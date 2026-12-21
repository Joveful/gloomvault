#pragma once

#include "core/math.h"

namespace gv {

// Every sound the game can make. All are synthesized at startup (audio/synth.cpp).
enum SoundId : int {
    kSndDoorMove,  // loop
    kSndDoorStop,
    kSndButton,
    kSndPickupHealth,
    kSndPickupMega,
    kSndPickupArmor,
    kSndPickupKey,
    kSndPickupAmmo,
    kSndSecret,
    kSndMessage,
    kSndDenied,
    kSndPain,
    kSndDeath,
    kSndLand,
    kSndJump,
    kSndHurt,
    kSndTeleport,
    kSndAmbient,  // loop
    kSndScattergun,
    kSndRivet,
    kSndMortar,
    kSndExplode,
    kSndRicochet,
    kSndBounce,
    kSndFlesh,
    kSndNoAmmo,
    kSndWeaponUp,
    kSndHuskSight,
    kSndHuskSwing,
    kSndHuskPain,
    kSndHuskDeath,
    kSndWardenSight,
    kSndWardenCast,
    kSndWardenPain,
    kSndWardenDeath,
    kSndOrbHit,
    kSoundCount,
};

// Attenuation: how fast a sound fades with distance (silent at 1000 / attenuation units).
constexpr float kAttnNone = 0.0f;  // heard everywhere at full volume (the player's own)
constexpr float kAttnNormal = 1.0f;
constexpr float kAttnIdle = 2.0f;
constexpr float kAttnStatic = 3.0f;

// Asks the platform layer to start or stop a sound. The game only queues these.
struct SoundEvent {
    SoundId sound = kSndMessage;
    Vec3 origin;
    bool positional = false;
    float volume = 1.0f;
    float attenuation = kAttnNormal;
    bool loop = false;
    int owner = -1;     // entity index; a loop is stopped by owner
    bool stop = false;  // stop `owner`'s sounds instead of starting one
};

}  // namespace gv
