// e1m1 end to end: compiles sealed, has the planned content, and can be walked from the
// start to the exit (monsters removed) with the player's own movement code: doors open,
// stairs climb, the key opens the vault, both secrets are reachable.

#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "compiler/compiler.h"
#include "core/map_parser.h"
#include "game/game.h"

namespace {

const gv::compiler::CompileResult& e1m1() {
    static const gv::compiler::CompileResult r = [] {
        std::ifstream f(std::string(GV_TEST_MAPS) + "/../../maps/e1m1.map");
        std::stringstream ss;
        ss << f.rdbuf();
        gv::compiler::CompileOptions opt;
        opt.lighting = false;
        return gv::compiler::compile_map(gv::parse_map(ss.str()), opt);
    }();
    return r;
}

void peaceful(gv::Game& g) {
    g.load(e1m1().world);
    for (gv::Entity& e : g.ents)
        if (e.monster != gv::MonsterKind::None) e.active = false;
    g.stats.god = true;
}

// Walks toward (x, y), jumping when blocked. True once within 20 units.
bool walk_to(gv::Game& g, float x, float y, int max_ticks = 900) {
    int stuck = 0;
    for (int i = 0; i < max_ticks; ++i) {
        const float dx = x - g.player.origin.x, dy = y - g.player.origin.y;
        if (std::hypot(dx, dy) < 20.0f || g.level_complete) return true;
        gv::PlayerInput in;
        in.yaw = std::atan2(dy, dx) * 180.0f / gv::kPi;
        in.forward = 1.0f;
        in.jump = stuck > 15 && stuck % 30 < 15;
        g.tick(in, gv::PmoveParams{}, 1.0f / 60.0f);
        stuck = std::hypot(g.player.velocity.x, g.player.velocity.y) < 40.0f ? stuck + 1 : 0;
    }
    std::printf("    stuck at %.0f %.0f %.0f heading for %.0f %.0f\n", g.player.origin.x, g.player.origin.y,
                g.player.origin.z, x, y);
    return false;
}

void wait(gv::Game& g, int ticks) {
    for (int i = 0; i < ticks; ++i) g.tick({}, gv::PmoveParams{}, 1.0f / 60.0f);
}

}  // namespace

TEST_CASE("e1m1 compiles sealed with its content") {
    const auto& r = e1m1();
    CHECK(r.error.empty());
    CHECK(!r.stats.leaked);
    gv::Game g;
    g.load(r.world);
    CHECK(g.stats.total_monsters >= 15 && g.stats.total_monsters <= 25);
    CHECK(g.stats.total_secrets == 2);
    int liquids = 0, doors = 0;
    for (const gv::Entity& e : g.ents) {
        liquids += e.classname == "func_liquid";
        doors += e.classname == "func_door";
    }
    CHECK(liquids == 1);
    CHECK(doors == 4);
}

TEST_CASE("e1m1 can be walked start to exit") {
    gv::Game g;
    peaceful(g);
    const float route1[][2] = {{-300, 0}, {-170, 0}, {-20, 0}, {120, 0}, {288, 0}, {460, 0},
                               {760, 0},  {960, 0},  {1180, 0}, {1344, 0}};
    for (const auto& p : route1) CHECK(walk_to(g, p[0], p[1]));
    CHECK(g.stats.keys & gv::kKeyBronze);
    CHECK(g.stats.weapons & (1 << gv::kRivetGun));
    const float route2[][2] = {{1180, 0}, {960, 0}, {760, 0}, {460, 0}, {288, 0}, {120, 0},
                               {64, 250}, {64, 400}, {64, 620}, {208, 780}, {208, 925}};
    for (const auto& p : route2) CHECK(walk_to(g, p[0], p[1]));
    CHECK(g.level_complete);
}

TEST_CASE("e1m1 crypt secret: the button opens the wall") {
    gv::Game g;
    peaceful(g);
    walk_to(g, -600, 112);
    walk_to(g, -700, 112, 60);  // lean on the button
    wait(g, 120);
    CHECK(walk_to(g, -448, -150));
    CHECK(walk_to(g, -448, -280));
    CHECK(g.stats.secrets == 1);
    CHECK(g.stats.armor == 150);
}

TEST_CASE("e1m1 courtyard secret: up the crates to the alcove") {
    gv::Game g;
    peaceful(g);
    for (const auto& p : {std::array<float, 2>{-170, 0}, {-20, 0}, {120, 0}, {288, 0}, {460, 0}, {470, -200}, {512, -296},
                          {592, -304}, {592, -370}})
        CHECK(walk_to(g, p[0], p[1]));
    CHECK(g.stats.secrets == 1);
    CHECK(g.stats.health > 100);
}

TEST_CASE("e1m1 slime pit hurts, and its steps lead out") {
    gv::Game g;
    peaceful(g);
    g.stats.god = false;
    g.player.origin = {300, -150, 0};  // dropped into the pit
    wait(g, 60);
    CHECK(g.stats.health < 100);
    CHECK(walk_to(g, 380, -232));
    CHECK(walk_to(g, 480, -232));
    CHECK(g.player.origin.z > 20.0f);  // back up on the courtyard floor
    g.player.origin = {300, 150, 0};  // the north half has its own way out
    wait(g, 30);
    CHECK(walk_to(g, 380, 232));
    CHECK(walk_to(g, 480, 232));
    CHECK(g.player.origin.z > 20.0f);
}
