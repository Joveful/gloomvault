#include "game/game.h"

#include <algorithm>
#include <cmath>

#include "core/map_parser.h"
#include "render/light_styles.h"

namespace gv {

namespace {

constexpr Vec3 kItemMins{-16, -16, 0};
constexpr Vec3 kItemMaxs{16, 16, 32};

constexpr int kDoorStartOpen = 1;
constexpr int kLightStartOff = 1;
constexpr int kHealthMega = 1;

bool boxes_touch(Vec3 amin, Vec3 amax, Vec3 bmin, Vec3 bmax) {
    return amin.x <= bmax.x && amax.x >= bmin.x && amin.y <= bmax.y && amax.y >= bmin.y && amin.z <= bmax.z &&
           amax.z >= bmin.z;
}

Vec3 move_dir(float angle) {
    if (angle == -1.0f) return {0, 0, 1};
    if (angle == -2.0f) return {0, 0, -1};
    const float r = deg_to_rad(angle);
    Vec3 d{std::cos(r), std::sin(r), 0};
    // Snap tiny components so axial doors move exactly axially.
    if (std::abs(d.x) < 1e-5f) d.x = 0;
    if (std::abs(d.y) < 1e-5f) d.y = 0;
    return d;
}

// --------------------------------------------------------------------------------------
// Movers

void mover_go(Game& g, Entity& e, Vec3 dest, MoveState state, ThinkFn arrive) {
    e.dest = dest;
    e.state = state;
    e.on_arrive = arrive;
    if (!e.moving) {
        e.moving = true;
        g.start_loop(e, kSndDoorMove, 0.7f);
    }
}

void door_go_down(Game& g, Entity& e);

void door_hit_top(Game& g, Entity& e) {
    e.state = MoveState::AtEnd;
    if (e.wait >= 0) {
        e.think = door_go_down;
        e.next_think = g.time + e.wait;
    }
}

void door_hit_bottom(Game&, Entity& e) { e.state = MoveState::AtStart; }

void door_go_down(Game& g, Entity& e) { mover_go(g, e, e.pos1, MoveState::ToStart, door_hit_bottom); }

void door_go_up(Game& g, Entity& e) {
    if (e.state == MoveState::ToEnd) return;
    if (e.state == MoveState::AtEnd) {
        // Already open: just restart the close timer.
        if (e.wait >= 0) e.next_think = g.time + e.wait;
        return;
    }
    mover_go(g, e, e.pos2, MoveState::ToEnd, door_hit_top);
    g.fire_targets(e);
}

void door_use(Game& g, Entity& e) { door_go_up(g, e); }

void door_touch(Game& g, Entity& e) {
    if (e.key != 0 && (g.stats.keys & e.key) != e.key) {
        if (g.time >= e.next_touch) {
            e.next_touch = g.time + 2.0f;
            g.center_print(e.key == kKeyBronze ? "You need the bronze key" : "You need the iron key");
            g.sound(kSndDenied);
        }
        return;
    }
    if (e.key != 0) {
        e.key = 0;      // unlocked for good
        e.wait = -1.0f;
        g.sound(kSndPickupKey, 0.6f);
    }
    door_go_up(g, e);
}

void button_return(Game& g, Entity& e);

void button_pressed(Game& g, Entity& e) {
    e.state = MoveState::AtEnd;
    g.fire_targets(e);
    if (e.wait >= 0) {
        e.think = button_return;
        e.next_think = g.time + e.wait;
    }
}

void button_return(Game& g, Entity& e) {
    mover_go(g, e, e.pos1, MoveState::ToStart, door_hit_bottom);
}

void button_press(Game& g, Entity& e) {
    if (e.state != MoveState::AtStart) return;
    g.sound_at(kSndButton, g.model_center(e));
    mover_go(g, e, e.pos2, MoveState::ToEnd, button_pressed);
}

void button_touch(Game& g, Entity& e) { button_press(g, e); }

// --------------------------------------------------------------------------------------
// Triggers

void trigger_fire(Game& g, Entity& e) {
    g.fire_targets(e);
    if (e.classname == "trigger_once" || e.classname == "trigger_secret") {
        e.active = false;
    } else {
        e.next_touch = g.time + std::max(0.2f, e.wait);
    }
}

void trigger_touch(Game& g, Entity& e) {
    if (g.time < e.next_touch) return;
    trigger_fire(g, e);
}

void secret_touch(Game& g, Entity& e) {
    ++g.stats.secrets;
    g.center_print("You found a secret area!");
    g.sound(kSndSecret);
    e.message.clear();
    trigger_fire(g, e);
}

void hurt_touch(Game& g, Entity& e) {
    if (g.time < e.next_touch) return;
    e.next_touch = g.time + 0.5f;
    g.damage_player(e.dmg);
}

void exit_touch(Game& g, Entity& e) {
    if (g.level_complete) return;
    g.level_complete = true;
    g.complete_time = g.time;
    g.next_map = e.fire_target;
    g.sound(kSndSecret);
    g.fire_targets(e);
    e.active = false;
}

void teleport_touch(Game& g, Entity& e) {
    Entity* dest = g.find_target(e.target);
    if (!dest) return;
    g.player.origin = dest->origin;
    const float r = deg_to_rad(dest->yaw);
    g.player.velocity = Vec3{std::cos(r), std::sin(r), 0} * 300.0f;
    g.player.on_ground = false;
    g.set_yaw = dest->yaw;
    g.teleported = true;
    g.sound(kSndTeleport);
    g.flash_color = {120, 150, 255};
    g.flash = 0.5f;
}

void relay_use(Game& g, Entity& e) { g.fire_targets(e); }

void liquid_touch(Game& g, Entity& e) {
    if (e.dmg <= 0 || g.time < e.next_touch) return;
    e.next_touch = g.time + 0.5f;
    g.damage_player(e.dmg);
    g.sound(kSndHurt, 0.6f);
}

void light_use(Game& g, Entity& e) {
    e.light_on = !e.light_on;
    g.sound_at(kSndButton, e.origin, kAttnIdle, 0.4f);
}

void delayed_fire(Game& g, Entity& e) {
    e.delay = 0.0f;
    g.fire_targets(e);
    e.active = false;
}

// --------------------------------------------------------------------------------------
// Items

const char* item_name(const Entity& e) {
    switch (e.item) {
    case ItemKind::Health: return "health";
    case ItemKind::MegaHealth: return "the vital essence";
    case ItemKind::Armor: return e.armor_level == 2 ? "heavy plating" : "light plating";
    case ItemKind::Key: return e.key == kKeyBronze ? "the bronze key" : "the iron key";
    case ItemKind::Shells: return "shells";
    case ItemKind::Rivets: return "rivets";
    case ItemKind::Pitch: return "pitch canisters";
    case ItemKind::Weapon:
        return e.weapon == kRivetGun ? "the rivet gun" : e.weapon == kPitchMortar ? "the pitch mortar" : "a weapon";
    case ItemKind::None: break;
    }
    return "something";
}

void item_touch(Game& g, Entity& e) {
    PlayerStats& s = g.stats;
    SoundId snd = kSndPickupAmmo;
    switch (e.item) {
    case ItemKind::Health:
        if (s.health >= 100) return;
        s.health = std::min(100, s.health + e.amount);
        snd = kSndPickupHealth;
        break;
    case ItemKind::MegaHealth:
        if (s.health >= 200) return;
        s.health = std::min(200, s.health + e.amount);
        snd = kSndPickupMega;
        break;
    case ItemKind::Armor: {
        const float absorb = e.armor_level == 2 ? 0.6f : 0.3f;
        if (absorb * static_cast<float>(e.amount) <= s.armor_absorb * static_cast<float>(s.armor)) return;
        s.armor = e.amount;
        s.armor_absorb = absorb;
        snd = kSndPickupArmor;
        break;
    }
    case ItemKind::Key:
        if (s.keys & e.key) return;
        s.keys |= e.key;
        snd = kSndPickupKey;
        break;
    case ItemKind::Shells:
        if (s.shells >= 100) return;
        s.shells = std::min(100, s.shells + e.amount);
        break;
    case ItemKind::Rivets:
        if (s.rivets >= 200) return;
        s.rivets = std::min(200, s.rivets + e.amount);
        break;
    case ItemKind::Pitch:
        if (s.pitch >= 50) return;
        s.pitch = std::min(50, s.pitch + e.amount);
        break;
    case ItemKind::Weapon: {
        const int bit = 1 << e.weapon;
        const bool had = (s.weapons & bit) != 0;
        if (e.weapon == kRivetGun) {
            if (had && s.rivets >= 200) return;
            s.rivets = std::min(200, s.rivets + e.amount);
        } else {
            if (had && s.pitch >= 50) return;
            s.pitch = std::min(50, s.pitch + e.amount);
        }
        s.weapons |= bit;
        if (!had) g.weapon_request = e.weapon;
        snd = kSndWeaponUp;
        break;
    }
    case ItemKind::None: return;
    }
    e.active = false;
    ++s.items;
    g.sound(snd);
    g.bonus_flash();
    g.notify(std::string("You got ") + item_name(e));
    g.fire_targets(e);
}

}  // namespace

// --------------------------------------------------------------------------------------

void Game::load(const World& w) {
    world = &w;
    ents.clear();
    spawn_queue_.clear();
    player = {};
    stats = {};
    time = 0.0f;
    sounds.clear();
    center_message.clear();
    center_until = 0.0f;
    flash = 0.0f;
    set_yaw.reset();
    teleported = true;
    notices.clear();
    level_complete = false;
    next_map.clear();
    want_restart = false;
    prev_jump_ = false;
    mega_decay_at_ = 0.0f;
    attack = false;
    weapon_request = -1;
    attack_ready = 0.0f;
    last_shot = -10.0f;
    switch_time = -10.0f;
    particles.clear();
    blasts.clear();
    rng_ = 0x2545f491u;
    next_click_ = 0.0f;
    player.origin = w.spawn_origin;
    set_yaw = w.spawn_yaw;
    if (!w.entities.empty()) spawn(w.entities);
    flush_spawns();
}

void Game::spawn(const std::string& text) {
    const MapParseResult parsed = parse_map(text);
    for (const MapEntity& me : parsed.entities) {
        Entity e;
        e.classname = me.classname();
        e.targetname = me.get("targetname");
        e.target = me.get("target");
        e.killtarget = me.get("killtarget");
        e.message = me.get("message");
        e.spawnflags = static_cast<int>(me.get_number("spawnflags", 0));
        e.delay = static_cast<float>(me.get_number("delay", 0));
        e.yaw = static_cast<float>(me.get_number("angle", 0));
        std::array<double, 3> o{};
        if (me.get_vec3("origin", o))
            e.origin = {static_cast<float>(o[0]), static_cast<float>(o[1]), static_cast<float>(o[2])};
        const std::string model = me.get("model");
        if (model.size() > 1 && model[0] == '*') {
            e.model = std::atoi(model.c_str() + 1);
            if (e.model < 0 || e.model >= static_cast<int>(world->models.size())) e.model = -1;
        }
        const std::string& cls = e.classname;

        if (e.model >= 0) {
            const Submodel& m = world->models[static_cast<std::size_t>(e.model)];
            e.origin = {};
            e.mins = m.mins;
            e.maxs = m.maxs;
        }

        if (cls == "func_door" || cls == "func_button") {
            if (e.model < 0) continue;
            const bool door = cls == "func_door";
            e.solid = true;
            e.speed = static_cast<float>(me.get_number("speed", door ? 100 : 40));
            e.wait = static_cast<float>(me.get_number("wait", door ? 3 : 1));
            e.lip = static_cast<float>(me.get_number("lip", door ? 8 : 4));
            e.dmg = static_cast<int>(me.get_number("dmg", 2));
            const Vec3 dir = move_dir(e.yaw);
            const Vec3 size = e.maxs - e.mins;
            const float dist =
                std::abs(dir.x) * size.x + std::abs(dir.y) * size.y + std::abs(dir.z) * size.z - e.lip;
            e.pos1 = {};
            e.pos2 = dir * dist;
            if (door) {
                const std::string key = me.get("key");
                if (key == "bronze") e.key = kKeyBronze;
                if (key == "iron") e.key = kKeyIron;
                if (e.spawnflags & kDoorStartOpen) {
                    std::swap(e.pos1, e.pos2);
                    e.origin = e.pos1;
                }
                e.use = door_use;
                if (e.targetname.empty()) e.touch = door_touch;
            } else {
                e.use = button_press;
                e.touch = button_touch;
            }
        } else if (cls == "func_liquid") {
            if (e.model < 0) continue;
            e.dmg = me.get("liquid") == "slime" ? 4 : me.get("liquid") == "lava" ? 15 : 0;
            e.touch = liquid_touch;
        } else if (cls == "func_wall") {
            if (e.model < 0) continue;
            e.solid = true;
        } else if (cls.rfind("trigger_", 0) == 0) {
            e.wait = static_cast<float>(me.get_number("wait", 0.2));
            if (cls == "trigger_relay") {
                e.use = relay_use;
            } else if (e.model < 0) {
                continue;
            } else if (cls == "trigger_once" || cls == "trigger_multiple") {
                e.touch = trigger_touch;
                e.use = trigger_fire;
            } else if (cls == "trigger_secret") {
                e.touch = secret_touch;
                ++stats.total_secrets;
            } else if (cls == "trigger_hurt") {
                e.dmg = static_cast<int>(me.get_number("dmg", 10));
                e.touch = hurt_touch;
            } else if (cls == "trigger_exit") {
                e.fire_target = me.get("map");
                e.touch = exit_touch;
            } else if (cls == "trigger_teleport") {
                e.touch = teleport_touch;
            } else {
                continue;
            }
        } else if (cls == "info_teleport_destination") {
            e.origin.z += 24.0f;  // placed at the feet; the player origin is 24 up
        } else if (cls == "light") {
            if (e.targetname.empty()) continue;
            e.style = static_cast<int>(me.get_number("style", -1));
            if (e.style < kFirstSwitchStyle) continue;
            e.light_on = !(e.spawnflags & kLightStartOff);
            e.use = light_use;
        } else if (cls == "monster_husk" || cls == "monster_warden") {
            const int idx = spawn_monster(cls == "monster_husk" ? MonsterKind::Husk : MonsterKind::Warden,
                                          e.origin, e.yaw);
            Entity& m = spawn_queue_[static_cast<std::size_t>(idx) - ents.size()];
            m.target = e.target;
            m.targetname = e.targetname;
            m.message = e.message;
            m.killtarget = e.killtarget;
            continue;
        } else if (cls == "weapon_rivetgun" || cls == "weapon_mortar") {
            e.item = ItemKind::Weapon;
            e.weapon = cls == "weapon_rivetgun" ? kRivetGun : kPitchMortar;
            e.amount = e.weapon == kRivetGun ? 40 : 5;
            e.mins = kItemMins;
            e.maxs = kItemMaxs;
            const TraceResult tr = trace_box(*world, e.origin + Vec3{0, 0, 8}, e.origin - Vec3{0, 0, 256},
                                             {-8, -8, 0}, {8, 8, 8}, kMaskShot);
            if (!tr.startsolid && tr.fraction < 1.0f) e.origin = tr.endpos;
            e.touch = item_touch;
            ++stats.total_items;
        } else if (cls == "ambient_drone") {
            e.amount = static_cast<int>(me.get_number("volume", 0.5) * 100);
            add_entity(e);
            continue;
        } else if (cls.rfind("item_", 0) == 0) {
            if (cls == "item_health") {
                const bool mega = e.spawnflags & kHealthMega;
                e.item = mega ? ItemKind::MegaHealth : ItemKind::Health;
                e.amount = mega ? 100 : 25;
            } else if (cls == "item_armor") {
                e.item = ItemKind::Armor;
                e.amount = 100;
            } else if (cls == "item_armor_heavy") {
                e.item = ItemKind::Armor;
                e.armor_level = 2;
                e.amount = 150;
            } else if (cls == "item_key_bronze" || cls == "item_key_iron") {
                e.item = ItemKind::Key;
                e.key = cls == "item_key_bronze" ? kKeyBronze : kKeyIron;
            } else if (cls == "item_shells") {
                e.item = ItemKind::Shells;
                e.amount = 20;
            } else if (cls == "item_rivets") {
                e.item = ItemKind::Rivets;
                e.amount = 50;
            } else if (cls == "item_pitch") {
                e.item = ItemKind::Pitch;
                e.amount = 5;
            } else {
                continue;
            }
            e.mins = kItemMins;
            e.maxs = kItemMaxs;
            // Settle on the floor below, so a mapper's sloppy placement still looks right.
            const TraceResult tr = trace_box(*world, e.origin + Vec3{0, 0, 8}, e.origin - Vec3{0, 0, 256},
                                             {-8, -8, 0}, {8, 8, 8}, kMaskShot);
            if (!tr.startsolid && tr.fraction < 1.0f) e.origin = tr.endpos;
            e.touch = item_touch;
            ++stats.total_items;
        } else {
            continue;  // worldspawn, info_player_start, plain lights...
        }
        add_entity(std::move(e));
    }
}

void Game::flush_spawns() {
    if (spawn_queue_.empty()) return;
    const bool first = ents.empty();
    for (Entity& e : spawn_queue_) ents.push_back(std::move(e));
    spawn_queue_.clear();
    if (first) {
        for (const Entity& e : ents)
            if (e.classname == "ambient_drone")
                start_loop(e, kSndAmbient, static_cast<float>(e.amount) / 100.0f);
    }
}

namespace {

// The player-sized box that monsters (and the player) present to traces.
const std::vector<CollisionBrush>& hull_brush() {
    static const std::vector<CollisionBrush> hull = [] {
        CollisionBrush b;
        b.contents = kBrushSolid;
        b.mins = kPlayerMins;
        b.maxs = kPlayerMaxs;
        for (int a = 0; a < 3; ++a) {
            Vec3 n;
            n[a] = 1;
            b.planes.push_back({n, kPlayerMaxs[a]});
            b.planes.push_back({n * -1.0f, -kPlayerMins[a]});
        }
        return std::vector<CollisionBrush>{b};
    }();
    return hull;
}

}  // namespace

TraceResult Game::trace(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask, int skip, int flags) const {
    TraceResult tr = trace_box(*world, start, end, mins, maxs, mask);
    if (tr.allsolid) return tr;
    const auto consider = [&](const std::vector<CollisionBrush>& brushes, Vec3 offset, int id) {
        const float before = tr.fraction;
        const bool was_solid = tr.startsolid;
        trace_brushes(brushes, offset, start, end, mins, maxs, mask, tr);
        if (tr.fraction < before || (tr.startsolid && !was_solid)) tr.entity = id;
    };
    for (std::size_t i = 0; i < ents.size() && !tr.allsolid; ++i) {
        const Entity& e = ents[i];
        if (!e.active || static_cast<int>(i) == skip) continue;
        if ((flags & kHitMovers) && e.solid && e.model >= 0) {
            consider(world->models[static_cast<std::size_t>(e.model)].brushes, e.origin, static_cast<int>(i));
        } else if ((flags & kHitMonsters) && e.monster != MonsterKind::None && e.ai != AiState::Dead) {
            consider(hull_brush(), e.origin, static_cast<int>(i));
        }
    }
    if ((flags & kHitPlayer) && !tr.allsolid && !noclip) consider(hull_brush(), player.origin, kTracePlayer);
    return tr;
}

bool Game::line_clear(Vec3 a, Vec3 b) const {
    return trace(a, b, {}, {}, kMaskShot, -1, kHitMovers).fraction == 1.0f;
}

bool Game::player_touches(const Entity& e, float expand) const {
    const Vec3 x{expand, expand, expand};
    return boxes_touch(player.origin + kPlayerMins, player.origin + kPlayerMaxs, e.abs_min() - x, e.abs_max() + x);
}

float Game::eye_height() const { return stats.dead ? -16.0f : kPlayerEyeHeight; }

bool Game::eye_in_liquid(Vec3 eye_pos) const {
    for (const Entity& e : ents) {
        if (!e.active || e.classname != "func_liquid") continue;
        const Vec3 a = e.abs_min(), b = e.abs_max();
        if (eye_pos.x > a.x && eye_pos.x < b.x && eye_pos.y > a.y && eye_pos.y < b.y && eye_pos.z > a.z &&
            eye_pos.z < b.z)
            return true;
    }
    return false;
}

Vec3 Game::model_center(const Entity& e) const { return (e.abs_min() + e.abs_max()) * 0.5f; }

Entity* Game::find_target(const std::string& name) {
    if (name.empty()) return nullptr;
    for (Entity& e : ents)
        if (e.active && e.targetname == name) return &e;
    return nullptr;
}

void Game::fire_targets(const Entity& src) {
    if (src.delay > 0.0f) {
        Entity d;
        d.classname = "delayed_fire";
        d.target = src.target;
        d.killtarget = src.killtarget;
        d.message = src.message;
        d.delay = src.delay;  // cleared by delayed_fire before firing
        d.think = delayed_fire;
        d.next_think = time + src.delay;
        add_entity(std::move(d));
        return;
    }
    if (!src.message.empty()) {
        center_print(src.message);
        sound(kSndMessage);
    }
    if (!src.killtarget.empty()) {
        for (Entity& e : ents) {
            if (e.active && e.targetname == src.killtarget) {
                e.active = false;
                stop_loop(e);
            }
        }
    }
    if (!src.target.empty()) {
        // Index loop: a use function may queue new entities, never reallocating `ents` here.
        for (std::size_t i = 0; i < ents.size(); ++i) {
            Entity& e = ents[i];
            if (e.active && e.targetname == src.target && e.use && &e != &src) e.use(*this, e);
        }
    }
}

void Game::damage_player(int amount, Vec3 from, bool has_from) {
    if (stats.dead || amount <= 0 || level_complete) return;
    if (has_from) {
        Vec3 dir = player.origin - from;
        dir.z = std::max(dir.z, 0.0f);
        player.velocity += normalize(dir) * (static_cast<float>(amount) * 6.0f);
    }
    if (stats.god) return;
    int save = static_cast<int>(std::ceil(stats.armor_absorb * static_cast<float>(amount)));
    save = std::min(save, stats.armor);
    stats.armor -= save;
    if (stats.armor == 0) stats.armor_absorb = 0.0f;
    stats.health -= amount - save;
    flash_color = {200, 20, 10};
    flash = std::min(0.8f, flash + 0.1f + 0.02f * static_cast<float>(amount));
    if (stats.health <= 0) {
        stats.health = 0;
        stats.dead = true;
        death_time = time;
        sound(kSndDeath);
        center_print("You are dead. Press jump to rise again.", 1e9f);
        return;
    }
    if (time >= next_pain_sound_) {
        next_pain_sound_ = time + 0.5f;
        sound(kSndPain);
    }
}

void Game::center_print(const std::string& msg, float seconds) {
    center_message = msg;
    center_until = time + seconds;
}

void Game::notify(const std::string& msg) {
    notices.push_back({msg, time + 3.0f});
    if (notices.size() > 4) notices.erase(notices.begin());
}

void Game::sound(SoundId id, float volume) {
    SoundEvent ev;
    ev.sound = id;
    ev.volume = volume;
    ev.attenuation = kAttnNone;
    sounds.push_back(ev);
}

void Game::sound_at(SoundId id, Vec3 where, float attenuation, float volume) {
    SoundEvent ev;
    ev.sound = id;
    ev.origin = where;
    ev.positional = true;
    ev.attenuation = attenuation;
    ev.volume = volume;
    sounds.push_back(ev);
}

void Game::start_loop(const Entity& e, SoundId id, float volume) {
    SoundEvent ev;
    ev.sound = id;
    ev.origin = e.model >= 0 ? model_center(e) : e.origin;
    ev.positional = true;
    ev.attenuation = id == kSndAmbient ? kAttnStatic : kAttnNormal;
    ev.volume = volume;
    ev.loop = true;
    ev.owner = index_of(e) < static_cast<int>(ents.size()) && index_of(e) >= 0 ? index_of(e) : -1;
    sounds.push_back(ev);
}

void Game::stop_loop(const Entity& e) {
    SoundEvent ev;
    ev.stop = true;
    ev.owner = index_of(e);
    sounds.push_back(ev);
}

void Game::bonus_flash() {
    flash_color = {215, 170, 60};
    flash = std::max(flash, 0.35f);
}

void Game::run_movers(float dt) {
    for (std::size_t i = 0; i < ents.size(); ++i) {
        Entity& e = ents[i];
        if (!e.active || !e.moving) continue;
        const Vec3 to = e.dest - e.origin;
        const float dist = length(to);
        const float step = e.speed * dt;
        const bool arrive = dist <= step;
        const Vec3 next = arrive ? e.dest : e.origin + to * (step / dist);
        const Vec3 delta = next - e.origin;

        // Would the mover end up inside the player? Push the player along, or be blocked.
        const auto& brushes = world->models[static_cast<std::size_t>(e.model)].brushes;
        bool blocked = false;
        if (!noclip) {
            TraceResult inside;
            trace_brushes(brushes, next, player.origin, player.origin, kPlayerMins, kPlayerMaxs, kMaskPlayer, inside);
            if (inside.startsolid) {
                const Vec3 push = delta * 1.01f + normalize(delta) * 0.05f;
                const TraceResult tr = trace(player.origin, player.origin + push, kPlayerMins, kPlayerMaxs, kMaskPlayer,
                                             static_cast<int>(i));
                if (tr.fraction == 1.0f && !tr.startsolid) {
                    player.origin = player.origin + push;
                } else {
                    blocked = true;
                }
            }
        }
        if (blocked) {
            if (time >= e.next_touch) {
                e.next_touch = time + 0.5f;
                damage_player(e.dmg);
            }
            // Closing doors bounce back open; opening movers just wait.
            if (e.state == MoveState::ToStart && e.classname == "func_door") {
                mover_go(*this, e, e.pos2, MoveState::ToEnd, door_hit_top);
            }
            continue;
        }
        e.origin = next;
        if (arrive) {
            e.moving = false;
            stop_loop(e);
            sound_at(kSndDoorStop, model_center(e), kAttnNormal, 0.8f);
            if (e.on_arrive) e.on_arrive(*this, e);
        }
    }
}

void Game::run_thinks() {
    for (std::size_t i = 0; i < ents.size(); ++i) {
        Entity& e = ents[i];
        if (!e.active || !e.think || e.next_think < 0 || e.next_think > time) continue;
        const ThinkFn fn = e.think;
        e.next_think = -1.0f;
        fn(*this, e);
    }
}

void Game::run_touches() {
    if (noclip || stats.dead) return;
    for (std::size_t i = 0; i < ents.size(); ++i) {
        Entity& e = ents[i];
        if (!e.active || !e.touch) continue;
        float expand = 0.0f;
        if (e.classname == "func_door") expand = 1.0f;     // the player stands against it
        if (e.classname == "func_button") expand = 2.0f;
        if (e.touch == door_touch) {
            // A field around the door, like the era's: opens as you walk up.
            const Vec3 x{40, 40, 8};
            if (!boxes_touch(player.origin + kPlayerMins, player.origin + kPlayerMaxs, e.abs_min() - x,
                             e.abs_max() + x))
                continue;
        } else if (!player_touches(e, expand)) {
            continue;
        }
        e.touch(*this, e);
    }
}

void Game::tick(const PlayerInput& in_raw, const PmoveParams& params, float dt) {
    time += dt;
    teleported = false;
    flash = std::max(0.0f, flash - dt * 1.2f);
    notices.erase(std::remove_if(notices.begin(), notices.end(), [&](const Notice& n) { return n.until <= time; }),
                  notices.end());
    if (!center_message.empty() && time >= center_until) center_message.clear();

    view_yaw = in_raw.yaw;
    const bool jump_edge = in_raw.jump && !prev_jump_;
    prev_jump_ = in_raw.jump;

    PlayerInput in = in_raw;
    if (stats.dead || level_complete) {
        in.forward = in.side = 0.0f;
        in.jump = false;
        const float since = time - (stats.dead ? death_time : complete_time);
        if (jump_edge && since > 1.0f) want_restart = true;
    }

    run_movers(dt);
    run_thinks();
    flush_spawns();

    if (!noclip) {
        const bool was_on_ground = player.on_ground;
        const float vz = player.velocity.z;
        const GameCollider collider(*this);
        pmove(player, in, collider, params, dt);
        if (!was_on_ground && player.on_ground && !stats.dead) {
            if (vz < -650.0f) {
                damage_player(5);
                sound(kSndLand);
            } else if (vz < -300.0f) {
                sound(kSndLand, 0.5f);
            }
        }
        if (was_on_ground && !player.on_ground && player.velocity.z > 0.0f && in.jump) sound(kSndJump, 0.5f);
    }

    run_touches();
    flush_spawns();
    run_weapons();
    flush_spawns();
    run_projectiles(dt);
    run_monsters(dt);
    flush_spawns();
    run_particles(dt);

    // Health over 100 (from the vital essence) wears off.
    if (stats.health > 100 && !stats.dead) {
        if (time >= mega_decay_at_) {
            --stats.health;
            mega_decay_at_ = time + 1.0f;
        }
    } else {
        mega_decay_at_ = time + 1.0f;
    }

    light_styles.clear();
    for (const Entity& e : ents)
        if (e.style >= kFirstSwitchStyle) light_styles.emplace_back(e.style, e.light_on ? kLightStyleUnit : 0);
}

}  // namespace gv
