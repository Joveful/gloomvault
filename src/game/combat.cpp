// Weapons, projectiles, explosions, damage and particles.

#include <algorithm>
#include <cmath>

#include "game/game.h"

namespace gv {

namespace {

constexpr int kScatterPellets = 8;
constexpr int kScatterPelletDamage = 6;
constexpr int kRivetDamage = 9;
constexpr int kOrbDamage = 18;
constexpr float kPitchDamage = 110.0f;
constexpr float kPitchRadius = 150.0f;
constexpr float kPitchFuse = 2.0f;
constexpr std::size_t kMaxParticles = 2000;

std::uint8_t blood(Game& g) { return ramp_color(kRampBlood, 4 + static_cast<int>(g.random() * 5)); }

}  // namespace

float Game::random() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(rng_ & 0xffffff) / static_cast<float>(0x1000000);
}

Vec3 Game::view_forward() const {
    const float p = deg_to_rad(view_pitch), y = deg_to_rad(view_yaw);
    return {std::cos(p) * std::cos(y), std::cos(p) * std::sin(y), -std::sin(p)};
}

void Game::spawn_particles(Vec3 at, Vec3 base_vel, int count, std::uint8_t color, int color_spread, float speed,
                           float life, float gravity, float size) {
    const int ramp = color / 16, shade = color % 16;
    for (int i = 0; i < count && particles.size() < kMaxParticles; ++i) {
        Vec3 d{random() * 2 - 1, random() * 2 - 1, random() * 2 - 1};
        if (dot(d, d) > 1.0f) d = d * 0.7f;
        GameParticle p;
        p.pos = at;
        p.vel = base_vel + d * (speed * (0.3f + 0.7f * random()));
        p.color = ramp_color(ramp, std::clamp(shade + static_cast<int>(random() * static_cast<float>(color_spread + 1)), 0, 15));
        p.until = time + life * (0.6f + 0.4f * random());
        p.gravity = gravity;
        p.size = size;
        particles.push_back(p);
    }
}

void Game::run_particles(float dt) {
    for (GameParticle& p : particles) {
        p.vel.z -= p.gravity * dt;
        p.pos += p.vel * dt;
    }
    particles.erase(std::remove_if(particles.begin(), particles.end(), [&](const GameParticle& p) { return p.until <= time; }),
                    particles.end());
    blasts.erase(std::remove_if(blasts.begin(), blasts.end(), [&](const Blast& b) { return time - b.start > 0.35f; }),
                 blasts.end());
}

bool Game::has_ammo(int w) const {
    if (!(stats.weapons & (1 << w))) return false;
    switch (w) {
    case kScattergun: return stats.shells > 0;
    case kRivetGun: return stats.rivets > 0;
    case kPitchMortar: return stats.pitch > 0;
    default: return false;
    }
}

void Game::switch_to_best() {
    for (int w : {kRivetGun, kScattergun, kPitchMortar}) {
        if (has_ammo(w)) {
            if (w != stats.weapon) {
                stats.weapon = w;
                switch_time = time;
                attack_ready = std::max(attack_ready, time + 0.3f);
            }
            return;
        }
    }
}

void Game::run_weapons() {
    if (stats.dead || level_complete || noclip) {
        weapon_request = -1;
        return;
    }
    if (weapon_request >= 0) {
        const int w = weapon_request;
        weapon_request = -1;
        if (w != stats.weapon && w < kNumWeapons && has_ammo(w)) {
            stats.weapon = w;
            switch_time = time;
            attack_ready = std::max(attack_ready, time + 0.3f);
            sound(kSndWeaponUp, 0.5f);
        }
    }
    if (!attack || time < attack_ready) return;
    if (!has_ammo(stats.weapon)) {
        if (time >= next_click_) {
            next_click_ = time + 0.5f;
            sound(kSndNoAmmo);
        }
        switch_to_best();
        return;
    }
    switch (stats.weapon) {
    case kScattergun:
        --stats.shells;
        fire_scattergun();
        attack_ready = time + 0.65f;
        break;
    case kRivetGun:
        --stats.rivets;
        fire_rivet();
        attack_ready = time + 0.1f;
        break;
    case kPitchMortar:
        --stats.pitch;
        fire_pitch();
        attack_ready = time + 0.75f;
        break;
    default: break;
    }
    last_shot = time;
    alert_monsters(eye(), 1000.0f);
}

void Game::fire_scattergun() {
    sound(kSndScattergun);
    const Vec3 f = view_forward();
    const float yr = deg_to_rad(view_yaw);
    const Vec3 r{std::sin(yr), -std::cos(yr), 0};
    const Vec3 u = cross(r, f);
    const Vec3 from = eye();
    std::vector<std::pair<int, int>> hits;
    bool ricochet = false;
    for (int i = 0; i < kScatterPellets; ++i) {
        const Vec3 dir = normalize(f + r * ((random() * 2 - 1) * 0.07f) + u * ((random() * 2 - 1) * 0.05f));
        const TraceResult tr = trace(from, from + dir * 4096.0f, {}, {}, kMaskShot, -1, kHitMovers | kHitMonsters);
        if (tr.fraction == 1.0f) continue;
        if (tr.entity >= 0 && ents[static_cast<std::size_t>(tr.entity)].takedamage) {
            auto it = std::find_if(hits.begin(), hits.end(), [&](const auto& h) { return h.first == tr.entity; });
            if (it == hits.end()) hits.emplace_back(tr.entity, kScatterPelletDamage);
            else it->second += kScatterPelletDamage;
            spawn_particles(tr.endpos, dir * -40.0f, 3, blood(*this), 2, 60, 0.5f, 400);
        } else {
            spawn_particles(tr.endpos + tr.plane.normal, tr.plane.normal * 30.0f, 2, ramp_color(kRampGrey, 8), 4, 40,
                            0.4f, 100);
            ricochet = ricochet || random() < 0.15f;
        }
    }
    for (const auto& [idx, dmg] : hits) damage_entity(ents[static_cast<std::size_t>(idx)], dmg, from, kOwnerPlayer);
    if (ricochet) sound(kSndRicochet, 0.4f);
}

void Game::fire_rivet() {
    sound(kSndRivet, 0.8f);
    drum_spin += 45.0f;
    const Vec3 f = view_forward();
    spawn_projectile(ProjKind::Rivet, eye() - Vec3{0, 0, 2}, f * 1100.0f, kOwnerPlayer);
}

void Game::fire_pitch() {
    sound(kSndMortar);
    const Vec3 f = view_forward();
    spawn_projectile(ProjKind::Pitch, eye() - Vec3{0, 0, 4}, f * 620.0f + Vec3{0, 0, 200}, kOwnerPlayer);
}

int Game::spawn_projectile(ProjKind kind, Vec3 at, Vec3 vel, int owner) {
    Entity p;
    p.classname = "projectile";
    p.proj = kind;
    p.origin = at;
    p.velocity = vel;
    p.owner = owner;
    p.expire = time + (kind == ProjKind::Pitch ? kPitchFuse : 5.0f);
    p.yaw = random() * 360.0f;
    return add_entity(std::move(p));
}

void Game::run_projectiles(float dt) {
    for (std::size_t i = 0; i < ents.size(); ++i) {
        Entity& e = ents[i];
        if (!e.active || e.proj == ProjKind::None) continue;
        if (time >= e.expire) {
            if (e.proj == ProjKind::Pitch) explode(e.origin, e.owner, kPitchDamage, kPitchRadius);
            e.active = false;
            continue;
        }
        if (e.proj == ProjKind::Pitch) {
            e.velocity.z -= 800.0f * dt;
            e.yaw += 400.0f * dt;
        }
        if (e.proj == ProjKind::Orb && random() < 0.5f)
            spawn_particles(e.origin, {}, 1, ramp_color(kRampGlow, 8), 6, 20, 0.4f, -20);
        const float r = e.proj == ProjKind::Pitch ? 3.0f : e.proj == ProjKind::Orb ? 4.0f : 0.0f;
        const Vec3 box{r, r, r};
        const int flags = kHitMovers | kHitMonsters | (e.owner == kOwnerPlayer ? 0 : kHitPlayer);
        const Vec3 next = e.origin + e.velocity * dt;
        const TraceResult tr = trace(e.origin, next, box * -1.0f, box, kMaskShot, e.owner >= 0 ? e.owner : -1, flags);
        if (tr.fraction == 1.0f && !tr.startsolid) {
            e.origin = next;
            continue;
        }
        Entity* victim = tr.entity >= 0 ? &ents[static_cast<std::size_t>(tr.entity)] : nullptr;
        const bool hit_player = tr.entity == kTracePlayer;
        switch (e.proj) {
        case ProjKind::Rivet:
            if (victim && victim->takedamage) {
                damage_entity(*victim, kRivetDamage, e.origin, e.owner);
                spawn_particles(tr.endpos, e.velocity * -0.05f, 4, blood(*this), 2, 50, 0.5f, 400);
                sound_at(kSndFlesh, tr.endpos, kAttnNormal, 0.6f);
            } else if (hit_player) {
                damage_player(kRivetDamage, e.origin, true);
            } else {
                spawn_particles(tr.endpos + tr.plane.normal, tr.plane.normal * 60.0f, 4, ramp_color(kRampFire, 9), 6,
                                90, 0.3f, 300);
                if (random() < 0.3f) sound_at(kSndRicochet, tr.endpos, kAttnNormal, 0.4f);
            }
            e.active = false;
            break;
        case ProjKind::Orb:
            if (hit_player) {
                damage_player(kOrbDamage, e.origin, true);
            } else if (victim && victim->takedamage) {
                damage_entity(*victim, kOrbDamage, e.origin, e.owner);
            }
            spawn_particles(tr.endpos, {}, 16, ramp_color(kRampGlow, 6), 9, 120, 0.5f, 0);
            sound_at(kSndOrbHit, tr.endpos);
            e.active = false;
            break;
        case ProjKind::Pitch:
            if ((victim && victim->monster != MonsterKind::None) || hit_player) {
                explode(tr.endpos, e.owner, kPitchDamage, kPitchRadius);
                e.active = false;
                break;
            }
            if (tr.startsolid) {
                e.velocity = {};
                break;
            }
            {
                // Bounce: reflect with energy loss; settle once slow on a floor.
                e.origin = tr.endpos;
                const Vec3 n = tr.plane.normal;
                const float vn = dot(e.velocity, n);
                e.velocity = (e.velocity - n * (vn * 1.6f)) * (n.z > 0.7f ? 0.5f : 0.65f);
                if (-vn > 120.0f) sound_at(kSndBounce, e.origin, kAttnNormal, std::min(1.0f, -vn / 500.0f));
                if (length(e.velocity) < 60.0f && n.z > 0.7f) e.velocity = {};
            }
            break;
        case ProjKind::None: break;
        }
    }
}

void Game::explode(Vec3 at, int owner, float damage, float radius) {
    sound_at(kSndExplode, at, 0.5f);
    spawn_particles(at, {0, 0, 40}, 50, ramp_color(kRampFire, 6), 9, 280, 0.7f, 250, 3.0f);
    spawn_particles(at, {0, 0, 30}, 24, ramp_color(kRampGrey, 4), 4, 90, 1.4f, -30, 5.0f);
    blasts.push_back({at, time});
    flash_color = {255, 160, 60};
    const Vec3 probe = at + Vec3{0, 0, 2};
    for (std::size_t i = 0; i < ents.size(); ++i) {
        Entity& e = ents[i];
        if (!e.active || !e.takedamage) continue;
        const Vec3 c = e.origin;
        const float dist = std::max(0.0f, length(c - at) - 20.0f);
        if (dist >= radius || !line_clear(probe, c)) continue;
        const float dmg = damage * (1.0f - dist / radius);
        e.body.velocity += normalize(c - at + Vec3{0, 0, 10}) * (dmg * 4.0f);
        damage_entity(e, static_cast<int>(dmg), at, owner);
    }
    if (!stats.dead && !noclip) {
        const Vec3 c = player.origin;
        const float dist = std::max(0.0f, length(c - at) - 20.0f);
        if (dist < radius && line_clear(probe, c)) {
            const float dmg = damage * (1.0f - dist / radius);
            // Knockback from the full damage: the pitch jump.
            player.velocity += normalize(c - at) * (dmg * 5.0f);
            if (player.velocity.z > 0) player.on_ground = false;
            const float taken = owner == kOwnerPlayer ? dmg * 0.5f : dmg;
            flash = std::max(flash, 0.3f);
            damage_player(static_cast<int>(taken));
        }
    }
}

void Game::damage_entity(Entity& e, int amount, Vec3 from, int attacker) {
    (void)attacker;
    if (!e.takedamage || amount <= 0) return;
    e.health -= amount;
    spawn_particles(e.origin + Vec3{0, 0, 8}, {0, 0, 30}, std::min(amount, 24) / 2 + 1, blood(*this), 3, 70, 0.6f, 500);
    if (e.monster == MonsterKind::None) return;
    const bool husk = e.monster == MonsterKind::Husk;
    if (e.health <= 0) {
        e.ai = AiState::Dead;
        e.ai_time = time;
        e.takedamage = false;
        ++stats.kills;
        sound_at(husk ? kSndHuskDeath : kSndWardenDeath, e.origin);
        Vec3 push = e.origin - from;
        push.z = 0;
        e.body.velocity += normalize(push) * 60.0f;
        fire_targets(e);
        return;
    }
    if (e.ai == AiState::Idle) {
        e.ai = AiState::Chase;
        e.ai_time = time;
        e.attack_ready = time + 0.4f;
    }
    if (time >= e.pain_ready && e.ai != AiState::Attack &&
        random() < (husk ? 0.35f : 0.3f) + static_cast<float>(amount) / 60.0f) {
        e.ai = AiState::Pain;
        e.ai_time = time;
        e.pain_ready = time + (husk ? 0.8f : 1.2f);
        sound_at(husk ? kSndHuskPain : kSndWardenPain, e.origin);
    }
}

}  // namespace gv
