#include "game/trace.h"

#include <algorithm>

namespace gv {

namespace {

// Stop this far in front of surfaces, so the next move doesn't start touching them.
constexpr float kSurfaceEpsilon = 0.03125f;

void trace_brush(const CollisionBrush& b, int index, Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs,
                 TraceResult& tr) {
    float enter = -1.0f, leave = 1.0f;
    bool starts_out = false, gets_out = false;
    const Plane* hit = nullptr;
    for (const Plane& p : b.planes) {
        // Push the plane out by the box: use the box corner that reaches furthest into it.
        const Vec3 corner{p.normal.x < 0 ? maxs.x : mins.x, p.normal.y < 0 ? maxs.y : mins.y,
                          p.normal.z < 0 ? maxs.z : mins.z};
        const float dist = p.dist - dot(corner, p.normal);
        const float d1 = dot(start, p.normal) - dist;
        const float d2 = dot(end, p.normal) - dist;
        // Exactly touching (d1 == 0) counts as outside: a player placed right on the floor
        // stands on it instead of being stuck in it.
        if (d1 >= 0) starts_out = true;
        if (d2 > 0) gets_out = true;
        // Entirely in front of one plane (or sliding along it): misses the brush.
        if (d1 >= 0 && (d2 >= kSurfaceEpsilon || d2 >= d1)) return;
        if (d1 < 0 && d2 <= 0) continue;  // entirely behind this plane
        if (d1 > d2) {  // entering
            const float f = std::max(0.0f, (d1 - kSurfaceEpsilon) / (d1 - d2));
            if (f > enter) {
                enter = f;
                hit = &p;
            }
        } else {  // leaving
            const float f = std::min(1.0f, (d1 + kSurfaceEpsilon) / (d1 - d2));
            leave = std::min(leave, f);
        }
    }
    if (!starts_out) {
        tr.startsolid = true;
        tr.brush = index;
        if (!gets_out) {
            tr.allsolid = true;
            tr.fraction = 0.0f;
        }
        return;
    }
    if (hit && enter < leave && enter > -1.0f && enter < tr.fraction) {
        tr.fraction = std::max(0.0f, enter);
        tr.plane = *hit;
        tr.brush = index;
    }
}

}  // namespace

void trace_brushes(const std::vector<CollisionBrush>& brushes, Vec3 offset, Vec3 start, Vec3 end, Vec3 mins,
                   Vec3 maxs, int mask, TraceResult& tr) {
    // Moving the brushes by `offset` is the same as moving the trace by -offset.
    const Vec3 s = start - offset, e = end - offset;
    const Vec3 lo{std::min(s.x, e.x) + mins.x - 1, std::min(s.y, e.y) + mins.y - 1, std::min(s.z, e.z) + mins.z - 1};
    const Vec3 hi{std::max(s.x, e.x) + maxs.x + 1, std::max(s.y, e.y) + maxs.y + 1, std::max(s.z, e.z) + maxs.z + 1};
    for (std::size_t i = 0; i < brushes.size(); ++i) {
        const CollisionBrush& b = brushes[i];
        if (!(b.contents & mask)) continue;
        if (b.mins.x > hi.x || b.maxs.x < lo.x || b.mins.y > hi.y || b.maxs.y < lo.y || b.mins.z > hi.z ||
            b.maxs.z < lo.z)
            continue;
        const float before = tr.fraction;
        trace_brush(b, static_cast<int>(i), s, e, mins, maxs, tr);
        if (tr.fraction < before) tr.plane.dist += dot(tr.plane.normal, offset);
        if (tr.allsolid) break;
    }
    tr.endpos = tr.fraction == 1.0f ? end : start + (end - start) * tr.fraction;
}

TraceResult WorldCollider::trace(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask) const {
    return trace_box(world_, start, end, mins, maxs, mask);
}

TraceResult trace_box(const World& w, Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask) {
    TraceResult tr;
    // Swept bounds for a quick per-brush rejection.
    const Vec3 lo{std::min(start.x, end.x) + mins.x - 1, std::min(start.y, end.y) + mins.y - 1,
                  std::min(start.z, end.z) + mins.z - 1};
    const Vec3 hi{std::max(start.x, end.x) + maxs.x + 1, std::max(start.y, end.y) + maxs.y + 1,
                  std::max(start.z, end.z) + maxs.z + 1};
    for (std::size_t i = 0; i < w.brushes.size(); ++i) {
        const CollisionBrush& b = w.brushes[i];
        if (!(b.contents & mask)) continue;
        if (b.mins.x > hi.x || b.maxs.x < lo.x || b.mins.y > hi.y || b.maxs.y < lo.y ||
            b.mins.z > hi.z || b.maxs.z < lo.z)
            continue;
        trace_brush(b, static_cast<int>(i), start, end, mins, maxs, tr);
        if (tr.allsolid) break;
    }
    tr.endpos = tr.fraction == 1.0f ? end : start + (end - start) * tr.fraction;
    return tr;
}

bool box_in_solid(const World& w, Vec3 origin, Vec3 mins, Vec3 maxs, int mask) {
    return trace_box(w, origin, origin, mins, maxs, mask).startsolid;
}

}  // namespace gv
