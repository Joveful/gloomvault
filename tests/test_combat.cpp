// Weapons, projectiles, explosions and monster AI on tests/maps/combat.map: an open room
// with a wall x[100,140] y[-256,0]. The player starts at (-300, 128).

#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "compiler/compiler.h"
#include "core/map_parser.h"
#include "game/game.h"
#include "game/scene.h"
#include "render/models.h"
#include "render/renderer.h"

namespace {

const gv::World& combat_world() {
    static const gv::World w = [] {
        std::ifstream f(std::string(GV_TEST_MAPS) + "/combat.map");
        std::stringstream ss;
        ss << f.rdbuf();
        gv::compiler::CompileOptions opt;
        opt.lighting = false;
        return gv::compiler::compile_map(gv::parse_map(ss.str()), opt).world;
    }();
    return w;
}

constexpr float kDt = 1.0f / 60.0f;

void run(gv::Game& g, int ticks, float yaw = 0.0f) {
    gv::PlayerInput in;
    in.yaw = yaw;
    for (int i = 0; i < ticks; ++i) g.tick(in, gv::PmoveParams{}, kDt);
}

gv::Entity& spawn(gv::Game& g, gv::MonsterKind k, float x, float y, float yaw) {
    const int idx = g.spawn_monster(k, {x, y, 24}, yaw);
    g.flush_spawns();
    return g.ents[static_cast<std::size_t>(idx)];
}

void place(gv::Game& g, float x, float y) {
    g.player.origin = {x, y, 24};
    g.player.velocity = {};
}

int count_projectiles(const gv::Game& g) {
    int n = 0;
    for (const gv::Entity& e : g.ents) n += e.active && e.proj != gv::ProjKind::None;
    return n;
}

}  // namespace

TEST_CASE("scattergun pellets hit a monster ahead") {
    gv::Game g;
    g.load(combat_world());
    const int idx = g.index_of(spawn(g, gv::MonsterKind::Husk, 0, 128, 180));
    g.attack = true;
    run(g, 1);
    const gv::Entity& husk = g.ents[static_cast<std::size_t>(idx)];
    CHECK(husk.health < 70 - 24);  // most of 8 x 6
    CHECK(g.stats.shells == 24);
    CHECK(!g.particles.empty());  // blood
}

TEST_CASE("walls stop shots") {
    gv::Game g;
    g.load(combat_world());
    place(g, -300, -128);
    const int idx = g.index_of(spawn(g, gv::MonsterKind::Husk, 300, -128, 0));
    g.attack = true;
    run(g, 1);
    CHECK(g.ents[static_cast<std::size_t>(idx)].health == 70);
}

TEST_CASE("rivets fly, then hit") {
    gv::Game g;
    g.load(combat_world());
    g.stats.weapons |= 1 << gv::kRivetGun;
    g.stats.weapon = gv::kRivetGun;
    g.stats.rivets = 10;
    const int idx = g.index_of(spawn(g, gv::MonsterKind::Husk, 200, 128, 180));
    g.attack = true;
    run(g, 1);
    g.attack = false;
    CHECK(count_projectiles(g) == 1);
    CHECK(g.ents[static_cast<std::size_t>(idx)].health == 70);  // not there yet
    run(g, 40);
    CHECK(count_projectiles(g) == 0);
    CHECK(g.ents[static_cast<std::size_t>(idx)].health == 61);
    CHECK(g.stats.rivets == 9);
}

TEST_CASE("rivet gun fires ten a second while held") {
    gv::Game g;
    g.load(combat_world());
    g.stats.weapons |= 1 << gv::kRivetGun;
    g.stats.weapon = gv::kRivetGun;
    g.stats.rivets = 50;
    g.attack = true;
    run(g, 60);
    CHECK(g.stats.rivets >= 39 && g.stats.rivets <= 41);
}

TEST_CASE("pitch explosion: splash damage and the pitch jump") {
    gv::Game g;
    g.load(combat_world());
    run(g, 5);  // settle on the floor
    const int idx = g.index_of(spawn(g, gv::MonsterKind::Husk, -230, 128, 180));
    g.explode(g.player.origin - gv::Vec3{0, 0, 22}, gv::kOwnerPlayer, 110, 150);
    CHECK(g.player.velocity.z > 300.0f);
    CHECK(g.stats.health < 100 && g.stats.health > 40);  // own blasts hurt half
    CHECK(g.ents[static_cast<std::size_t>(idx)].health < 70);
    const float z0 = g.player.origin.z;
    run(g, 30);
    CHECK(g.player.origin.z > z0 + 60.0f);
}

TEST_CASE("pitch canister bounces and explodes on its fuse") {
    gv::Game g;
    g.load(combat_world());
    g.stats.weapons |= 1 << gv::kPitchMortar;
    g.stats.weapon = gv::kPitchMortar;
    g.stats.pitch = 3;
    g.attack = true;
    run(g, 1);
    g.attack = false;
    CHECK(count_projectiles(g) == 1);
    run(g, 60);
    CHECK(count_projectiles(g) == 1);  // still rolling
    run(g, 70);
    CHECK(count_projectiles(g) == 0);
    CHECK(g.stats.health == 100);  // far away by then
}

TEST_CASE("husk sees the player, closes in and strikes") {
    gv::Game g;
    g.load(combat_world());
    gv::Entity& h = spawn(g, gv::MonsterKind::Husk, 100, 128, 180);
    const int idx = g.index_of(h);
    run(g, 20);
    CHECK(g.ents[static_cast<std::size_t>(idx)].ai != gv::AiState::Idle);
    run(g, 180);
    CHECK(g.stats.health < 100);
    CHECK(g.ents[static_cast<std::size_t>(idx)].origin.x < 0.0f);
}

TEST_CASE("husk behind a wall stays asleep") {
    gv::Game g;
    g.load(combat_world());
    place(g, -300, -128);
    const int idx = g.index_of(spawn(g, gv::MonsterKind::Husk, 300, -128, 180));
    run(g, 120);
    CHECK(g.ents[static_cast<std::size_t>(idx)].ai == gv::AiState::Idle);
}

TEST_CASE("gunfire wakes a monster facing away") {
    gv::Game g;
    g.load(combat_world());
    const int idx = g.index_of(spawn(g, gv::MonsterKind::Husk, 300, 128, 0));
    run(g, 30);
    CHECK(g.ents[static_cast<std::size_t>(idx)].ai == gv::AiState::Idle);
    g.attack = true;
    run(g, 1, 180.0f);  // shoot the other way
    CHECK(g.ents[static_cast<std::size_t>(idx)].ai == gv::AiState::Chase);
}

TEST_CASE("warden casts orbs that hurt") {
    gv::Game g;
    g.load(combat_world());
    spawn(g, gv::MonsterKind::Warden, 300, 128, 180);
    bool saw_orb = false;
    for (int i = 0; i < 240; ++i) {
        run(g, 1);
        saw_orb = saw_orb || count_projectiles(g) > 0;
    }
    CHECK(saw_orb);
    CHECK(g.stats.health < 100);
}

TEST_CASE("dead monsters count, fall and stop blocking") {
    gv::Game g;
    g.load(combat_world());
    gv::Entity& h = spawn(g, gv::MonsterKind::Husk, 0, 128, 180);
    const auto before = g.trace({-100, 128, 24}, {100, 128, 24}, {}, {}, gv::kMaskShot);
    CHECK(before.fraction < 1.0f);
    g.damage_entity(h, 100, {-100, 128, 24}, gv::kOwnerPlayer);
    CHECK(h.ai == gv::AiState::Dead);
    CHECK(g.stats.kills == 1);
    CHECK(g.stats.total_monsters == 1);
    const auto after = g.trace({-100, 128, 24}, {100, 128, 24}, {}, {}, gv::kMaskShot);
    CHECK(after.fraction == 1.0f);
}

TEST_CASE("weapon pickup gives the weapon and switches to it") {
    gv::Game g;
    g.load(combat_world());
    place(g, -400, 200);
    run(g, 1);
    CHECK(g.stats.weapons & (1 << gv::kRivetGun));
    CHECK(g.stats.rivets == 40);
    run(g, 1);
    CHECK(g.stats.weapon == gv::kRivetGun);
}

TEST_CASE("empty weapon switches to one with ammo") {
    gv::Game g;
    g.load(combat_world());
    g.stats.shells = 0;
    g.stats.weapons |= 1 << gv::kRivetGun;
    g.stats.rivets = 5;
    g.attack = true;
    run(g, 1);
    CHECK(g.stats.weapon == gv::kRivetGun);
    CHECK(g.stats.rivets == 5);  // switching takes a moment
    run(g, 30);
    CHECK(g.stats.rivets < 5);
}

TEST_CASE("models draw with depth, the weapon draws on top") {
    const gv::Colormap cm = gv::build_colormap(gv::make_default_palette());
    gv::Renderer r(cm);
    gv::World w = combat_world();
    const std::vector<gv::Texture> tex = gv::make_procedural_textures(gv::make_default_palette());
    gv::attach_textures(w, tex);
    r.set_world(&w);
    gv::Camera cam;
    cam.origin = {-300, 128, 46};
    cam.update(320, 240);
    gv::Framebuffer plain, with;
    gv::RenderSettings rs;
    rs.fullbright = true;
    r.render(plain, cam, rs);

    gv::Scene scene;
    gv::Mesh husk;
    gv::FigurePose pose;
    pose.feet = {-200, 128, 0};
    pose.yaw = 180;
    gv::build_husk(husk, pose);
    scene.meshes.push_back(husk);
    gv::Mesh gun;
    gv::build_view_weapon(gun, cam, gv::HeldWeapon::Scattergun, {});
    scene.meshes.push_back(gun);
    r.render(with, cam, rs, scene);

    int center_diff = 0, gun_diff = 0;
    for (int y = 90; y < 130; ++y)
        for (int x = 150; x < 170; ++x) center_diff += plain.row(y)[x] != with.row(y)[x];
    for (int y = 170; y < 240; ++y)
        for (int x = 160; x < 280; ++x) gun_diff += plain.row(y)[x] != with.row(y)[x];
    CHECK(center_diff > 100);
    CHECK(gun_diff > 300);

    // A husk behind the camera's wall-side is hidden by the world.
    gv::Framebuffer hidden;
    gv::Scene behind;
    pose.feet = {300, -128, 0};  // behind the wall from here? No: in the open, but out of view.
    gv::Mesh far;
    gv::build_husk(far, pose);
    behind.meshes.push_back(far);
    gv::Camera c2 = cam;
    c2.origin = {-300, -128, 46};
    c2.update(320, 240);
    gv::Framebuffer p2;
    r.render(p2, c2, rs);
    r.render(hidden, c2, rs, behind);
    int diff = 0;
    for (std::size_t i = 0; i < p2.pixels.size(); ++i) diff += p2.pixels[i] != hidden.pixels[i];
    CHECK(diff == 0);  // the wall at x 100-140 hides it
}

TEST_CASE("scene lists monsters, projectiles, particles and the weapon") {
    gv::Game g;
    g.load(combat_world());
    spawn(g, gv::MonsterKind::Warden, 0, 128, 180);
    g.attack = true;
    run(g, 1);
    gv::Camera cam;
    cam.origin = g.eye();
    cam.update(320, 240);
    gv::Scene s;
    gv::build_scene(g, cam, {}, false, s);
    int view = 0;
    for (const gv::Mesh& m : s.meshes) view += m.view_model;
    CHECK(view == 1);
    CHECK(s.meshes.size() >= 3u);  // warden, rivet gun pickup, weapon in hand
    CHECK(!s.particles.empty());
}
