#include "render/models.h"

#include <algorithm>
#include <cmath>

namespace gv {

namespace {

using X = Xform;

std::uint8_t c(int ramp, int shade) { return ramp_color(ramp, std::clamp(shade, 0, 15)); }

X figure_base(const FigurePose& p) { return X::translate(p.feet) * X::rot_z(p.yaw); }

void weapon_geometry(Mesh& m, const X& w, HeldWeapon kind, float spin) {
    switch (kind) {
    case HeldWeapon::Scattergun: {
        const auto barrel = c(kRampGrey, 5), metal = c(kRampGrey, 8), wood = c(kRampBrown, 7);
        add_box(m, w, {4, 0.2f, -0.9f}, {30, 2.0f, 0.9f}, barrel, c(kRampGrey, 9));
        add_box(m, w, {4, -2.0f, -0.9f}, {30, -0.2f, 0.9f}, barrel, c(kRampGrey, 9));
        add_box(m, w, {-1, -2.6f, -2.6f}, {8, 2.6f, 1.2f}, metal, c(kRampGrey, 10));
        add_box(m, w, {9, -1.8f, -2.8f}, {19, 1.8f, -0.9f}, wood);
        add_box(m, w, {-12, -2.0f, -5.5f}, {-1, 2.0f, -0.4f}, wood, c(kRampBrown, 9));
        add_box(m, w, {28, -2.3f, -1.2f}, {30.5f, 2.3f, 1.2f}, c(kRampGrey, 3));  // muzzle ring
        break;
    }
    case HeldWeapon::RivetGun: {
        const auto body = c(kRampSlate, 7), brass = c(kRampBrass, 10);
        add_box(m, w, {-2, -2.6f, -2.2f}, {22, 2.6f, 2.2f}, body, c(kRampSlate, 10));
        add_box(m, w, {22, -1.2f, -1.0f}, {31, 1.2f, 1.0f}, c(kRampGrey, 6));
        add_box(m, w, {20, -2.8f, -2.4f}, {22.5f, 2.8f, 2.4f}, brass);
        add_box(m, w, {2, -2.8f, -2.4f}, {4, 2.8f, 2.4f}, brass);
        // The rivet drum turns as it feeds.
        const X drum = w * X::translate({10, 0, -4.5f}) * X::rot_x(spin);
        add_box(m, drum, {-4, -3.4f, -3.4f}, {4, 3.4f, 3.4f}, c(kRampVerdigris, 8));
        add_box(m, w, {-3, -1.6f, -7}, {1, 1.6f, -2}, c(kRampBrown, 6));  // grip
        break;
    }
    case HeldWeapon::PitchMortar: {
        const auto tube = c(kRampOlive, 6), rust = c(kRampRust, 7);
        add_box(m, w, {0, -2.5f, -2.5f}, {24, 2.5f, 2.5f}, tube, c(kRampOlive, 9));
        add_box(m, w, {22, -3.0f, -3.0f}, {26, 3.0f, 3.0f}, rust);
        add_box(m, w, {6, -2.8f, -2.8f}, {9, 2.8f, 2.8f}, rust);
        add_box(m, w, {-4, -1.8f, -1.8f}, {0, 1.8f, 1.8f}, c(kRampGrey, 4));
        add_box(m, w, {2, -1.2f, -7}, {5, 1.2f, -2.5f}, c(kRampBrown, 6));
        add_box(m, w, {12, -0.6f, 2.5f}, {13.5f, 0.6f, 3.8f}, c(kRampFire, 10));  // pilot flame
        break;
    }
    }
}

}  // namespace

void build_husk(Mesh& m, const FigurePose& p) {
    X base = figure_base(p);
    if (p.death > 0) base = base * X::translate({0, 0, 5 * p.death}) * X::rot_y(-86 * p.death);
    if (p.pain > 0) base = base * X::rot_y(-14 * p.pain);

    const auto skin = c(kRampSkin, 8), dark = c(kRampSkin, 5), wrap = c(kRampMauve, 7);
    const float swing = std::sin(p.walk) * 30.0f * p.stride;
    const float lift = std::abs(std::sin(p.walk)) * 1.5f * p.stride;

    for (int side : {-1, 1}) {
        const X leg = base * X::translate({0, 5.0f * static_cast<float>(side), 22}) *
                      X::rot_y(swing * static_cast<float>(side));
        add_box(m, leg, {-3, -2.8f, -12}, {3, 2.8f, 0}, wrap);
        const X shin = leg * X::translate({0, 0, -12}) * X::rot_y(std::max(0.0f, -swing * static_cast<float>(side)) * 0.8f);
        add_box(m, shin, {-2.5f, -2.3f, -10}, {2.5f, 2.3f, 0}, dark);
        add_box(m, shin, {-2.5f, -2.6f, -10}, {5.5f, 2.6f, -8}, dark);
    }

    const X hip = base * X::translate({0, 0, 22 + lift});
    const X torso = hip * X::rot_y(30);
    add_box(m, torso, {-6, -9, 0}, {6, 9, 20}, skin, c(kRampSkin, 8));
    add_box(m, torso, {-6.5f, -9.5f, 2}, {6.5f, 9.5f, 7}, wrap);  // rag wrapping
    // Spine ridge.
    add_box(m, torso, {-8, -1.5f, 6}, {-5.5f, 1.5f, 19}, dark);

    const X head = torso * X::translate({3, 0, 20}) * X::rot_y(-22);
    add_box(m, head, {-4, -4.5f, 0}, {6, 4.5f, 9}, skin, c(kRampSkin, 8));
    add_box(m, head, {2, -3, -3}, {6.5f, 3, 1}, dark);  // slack jaw
    const auto eye = c(kRampFire, 13);
    add_box(m, head, {6, -3.2f, 4.5f}, {6.6f, -1.2f, 6.2f}, eye);
    add_box(m, head, {6, 1.2f, 4.5f}, {6.6f, 3.2f, 6.2f}, eye);

    // Arms: hanging (relative -30 cancels the hunch), swinging opposite the legs.
    float arm = -30.0f;
    if (p.attack >= 0) {
        const float t = p.attack;
        if (t < 0.45f) {
            arm = -30 - 130 * (t / 0.45f);
        } else if (t < 0.62f) {
            arm = -160 + 150 * ((t - 0.45f) / 0.17f);
        } else {
            arm = -10 - 20 * ((t - 0.62f) / 0.38f);
        }
    }
    for (int side : {-1, 1}) {
        const float a = p.attack >= 0 ? arm : arm - swing * static_cast<float>(side) * 0.8f;
        const X up = torso * X::translate({1, 11.0f * static_cast<float>(side), 17}) * X::rot_y(a);
        add_box(m, up, {-2.4f, -2.4f, -14}, {2.4f, 2.4f, 0}, skin);
        const X fore = up * X::translate({0, 0, -14}) * X::rot_y(-18);
        add_box(m, fore, {-2, -2, -15}, {2, 2, 0}, dark);
        add_box(m, fore, {-1, -2.4f, -20}, {3.5f, 2.4f, -15}, c(kRampGrey, 12));  // claws
    }
}

void build_warden(Mesh& m, const FigurePose& p) {
    X base = figure_base(p);
    if (p.death > 0) base = base * X::translate({0, 0, -10 * p.death}) * X::rot_y(80 * p.death);
    if (p.pain > 0) base = base * X::rot_y(-12 * p.pain);
    base = base * X::translate({0, 0, std::abs(std::sin(p.walk)) * 1.2f * p.stride}) *
           X::rot_x(std::sin(p.walk) * 4.0f * p.stride);

    const auto robe = c(kRampSlate, 7), robe_hi = c(kRampSlate, 9), brass = c(kRampBrass, 11);
    add_box(m, base, {-12, -12, 0}, {12, 12, 22}, robe, robe_hi);
    add_box(m, base, {-9, -10, 22}, {9, 10, 44}, robe_hi);
    add_box(m, base, {-9.6f, -10.6f, 20}, {9.6f, 10.6f, 24}, brass);  // belt
    add_box(m, base, {9, -3, 6}, {12.5f, 3, 40}, c(kRampVerdigris, 7));  // front panel
    add_box(m, base, {-10, -14, 40}, {10, 14, 46}, c(kRampVerdigris, 6), c(kRampVerdigris, 9));
    add_box(m, base, {-5, -5, 46}, {6, 5, 58}, brass, c(kRampBrass, 12));  // mask
    add_box(m, base, {6, -3.5f, 52}, {6.6f, 3.5f, 53.8f}, c(kRampGlow, 14));  // eye slit
    add_box(m, base, {-7, -6.5f, 54}, {4, 6.5f, 63}, c(kRampSlate, 3));  // hood

    // Left arm hangs; right arm holds the staff, tipped forward to cast.
    add_box(m, base * X::translate({0, 14, 44}) * X::rot_y(-8), {-3, -3, -22}, {3, 3, 0}, robe);
    float tilt = 0;
    float glow = 0;
    if (p.attack >= 0) {
        const float t = p.attack;
        tilt = t < 0.6f ? 75.0f * (t / 0.6f) : 75.0f * (1.0f - (t - 0.6f) / 0.4f);
        glow = t < 0.6f ? t / 0.6f : 0.0f;
    }
    const X arm = base * X::translate({0, -14, 44}) * X::rot_y(-30 - tilt * 0.5f);
    add_box(m, arm, {-3, -3, -18}, {3, 3, 0}, robe);
    const X staff = base * X::translate({9, -16, 26}) * X::rot_y(tilt);
    add_box(m, staff, {-1.2f, -1.2f, -26}, {1.2f, 1.2f, 40}, c(kRampBrown, 6));
    const float r = 3.0f + 2.5f * glow;
    add_box(m, staff, {-r, -r, 40}, {r, r, 40 + 2 * r}, c(kRampGlow, 11 + static_cast<int>(glow * 4)));
}

void build_view_weapon(Mesh& m, const Camera& cam, HeldWeapon kind, const ViewWeaponPose& p) {
    m.view_model = true;
    // Weapon units are scaled down and held just past the near plane, low and right.
    constexpr float kScale = 0.4f;
    X w;
    w.x = cam.forward * kScale;
    w.y = cam.right * -kScale;
    w.z = cam.up * kScale;
    w.o = cam.origin + cam.forward * (3.6f - 1.0f * p.recoil) + cam.right * (2.2f + p.bob_x * 0.4f) +
          cam.up * (-2.5f + p.bob_y * 0.4f - 5.0f * p.lower);
    w = w * X::rot_y(-7.0f * p.recoil);
    weapon_geometry(m, w, kind, p.spin);
}

void build_rivet(Mesh& m, Vec3 origin, Vec3 v) {
    const float yaw = std::atan2(v.y, v.x) * 180.0f / kPi;
    const float pitch = -std::atan2(v.z, std::hypot(v.x, v.y)) * 180.0f / kPi;
    const X xf = X::translate(origin) * X::rot_z(yaw) * X::rot_y(pitch);
    add_box(m, xf, {-3, -0.8f, -0.8f}, {3, 0.8f, 0.8f}, c(kRampFire, 12));
}

void build_pitch_canister(Mesh& m, Vec3 origin, float tumble) {
    const X xf = X::translate(origin) * X::rot_z(tumble) * X::rot_y(tumble * 0.7f);
    add_box(m, xf, {-3, -3, -3.5f}, {3, 3, 3.5f}, c(kRampOlive, 6), c(kRampOlive, 9));
    add_box(m, xf, {-1, -1, 3.5f}, {1, 1, 5}, c(kRampFire, 14));
}

void build_orb(Mesh& m, Vec3 origin, float pulse) {
    const float r = 4.0f + pulse;
    add_box(m, X::translate(origin) * X::rot_z(pulse * 90.0f), {-r, -r, -r}, {r, r, r}, c(kRampGlow, 12));
    const float q = r * 0.6f;
    add_box(m, X::translate(origin) * X::rot_y(45) * X::rot_z(45), {-q, -q, -q * 1.8f}, {q, q, q * 1.8f},
            c(kRampGlow, 15));
}

void build_fireball(Mesh& m, Vec3 origin, float t) {
    const float r = 10.0f + 34.0f * t;
    const int shade = 15 - static_cast<int>(t * 9.0f);
    add_box(m, X::translate(origin) * X::rot_z(t * 70.0f) * X::rot_y(30), {-r, -r, -r * 0.8f}, {r, r, r * 0.8f},
            c(kRampFire, shade));
    const float q = r * 0.75f;
    add_box(m, X::translate(origin + Vec3{0, 0, r * 0.3f}) * X::rot_x(45) * X::rot_z(-t * 50.0f), {-q, -q, -q},
            {q, q, q}, c(kRampFire, std::min(15, shade + 2)));
}

void build_weapon_pickup(Mesh& m, Vec3 origin, float yaw, HeldWeapon kind) {
    weapon_geometry(m, X::translate(origin + Vec3{0, 0, 8}) * X::rot_z(yaw) * X::translate({-10, 0, 0}), kind, 0);
}

}  // namespace gv
