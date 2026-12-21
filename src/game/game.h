#pragma once

// Game state for one level: the player, entities (doors, buttons, triggers, items, lights)
// and the rules connecting them. No SDL, no rendering: the platform layer reads the state
// and the queued events.

#include <optional>
#include <string>
#include <vector>

#include "core/palette.h"
#include "game/pmove.h"
#include "game/sounds.h"
#include "game/trace.h"
#include "render/world.h"

namespace gv {

struct Game;
struct Entity;

using ThinkFn = void (*)(Game&, Entity&);
using TouchFn = void (*)(Game&, Entity&);  // the player touched this entity
using UseFn = void (*)(Game&, Entity&);    // fired by a trigger or button through "target"

enum KeyBits : int { kKeyBronze = 1, kKeyIron = 2 };

enum class MoveState { AtStart, AtEnd, ToEnd, ToStart };

enum class ItemKind { None, Health, MegaHealth, Armor, Key, Shells, Rivets, Pitch, Weapon };

enum WeaponIndex : int { kScattergun = 0, kRivetGun = 1, kPitchMortar = 2, kNumWeapons = 3 };

enum class MonsterKind { None, Husk, Warden };
enum class AiState { Idle, Chase, Attack, Pain, Dead };
enum class ProjKind { None, Rivet, Pitch, Orb };

// What a trace may hit besides the world.
enum TraceFlags : int { kHitMovers = 1, kHitMonsters = 2, kHitPlayer = 4, kHitAll = 7 };

constexpr int kOwnerPlayer = -2;

struct Entity {
    bool active = true;
    std::string classname, targetname, target, killtarget, message;
    int spawnflags = 0;

    // Brush entities: `model` is a submodel index and `origin` the offset from where the map
    // placed it. Point entities: `origin` is the position. Bounds are relative to origin.
    int model = -1;
    Vec3 origin, mins, maxs;
    bool solid = false;  // blocks movement (doors, buttons, walls)
    float yaw = 0.0f;

    // Movers (doors, buttons).
    Vec3 pos1, pos2;  // closed and open offsets
    Vec3 dest;
    bool moving = false;
    MoveState state = MoveState::AtStart;
    float speed = 100.0f, wait = 3.0f, lip = 8.0f;
    int dmg = 0;
    int key = 0;  // KeyBits needed to open
    ThinkFn on_arrive = nullptr;

    float delay = 0.0f;  // seconds before firing targets
    float next_touch = 0.0f;  // touch debounce
    float next_think = -1.0f;
    ThinkFn think = nullptr;
    TouchFn touch = nullptr;
    UseFn use = nullptr;

    // Items.
    ItemKind item = ItemKind::None;
    int amount = 0;
    int armor_level = 1;

    // Switchable lights.
    int style = -1;
    bool light_on = true;

    // Teleport destination / delayed-fire helper.
    std::string fire_target;

    // Combat. Monsters move with the player's movement code through `body`.
    int health = 0;
    bool takedamage = false;
    MonsterKind monster = MonsterKind::None;
    AiState ai = AiState::Idle;
    float ai_time = 0;       // when the current state began
    float attack_ready = 0;  // earliest next attack
    bool attack_done = false;
    float pain_ready = 0;
    float look_time = 0;
    float side_until = 0, side_yaw = 0, stuck_time = 0;
    float walk_phase = 0;
    PlayerState body;

    // Projectiles.
    ProjKind proj = ProjKind::None;
    Vec3 velocity;
    int owner = -1;  // entity index or kOwnerPlayer
    float expire = 0;
    int weapon = -1;  // weapon pickups: WeaponIndex

    Vec3 abs_min() const { return origin + mins; }
    Vec3 abs_max() const { return origin + maxs; }
};

struct PlayerStats {
    int health = 100;
    int armor = 0;
    float armor_absorb = 0.0f;  // fraction of damage armor takes
    int keys = 0;
    int shells = 25, rivets = 0, pitch = 0;
    bool dead = false;
    int secrets = 0, total_secrets = 0;
    int kills = 0, total_monsters = 0;
    int weapons = 1;  // bit per WeaponIndex; the scattergun to start
    int weapon = kScattergun;
    int items = 0, total_items = 0;
    bool god = false;
};

struct Game {
    const World* world = nullptr;
    std::vector<Entity> ents;
    PlayerState player;
    PlayerStats stats;
    float time = 0.0f;
    bool noclip = false;

    // Input besides movement, set by the platform layer before tick().
    bool attack = false;
    float view_pitch = 0.0f;
    float view_yaw = 0.0f;  // taken from the movement input each tick  // degrees, positive looks down
    int weapon_request = -1;  // WeaponIndex to switch to

    // Weapon state, for the view model.
    float attack_ready = 0.0f;
    float last_shot = -10.0f;
    float switch_time = -10.0f;
    float drum_spin = 0.0f;

    struct GameParticle {
        Vec3 pos, vel;
        std::uint8_t color;
        float until, gravity, size;
    };
    std::vector<GameParticle> particles;
    struct Blast {
        Vec3 pos;
        float start;
    };
    std::vector<Blast> blasts;  // fireballs, for the renderer

    // Output for the platform layer, filled during tick().
    std::vector<SoundEvent> sounds;
    std::string center_message;
    float center_until = 0.0f;
    Rgb flash_color{0, 0, 0};
    float flash = 0.0f;  // 0..1, decays
    std::optional<float> set_yaw;  // teleports turn the view
    bool teleported = false;       // don't interpolate the view this tick
    struct Notice {
        std::string text;
        float until;
    };
    std::vector<Notice> notices;   // top-left pickup lines, newest last
    float death_time = 0.0f;
    bool level_complete = false;
    float complete_time = 0.0f;
    std::string next_map;   // set by an exit with a "map" key
    bool want_restart = false;

    // Brightness of switchable light styles (style -> kLightStyleUnit or 0).
    std::vector<std::pair<int, int>> light_styles;

    // Resets everything and spawns the world's entities.
    void load(const World& w);
    void tick(const PlayerInput& in, const PmoveParams& params, float dt);

    // Collision against the world and every solid brush entity.
    TraceResult trace(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask, int skip = -1,
                      int flags = kHitMovers | kHitMonsters) const;
    // Clear line between two points, through world and doors only.
    bool line_clear(Vec3 a, Vec3 b) const;

    // Combat (combat.cpp).
    void damage_entity(Entity& e, int amount, Vec3 from, int attacker);
    void explode(Vec3 at, int owner, float damage, float radius);
    void spawn_particles(Vec3 at, Vec3 base_vel, int count, std::uint8_t color, int color_spread, float speed,
                         float life, float gravity = 0.0f, float size = 1.0f);
    int spawn_monster(MonsterKind kind, Vec3 origin, float yaw);
    void alert_monsters(Vec3 noise_at, float radius);
    float random();  // 0..1, deterministic per level
    Vec3 view_forward() const;
    Vec3 eye() const { return player.origin + Vec3{0, 0, kPlayerEyeHeight}; }
    // Queues an entity to be added after the current phase (keeps references valid).
    // Returns the index it will have once flush_spawns() runs.
    int add_entity(Entity e) {
        spawn_queue_.push_back(std::move(e));
        return static_cast<int>(ents.size() + spawn_queue_.size()) - 1;
    }
    void flush_spawns();

    void damage_player(int amount, Vec3 from = {}, bool has_from = false);
    void center_print(const std::string& msg, float seconds = 2.5f);
    void notify(const std::string& msg);
    void sound(SoundId id, float volume = 1.0f);                    // the player's own
    void sound_at(SoundId id, Vec3 where, float attenuation = kAttnNormal, float volume = 1.0f);
    void start_loop(const Entity& e, SoundId id, float volume = 1.0f);
    void stop_loop(const Entity& e);
    void bonus_flash();

    void fire_targets(const Entity& source);
    Entity* find_target(const std::string& name);
    int index_of(const Entity& e) const { return static_cast<int>(&e - ents.data()); }
    Vec3 model_center(const Entity& e) const;

    bool player_touches(const Entity& e, float expand = 0.0f) const;
    bool eye_in_liquid(Vec3 eye_pos) const;
    float eye_height() const;

private:
    void spawn(const std::string& entity_text);
    std::vector<Entity> spawn_queue_;
    void run_movers(float dt);
    void run_thinks();
    void run_touches();
    void run_weapons();
    void run_projectiles(float dt);
    void run_monsters(float dt);
    void run_particles(float dt);
    void monster_think(Entity& e, float dt);
    void fire_scattergun();
    void fire_rivet();
    void fire_pitch();
    int spawn_projectile(ProjKind kind, Vec3 at, Vec3 vel, int owner);
    bool has_ammo(int weapon) const;
    void switch_to_best();
    std::uint32_t rng_ = 0x2545f491u;
    float next_click_ = 0.0f;
    bool prev_jump_ = false;
    float mega_decay_at_ = 0.0f;
    float next_pain_sound_ = 0.0f;
};

// Collider view of a Game, for pmove.
class GameCollider : public Collider {
public:
    explicit GameCollider(const Game& g, int skip = -1, int flags = kHitMovers | kHitMonsters)
        : game_(g), skip_(skip), flags_(flags) {}
    TraceResult trace(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, int mask) const override {
        return game_.trace(start, end, mins, maxs, mask, skip_, flags_);
    }

private:
    const Game& game_;
    int skip_, flags_;
};

}  // namespace gv
