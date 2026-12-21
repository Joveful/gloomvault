#pragma once

#include "core/math.h"
#include "render/world.h"

namespace gv {

struct TraceResult {
    float fraction = 1.0f;  // how far along start->end the box got (1 = all the way)
    Vec3 endpos;
    Plane plane;            // surface hit (valid when fraction < 1)
    bool startsolid = false;  // the box started inside a brush
    bool allsolid = false;    // ...and never left it
    int brush = -1;
    int entity = -1;  // Game::trace: index of the entity hit, kTracePlayer, or -1 for the world
};

constexpr int kTracePlayer = -2;

// Adds the brushes of one set (e.g. a door's submodel, displaced by `offset`) to a trace in
// progress: tr keeps the nearest hit across calls. Initialize tr with fraction 1.
void trace_brushes(const std::vector<CollisionBrush>& brushes, Vec3 offset, Vec3 start, Vec3 end, Vec3 mins,
                   Vec3 maxs, int mask, TraceResult& tr);

// Anything the player can bump into: the world plus moving brush entities.
class Collider {
public:
    virtual ~Collider() = default;
    virtual TraceResult trace(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask) const = 0;
};

class WorldCollider : public Collider {
public:
    explicit WorldCollider(const World& w) : world_(w) {}
    TraceResult trace(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask) const override;

private:
    const World& world_;
};

// Sweeps the box [mins, maxs] (relative to the moving origin) from start to end through
// the world's collision brushes whose contents match `mask`. A zero-size box is a ray.
TraceResult trace_box(const World& w, Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask);

// True if a box at `origin` overlaps a brush.
bool box_in_solid(const World& w, Vec3 origin, Vec3 mins, Vec3 maxs, int mask);

}  // namespace gv
