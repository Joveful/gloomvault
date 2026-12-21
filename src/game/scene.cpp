#include "game/scene.h"

#include <algorithm>
#include <cmath>

#include "render/models.h"

namespace gv {

int light_level_at(const World& world, Vec3 p) {
    const int lv = world.light_below(p);
    // Lightmap 0..255 -> colormap level (32 = as authored), lifted a little so things read.
    return lv < 0 ? kLightIdentity : std::clamp((lv >> 2) + 8, 16, kLightLevels - 1);
}

namespace {

HeldWeapon held(int w) {
    return w == kRivetGun ? HeldWeapon::RivetGun : w == kPitchMortar ? HeldWeapon::PitchMortar : HeldWeapon::Scattergun;
}

IconId item_icon(const Entity& e) {
    switch (e.item) {
    case ItemKind::MegaHealth: return kIconMegaHealth;
    case ItemKind::Armor: return kIconArmor;
    case ItemKind::Key: return e.key == kKeyBronze ? kIconKeyBronze : kIconKeyIron;
    case ItemKind::Shells: return kIconShells;
    case ItemKind::Rivets: return kIconRivets;
    case ItemKind::Pitch: return kIconPitch;
    default: return kIconHealth;
    }
}

}  // namespace

void build_scene(const Game& g, const Camera& view, Vec3 bob, bool fullbright, Scene& out) {
    const World& w = *g.world;
    const auto level = [&](Vec3 p) { return fullbright ? kLightIdentity : light_level_at(w, p); };
    for (const Entity& e : g.ents) {
        if (!e.active) continue;
        if (e.model >= 0 && e.classname.rfind("trigger_", 0) != 0) out.models.push_back({e.model, e.origin});

        if (e.item == ItemKind::Weapon) {
            Mesh m;
            build_weapon_pickup(m, e.origin + Vec3{0, 0, 2.0f * std::sin(g.time * 2.0f)}, g.time * 90.0f, held(e.weapon));
            m.light = std::min(kLightLevels - 1, level(e.origin + Vec3{0, 0, 8}) + 4);
            out.meshes.push_back(std::move(m));
        } else if (e.item != ItemKind::None) {
            Sprite sp;
            const float phase = static_cast<float>(g.index_of(e)) * 1.7f;
            sp.origin = e.origin + Vec3{0, 0, 6.0f + 3.0f * std::sin(g.time * 2.5f + phase)};
            sp.height = e.item == ItemKind::Key ? 14.0f : 18.0f;
            sp.icon = &icon(item_icon(e));
            sp.light = level(e.origin + Vec3{0, 0, 8});
            out.sprites.push_back(sp);
        }

        if (e.monster != MonsterKind::None) {
            const bool husk = e.monster == MonsterKind::Husk;
            const float t = g.time - e.ai_time;
            FigurePose p;
            p.feet = e.origin + Vec3{0, 0, kPlayerMins.z};
            p.yaw = e.yaw;
            p.walk = e.walk_phase;
            p.stride = std::clamp(std::hypot(e.body.velocity.x, e.body.velocity.y) / (husk ? 230.0f : 150.0f), 0.0f, 1.0f);
            if (e.ai == AiState::Attack) p.attack = std::clamp(t / (husk ? 0.75f : 0.95f), 0.0f, 1.0f);
            if (e.ai == AiState::Pain) p.pain = std::sin(kPi * std::clamp(t / (husk ? 0.3f : 0.4f), 0.0f, 1.0f));
            if (e.ai == AiState::Dead) p.death = std::clamp(t / 0.5f, 0.0f, 1.0f);
            Mesh m;
            if (husk) build_husk(m, p);
            else build_warden(m, p);
            m.light = level(e.origin);
            out.meshes.push_back(std::move(m));
        }

        if (e.proj != ProjKind::None) {
            Mesh m;
            switch (e.proj) {
            case ProjKind::Rivet: build_rivet(m, e.origin, e.velocity); break;
            case ProjKind::Pitch: build_pitch_canister(m, e.origin, e.yaw); break;
            case ProjKind::Orb: build_orb(m, e.origin, 1.5f * std::sin(g.time * 20.0f)); break;
            case ProjKind::None: break;
            }
            m.light = e.proj == ProjKind::Pitch ? level(e.origin) : kLightIdentity;
            out.meshes.push_back(std::move(m));
        }
    }

    for (const Game::GameParticle& p : g.particles) out.particles.push_back({p.pos, p.color, p.size});
    for (const Game::Blast& b : g.blasts) {
        Mesh m;
        build_fireball(m, b.pos, std::clamp((g.time - b.start) / 0.35f, 0.0f, 1.0f));
        m.light = kLightIdentity;
        out.meshes.push_back(std::move(m));
    }

    if (!g.stats.dead && !g.level_complete && !g.noclip) {
        ViewWeaponPose vp;
        vp.bob_x = bob.x;
        vp.bob_y = bob.y;
        vp.recoil = std::clamp(1.0f - (g.time - g.last_shot) / (g.stats.weapon == kRivetGun ? 0.08f : 0.25f), 0.0f, 1.0f);
        const float since_switch = g.time - g.switch_time;
        vp.lower = since_switch < 0.3f ? 1.0f - since_switch / 0.3f : 0.0f;
        vp.spin = g.drum_spin;
        Mesh m;
        build_view_weapon(m, view, held(g.stats.weapon), vp);
        int lv = std::min(level(g.player.origin), 34);  // never glare
        if (g.time - g.last_shot < 0.07f) lv = std::min(kLightLevels - 1, lv + 18);  // muzzle flash
        m.light = lv;
        out.meshes.push_back(std::move(m));
    }
}

}  // namespace gv
