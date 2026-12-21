#include "game/pmove.h"

#include <cmath>

#include "game/trace.h"

namespace gv {

namespace {

constexpr float kMinWalkNormal = 0.7f;  // steeper than ~45 degrees is a wall
constexpr int kMaxClipPlanes = 5;

TraceResult player_trace(const Collider& w, Vec3 a, Vec3 b) {
    return w.trace(a, b, kPlayerMins, kPlayerMaxs, kMaskPlayer);
}

void categorize_position(PlayerState& ps, const Collider& w) {
    // Moving up fast (a jump) never counts as standing.
    if (ps.velocity.z > 180.0f) {
        ps.on_ground = false;
        return;
    }
    const TraceResult tr = player_trace(w, ps.origin, ps.origin - Vec3{0, 0, 1});
    ps.on_ground = tr.fraction < 1.0f && !tr.allsolid && tr.plane.normal.z >= kMinWalkNormal;
    if (ps.on_ground) {
        ps.ground_plane = tr.plane;
        // Snap down onto the floor so the player doesn't hover.
        if (!tr.startsolid) ps.origin = tr.endpos;
    }
}

void apply_friction(PlayerState& ps, const PmoveParams& p, float dt) {
    if (!ps.on_ground) return;
    Vec3 v = ps.velocity;
    v.z = 0;
    const float speed = length(v);
    if (speed < 1.0f) {
        ps.velocity.x = ps.velocity.y = 0;
        return;
    }
    const float control = std::max(speed, p.stop_speed);
    const float new_speed = std::max(0.0f, speed - control * p.friction * dt);
    const float scale = new_speed / speed;
    ps.velocity.x *= scale;
    ps.velocity.y *= scale;
}

void accelerate(PlayerState& ps, Vec3 wishdir, float wishspeed, float accel, float dt) {
    const float current = dot(ps.velocity, wishdir);
    const float add = wishspeed - current;
    if (add <= 0) return;
    ps.velocity += wishdir * std::min(add, accel * wishspeed * dt);
}

// In the air the speed gained toward wishdir is capped (30), but the acceleration rate still
// uses the full wishspeed. Turning while strafing keeps wishdir nearly perpendicular to the
// velocity, so "current" stays small and speed keeps growing: strafe-jumping.
void air_accelerate(PlayerState& ps, Vec3 wishdir, float wishspeed, const PmoveParams& p, float dt) {
    const float capped = std::min(wishspeed, p.air_wish_cap);
    const float current = dot(ps.velocity, wishdir);
    const float add = capped - current;
    if (add <= 0) return;
    ps.velocity += wishdir * std::min(add, p.air_accelerate * wishspeed * dt);
}

// Moves along velocity, sliding along anything hit. Returns false if completely blocked.
bool slide_move(PlayerState& ps, const Collider& w, float dt) {
    Vec3 planes[kMaxClipPlanes];
    int num_planes = 0;
    const Vec3 primal = ps.velocity;
    float time_left = dt;
    for (int bump = 0; bump < 4; ++bump) {
        if (length(ps.velocity) == 0.0f) break;
        const Vec3 end = ps.origin + ps.velocity * time_left;
        const TraceResult tr = player_trace(w, ps.origin, end);
        if (tr.allsolid) {
            ps.velocity = {};  // stuck inside a brush
            return false;
        }
        if (tr.fraction > 0) {
            ps.origin = tr.endpos;
            num_planes = 0;
        }
        if (tr.fraction == 1.0f) break;
        time_left -= time_left * tr.fraction;
        if (num_planes >= kMaxClipPlanes) {
            ps.velocity = {};
            return false;
        }
        planes[num_planes++] = tr.plane.normal;

        // Find a velocity that slides along every plane touched so far.
        int i = 0;
        for (; i < num_planes; ++i) {
            const Vec3 v = clip_velocity(primal, planes[i]);
            int j = 0;
            for (; j < num_planes; ++j)
                if (j != i && dot(v, planes[j]) < 0) break;
            if (j == num_planes) {
                ps.velocity = v;
                break;
            }
        }
        if (i == num_planes) {
            // In a crease between two planes: slide along their shared edge.
            if (num_planes != 2) {
                ps.velocity = {};
                return false;
            }
            const Vec3 dir = cross(planes[0], planes[1]);
            ps.velocity = dir * dot(dir, ps.velocity);
        }
        // Never bounce back against the original direction (no jitter in corners).
        if (dot(ps.velocity, primal) <= 0) {
            ps.velocity = {};
            break;
        }
    }
    return true;
}

// Ground movement: try a plain slide, and also "step up, slide, step down"; keep whichever
// gets further horizontally. That's how stairs work without ramps.
void ground_move(PlayerState& ps, const Collider& w, const PmoveParams& p, float dt) {
    const Vec3 start_o = ps.origin, start_v = ps.velocity;
    slide_move(ps, w, dt);
    const Vec3 down_o = ps.origin, down_v = ps.velocity;

    ps.origin = start_o;
    ps.velocity = start_v;
    const TraceResult up = player_trace(w, ps.origin, ps.origin + Vec3{0, 0, p.step_size});
    if (up.allsolid) {
        ps.origin = down_o;
        ps.velocity = down_v;
        return;
    }
    ps.origin = up.endpos;
    slide_move(ps, w, dt);
    const TraceResult down = player_trace(w, ps.origin, ps.origin - Vec3{0, 0, p.step_size + 1.0f});
    // Stepping onto something too steep to stand on doesn't count.
    if (down.allsolid || (down.fraction < 1.0f && down.plane.normal.z < kMinWalkNormal)) {
        ps.origin = down_o;
        ps.velocity = down_v;
        return;
    }
    ps.origin = down.endpos;
    const Vec3 up_o = ps.origin;
    const float down_dist = (down_o.x - start_o.x) * (down_o.x - start_o.x) +
                            (down_o.y - start_o.y) * (down_o.y - start_o.y);
    const float up_dist = (up_o.x - start_o.x) * (up_o.x - start_o.x) +
                          (up_o.y - start_o.y) * (up_o.y - start_o.y);
    if (down_dist >= up_dist) {
        ps.origin = down_o;
        ps.velocity = down_v;
        return;
    }
    // Keep the stepped result, but the vertical speed of the plain move.
    ps.velocity.z = down_v.z;
    if (ps.origin.z > down_o.z + 0.5f) ps.stepped = ps.origin.z - down_o.z;
}

}  // namespace

Vec3 clip_velocity(Vec3 v, Vec3 n, float overbounce) {
    const float backoff = dot(v, n) * overbounce;
    Vec3 out = v - n * backoff;
    // Kill tiny leftovers so the player comes to rest.
    if (std::abs(out.x) < 0.1f) out.x = 0;
    if (std::abs(out.y) < 0.1f) out.y = 0;
    if (std::abs(out.z) < 0.1f) out.z = 0;
    return out;
}

void pmove(PlayerState& ps, const PlayerInput& in, const Collider& w, const PmoveParams& p, float dt) {
    ps.stepped = 0.0f;
    categorize_position(ps, w);

    // Wish direction on the horizontal plane, from yaw only.
    const float yaw = deg_to_rad(in.yaw);
    const Vec3 forward{std::cos(yaw), std::sin(yaw), 0};
    const Vec3 right{std::sin(yaw), -std::cos(yaw), 0};
    Vec3 wishvel = forward * in.forward + right * in.side;
    float wishspeed = std::min(1.0f, length(wishvel)) * p.max_speed * in.speed_scale;
    const Vec3 wishdir = normalize(wishvel);

    // Jump.
    if (in.jump) {
        if (ps.on_ground && (!ps.jump_held || p.auto_hop)) {
            ps.velocity.z = p.jump_speed;
            ps.on_ground = false;
        }
        ps.jump_held = true;
    } else {
        ps.jump_held = false;
    }

    if (ps.on_ground) {
        apply_friction(ps, p, dt);
        accelerate(ps, wishdir, wishspeed, p.accelerate, dt);
        ps.velocity.z = 0;
        ground_move(ps, w, p, dt);
    } else {
        air_accelerate(ps, wishdir, wishspeed, p, dt);
        // Gravity: half before the move and half after gives an exact parabola.
        ps.velocity.z -= p.gravity * dt * 0.5f;
        slide_move(ps, w, dt);
        ps.velocity.z -= p.gravity * dt * 0.5f;
    }
    categorize_position(ps, w);
    if (ps.on_ground && ps.velocity.z < 0) ps.velocity.z = 0;
}

}  // namespace gv
