// Cars and characters are shaped on the CPU: once per game update their points
// are written, already in world position, into dynamic vertex buffers. The game
// writes into a shadow copy here; before a redraw the real buffer is filled with
// a blend of the previous and current shapes.
#pragma once
#include <windows.h>
#include <d3d9.h>
#include <string.h>
#include <math.h>
#include <unordered_map>
#include <vector>
#include "interp.h"
#include "rigid.h"

namespace vbuf {

struct Buffer {
    std::vector<BYTE> cur, out;  // what the game wrote, and what was last sent to the card
    DWORD fvf = 0;
    unsigned serial = 1, outSerial = 0, changeFrame = 0;
    UINT lockOffset = 0, lockSize = 0;
    void* real = nullptr;
    bool blended = false;  // the real buffer holds a blend, not the current shape
};
// One drawn object's shape in this update and the one before. Some objects are
// kept in two buffers that take turns, so this is not stored with the buffer.
struct History {
    std::vector<BYTE> latest, prev;
    const void* vb = nullptr;
    unsigned serial = 0, tick = 0, frame = 0, changeFrame = 0;
    bool follows = false;  // changed in the update right after the previous change
    float middle[3] = {};  // where the object is, to tell look-alikes apart
    std::vector<rigid::Motion> motions;  // one per solid piece
    std::vector<BYTE> piece;             // which motion each point follows; empty when there is one
    unsigned born = 0;
};
static std::unordered_map<const void*, Buffer> buffers;
static std::unordered_map<unsigned long long, std::vector<History>> histories;
static unsigned blendedDraws;

typedef HRESULT(WINAPI* LockFn)(IDirect3DVertexBuffer9*, UINT, UINT, void**, DWORD);
typedef HRESULT(WINAPI* UnlockFn)(IDirect3DVertexBuffer9*);
static LockFn o_Lock;
static UnlockFn o_Unlock;

static void Created(const void* vb, UINT length, DWORD usage, DWORD fvf) {
    buffers.erase(vb);  // the address may have belonged to a released buffer
    if (!(usage & D3DUSAGE_DYNAMIC)) return;
    Buffer& b = buffers[vb];
    b.cur.resize(length);
    b.fvf = fvf;
}

static HRESULT WINAPI h_Lock(IDirect3DVertexBuffer9* v, UINT off, UINT size, void** data, DWORD flags) {
    HRESULT hr = o_Lock(v, off, size, data, flags);
    auto it = buffers.find(v);
    if (FAILED(hr) || it == buffers.end() || (flags & D3DLOCK_READONLY)) return hr;
    Buffer& b = it->second;
    if (off >= b.cur.size()) return hr;
    b.lockOffset = off;
    b.lockSize = size && off + size <= b.cur.size() ? size : (UINT)b.cur.size() - off;
    b.real = *data;
    *data = b.cur.data() + off;
    return hr;
}

static HRESULT WINAPI h_Unlock(IDirect3DVertexBuffer9* v) {
    auto it = buffers.find(v);
    if (it != buffers.end() && it->second.real) {
        Buffer& b = it->second;
        memcpy(b.real, b.cur.data() + b.lockOffset, b.lockSize);
        b.real = nullptr;
        b.blended = false;
        b.serial++;
    }
    return o_Unlock(v);
}

static bool Moved(const std::vector<BYTE>& before, const BYTE* now, size_t size, UINT stride) {
    if (before.size() != size) return true;
    for (size_t at = 0; at + 12 <= size; at += stride) {
        const float* a = (const float*)(now + at);
        const float* c = (const float*)&before[at];
        if (fabsf(a[0] - c[0]) > 0.001f || fabsf(a[1] - c[1]) > 0.001f || fabsf(a[2] - c[2]) > 0.001f) return true;
    }
    return false;
}

// Called before a draw, after the camera has been resolved for this frame.
// `signature` names the object being drawn; first/count are its points.
static void Prepare(const void* vb, UINT stride, UINT offset, UINT first, UINT count, unsigned long long signature) {
    auto it = buffers.find(vb);
    if (it == buffers.end() || stride < 12 || !count) return;
    Buffer& b = it->second;
    // pre-transformed screen positions are left alone
    if (b.fvf && (b.fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ) return;
    size_t start = offset + (size_t)first * stride, size = (size_t)count * stride;
    if (start + size > b.cur.size()) return;

    const BYTE* now = b.cur.data() + start;
    // Look-alikes, such as the four wheels, are told apart by where they are.
    float middle[3] = {};
    for (size_t at = 0; at + 12 <= size; at += stride)
        for (int c = 0; c < 3; c++) middle[c] += ((const float*)(now + at))[c] / count;
    std::vector<History>& same = histories[signature];
    History* found = nullptr;
    float best = interp::MAX_STEP * interp::MAX_STEP;
    for (History& k : same) {
        if (k.frame == interp::frame) continue;
        float far2 = 0;
        bool still = interp::tick - (k.tick > k.born ? k.tick : k.born) >= 2;
        for (int c = 0; c < 3; c++) far2 += (middle[c] - k.middle[c]) * (middle[c] - k.middle[c]);
        // something that has been standing still cannot jump far; a neighbour is another object
        if (far2 < best && (!still || far2 < 4.0f)) { best = far2; found = &k; }
    }
    if (!found) { same.emplace_back(); found = &same.back(); found->born = interp::tick; }
    History& h = *found;
    h.frame = interp::frame;
    memcpy(h.middle, middle, sizeof middle);

    if (h.vb != vb || h.serial != b.serial || h.latest.size() != size) {
        if (Moved(h.latest, now, size, stride)) {
            if (interp::frame - h.changeFrame > 1) interp::Changed();
            h.follows = h.tick && interp::tick == h.tick + 1;
            h.tick = interp::tick;
            h.changeFrame = interp::frame;
            h.prev.swap(h.latest);
            h.latest.assign(now, now + size);
            h.motions.clear();
            h.piece.clear();
            if (h.follows && h.prev.size() == size) {
                h.motions.push_back(rigid::Fit(h.prev.data(), h.latest.data(), count, stride));
                std::vector<std::vector<UINT>> members;
                if (!h.motions[0].solid && rigid::Split(h.prev.data(), count, stride, h.piece, members)) {
                    h.motions.clear();
                    for (auto& m : members) h.motions.push_back(rigid::Fit(h.prev.data(), h.latest.data(), m.size(), stride, m.data()));
                } else {
                    h.piece.clear();
                }
            }
        }
        h.latest.assign(now, now + size);        h.vb = vb;
        h.serial = b.serial;
    }
    float t = interp::Phase();
    bool blend = interp::enabled && h.follows && h.tick == interp::tick && t != 1.0f && h.prev.size() == size;
    if (!blend && !b.blended) return;

    if (b.outSerial != b.serial) { b.out = b.cur; b.outSerial = b.serial; }
    BYTE* out = b.out.data() + start;
    memcpy(out, now, size);
    if (blend) {
        const float limit = interp::MAX_STEP * interp::MAX_STEP;
        for (size_t at = 0; at + 12 <= size; at += stride) {
            float* to = (float*)(out + at);
            const float* from = (const float*)&h.prev[at];
            float dx = to[0] - from[0], dy = to[1] - from[1], dz = to[2] - from[2];
            if (!(dx * dx + dy * dy + dz * dz < limit)) continue;  // a different thing now uses this slot
            size_t which = h.piece.empty() ? 0 : h.piece[at / stride];
            if (which < h.motions.size() && h.motions[which].solid) {  // turn a solid piece, do not slide its points
                const rigid::Motion& m = h.motions[which];
                float in[3] = {from[0] - m.from[0], from[1] - m.from[1], from[2] - m.from[2]}, turned[3];
                rigid::Turn(m.axis, m.angle * t, in, turned);
                for (int c = 0; c < 3; c++) to[c] = turned[c] + m.from[c] + (m.to[c] - m.from[c]) * t;
                continue;
            }
            to[0] = from[0] + dx * t;
            to[1] = from[1] + dy * t;
            to[2] = from[2] + dz * t;
        }
        blendedDraws++;
    }
    IDirect3DVertexBuffer9* v = (IDirect3DVertexBuffer9*)vb;
    void* data;
    if (FAILED(o_Lock(v, 0, 0, &data, D3DLOCK_DISCARD))) return;
    memcpy(data, b.out.data(), b.out.size());
    o_Unlock(v);
    b.blended = true;
}

// Forget objects that have not been drawn for a while.
static void EndFrame() {
    if (interp::frame % 120) return;
    for (auto it = histories.begin(); it != histories.end();)
    {
        auto& same = it->second;
        for (size_t i = same.size(); i--;)
            if (interp::frame - same[i].frame > 60) { same[i] = std::move(same.back()); same.pop_back(); }
        it = same.empty() ? histories.erase(it) : ++it;
    }
}

}  // namespace vbuf
