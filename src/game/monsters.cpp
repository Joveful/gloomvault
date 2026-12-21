// Monster AI: the Husk (melee rusher) and the Warden (ranged caster).
// States: idle -> chase -> attack / pain -> dead. Monsters move with the player's own
// movement code, so they slide along walls and climb stairs the same way.

#include <algorithm>
#include <cmath>

#include "game/game.h"

namespace gv {

namespace {

constexpr float kMonsterEye = 22.0f;

struct MonsterInfo {
    int health;
    float speed;
    float turn;  // degrees per second
};

MonsterInfo info(MonsterKind k) {
    return k == MonsterKind::Husk ? MonsterInfo{70, 230.0f, 540.0f} : MonsterInfo{120, 150.0f, 360.0f};
}

float yaw_to(Vec3 v) { return std::atan2(v.y, v.x) * 180.0f / kPi; }

float angle_diff(float a, float b) {
    float d = std::fmod(a - b + 540.0f, 360.0f) - 180.0f;
    return d;
}

void turn_toward(Entity& e, float want, float rate, float dt) {
    const float d = angle_diff(want, e.yaw);
    const float step = rate * dt;
    e.yaw += std::clamp(d, -step, step);
}

}  // namespace

int Game::spawn_monster(MonsterKind kind, Vec3 origin, float yaw) {
    Entity e;
    e.classname = kind == MonsterKind::Husk ? "monster_husk" : "monster_warden";
    e.monster = kind;
    e.origin = origin;
    e.body.origin = origin;
    e.mins = kPlayerMins;
    e.maxs = kPlayerMaxs;
    e.yaw = yaw;
    e.health = info(kind).health;
    e.takedamage = true;
    e.ai = AiState::Idle;
    e.look_time = random() * 0.2f;
    ++stats.total_monsters;
    return add_entity(std::move(e));
}

void Game::alert_monsters(Vec3 at, float radius) {
    for (Entity& e : ents) {
        if (!e.active || e.monster == MonsterKind::None || e.ai != AiState::Idle) continue;
        const float d = length(e.origin - at);
        if (d > radius) continue;
        if (d > 300.0f && !line_clear(e.origin + Vec3{0, 0, kMonsterEye}, at)) continue;
        e.ai = AiState::Chase;
        e.ai_time = time;
        e.attack_ready = time + 0.5f;
        sound_at(e.monster == MonsterKind::Husk ? kSndHuskSight : kSndWardenSight, e.origin);
    }
}

void Game::run_monsters(float dt) {
    if (level_complete) return;
    for (std::size_t i = 0; i < ents.size(); ++i) {
        Entity& e = ents[i];
        if (e.active && e.monster != MonsterKind::None) monster_think(e, dt);
    }
}

void Game::monster_think(Entity& e, float dt) {
    const bool husk = e.monster == MonsterKind::Husk;
    const MonsterInfo mi = info(e.monster);
    const int self = index_of(e);
    const Vec3 to = player.origin - e.origin;
    const float dist = length(to);
    const float hdist = std::hypot(to.x, to.y);
    const float want_yaw = yaw_to(to);
    const Vec3 my_eye = e.origin + Vec3{0, 0, kMonsterEye};
    const bool target_ok = !stats.dead && !noclip;

    PlayerInput in;
    in.yaw = e.yaw;
    PmoveParams pm;
    pm.max_speed = mi.speed;
    bool wants_move = false;

    const float t = time - e.ai_time;
    switch (e.ai) {
    case AiState::Dead:
        break;

    case AiState::Idle:
        if (target_ok && time >= e.look_time) {
            e.look_time = time + 0.2f + random() * 0.1f;
            const float fy = deg_to_rad(e.yaw);
            const Vec3 facing{std::cos(fy), std::sin(fy), 0};
            const bool in_view = dist < 160.0f || dot(facing, to) > -0.2f * dist;
            if (dist < 1600.0f && in_view && line_clear(my_eye, eye())) {
                e.ai = AiState::Chase;
                e.ai_time = time;
                e.attack_ready = time + (husk ? 0.2f : 0.7f);
                sound_at(husk ? kSndHuskSight : kSndWardenSight, e.origin);
            }
        }
        break;

    case AiState::Chase: {
        if (!target_ok) {
            e.ai = AiState::Idle;
            break;
        }
        turn_toward(e, want_yaw, mi.turn, dt);
        const bool sees = line_clear(my_eye, eye());
        if (husk && hdist < 70.0f && std::abs(to.z) < 50.0f && time >= e.attack_ready) {
            e.ai = AiState::Attack;
            e.ai_time = time;
            e.attack_done = false;
            sound_at(kSndHuskSwing, e.origin, kAttnNormal, 0.8f);
            break;
        }
        if (!husk && sees && dist < 1500.0f && time >= e.attack_ready) {
            e.ai = AiState::Attack;
            e.ai_time = time;
            e.attack_done = false;
            sound_at(kSndWardenCast, e.origin);
            break;
        }
        // Walk at the player, or sidestep for a moment after getting stuck.
        in.yaw = time < e.side_until ? e.side_yaw : want_yaw;
        in.forward = 1.0f;
        if (!husk && sees && dist < 320.0f && time >= e.side_until) {
            // Wardens keep their distance and drift sideways.
            in.yaw = want_yaw;
            in.forward = dist < 220.0f ? -0.6f : 0.0f;
            in.side = (static_cast<int>(time / 1.7f) + self) % 2 ? 0.7f : -0.7f;
        }
        wants_move = true;
        break;
    }

    case AiState::Attack:
        if (husk) {
            if (t < 0.35f) turn_toward(e, want_yaw, mi.turn, dt);
            in.forward = t < 0.35f ? 0.5f : 0.0f;
            if (!e.attack_done && t >= 0.35f) {
                e.attack_done = true;
                if (target_ok && hdist < 90.0f && std::abs(to.z) < 56.0f) damage_player(12, e.origin, true);
            }
            if (t >= 0.75f) {
                e.ai = AiState::Chase;
                e.ai_time = time;
                e.attack_ready = time + 0.25f;
            }
        } else {
            turn_toward(e, want_yaw, mi.turn, dt);
            if (!e.attack_done && t >= 0.55f) {
                e.attack_done = true;
                const float fy = deg_to_rad(e.yaw);
                const Vec3 from = e.origin + Vec3{std::cos(fy) * 14.0f, std::sin(fy) * 14.0f, 36.0f};
                const Vec3 dir = normalize(eye() - Vec3{0, 0, 6} - from);
                if (target_ok) spawn_projectile(ProjKind::Orb, from, dir * 520.0f, self);
            }
            if (t >= 0.95f) {
                e.ai = AiState::Chase;
                e.ai_time = time;
                e.attack_ready = time + 1.2f + random() * 1.2f;
            }
        }
        break;

    case AiState::Pain:
        if (t >= (husk ? 0.3f : 0.4f)) {
            e.ai = AiState::Chase;
            e.ai_time = time;
        }
        break;
    }

    const Vec3 before = e.body.origin;
    const GameCollider collider(*this, self, e.ai == AiState::Dead ? kHitMovers : kHitAll);
    pmove(e.body, in, collider, pm, dt);
    e.origin = e.body.origin;
    const float moved = std::hypot(e.origin.x - before.x, e.origin.y - before.y);
    e.walk_phase += moved * (2.0f * kPi / 56.0f);

    if (wants_move && e.body.on_ground) {
        if (moved < mi.speed * dt * 0.2f) {
            e.stuck_time += dt;
            if (e.stuck_time > 0.25f) {
                e.stuck_time = 0;
                e.side_until = time + 0.6f;
                e.side_yaw = want_yaw + (random() < 0.5f ? 75.0f : -75.0f);
            }
        } else {
            e.stuck_time = 0;
        }
    }
}

}  // namespace gv
