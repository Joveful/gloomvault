#include "render/hud.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/palette.h"
#include "game/game.h"
#include "render/font_data.h"

namespace gv {

namespace {

constexpr int kGlyphAdvance = 6;
constexpr int kLineHeight = 9;

void put(Framebuffer& fb, int x, int y, std::uint8_t c) {
    if (x >= 0 && y >= 0 && x < fb.width && y < fb.height) fb.row(y)[x] = c;
}

void draw_glyph(Framebuffer& fb, int x, int y, char ch, std::uint8_t color) {
    const int idx = static_cast<unsigned char>(ch) - 32;
    if (idx < 0 || idx >= 95) return;
    for (int r = 0; r < 7; ++r) {
        const std::uint8_t bits = kFont5x7[idx][r];
        for (int b = 0; b < 5; ++b)
            if (bits & (1 << (4 - b))) put(fb, x + b, y + r, color);
    }
}

// Darkens a rectangle through the colormap (a translucent backdrop for text).
void darken(Framebuffer& fb, int x0, int y0, int x1, int y1, const Colormap* cm, int level) {
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    x1 = std::min(fb.width, x1);
    y1 = std::min(fb.height, y1);
    for (int y = y0; y < y1; ++y) {
        std::uint8_t* row = fb.row(y);
        for (int x = x0; x < x1; ++x) row[x] = cm ? cm->shade(level, row[x]) : ramp_color(kRampGrey, 0);
    }
}

const Colormap& hud_colormap() {
    static const Colormap cm = build_colormap(make_default_palette());
    return cm;
}

void draw_number(Framebuffer& fb, int x, int y, int value, int digits, bool alert) {
    std::string s = std::to_string(std::clamp(value, -99, 999));
    if (static_cast<int>(s.size()) > digits) s = s.substr(s.size() - static_cast<std::size_t>(digits));
    // Right-aligned in `digits` cells.
    x += (digits - static_cast<int>(s.size())) * 12;
    for (char c : s) {
        draw_icon(fb, x, y, big_digit(c == '-' ? 10 : c - '0', alert));
        x += 12;
    }
}

// Status bar: carved stone with a lit top edge.
void draw_bar_background(Framebuffer& fb) {
    const int top = fb.height - kStatusBarHeight;
    for (int y = top; y < fb.height; ++y) {
        std::uint8_t* row = fb.row(y);
        for (int x = 0; x < fb.width; ++x) {
            // Cheap hash noise: a fixed grainy texture.
            unsigned h = static_cast<unsigned>(x * 374761393 + y * 668265263);
            h = (h ^ (h >> 13)) * 1274126177u;
            int shade = 3 + static_cast<int>((h >> 28) & 3);
            if (y == top) shade = 9;
            else if (y == top + 1) shade = 7;
            else if (y == fb.height - 1) shade = 1;
            row[x] = ramp_color(kRampStone, shade);
        }
    }
    // Recessed panels behind each readout.
    const auto panel = [&](int x0, int x1) {
        for (int y = top + 3; y < fb.height - 2; ++y)
            for (int x = x0; x < x1; ++x) {
                int shade = 1;
                if (y == top + 3 || x == x0) shade = 0;
                if (y == fb.height - 3 || x == x1 - 1) shade = 5;
                put(fb, x, y, ramp_color(kRampStone, shade));
            }
    };
    panel(2, 62);
    panel(96, 156);
    panel(164, 208);
    panel(226, 318);
}

void draw_crosshair(Framebuffer& fb) {
    const int cx = fb.width / 2, cy = (fb.height - kStatusBarHeight) / 2 + kStatusBarHeight / 2;
    const std::uint8_t c = ramp_color(kRampGlow, 12);
    put(fb, cx, cy, c);
    for (int d : {3, 4}) {
        put(fb, cx - d, cy, c);
        put(fb, cx + d, cy, c);
        put(fb, cx, cy - d, c);
        put(fb, cx, cy + d, c);
    }
}

std::vector<std::string> wrap(std::string_view text, std::size_t width) {
    std::vector<std::string> lines;
    std::string cur;
    std::size_t i = 0;
    while (i <= text.size()) {
        const std::size_t sp = std::min(text.find_first_of(" \n", i), text.size());
        const std::string word(text.substr(i, sp - i));
        if (!cur.empty() && cur.size() + 1 + word.size() > width) {
            lines.push_back(cur);
            cur.clear();
        }
        if (!cur.empty()) cur += ' ';
        cur += word;
        if (sp < text.size() && text[sp] == '\n') {
            lines.push_back(cur);
            cur.clear();
        }
        i = sp + 1;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

void draw_tally(Framebuffer& fb, const Game& g) {
    const int x0 = 70, x1 = 250, y0 = 50, y1 = 150;
    darken(fb, x0, y0, x1, y1, &hud_colormap(), 12);
    const std::uint8_t edge = ramp_color(kRampBrass, 10);
    for (int x = x0; x < x1; ++x) {
        put(fb, x, y0, edge);
        put(fb, x, y1 - 1, edge);
    }
    for (int y = y0; y < y1; ++y) {
        put(fb, x0, y, edge);
        put(fb, x1 - 1, y, edge);
    }
    const std::uint8_t title = ramp_color(kRampBrass, 15), text = ramp_color(kRampTan, 13);
    draw_text_centered(fb, y0 + 10, "THE VAULT IS BREACHED", title);
    const int secs = static_cast<int>(g.complete_time);
    char buf[64];
    std::snprintf(buf, sizeof buf, "TIME     %d:%02d", secs / 60, secs % 60);
    draw_text(fb, x0 + 30, y0 + 32, buf, text);
    std::snprintf(buf, sizeof buf, "KILLS    %d / %d", g.stats.kills, g.stats.total_monsters);
    draw_text(fb, x0 + 30, y0 + 44, buf, text);
    std::snprintf(buf, sizeof buf, "SECRETS  %d / %d", g.stats.secrets, g.stats.total_secrets);
    draw_text(fb, x0 + 30, y0 + 56, buf, text);
    std::snprintf(buf, sizeof buf, "ITEMS    %d / %d", g.stats.items, g.stats.total_items);
    draw_text(fb, x0 + 30, y0 + 68, buf, text);
    if (g.time - g.complete_time > 1.0f) draw_text_centered(fb, y0 + 86, "PRESS JUMP", ramp_color(kRampTan, 9));
}

}  // namespace

void draw_text(Framebuffer& fb, int x, int y, std::string_view text, std::uint8_t color, bool shadow) {
    const std::uint8_t black = ramp_color(kRampGrey, 0);
    for (char ch : text) {
        if (shadow) draw_glyph(fb, x + 1, y + 1, ch, black);
        draw_glyph(fb, x, y, ch, color);
        x += kGlyphAdvance;
    }
}

int text_width(std::string_view text) { return static_cast<int>(text.size()) * kGlyphAdvance - 1; }

void draw_text_centered(Framebuffer& fb, int y, std::string_view text, std::uint8_t color) {
    draw_text(fb, (fb.width - text_width(text)) / 2, y, text, color);
}

void draw_icon(Framebuffer& fb, int x, int y, const Icon& ic) {
    for (int iy = 0; iy < ic.height; ++iy)
        for (int ix = 0; ix < ic.width; ++ix) {
            const std::uint8_t c = ic.at(ix, iy);
            if (c) put(fb, x + ix, y + iy, c);
        }
}

void draw_hud(Framebuffer& fb, const Game& g) {
    const PlayerStats& s = g.stats;
    const int top = fb.height - kStatusBarHeight;

    if (!s.dead && !g.level_complete) draw_crosshair(fb);

    draw_bar_background(fb);
    const int iy = top + 5, ny = top + 4;
    draw_icon(fb, 5, iy, icon(kIconArmor));
    draw_number(fb, 22, ny, s.armor, 3, false);
    draw_icon(fb, 99, iy, icon(s.health > 100 ? kIconMegaHealth : kIconHealth));
    draw_number(fb, 116, ny, s.health, 3, s.health <= 25);
    if (s.keys & kKeyBronze) draw_icon(fb, 168, iy, icon(kIconKeyBronze));
    if (s.keys & kKeyIron) draw_icon(fb, 188, iy, icon(kIconKeyIron));
    // Ammo of the weapon in hand, and which weapons are carried (1-3).
    const int ammo = s.weapon == kRivetGun ? s.rivets : s.weapon == kPitchMortar ? s.pitch : s.shells;
    const IconId ammo_icon = s.weapon == kRivetGun ? kIconRivets : s.weapon == kPitchMortar ? kIconPitch : kIconShells;
    draw_icon(fb, 229, iy, icon(ammo_icon));
    draw_number(fb, 246, ny, ammo, 3, ammo == 0);
    for (int w = 0; w < kNumWeapons; ++w) {
        if (!(s.weapons & (1 << w))) continue;
        const char digit[2] = {static_cast<char>('1' + w), 0};
        const std::uint8_t col = w == s.weapon ? ramp_color(kRampBrass, 15) : ramp_color(kRampStone, 9);
        draw_text(fb, 287 + w * 10, top + 9, digit, col);
    }

    // Pickup notices, top left.
    int y = 2;
    for (const Game::Notice& n : g.notices) {
        draw_text(fb, 2, y, n.text, ramp_color(kRampTan, 14));
        y += kLineHeight;
    }

    if (!g.center_message.empty() && !g.level_complete) {
        const auto lines = wrap(g.center_message, 48);
        int cy = 64 - static_cast<int>(lines.size()) * kLineHeight / 2;
        for (const std::string& line : lines) {
            draw_text_centered(fb, cy, line, ramp_color(kRampBrass, 15));
            cy += kLineHeight;
        }
    }

    if (g.level_complete) draw_tally(fb, g);
}

}  // namespace gv
