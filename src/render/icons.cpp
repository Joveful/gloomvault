#include "render/icons.h"

#include <array>
#include <string_view>

#include "core/palette.h"

namespace gv {

namespace {

// Builds an icon from rows of characters: ' ' transparent, others map through `key`.
struct Key {
    char ch;
    std::uint8_t color;
};

Icon from_art(std::initializer_list<std::string_view> rows, std::initializer_list<Key> keys) {
    Icon ic;
    ic.height = static_cast<int>(rows.size());
    ic.width = static_cast<int>(rows.begin()->size());
    ic.pixels.assign(static_cast<std::size_t>(ic.width * ic.height), 0);
    int y = 0;
    for (std::string_view r : rows) {
        for (int x = 0; x < ic.width && x < static_cast<int>(r.size()); ++x) {
            for (const Key& k : keys)
                if (k.ch == r[static_cast<std::size_t>(x)]) ic.pixels[static_cast<std::size_t>(y * ic.width + x)] = k.color;
        }
        ++y;
    }
    return ic;
}

const std::array<Icon, kIconCount>& icons() {
    static const std::array<Icon, kIconCount> all = [] {
        std::array<Icon, kIconCount> a;
        const auto dark = ramp_color(kRampGrey, 1);
        a[kIconHealth] = from_art(
            {
                " oooooooooooo ",
                "oWWWWWWWWWWWWo",
                "oWWWWrrrrWWWWo",
                "oWWWWrRRrWWWWo",
                "oWWWWrRRrWWWWo",
                "oWrrrrRRrrrrWo",
                "oWrRRRRRRRRrWo",
                "oWrRRRRRRRRrWo",
                "oWrrrrRRrrrrWo",
                "oWWWWrRRrWWWWo",
                "oWWWWrRRrWWWWo",
                "oWWWWrrrrWWWWo",
                "oWWWWWWWWWWWWo",
                " oooooooooooo ",
            },
            {{'o', dark}, {'W', ramp_color(kRampTan, 11)}, {'r', ramp_color(kRampBlood, 6)},
             {'R', ramp_color(kRampBlood, 12)}});
        a[kIconMegaHealth] = from_art(
            {
                "  oooooooooo  ",
                " oGGGGGGGGGGo ",
                "oGGGGggggGGGGo",
                "oGGGGgYYgGGGGo",
                "oGGGGgYYgGGGGo",
                "oGggggYYggggGo",
                "oGgYYYYYYYYgGo",
                "oGgYYYYYYYYgGo",
                "oGggggYYggggGo",
                "oGGGGgYYgGGGGo",
                "oGGGGgYYgGGGGo",
                "oGGGGggggGGGGo",
                " oGGGGGGGGGGo ",
                "  oooooooooo  ",
            },
            {{'o', dark}, {'G', ramp_color(kRampGlow, 5)}, {'g', ramp_color(kRampGlow, 9)},
             {'Y', ramp_color(kRampGlow, 15)}});
        a[kIconArmor] = from_art(
            {
                "oooooooooooooo",
                "oAAAAAAAAAAAAo",
                "oAaaaaaaaaaaAo",
                "oAaBBBBBBBBaAo",
                "oAaBBBBBBBBaAo",
                "oAaBBBBBBBBaAo",
                "oAaBBBBBBBBaAo",
                " oAaBBBBBBaAo ",
                " oAaBBBBBBaAo ",
                "  oAaBBBBaAo  ",
                "   oAaBBaAo   ",
                "    oAaaAo    ",
                "     oAAo     ",
                "      oo      ",
            },
            {{'o', dark}, {'A', ramp_color(kRampBrass, 13)}, {'a', ramp_color(kRampBrass, 7)},
             {'B', ramp_color(kRampMoss, 8)}});
        const auto key_art = std::initializer_list<std::string_view>{
            "   oooo       ",
            "  oKKKKo      ",
            " oKkooKKo     ",
            " oKo  oKo     ",
            " oKo  oKo     ",
            " oKkooKKo     ",
            "  oKKKKKoooooo",
            "   ooooKKKKKKo",
            "       oKoKoKo",
            "       oKooKoo",
            "       oo  oo ",
            "              ",
            "              ",
            "              ",
        };
        a[kIconKeyBronze] = from_art(key_art, {{'o', dark}, {'K', ramp_color(kRampBrass, 12)},
                                               {'k', ramp_color(kRampBrass, 7)}});
        a[kIconKeyIron] = from_art(key_art, {{'o', dark}, {'K', ramp_color(kRampSlate, 13)},
                                             {'k', ramp_color(kRampSlate, 7)}});
        a[kIconShells] = from_art(
            {
                "              ",
                " oo oo oo oo  ",
                "oRRoRRoRRoRRo ",
                "oRRoRRoRRoRRo ",
                "oRRoRRoRRoRRo ",
                "oRRoRRoRRoRRo ",
                "oRRoRRoRRoRRo ",
                "oRRoRRoRRoRRo ",
                "oBBoBBoBBoBBo ",
                "oBBoBBoBBoBBo ",
                " oo oo oo oo  ",
                "              ",
                "              ",
                "              ",
            },
            {{'o', dark}, {'R', ramp_color(kRampBlood, 9)}, {'B', ramp_color(kRampBrass, 12)}});
        a[kIconRivets] = from_art(
            {
                "              ",
                "  oo  oo  oo  ",
                " oSSooSSooSSo ",
                " oSSooSSooSSo ",
                "  oo  oo  oo  ",
                "  os  os  os  ",
                "  os  os  os  ",
                "  os  os  os  ",
                "  os  os  os  ",
                "  oo  oo  oo  ",
                "              ",
                "              ",
                "              ",
                "              ",
            },
            {{'o', dark}, {'S', ramp_color(kRampSlate, 13)}, {'s', ramp_color(kRampSlate, 9)}});
        a[kIconPitch] = from_art(
            {
                "     oooo     ",
                "    oFFFFo    ",
                "     oPPo     ",
                "   ooPPPPoo   ",
                "  oPPPPPPPPo  ",
                " oPPPPPPPPPPo ",
                " oPPPpPPPPPPo ",
                " oPPpPPPPPPPo ",
                " oPPPPPPPPPPo ",
                "  oPPPPPPPPo  ",
                "   oooooooo   ",
                "              ",
                "              ",
                "              ",
            },
            {{'o', dark}, {'P', ramp_color(kRampOlive, 4)}, {'p', ramp_color(kRampOlive, 9)},
             {'F', ramp_color(kRampFire, 12)}});
        return a;
    }();
    return all;
}

// 5x7 digit shapes, drawn 2x as 10x14 with a dark outline.
constexpr std::array<std::array<std::string_view, 7>, 11> kDigits = {{
    {"#####", "#...#", "#...#", "#...#", "#...#", "#...#", "#####"},
    {"..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."},
    {"#####", "....#", "....#", "#####", "#....", "#....", "#####"},
    {"#####", "....#", "....#", ".####", "....#", "....#", "#####"},
    {"#...#", "#...#", "#...#", "#####", "....#", "....#", "....#"},
    {"#####", "#....", "#....", "#####", "....#", "....#", "#####"},
    {"#####", "#....", "#....", "#####", "#...#", "#...#", "#####"},
    {"#####", "....#", "...#.", "..#..", "..#..", "..#..", "..#.."},
    {"#####", "#...#", "#...#", "#####", "#...#", "#...#", "#####"},
    {"#####", "#...#", "#...#", "#####", "....#", "....#", "#####"},
    {".....", ".....", ".....", "#####", ".....", ".....", "....."},
}};

Icon make_digit(int d, bool alert) {
    Icon ic;
    ic.width = 12;
    ic.height = 16;
    ic.pixels.assign(static_cast<std::size_t>(ic.width * ic.height), 0);
    const auto& rows = kDigits[static_cast<std::size_t>(d)];
    const int ramp = alert ? kRampBlood : kRampBrass;
    const auto lit = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= 5 || y >= 7) return false;
        return rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == '#';
    };
    for (int y = 0; y < ic.height; ++y) {
        for (int x = 0; x < ic.width; ++x) {
            const int gx = (x - 1) / 2, gy = (y - 1) / 2;
            const bool on = x >= 1 && y >= 1 && lit(gx, gy);
            std::uint8_t c = 0;
            if (on) {
                // Brighter at the top of each stroke row: a little chiseled depth.
                c = ramp_color(ramp, ((y - 1) % 2 == 0) ? 14 : 11);
            } else {
                // Outline: any lit neighbor (in pixel space) makes a dark edge.
                for (int dy = -1; dy <= 1 && !c; ++dy)
                    for (int dx = -1; dx <= 1 && !c; ++dx) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx >= 1 && ny >= 1 && lit((nx - 1) / 2, (ny - 1) / 2)) c = ramp_color(kRampGrey, 1);
                    }
            }
            ic.pixels[static_cast<std::size_t>(y * ic.width + x)] = c;
        }
    }
    return ic;
}

}  // namespace

const Icon& icon(IconId id) { return icons()[static_cast<std::size_t>(id)]; }

const Icon& big_digit(int digit, bool alert) {
    static const auto digits = [] {
        std::array<std::array<Icon, 11>, 2> d;
        for (int a = 0; a < 2; ++a)
            for (int i = 0; i < 11; ++i) d[static_cast<std::size_t>(a)][static_cast<std::size_t>(i)] = make_digit(i, a == 1);
        return d;
    }();
    return digits[alert ? 1 : 0][static_cast<std::size_t>(digit < 0 || digit > 10 ? 10 : digit)];
}

}  // namespace gv
