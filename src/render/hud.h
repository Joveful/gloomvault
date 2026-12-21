#pragma once

#include <cstdint>
#include <string_view>

#include "core/framebuffer.h"
#include "render/icons.h"

namespace gv {

struct Game;

constexpr int kStatusBarHeight = 24;

// 8x8 bitmap font drawn straight into the 8-bit framebuffer (our own glyphs, ASCII 32-126).
void draw_text(Framebuffer& fb, int x, int y, std::string_view text, std::uint8_t color, bool shadow = true);
int text_width(std::string_view text);
void draw_text_centered(Framebuffer& fb, int y, std::string_view text, std::uint8_t color);

void draw_icon(Framebuffer& fb, int x, int y, const Icon& ic);

// Status bar, crosshair, pickup notices, center message, end-of-level tally.
void draw_hud(Framebuffer& fb, const Game& game);

}  // namespace gv
