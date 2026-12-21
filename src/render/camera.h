#pragma once

#include "core/math.h"

namespace gv {

// View space: x right, y up, z forward (depth).
struct Camera {
    Vec3 origin;
    float pitch = 0.0f;  // degrees, positive looks down
    float yaw = 0.0f;    // degrees, counter-clockwise from +X
    float roll = 0.0f;   // degrees, positive tilts the view clockwise
    float fov_x = 90.0f;

    // Derived by update().
    Vec3 forward{1, 0, 0}, right{0, -1, 0}, up{0, 0, 1};
    float proj = 160.0f;  // pixels per unit at depth 1
    float cx = 160.0f, cy = 120.0f;
    int width = 320, height = 240;

    void update(int screen_w, int screen_h) {
        width = screen_w;
        height = screen_h;
        const float p = deg_to_rad(pitch), y = deg_to_rad(yaw);
        forward = {std::cos(p) * std::cos(y), std::cos(p) * std::sin(y), -std::sin(p)};
        right = {std::sin(y), -std::cos(y), 0.0f};
        up = cross(right, forward);
        if (roll != 0.0f) {
            const float r = deg_to_rad(roll);
            const Vec3 rr = right * std::cos(r) - up * std::sin(r);
            up = up * std::cos(r) + right * std::sin(r);
            right = rr;
        }
        cx = static_cast<float>(screen_w) * 0.5f;
        cy = static_cast<float>(screen_h) * 0.5f;
        proj = cx / std::tan(deg_to_rad(fov_x) * 0.5f);
    }

    Vec3 to_view(Vec3 world) const { return rotate(world - origin); }
    Vec3 rotate(Vec3 dir) const { return {dot(dir, right), dot(dir, up), dot(dir, forward)}; }
};

}  // namespace gv
