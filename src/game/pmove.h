#pragma once

#include "core/math.h"
#include "game/trace.h"
#include "render/world.h"

namespace gv {

// Player hull, in the era's units: 32 wide, 56 tall, origin 24 above the feet.
inline constexpr Vec3 kPlayerMins{-16, -16, -24};
inline constexpr Vec3 kPlayerMaxs{16, 16, 32};
inline constexpr float kPlayerEyeHeight = 22.0f;

struct PmoveParams {
    float gravity = 800.0f;
    float friction = 4.0f;
    float stop_speed = 100.0f;   // friction acts as if at least this fast: quick stops
    float accelerate = 10.0f;
    float air_accelerate = 10.0f;
    float air_wish_cap = 30.0f;  // max speed gained toward wishdir per air tick: strafe-jumping
    float max_speed = 320.0f;
    float jump_speed = 270.0f;
    float step_size = 18.0f;
    bool auto_hop = false;       // jump again while holding the key
};

struct PlayerInput {
    float forward = 0;  // -1..1
    float side = 0;     // -1..1, positive = right
    float speed_scale = 1.0f;  // < 1 while "walk" is held
    bool jump = false;
    float yaw = 0;      // degrees
};

struct PlayerState {
    Vec3 origin;
    Vec3 velocity;
    bool on_ground = false;
    Plane ground_plane;
    bool jump_held = false;  // jump must be released before it triggers again
    float stepped = 0.0f;    // height climbed by a step this tick (for view smoothing)
};

// Advances the player one tick of `dt` seconds.
void pmove(PlayerState& ps, const PlayerInput& in, const Collider& world, const PmoveParams& p, float dt);

// Removes the part of `v` going into the plane with normal n. Exposed for tests.
Vec3 clip_velocity(Vec3 v, Vec3 n, float overbounce = 1.0f);

}  // namespace gv
