#pragma once

// Our own box-built figures. Posed procedurally each frame (no keyframe files yet).

#include "render/camera.h"
#include "render/mesh.h"

namespace gv {

struct FigurePose {
    Vec3 feet;           // bottom center
    float yaw = 0;       // facing, degrees
    float walk = 0;      // walk cycle phase, radians
    float stride = 0;    // 0 standing .. 1 full stride
    float attack = -1;   // <0 not attacking, else 0..1 through the attack
    float pain = 0;      // 0..1 flinch
    float death = 0;     // 0 alive .. 1 lying dead
};

// Husk: hunched, long-armed, hollow-eyed. Melee.
void build_husk(Mesh& out, const FigurePose& p);
// Warden: tall robed caster with a brass mask and a glowing staff.
void build_warden(Mesh& out, const FigurePose& p);

enum class HeldWeapon { Scattergun, RivetGun, PitchMortar };

struct ViewWeaponPose {
    float bob_x = 0, bob_y = 0;  // sway from walking, units
    float recoil = 0;            // 1 right after firing, falls to 0
    float lower = 0;             // 0 ready .. 1 put away (switching)
    float spin = 0;              // rivet gun drum angle, degrees
};

// The weapon in hand, in world space in front of `cam`.
void build_view_weapon(Mesh& out, const Camera& cam, HeldWeapon w, const ViewWeaponPose& p);

void build_rivet(Mesh& out, Vec3 origin, Vec3 velocity);
void build_pitch_canister(Mesh& out, Vec3 origin, float tumble);
void build_orb(Mesh& out, Vec3 origin, float pulse);
// Fireball of an explosion, t = 0..1 through its life.
void build_fireball(Mesh& out, Vec3 origin, float t);
// The weapon lying on the floor as a pickup.
void build_weapon_pickup(Mesh& out, Vec3 origin, float yaw, HeldWeapon w);

}  // namespace gv
