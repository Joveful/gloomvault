#pragma once

#include "game/game.h"
#include "render/camera.h"
#include "render/renderer.h"

namespace gv {

// Turns game state into things to draw: doors, item sprites and pickups, monsters,
// projectiles, particles and the held weapon. `bob` sways the weapon while walking.
void build_scene(const Game& game, const Camera& view, Vec3 bob, bool fullbright, Scene& out);

// Colormap level for something standing at p (from the lightmap below it).
int light_level_at(const World& world, Vec3 p);

}  // namespace gv
