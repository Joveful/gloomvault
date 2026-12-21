// Gloomvault: an original retro FPS.
// Milestone 8: the e1m1 slice, sky and liquids.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "core/console.h"
#include "core/framebuffer.h"
#include "core/math.h"
#include "core/palette.h"
#include "game/game.h"
#include "game/scene.h"
#include "game/pmove.h"
#include "game/trace.h"
#include "platform/audio.h"
#include "platform/video.h"
#include "render/camera.h"
#include "render/hud.h"
#include "render/level.h"
#include "render/renderer.h"
#include "render/test_room.h"

namespace {

constexpr int kTickRate = 60;
constexpr Uint64 kTickNs = 1'000'000'000ull / kTickRate;
constexpr Uint64 kMaxFrameNs = 250'000'000ull;  // avoid a spiral of death after a stall

struct Input {
    bool keys[SDL_SCANCODE_COUNT] = {};
};

float arg_float(const gv::Console::Args& a, std::size_t i, float fallback) {
    return i < a.size() ? std::strtof(a[i].c_str(), nullptr) : fallback;
}

}  // namespace

int main(int argc, char** argv) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    gv::Console con;
    con.print("Gloomvault -- milestone 8");
    con.print("map <name> loads maps/<name>.lvl");
    con.print("WASD move, space jump, shift walk, mouse/ctrl fire, 1-3 or wheel switch weapons.");
    con.print("Press ` for the console.");

    const gv::Palette palette = gv::make_default_palette();
    const gv::Colormap colormap = gv::build_colormap(palette);
    const std::vector<gv::Texture> textures = gv::make_procedural_textures(palette);
    gv::World world = gv::make_test_room(palette);

    {
        gv::Video video;
        if (!video.init("Gloomvault", gv::kScreenWidth * 3, gv::kScreenHeight * 3)) {
            SDL_Quit();
            return 1;
        }
        SDL_Window* window = video.window();

        gv::Renderer renderer(colormap);
        renderer.set_world(&world);

        gv::Audio audio;
        audio.init();
        gv::Mixer* mixer = audio.mixer();

        gv::Cvar& sensitivity = con.register_cvar("sensitivity", "1");
        gv::Cvar& showfps = con.register_cvar("r_showfps", "1");
        gv::Cvar& r_speeds = con.register_cvar("r_speeds", "0");
        gv::Cvar& fov = con.register_cvar("fov", "90");
        gv::Cvar& r_fullbright = con.register_cvar("r_fullbright", "0");
        gv::Cvar& r_mipscale = con.register_cvar("r_mipscale", "1");
        gv::Cvar& r_forcemip = con.register_cvar("r_forcemip", "-1");
        gv::Cvar& noclip_speed = con.register_cvar("noclip_speed", "320");
        gv::Cvar& cl_showspeed = con.register_cvar("cl_showspeed", "0");
        gv::Cvar& cl_bob = con.register_cvar("cl_bob", "0.02");
        gv::Cvar& cl_bobcycle = con.register_cvar("cl_bobcycle", "0.6");
        gv::Cvar& cl_bobup = con.register_cvar("cl_bobup", "0.5");
        gv::Cvar& cl_rollangle = con.register_cvar("cl_rollangle", "2");
        gv::Cvar& cl_rollspeed = con.register_cvar("cl_rollspeed", "200");
        gv::Cvar& sv_gravity = con.register_cvar("sv_gravity", "800");
        gv::Cvar& sv_friction = con.register_cvar("sv_friction", "4");
        gv::Cvar& sv_stopspeed = con.register_cvar("sv_stopspeed", "100");
        gv::Cvar& sv_accelerate = con.register_cvar("sv_accelerate", "10");
        gv::Cvar& sv_airaccelerate = con.register_cvar("sv_airaccelerate", "10");
        gv::Cvar& sv_maxspeed = con.register_cvar("sv_maxspeed", "320");
        gv::Cvar& sv_jumpspeed = con.register_cvar("sv_jumpspeed", "270");
        gv::Cvar& pm_autohop = con.register_cvar("pm_autohop", "0");
        gv::Cvar& volume = con.register_cvar("volume", "0.7");
        gv::Cvar& hud = con.register_cvar("hud", "1");

        bool running = true;
        bool console_open = false;
        bool want_screenshot = false;
        gv::ColorShift flash;

        // The camera holds the view angles; the player holds the position (feet-origin,
        // eyes kPlayerEyeHeight above it).
        gv::Camera cam;
        cam.yaw = 35.0f;
        gv::Game game;
        game.load(world);
        gv::PlayerState& player = game.player;
        player.origin = {-200, -160, 50};
        gv::Vec3 prev_origin = player.origin;
        bool& noclip = game.noclip;
        std::string current_map;
        float step_offset = 0.0f;  // view lag after climbing a step, decays to 0
        float bob_time = 0.0f;
        const auto can_walk = [&] { return !world.brushes.empty(); };

        con.add_command("quit", [&](const gv::Console::Args&) { running = false; });
        con.add_command("screenshot", [&](const gv::Console::Args&) { want_screenshot = true; });
        con.add_command("flash", [&](const gv::Console::Args&) { flash = {{200, 40, 20}, 0.6f}; });
        con.add_command("setpos", [&](const gv::Console::Args& a) {
            player.origin = {arg_float(a, 1, player.origin.x), arg_float(a, 2, player.origin.y),
                             arg_float(a, 3, player.origin.z)};
            player.velocity = {};
            prev_origin = player.origin;
        });
        con.add_command("setang", [&](const gv::Console::Args& a) {
            cam.pitch = arg_float(a, 1, cam.pitch);
            cam.yaw = arg_float(a, 2, cam.yaw);
        });
        con.add_command("noclip", [&](const gv::Console::Args&) {
            if (noclip && can_walk() &&
                game.trace(player.origin, player.origin, gv::kPlayerMins, gv::kPlayerMaxs, gv::kMaskPlayer).startsolid) {
                con.print("can't leave noclip inside a wall");
                return;
            }
            noclip = !noclip;
            player.velocity = {};
            con.print(noclip ? "noclip ON" : "noclip OFF");
        });
        // Quake-style held actions: "+forward" starts moving, "-forward" stops. They combine
        // with the keyboard, and let scripts (and tests) drive the player.
        enum Action { kForward, kBack, kLeft, kRight, kJump, kWalk, kAttack, kActionCount };
        bool held[kActionCount] = {};
        const char* action_names[kActionCount] = {"forward", "back", "moveleft", "moveright", "jump", "speed", "attack"};
        bool mouse_attack = false;
        con.add_command("weapon", [&](const gv::Console::Args& a) {
            game.weapon_request = static_cast<int>(arg_float(a, 1, 1)) - 1;
        });
        con.add_command("spawn", [&](const gv::Console::Args& a) {
            // spawn husk|warden: puts a monster 128 units ahead (testing).
            if (a.size() < 2) return;
            const float yr = gv::deg_to_rad(cam.yaw);
            const gv::Vec3 at = player.origin + gv::Vec3{std::cos(yr), std::sin(yr), 0} * 128.0f;
            game.spawn_monster(a[1] == "warden" ? gv::MonsterKind::Warden : gv::MonsterKind::Husk, at, cam.yaw + 180);
            game.flush_spawns();
        });
        for (int i = 0; i < kActionCount; ++i) {
            con.add_command(std::string("+") + action_names[i], [&held, i](const gv::Console::Args&) { held[i] = true; });
            con.add_command(std::string("-") + action_names[i], [&held, i](const gv::Console::Args&) { held[i] = false; });
        }
        con.add_command("god", [&](const gv::Console::Args&) {
            game.stats.god = !game.stats.god;
            con.print(game.stats.god ? "godmode ON" : "godmode OFF");
        });
        con.add_command("kill", [&](const gv::Console::Args&) {
            const bool god = game.stats.god;
            game.stats.god = false;
            game.damage_player(10000);
            game.stats.god = god;
        });
        con.add_command("give", [&](const gv::Console::Args& a) {
            const std::string what = a.size() > 1 ? a[1] : "all";
            const int n = static_cast<int>(arg_float(a, 2, 0));
            gv::PlayerStats& st = game.stats;
            if (what == "health" || what == "all") st.health = n > 0 ? n : 100;
            if (what == "armor" || what == "all") {
                st.armor = n > 0 ? n : 150;
                st.armor_absorb = 0.6f;
            }
            if (what == "keys" || what == "all") st.keys = gv::kKeyBronze | gv::kKeyIron;
            if (what == "weapons" || what == "all") st.weapons = (1 << gv::kNumWeapons) - 1;
            if (what == "ammo" || what == "all") {
                st.shells = 100;
                st.rivets = 200;
                st.pitch = 50;
            }
        });
        con.add_command("fire", [&](const gv::Console::Args& a) {
            // Fires an entity name like a trigger would (for testing maps).
            if (a.size() < 2) return;
            gv::Entity src;
            src.target = a[1];
            game.fire_targets(src);
        });
        con.add_command("entlist", [&](const gv::Console::Args&) {
            for (const gv::Entity& e : game.ents) {
                char buf[128];
                std::snprintf(buf, sizeof buf, "%3d %-22s %s %s", game.index_of(e), e.classname.c_str(),
                              e.targetname.c_str(), e.active ? "" : "(gone)");
                con.print(buf);
                std::printf("%s\n", buf);
            }
        });
        con.add_command("status", [&](const gv::Console::Args&) {
            const gv::PlayerStats& st = game.stats;
            char buf[160];
            std::snprintf(buf, sizeof buf,
                          "health %d armor %d keys %d shells %d rivets %d pitch %d items %d/%d secrets %d/%d%s%s",
                          st.health, st.armor, st.keys, st.shells, st.rivets, st.pitch, st.items, st.total_items,
                          st.secrets, st.total_secrets, st.dead ? " DEAD" : "",
                          game.level_complete ? " COMPLETE" : "");
            con.print(buf);
            std::printf("%s\n", buf);
        });
        con.add_command("viewpos", [&](const gv::Console::Args&) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "pos %.0f %.0f %.0f  ang %.1f %.1f  t %.2f", player.origin.x,
                          player.origin.y, player.origin.z, cam.pitch, cam.yaw, game.time);
            con.print(buf);
            std::printf("%s\n", buf);
        });

        gv::Framebuffer fb;

        // Classic benchmark: one full turn in 128 frames from the current position.
        con.add_command("map", [&](const gv::Console::Args& a) {
            if (a.size() < 2) {
                con.print("usage: map <name>");
                return;
            }
            gv::World loaded;
            std::string err;
            const std::string file = "maps/" + a[1] + ".lvl";
            if (!gv::load_level(file, loaded, &err)) {
                con.print("map: " + err);
                std::fprintf(stderr, "map: %s\n", err.c_str());
                return;
            }
            gv::attach_textures(loaded, textures);
            world = std::move(loaded);
            renderer.set_world(&world);
            if (mixer) mixer->stop_all();
            for (int st = 0; st < gv::kNumLightStyles; ++st) renderer.set_style_override(st, -1);
            const bool keep_noclip = noclip;
            game.load(world);
            game.set_yaw.reset();  // cam.yaw is set below; a later setang must win
            noclip = keep_noclip;
            current_map = a[1];
            cam.yaw = world.spawn_yaw;
            cam.pitch = 0;
            prev_origin = player.origin;
            step_offset = 0.0f;
            con.print("loaded " + file + ": " + std::to_string(world.faces.size()) + " faces");
        });

        con.add_command("timerefresh", [&](const gv::Console::Args&) {
            gv::Camera view = cam;
            view.origin = player.origin + gv::Vec3{0, 0, gv::kPlayerEyeHeight};
            view.fov_x = std::clamp(fov.number, 10.0f, 170.0f);
            gv::RenderSettings rs;
            rs.fullbright = r_fullbright.enabled();
            const Uint64 start = SDL_GetTicksNS();
            constexpr int kFrames = 128;
            for (int i = 0; i < kFrames; ++i) {
                view.yaw = cam.yaw + 360.0f * static_cast<float>(i) / kFrames;
                view.update(fb.width, fb.height);
                renderer.render(fb, view, rs);
            }
            const double secs = static_cast<double>(SDL_GetTicksNS() - start) / 1e9;
            char buf[80];
            std::snprintf(buf, sizeof buf, "timerefresh: %.3f ms/frame, %.0f fps (render only)",
                          secs * 1000.0 / kFrames, kFrames / secs);
            con.print(buf);
            std::printf("%s\n", buf);
        });

        {
            // Start in the first level unless the command line picks a map.
            const auto lines = gv::Console::parse_command_line(argc, argv);
            const bool picks_map = std::any_of(lines.begin(), lines.end(),
                                               [](const std::string& l) { return l.rfind("map ", 0) == 0; });
            if (!picks_map && std::filesystem::exists("maps/e1m1.lvl")) con.queue("map e1m1");
            for (const auto& line : lines) con.queue(line);
        }

        const auto set_console = [&](bool open) {
            console_open = open;
            SDL_SetWindowRelativeMouseMode(window, !open);
            if (open) {
                SDL_StartTextInput(window);
            } else {
                SDL_StopTextInput(window);
            }
        };
        set_console(false);

        Input input;

        Uint64 prev = SDL_GetTicksNS();
        Uint64 accumulator = 0;
        Uint64 sim_ticks = 0;
        Uint64 fps_window_start = prev;
        int fps_frames = 0;
        std::string fps_text;

        while (running) {
            con.run_queued();

            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                switch (e.type) {
                case SDL_EVENT_QUIT:
                    running = false;
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (e.key.scancode == SDL_SCANCODE_GRAVE) {
                        set_console(!console_open);
                        break;
                    }
                    if (e.key.scancode == SDL_SCANCODE_F12) {
                        want_screenshot = true;
                        break;
                    }
                    if (console_open) {
                        if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) {
                            con.submit_input();
                        } else if (e.key.key == SDLK_BACKSPACE && !con.input.empty()) {
                            con.input.pop_back();
                        } else if (e.key.key == SDLK_ESCAPE) {
                            set_console(false);
                        }
                        break;
                    }
                    if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
                        // Release the mouse; clicking the window grabs it again.
                        SDL_SetWindowRelativeMouseMode(window, false);
                    }
                    input.keys[e.key.scancode] = true;
                    if (e.key.scancode >= SDL_SCANCODE_1 && e.key.scancode <= SDL_SCANCODE_3)
                        game.weapon_request = e.key.scancode - SDL_SCANCODE_1;
                    break;
                case SDL_EVENT_KEY_UP:
                    input.keys[e.key.scancode] = false;
                    break;
                case SDL_EVENT_TEXT_INPUT:
                    if (console_open) {
                        for (const char* c = e.text.text; *c; ++c) {
                            if (*c != '`' && *c != '~') con.input += *c;
                        }
                    }
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    if (!console_open) {
                        if (SDL_GetWindowRelativeMouseMode(window) && e.button.button == SDL_BUTTON_LEFT)
                            mouse_attack = true;
                        SDL_SetWindowRelativeMouseMode(window, true);
                    }
                    break;
                case SDL_EVENT_MOUSE_BUTTON_UP:
                    if (e.button.button == SDL_BUTTON_LEFT) mouse_attack = false;
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    if (!console_open && e.wheel.y != 0) {
                        // Next/previous owned weapon.
                        const int dir = e.wheel.y > 0 ? 1 : -1;
                        for (int k = 1; k <= gv::kNumWeapons; ++k) {
                            const int w = (game.stats.weapon + dir * k + gv::kNumWeapons * 2) % gv::kNumWeapons;
                            if (game.stats.weapons & (1 << w)) {
                                game.weapon_request = w;
                                break;
                            }
                        }
                    }
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    // Mouse look applies every frame (not per tick) so it never lags.
                    if (SDL_GetWindowRelativeMouseMode(window)) {
                        cam.yaw -= e.motion.xrel * sensitivity.number * 0.15f;
                        cam.pitch = std::clamp(cam.pitch + e.motion.yrel * sensitivity.number * 0.15f,
                                               -89.0f, 89.0f);
                    }
                    break;
                default:
                    break;
                }
            }

            const Uint64 now = SDL_GetTicksNS();
            accumulator += std::min(now - prev, kMaxFrameNs);
            prev = now;

            // Fixed-rate simulation.
            while (accumulator >= kTickNs) {
                accumulator -= kTickNs;
                ++sim_ticks;
                constexpr float dt = 1.0f / kTickRate;
                prev_origin = player.origin;
                const auto key = [&](SDL_Scancode sc) {
                    const Action a = sc == SDL_SCANCODE_W   ? kForward
                                     : sc == SDL_SCANCODE_S ? kBack
                                     : sc == SDL_SCANCODE_A ? kLeft
                                     : sc == SDL_SCANCODE_D ? kRight
                                     : sc == SDL_SCANCODE_SPACE ? kJump
                                     : sc == SDL_SCANCODE_LSHIFT ? kWalk
                                                                 : kActionCount;
                    const bool scripted = a != kActionCount && held[a];
                    return scripted || (!console_open && input.keys[sc]) ? 1.0f : 0.0f;
                };
                if (noclip || !can_walk()) {
                    cam.update(fb.width, fb.height);
                    gv::Vec3 wish = cam.forward * (key(SDL_SCANCODE_W) - key(SDL_SCANCODE_S)) +
                                    cam.right * (key(SDL_SCANCODE_D) - key(SDL_SCANCODE_A)) +
                                    gv::Vec3{0, 0, 1} * (key(SDL_SCANCODE_SPACE) - key(SDL_SCANCODE_C));
                    float speed = noclip_speed.number;
                    if (key(SDL_SCANCODE_LSHIFT) > 0) speed *= 2.0f;
                    player.origin += gv::normalize(wish) * (speed * dt);
                    player.velocity = {};
                    player.on_ground = false;
                } else {
                    gv::PmoveParams pm;
                    pm.gravity = sv_gravity.number;
                    pm.friction = sv_friction.number;
                    pm.stop_speed = sv_stopspeed.number;
                    pm.accelerate = sv_accelerate.number;
                    pm.air_accelerate = sv_airaccelerate.number;
                    pm.max_speed = sv_maxspeed.number;
                    pm.jump_speed = sv_jumpspeed.number;
                    pm.auto_hop = pm_autohop.enabled();
                    gv::PlayerInput in;
                    in.forward = key(SDL_SCANCODE_W) - key(SDL_SCANCODE_S);
                    in.side = key(SDL_SCANCODE_D) - key(SDL_SCANCODE_A);
                    in.jump = key(SDL_SCANCODE_SPACE) > 0;
                    in.speed_scale = key(SDL_SCANCODE_LSHIFT) > 0 ? 0.5f : 1.0f;
                    in.yaw = cam.yaw;
                    game.view_pitch = cam.pitch;
                    game.attack = held[kAttack] || (mouse_attack && !console_open) ||
                                  (!console_open && input.keys[SDL_SCANCODE_LCTRL]);
                    game.tick(in, pm, dt);
                    if (player.stepped > 0) step_offset = std::max(-24.0f, step_offset - player.stepped);
                }
                if (noclip && can_walk()) {
                    // Flying still runs the world: doors move, lights switch, timers fire.
                    gv::PlayerInput idle;
                    idle.yaw = cam.yaw;
                    game.tick(idle, gv::PmoveParams{}, dt);
                }
                if (game.set_yaw) {
                    cam.yaw = *game.set_yaw;
                    game.set_yaw.reset();
                }
                if (game.teleported) {
                    prev_origin = player.origin;
                    step_offset = 0.0f;
                }
                if (game.want_restart) {
                    const std::string next = game.next_map.empty() ? current_map : game.next_map;
                    game.want_restart = false;
                    if (!next.empty()) {
                        con.execute("map " + next);
                    } else {
                        game.load(world);
                    }
                    prev_origin = player.origin;
                }
                step_offset = std::min(0.0f, step_offset + 120.0f * dt);
                if (player.on_ground) bob_time += dt;
                flash.amount = std::max(0.0f, flash.amount - dt * 1.5f);

                if (mixer) {
                    for (const gv::SoundEvent& ev : game.sounds) mixer->play(ev);
                }
                game.sounds.clear();
            }

            // Render at the interpolated position between the last two ticks.
            const float alpha = static_cast<float>(accumulator) / static_cast<float>(kTickNs);
            gv::Camera view = cam;
            const float eye = can_walk() ? game.eye_height() : gv::kPlayerEyeHeight;
            view.origin = gv::lerp(prev_origin, player.origin, alpha) + gv::Vec3{0, 0, eye + step_offset};
            const float hspeed = std::hypot(player.velocity.x, player.velocity.y);
            gv::Vec3 weapon_bob;
            if (!noclip && can_walk() && !game.stats.dead) {
                // View bob: a quick rise and slower fall each step cycle, scaled by speed.
                const float cycle_len = std::max(0.05f, cl_bobcycle.number);
                const float up_frac = std::clamp(cl_bobup.number, 0.05f, 0.95f);
                float cycle = std::fmod(bob_time, cycle_len) / cycle_len;
                cycle = cycle < up_frac ? gv::kPi * cycle / up_frac
                                        : gv::kPi + gv::kPi * (cycle - up_frac) / (1.0f - up_frac);
                float bob = hspeed * cl_bob.number;
                bob = std::clamp(bob * 0.3f + bob * 0.7f * std::sin(cycle), -7.0f, 4.0f);
                if (player.on_ground) {
                    view.origin.z += bob;
                    weapon_bob = {std::sin(bob_time * gv::kPi / cycle_len) * hspeed * 0.004f, bob * 0.3f, 0};
                }
                // Roll into strafes.
                view.update(fb.width, fb.height);
                const float side = gv::dot(player.velocity, view.right);
                const float mag = std::abs(side);
                const float roll = mag < cl_rollspeed.number
                                       ? mag * cl_rollangle.number / std::max(1.0f, cl_rollspeed.number)
                                       : cl_rollangle.number;
                view.roll = side < 0 ? -roll : roll;
            }
            view.fov_x = std::clamp(fov.number, 10.0f, 170.0f);
            view.update(fb.width, fb.height);

            gv::RenderSettings rs;
            rs.fullbright = r_fullbright.enabled();
            rs.mip_scale = std::max(0.01f, r_mipscale.number);
            rs.force_mip = static_cast<int>(r_forcemip.number);
            for (const auto& [style, value] : game.light_styles) renderer.set_style_override(style, value);
            renderer.set_light_styles(static_cast<float>(sim_ticks) / kTickRate);

            // Brush entities, items, monsters, projectiles, particles and the held weapon.
            gv::Scene scene;
            if (can_walk()) gv::build_scene(game, view, weapon_bob, r_fullbright.enabled(), scene);

            const Uint64 render_start = SDL_GetTicksNS();
            renderer.render(fb, view, rs, scene);
            const double render_ms = static_cast<double>(SDL_GetTicksNS() - render_start) / 1e6;
            if (can_walk() && hud.enabled()) gv::draw_hud(fb, game);
            if (mixer) {
                mixer->set_volume(std::clamp(volume.number, 0.0f, 1.0f));
                mixer->set_listener(view.origin, view.right);
            }
            // Pickup and damage flashes tint the palette, mixed with the console's test flash.
            gv::ColorShift shift = flash;
            if (game.flash > shift.amount) shift = {game.flash_color, game.flash};
            if (can_walk() && game.eye_in_liquid(view.origin) && shift.amount < 0.45f) shift = {{40, 140, 30}, 0.45f};

            if (want_screenshot) {
                want_screenshot = false;
                const auto path = video.save_screenshot(fb, palette, "screenshots");
                con.print(path.empty() ? "screenshot failed" : "wrote " + path.string());
                if (!path.empty()) std::printf("wrote %s\n", path.string().c_str());
            }

            ++fps_frames;
            if (now - fps_window_start >= 500'000'000ull) {
                const double secs = static_cast<double>(now - fps_window_start) / 1e9;
                char buf[32];
                std::snprintf(buf, sizeof buf, "%.0f fps", fps_frames / secs);
                fps_text = buf;
                fps_frames = 0;
                fps_window_start = now;
            }

            std::string status = showfps.enabled() ? fps_text : std::string{};
            if (cl_showspeed.enabled()) status = std::to_string(static_cast<int>(hspeed)) + " ups " + status;
            if (r_speeds.enabled()) {
                const auto& st = renderer.stats();
                char buf[64];
                std::snprintf(buf, sizeof buf, "%.2fms f%d n%d s%d ", render_ms, st.faces_drawn,
                              st.nodes_visited, st.surfaces_built);
                status = buf + status;
            }
            video.present(fb, palette, shift, console_open ? &con : nullptr, status);
        }
    }

    SDL_Quit();
    return 0;
}
