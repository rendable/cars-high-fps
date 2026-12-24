// Does a set of points move as one solid piece between two updates, and if so,
// how does it turn? Spinning wheels need this: sliding each point in a straight
// line would squash them.
#pragma once
#include <math.h>
#include <windows.h>
#include <unordered_map>
#include <vector>

namespace rigid {

struct Motion {
    bool solid = false;
    float from[3] = {}, to[3] = {};  // middle of the points before and after
    float axis[3] = {}, angle = 0;  // turn between them
    float error = -1;               // misfit relative to the size of the piece
};

// Largest eigenvector of a symmetric 4x4 (Jacobi rotations).
static void Eigen(double a[4][4], double out[4]) {
    double v[4][4] = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1}};
    for (int sweep = 0; sweep < 20; sweep++)
        for (int p = 0; p < 3; p++)
            for (int q = p + 1; q < 4; q++) {
                if (fabs(a[p][q]) < 1e-12) continue;
                double theta = 0.5 * atan2(2 * a[p][q], a[q][q] - a[p][p]), c = cos(theta), s = sin(theta);
                for (int k = 0; k < 4; k++) {
                    double x = a[k][p], y = a[k][q];
                    a[k][p] = c * x - s * y; a[k][q] = s * x + c * y;
                }
                for (int k = 0; k < 4; k++) {
                    double x = a[p][k], y = a[q][k];
                    a[p][k] = c * x - s * y; a[q][k] = s * x + c * y;
                    x = v[k][p]; y = v[k][q];
                    v[k][p] = c * x - s * y; v[k][q] = s * x + c * y;
                }
            }
    int best = 0;
    for (int i = 1; i < 4; i++) if (a[i][i] > a[best][best]) best = i;
    for (int i = 0; i < 4; i++) out[i] = v[i][best];
}

static void Turn(const float axis[3], float angle, const float in[3], float out[3]) {
    float c = cosf(angle), s = sinf(angle);
    float dot = axis[0] * in[0] + axis[1] * in[1] + axis[2] * in[2];
    for (int i = 0; i < 3; i++) {
        int j = (i + 1) % 3, k = (i + 2) % 3;
        out[i] = in[i] * c + (axis[j] * in[k] - axis[k] * in[j]) * s + axis[i] * dot * (1 - c);
    }
}

static Motion Fit(const BYTE* before, const BYTE* after, size_t n, UINT stride, const UINT* which = nullptr) {
    Motion m;
    if (n < 4) return m;
    auto at = [&](const BYTE* data, size_t i) { return (const float*)(data + (size_t)(which ? which[i] : i) * stride); };
    double a[3] = {}, b[3] = {}, h[3][3] = {};
    for (size_t i = 0; i < n; i++)
        for (int c = 0; c < 3; c++) { a[c] += at(before, i)[c]; b[c] += at(after, i)[c]; }
    for (int c = 0; c < 3; c++) { a[c] /= n; b[c] /= n; m.from[c] = (float)a[c]; m.to[c] = (float)b[c]; }
    double size2 = 0;
    for (size_t i = 0; i < n; i++) {
        const float* p = at(before, i);
        const float* q = at(after, i);
        for (int r = 0; r < 3; r++) {
            size2 += (p[r] - a[r]) * (p[r] - a[r]);
            for (int c = 0; c < 3; c++) h[r][c] += (p[r] - a[r]) * (q[c] - b[c]);
        }
    }
    if (size2 < 1e-9) return m;
    double k[4][4] = {
        {h[0][0] + h[1][1] + h[2][2], h[1][2] - h[2][1], h[2][0] - h[0][2], h[0][1] - h[1][0]},
        {h[1][2] - h[2][1], h[0][0] - h[1][1] - h[2][2], h[0][1] + h[1][0], h[2][0] + h[0][2]},
        {h[2][0] - h[0][2], h[0][1] + h[1][0], -h[0][0] + h[1][1] - h[2][2], h[1][2] + h[2][1]},
        {h[0][1] - h[1][0], h[2][0] + h[0][2], h[1][2] + h[2][1], -h[0][0] - h[1][1] + h[2][2]}};
    double q[4];
    Eigen(k, q);
    if (q[0] < 0) for (double& x : q) x = -x;  // the shorter way round
    double len = sqrt(q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    m.angle = (float)(2 * atan2(len, q[0]));
    for (int i = 0; i < 3; i++) m.axis[i] = len > 1e-9 ? (float)(q[i + 1] / len) : (i == 0);
    double miss = 0;
    for (size_t i = 0; i < n; i++) {
        const float* p = at(before, i);
        const float* t = at(after, i);
        float in[3] = {p[0] - m.from[0], p[1] - m.from[1], p[2] - m.from[2]}, out[3];
        Turn(m.axis, m.angle, in, out);
        for (int c = 0; c < 3; c++) miss += (out[c] + m.to[c] - t[c]) * (out[c] + m.to[c] - t[c]);
    }
    m.error = (float)sqrt(miss / size2);
    m.solid = m.error < 0.05f;
    return m;
}

// One draw can hold several separate things, such as all four wheels, each
// turning about its own axle. Points close to each other form one piece.
static const size_t MAX_PIECES = 24;
static bool Split(const BYTE* data, size_t n, UINT stride, std::vector<BYTE>& piece, std::vector<std::vector<UINT>>& members) {
    const float cell = 0.6f;
    auto key = [](int x, int y, int z) { return ((unsigned long long)(x & 0x1fffff) << 42) | ((unsigned long long)(y & 0x1fffff) << 21) | (unsigned long long)(z & 0x1fffff); };
    std::unordered_map<unsigned long long, std::vector<UINT>> cells;
    for (size_t i = 0; i < n; i++) {
        const float* p = (const float*)(data + i * stride);
        cells[key((int)floorf(p[0] / cell), (int)floorf(p[1] / cell), (int)floorf(p[2] / cell))].push_back((UINT)i);
    }
    piece.assign(n, 255);
    members.clear();
    std::vector<unsigned long long> todo;
    for (auto& start : cells) {
        if (piece[start.second[0]] != 255) continue;
        if (members.size() == MAX_PIECES) return false;
        BYTE id = (BYTE)members.size();
        members.emplace_back();
        for (UINT i : start.second) piece[i] = id;
        todo.assign(1, start.first);
        while (!todo.empty()) {
            unsigned long long at = todo.back();
            todo.pop_back();
            for (UINT i : cells[at]) members[id].push_back(i);
            int x = (int)(at >> 42), y = (int)((at >> 21) & 0x1fffff), z = (int)(at & 0x1fffff);
            for (int dx = -1; dx <= 1; dx++)
                for (int dy = -1; dy <= 1; dy++)
                    for (int dz = -1; dz <= 1; dz++) {
                        auto next = cells.find(key(x + dx, y + dy, z + dz));
                        if (next == cells.end() || piece[next->second[0]] != 255) continue;
                        for (UINT i : next->second) piece[i] = id;
                        todo.push_back(next->first);
                    }
        }
    }
    return members.size() > 1;
}

}  // namespace rigid