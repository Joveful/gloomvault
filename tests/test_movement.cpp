#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "compiler/compiler.h"
#include "core/map_parser.h"
#include "game/pmove.h"
#include "game/trace.h"

namespace {

const gv::World& steps_world() {
    static const gv::World w = [] {
        std::ifstream f(std::string(GV_TEST_MAPS) + "/steps.map");
        std::stringstream ss;
        ss << f.rdbuf();
        gv::compiler::CompileOptions opt;
        opt.lighting = false;
        return gv::compiler::compile_map(gv::parse_map(ss.str()), opt).world;
    }();
    return w;
}

const gv::WorldCollider& steps_collider() {
    static const gv::WorldCollider c(steps_world());
    return c;
}

bool near(float a, float b, float eps) { return std::abs(a - b) < eps; }

// Runs pmove for `ticks` 60 Hz ticks with constant input.
void run(gv::PlayerState& ps, const gv::PlayerInput& in, int ticks, const gv::PmoveParams& p = {}) {
    for (int i = 0; i < ticks; ++i) gv::pmove(ps, in, steps_collider(), p, 1.0f / 60.0f);
}

gv::PlayerState standing_at(float x, float y) {
    gv::PlayerState ps;
    ps.origin = {x, y, 24.0f};
    return ps;
}

}  // namespace

TEST_CASE("collision brushes are emitted with bevels and clip contents") {
    const auto& w = steps_world();
    CHECK(!w.brushes.empty());
    bool clip = false;
    for (const auto& b : w.brushes) {
        CHECK(b.planes.size() >= 6);
        clip |= b.contents == gv::kBrushPlayerClip;
    }
    CHECK(clip);
}

TEST_CASE("trace: ray down hits the floor, box stops short of a wall") {
    const auto& w = steps_world();
    const auto ray = gv::trace_box(w, {0, -64, 100}, {0, -64, -100}, {}, {}, gv::kMaskShot);
    CHECK(ray.fraction < 1.0f);
    CHECK(near(ray.endpos.z, 0.0f, 0.1f));
    CHECK(ray.plane.normal.z > 0.99f);
    // Player box moving toward the +y wall (inner face y = 128) stops 16 units away.
    const auto box = gv::trace_box(w, {0, 64, 60}, {0, 400, 60}, gv::kPlayerMins, gv::kPlayerMaxs, gv::kMaskPlayer);
    CHECK(near(box.endpos.y, 112.0f, 0.1f));
    CHECK(!box.startsolid);
}

TEST_CASE("trace: start inside a brush is startsolid") {
    const auto& w = steps_world();
    const auto tr = gv::trace_box(w, {0, 0, -8}, {0, 0, -8}, {}, {}, gv::kMaskShot);
    CHECK(tr.startsolid);
    CHECK(gv::box_in_solid(steps_world(), {0, 0, 10}, gv::kPlayerMins, gv::kPlayerMaxs, gv::kMaskPlayer));
    CHECK(!gv::box_in_solid(steps_world(), {0, 0, 24.5f}, gv::kPlayerMins, gv::kPlayerMaxs, gv::kMaskPlayer));
}

TEST_CASE("clip brushes block players but not shots") {
    const auto& w = steps_world();
    const auto player = gv::trace_box(w, {0, -64, 60}, {-250, -64, 60}, gv::kPlayerMins, gv::kPlayerMaxs, gv::kMaskPlayer);
    CHECK(near(player.endpos.x, -128.0f, 0.1f));
    const auto shot = gv::trace_box(w, {0, -64, 60}, {-250, -64, 60}, {}, {}, gv::kMaskShot);
    CHECK(near(shot.endpos.x, -250.0f, 0.1f));
}

TEST_CASE("pmove: standing still stays put on the floor") {
    gv::PlayerState ps = standing_at(0, -64);
    run(ps, {}, 120);
    CHECK(ps.on_ground);
    CHECK(near(ps.origin.z, 24.0f, 0.05f));
    CHECK(near(ps.origin.x, 0.0f, 0.01f));
}

TEST_CASE("pmove: running reaches max speed, friction brings it to rest") {
    gv::PlayerState ps = standing_at(-100, -64);
    gv::PlayerInput in;
    in.forward = 1;
    in.yaw = 90;  // run along +y, across the room
    ps.origin = {-100, -100, 24};
    run(ps, in, 30);
    const float speed = std::hypot(ps.velocity.x, ps.velocity.y);
    CHECK(near(speed, 320.0f, 1.0f));
    run(ps, {}, 60);
    CHECK(std::hypot(ps.velocity.x, ps.velocity.y) == 0.0f);
}

TEST_CASE("pmove: an 18-unit step is climbed, a 19-unit step is not") {
    gv::PlayerInput in;
    in.forward = 1;
    in.yaw = 0;  // toward +x
    gv::PlayerState a = standing_at(0, -64);
    run(a, in, 60);
    CHECK(a.origin.x > 100.0f);
    CHECK(near(a.origin.z, 42.0f, 0.1f));  // standing on the step: 24 + 18
    gv::PlayerState b = standing_at(0, 64);
    run(b, in, 60);
    CHECK(near(b.origin.x, 48.0f, 0.1f));  // blocked at the step's face (64 - 16)
    CHECK(near(b.origin.z, 24.0f, 0.1f));
}

TEST_CASE("pmove: jump height and landing") {
    gv::PlayerState ps = standing_at(0, -64);
    gv::PlayerInput in;
    in.jump = true;
    float peak = 0;
    for (int i = 0; i < 90; ++i) {
        gv::pmove(ps, in, steps_collider(), {}, 1.0f / 60.0f);
        peak = std::max(peak, ps.origin.z);
    }
    // v^2 / 2g = 270^2 / 1600 = 45.6 units.
    CHECK(near(peak - 24.0f, 45.6f, 1.0f));
    CHECK(ps.on_ground);
    CHECK(near(ps.origin.z, 24.0f, 0.1f));
    // Holding jump does not jump again (unless pm_autohop).
    CHECK(ps.velocity.z == 0.0f);
}

TEST_CASE("pmove: air strafing gains speed beyond max speed") {
    // Mid-air with no floor nearby: high in the room, turning while strafing right.
    gv::PlayerState ps;
    ps.origin = {-60, -100, 150};
    ps.velocity = {320, 0, 0};
    gv::PmoveParams p;
    p.gravity = 0;  // isolate air acceleration
    gv::PlayerInput in;
    in.side = 1;   // strafe right...
    float yaw = 90; // ...while facing +y: right is +x, along the velocity
    for (int i = 0; i < 80; ++i) {
        // Keep the wish direction close to perpendicular to the velocity (89 degrees to the
        // right of it), as a player does by turning the mouse while strafing.
        const float vel_yaw = std::atan2(ps.velocity.y, ps.velocity.x) * 180.0f / gv::kPi;
        yaw = vel_yaw + 90.0f - 89.0f;  // strafe right => wishdir = yaw - 90
        in.yaw = yaw;
        gv::pmove(ps, in, steps_collider(), p, 1.0f / 60.0f);
        ps.origin = {-60, -100, 150};  // stay in open space
    }
    CHECK(std::hypot(ps.velocity.x, ps.velocity.y) > 360.0f);
}

TEST_CASE("pmove: air acceleration without turning does not exceed max speed") {
    gv::PlayerState ps;
    ps.origin = {-60, -100, 150};
    gv::PmoveParams p;
    p.gravity = 0;
    gv::PlayerInput in;
    in.forward = 1;
    for (int i = 0; i < 300; ++i) {
        gv::pmove(ps, in, steps_collider(), p, 1.0f / 60.0f);
        ps.origin = {-60, -100, 150};
    }
    CHECK(std::hypot(ps.velocity.x, ps.velocity.y) <= 30.5f);
}

TEST_CASE("clip_velocity removes the into-plane component") {
    const gv::Vec3 v = gv::clip_velocity({100, 0, -50}, {0, 0, 1});
    CHECK(v.x == 100.0f && v.z == 0.0f);
}
