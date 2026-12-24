// In-between pictures. The game redraws the whole scene many times per 29.97 Hz
// update with identical matrices. For each object (and the camera) this keeps the
// matrix of the previous and current update and hands out a blend of the two, so
// the redraws show movement. The picture runs one update (33 ms) behind.
#pragma once
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <unordered_map>
#include <vector>

namespace interp {

const double PERIOD = 1.0 / 29.97;
const float MAX_STEP = 15.0f;         // furthest an object moves in one update; more is a different object
const float MAX_CAMERA_STEP = 50.0f;  // more is a camera cut
const float MIN_TURN_COS = 0.7f;      // turned further than about 45 degrees: do not blend the rotation

struct Track { D3DMATRIX prev, cur; unsigned tick, frame, born; };

static std::unordered_map<unsigned long long, std::vector<Track>> tracks;
static bool enabled = true;
static unsigned tick = 1, frame = 1;
static double tickStart, frameStart;
static struct { unsigned moved, added; float maxStep, maxCameraStep; } stats;
static char kind;  // how the last Resolve matched: same, moved or new

static double Now() {
    static LARGE_INTEGER rate;
    LARGE_INTEGER c;
    if (!rate.QuadPart) QueryPerformanceFrequency(&rate);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / rate.QuadPart;
}

// Something moved, so the game has run an update since the last one we saw.
static void Changed() {
    if (frameStart - tickStart < PERIOD * 0.5) return;
    // Updates are evenly spaced but only noticed at the next redraw, so keep a
    // steady clock and nudge it towards what is seen.
    double predicted = tickStart + PERIOD;
    tickStart = fabs(frameStart - predicted) < PERIOD ? predicted + (frameStart - predicted) * 0.05 : frameStart;
    tick++;
}

static float RowDot(const D3DMATRIX& a, const D3DMATRIX& b, int r) {
    return a.m[r][0] * b.m[r][0] + a.m[r][1] * b.m[r][1] + a.m[r][2] * b.m[r][2];
}
static bool SimilarTurn(const D3DMATRIX& a, const D3DMATRIX& b) {
    for (int r = 0; r < 3; r++) {
        float len = sqrtf(RowDot(a, a, r) * RowDot(b, b, r));
        if (len > 1e-8f && RowDot(a, b, r) < MIN_TURN_COS * len) return false;
    }
    return true;
}

static D3DMATRIX Blend(const D3DMATRIX& a, const D3DMATRIX& b, float t) {
    D3DMATRIX out = b;
    for (int c = 0; c < 3; c++) out.m[3][c] = a.m[3][c] + (b.m[3][c] - a.m[3][c]) * t;
    if (!SimilarTurn(a, b)) return out;  // fast spin: keep the newest rotation
    for (int r = 0; r < 3; r++) {
        float la = sqrtf(RowDot(a, a, r)), lb = sqrtf(RowDot(b, b, r)), v[3], lv = 0;
        for (int c = 0; c < 3; c++) { v[c] = a.m[r][c] + (b.m[r][c] - a.m[r][c]) * t; lv += v[c] * v[c]; }
        if (lv < 1e-12f) continue;
        float scale = (la + (lb - la) * t) / sqrtf(lv);
        for (int c = 0; c < 3; c++) out.m[r][c] = v[c] * scale;
    }
    return out;
}

// Turns a view matrix into the camera's own position and rotation, and back.
static D3DMATRIX Invert(const D3DMATRIX& m) {
    D3DMATRIX out = m;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) out.m[r][c] = m.m[c][r];
    for (int c = 0; c < 3; c++)
        out.m[3][c] = -(m.m[3][0] * out.m[0][c] + m.m[3][1] * out.m[1][c] + m.m[3][2] * out.m[2][c]);
    return out;
}

// How far between the previous and current update this frame is.
static float Phase() {
    // Slightly outside 0..1 carries on at the same speed, which keeps the motion
    // even when an update is noticed early or late. Much later means it stopped.
    double t = (frameStart - tickStart) / PERIOD;
    return t > 1.6 ? 1 : t < -0.5 ? -0.5f : (float)t;
}

// Finds which tracked object this matrix belongs to and returns what to draw.
static D3DMATRIX Resolve(unsigned long long key, const D3DMATRIX& m, bool camera) {
    std::vector<Track>& list = tracks[key];
    Track* found = nullptr;
    for (Track& k : list)
        if (!memcmp(&k.cur, &m, sizeof m)) { found = &k; break; }
    kind = found ? 's' : 'm';
    if (!found) {
        float best = camera ? MAX_CAMERA_STEP : MAX_STEP;
        best *= best;
        for (Track& k : list) {
            if (k.frame == frame) continue;
            float d = 0;
            for (int c = 0; c < 3; c++) {
                // where it should be if it keeps its speed
                float expected = k.cur.m[3][c] * 2 - k.prev.m[3][c];
                d += (m.m[3][c] - expected) * (m.m[3][c] - expected);
            }
            // far away and turned differently is another object; close by may just be spinning fast
            // something that has been standing still cannot jump far; a neighbour is another object
            bool still = !camera && interp::tick - (k.tick > k.born ? k.tick : k.born) >= 2;
            if (still && d >= 4.0f) continue;
            if (d < best && (d < 25.0f || SimilarTurn(k.cur, m))) { best = d; found = &k; }
        }
        if (found) {
            Changed();
            float step = 0;
            for (int c = 0; c < 3; c++) step += (m.m[3][c] - found->cur.m[3][c]) * (m.m[3][c] - found->cur.m[3][c]);
            float& most = camera ? stats.maxCameraStep : stats.maxStep;
            if (sqrtf(step) > most) most = sqrtf(step);
            stats.moved++;
            found->prev = found->cur;
            found->cur = m;
            found->tick = tick;
        } else {
            list.push_back({m, m, 0, frame, interp::tick});
            stats.added++;
            kind = 'n';
            return m;
        }
    }
    found->frame = frame;
    if (!enabled || found->tick != tick) return found->cur;  // standing still since the last update
    return Blend(found->prev, found->cur, Phase());
}

static void EndFrame() {
    double now = Now();
    frameStart = now;
    frame++;
    if (frame % 120) return;
    // forget objects not drawn for a while
    for (auto it = tracks.begin(); it != tracks.end();) {
        auto& list = it->second;
        for (size_t i = list.size(); i--;)
            if (frame - list[i].frame > 60) { list[i] = list.back(); list.pop_back(); }
        it = list.empty() ? tracks.erase(it) : ++it;
    }
}

}  // namespace interp
