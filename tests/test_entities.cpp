// Game logic on tests/maps/entities.map: a room split by two doors (one locked), a button
// wired to a switchable light, a trigger_once, trigger_hurt, a teleporter and two items.

#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

#include "audio/mixer.h"
#include "audio/synth.h"
#include "check.h"
#include "compiler/compiler.h"
#include "core/map_parser.h"
#include "game/game.h"
#include "render/hud.h"
#include "render/light_styles.h"

namespace {

const gv::World& ent_world() {
    static const gv::World w = [] {
        std::ifstream f(std::string(GV_TEST_MAPS) + "/entities.map");
        std::stringstream ss;
        ss << f.rdbuf();
        gv::compiler::CompileOptions opt;
        opt.lighting = false;
        return gv::compiler::compile_map(gv::parse_map(ss.str()), opt).world;
    }();
    return w;
}

constexpr float kDt = 1.0f / 60.0f;

void run(gv::Game& g, int ticks, const gv::PlayerInput& in = {}) {
    for (int i = 0; i < ticks; ++i) g.tick(in, gv::PmoveParams{}, kDt);
}

void place(gv::Game& g, float x, float y) {
    g.player.origin = {x, y, 24.0f};
    g.player.velocity = {};
}

gv::Entity& find(gv::Game& g, const std::string& cls, int nth = 0) {
    for (gv::Entity& e : g.ents)
        if (e.classname == cls && nth-- == 0) return e;
    static gv::Entity none;
    return none;
}

int style_value(const gv::Game& g, int style) {
    for (const auto& [s, v] : g.light_styles)
        if (s == style) return v;
    return -1;
}

bool near(float a, float b, float eps = 0.5f) { return std::abs(a - b) < eps; }

}  // namespace

TEST_CASE("brush entities compile into submodels") {
    const gv::World& w = ent_world();
    CHECK(w.models.size() == 6u);  // 2 doors, button, trigger_once, trigger_hurt, trigger_teleport
    int with_faces = 0, without = 0;
    for (const gv::Submodel& m : w.models) {
        CHECK(!m.brushes.empty());
        (m.num_faces > 0 ? with_faces : without)++;
    }
    CHECK(with_faces == 3);
    CHECK(without == 3);  // triggers are invisible
    CHECK(w.entities.find("\"model\" \"*0\"") != std::string::npos);
    // The named light got a switchable style.
    CHECK(w.entities.find("\"style\" \"" + std::to_string(gv::kFirstSwitchStyle) + "\"") != std::string::npos);
}

TEST_CASE("game spawns doors, triggers and items") {
    gv::Game g;
    g.load(ent_world());
    CHECK(g.ents.size() == 10u);
    CHECK(g.stats.total_items == 2);
    const gv::Entity& door = find(g, "func_door");
    CHECK(near(door.pos2.z, 120.0f));  // 128 tall, lip 8
    CHECK(near(find(g, "func_button").pos2.x, -12.0f));
    CHECK(near(find(g, "item_key_bronze").origin.z, 0.0f));  // dropped to the floor
    CHECK(near(g.player.origin.x, -200.0f));
}

TEST_CASE("closed door blocks traces, open door doesn't") {
    gv::Game g;
    g.load(ent_world());
    const auto tr = g.trace({-100, -64, 24}, {100, -64, 24}, gv::kPlayerMins, gv::kPlayerMaxs, gv::kMaskPlayer);
    CHECK(tr.fraction < 1.0f);
    CHECK(near(tr.endpos.x, -16.0f, 0.1f));
    find(g, "func_door").origin = {0, 0, 120};
    const auto tr2 = g.trace({-100, -64, 24}, {100, -64, 24}, gv::kPlayerMins, gv::kPlayerMaxs, gv::kMaskPlayer);
    CHECK(tr2.fraction == 1.0f);
}

TEST_CASE("door opens on approach and closes after its wait") {
    gv::Game g;
    g.load(ent_world());
    gv::Entity& door = find(g, "func_door");
    place(g, -100, -64);
    run(g, 2);
    CHECK(door.state == gv::MoveState::AtStart);
    place(g, -30, -64);
    run(g, 1);
    CHECK(door.state == gv::MoveState::ToEnd);
    run(g, 80);  // 120 units at 100 u/s
    CHECK(door.state == gv::MoveState::AtEnd);
    CHECK(near(door.origin.z, 120.0f));
    place(g, -200, -64);
    run(g, 60 * 2 + 80);  // wait 2 s, then the trip back
    CHECK(door.state == gv::MoveState::AtStart);
    CHECK(near(door.origin.z, 0.0f));
}

TEST_CASE("player walks through an opened door") {
    gv::Game g;
    g.load(ent_world());
    place(g, -100, -64);
    gv::PlayerInput in;
    in.forward = 1;
    in.yaw = 0;
    run(g, 120, in);  // the door opens as we come; we pass under it
    CHECK(g.player.origin.x > 40.0f);
}

TEST_CASE("locked door needs the key") {
    gv::Game g;
    g.load(ent_world());
    gv::Entity& locked = find(g, "func_door", 1);
    place(g, -30, 64);
    run(g, 2);
    CHECK(!locked.moving);
    CHECK(g.center_message.find("bronze") != std::string::npos);
    g.stats.keys = gv::kKeyBronze;
    run(g, 1);
    CHECK(locked.moving);
    run(g, 120);
    CHECK(locked.state == gv::MoveState::AtEnd);
    place(g, -200, 0);
    run(g, 300);
    CHECK(locked.state == gv::MoveState::AtEnd);  // unlocked doors stay open
}

TEST_CASE("health is picked up only when hurt") {
    gv::Game g;
    g.load(ent_world());
    place(g, -200, -64);
    run(g, 1);
    CHECK(find(g, "item_health").active);  // full health
    g.stats.health = 50;
    run(g, 1);
    CHECK(g.stats.health == 75);
    CHECK(!find(g, "item_health").active);
    CHECK(g.stats.items == 1);
    CHECK(!g.notices.empty());
    CHECK(!g.sounds.empty());
}

TEST_CASE("key pickup sets the key bit") {
    gv::Game g;
    g.load(ent_world());
    place(g, -200, 64);
    run(g, 1);
    CHECK(g.stats.keys == gv::kKeyBronze);
}

TEST_CASE("trigger_once switches a light on, once") {
    gv::Game g;
    g.load(ent_world());
    run(g, 1);
    CHECK(style_value(g, gv::kFirstSwitchStyle) == 0);  // starts off
    place(g, -144, 96);
    run(g, 1);
    CHECK(style_value(g, gv::kFirstSwitchStyle) == gv::kLightStyleUnit);
    CHECK(g.center_message == "lights");
    CHECK(!find(g, "trigger_once").active);
}

TEST_CASE("button presses, fires its target and returns") {
    gv::Game g;
    g.load(ent_world());
    gv::Entity& button = find(g, "func_button");
    place(g, 222, -32);
    run(g, 1);
    CHECK(button.moving);
    place(g, 150, -32);
    run(g, 30);  // 12 units at 40 u/s
    CHECK(button.state == gv::MoveState::AtEnd);
    CHECK(style_value(g, gv::kFirstSwitchStyle) == gv::kLightStyleUnit);
    run(g, 60 + 30);
    CHECK(button.state == gv::MoveState::AtStart);
}

TEST_CASE("trigger_hurt damages, armor absorbs part") {
    gv::Game g;
    g.load(ent_world());
    g.stats.armor = 100;
    g.stats.armor_absorb = 0.3f;
    place(g, -80, -112);
    run(g, 1);
    CHECK(g.stats.armor == 97);
    CHECK(g.stats.health == 93);
    run(g, 10);
    CHECK(g.stats.health == 93);  // half-second interval
    CHECK(g.flash > 0.0f);
}

TEST_CASE("death and restart request") {
    gv::Game g;
    g.load(ent_world());
    g.damage_player(150);
    CHECK(g.stats.dead);
    CHECK(g.stats.health == 0);
    gv::PlayerInput jump;
    jump.jump = true;
    run(g, 30, jump);
    CHECK(!g.want_restart);  // too soon, and held from before
    run(g, 60);
    run(g, 1, jump);
    CHECK(g.want_restart);
}

TEST_CASE("teleporter moves and turns the player") {
    gv::Game g;
    g.load(ent_world());
    g.set_yaw.reset();
    place(g, -240, 112);
    run(g, 1);
    CHECK(near(g.player.origin.x, 128.0f, 6.0f));
    CHECK(near(g.player.origin.y, 64.0f, 6.0f));
    CHECK(g.set_yaw.has_value() && near(*g.set_yaw, 90.0f));
}

TEST_CASE("closing door blocked by the player goes back up") {
    gv::Game g;
    g.load(ent_world());
    gv::Entity& door = find(g, "func_door");
    door.touch = nullptr;  // no proximity field: only the timer moves it
    door.origin = door.pos2;
    door.state = gv::MoveState::AtEnd;
    // Start it closing with the player standing underneath.
    place(g, 8, -64);
    door.dest = door.pos1;
    door.state = gv::MoveState::ToStart;
    door.moving = true;
    run(g, 90);
    CHECK(g.stats.health < 100);
    CHECK(door.origin.z > 50.0f);  // never came down onto the player
    CHECK(door.state == gv::MoveState::ToEnd || door.state == gv::MoveState::AtEnd);
}

TEST_CASE("mixer attenuates, pans and stops loops") {
    std::vector<gv::SoundBuffer> sounds(gv::kSoundCount, gv::SoundBuffer(100, 0.5f));
    gv::Mixer m(sounds);
    m.set_volume(1.0f);
    m.set_listener({0, 0, 0}, {0, -1, 0});
    std::int16_t out[20];

    gv::SoundEvent ev;
    ev.sound = gv::kSndButton;
    m.play(ev);
    m.mix(out, 10);
    CHECK(out[0] > 10000 && out[0] == out[1]);  // centered
    m.mix(out, 10);
    m.stop_all();

    gv::SoundEvent right;
    right.sound = gv::kSndButton;
    right.positional = true;
    right.origin = {0, -500, 0};  // straight to the right, half the fade distance
    m.play(right);
    m.mix(out, 10);
    CHECK(out[0] == 0);
    CHECK(out[1] > 3000);

    m.stop_all();
    gv::SoundEvent loop;
    loop.sound = gv::kSndDoorMove;
    loop.loop = true;
    loop.owner = 3;
    m.play(loop);
    std::int16_t big[600];
    m.mix(big, 300);  // longer than the 100-sample buffer: keeps going
    CHECK(m.active_channels() == 1);
    gv::SoundEvent stop;
    stop.stop = true;
    stop.owner = 3;
    m.play(stop);
    CHECK(m.active_channels() == 0);

    m.play(ev);
    m.mix(big, 300);
    CHECK(m.active_channels() == 0);  // one-shots end
}

TEST_CASE("synthesized sounds are present and in range") {
    const auto sounds = gv::synthesize_sounds();
    CHECK(sounds.size() == static_cast<std::size_t>(gv::kSoundCount));
    for (const gv::SoundBuffer& s : sounds) {
        CHECK(s.size() > 1000u);
        float peak = 0;
        for (float v : s) peak = std::max(peak, std::abs(v));
        CHECK(peak > 0.1f && peak <= 1.0f);
    }
}

TEST_CASE("hud draws text and the status bar") {
    gv::Framebuffer fb;
    fb.clear(0);
    gv::draw_text(fb, 10, 10, "A", 200, false);
    CHECK(fb.row(10)[12] == 200);  // top of the A's apex
    CHECK(fb.row(10)[10] == 0);
    gv::Game g;
    g.load(ent_world());
    fb.clear(0);
    gv::draw_hud(fb, g);
    int bar = 0;
    for (int y = fb.height - gv::kStatusBarHeight; y < fb.height; ++y)
        for (int x = 0; x < fb.width; ++x) bar += fb.row(y)[x] != 0;
    CHECK(bar > fb.width * gv::kStatusBarHeight / 2);
}
