#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

#include "core/framebuffer.h"
#include "core/palette.h"

struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;

namespace gv {

class Console;

// Screen tint applied to the palette at present time (damage/pickup flashes).
struct ColorShift {
    Rgb color{0, 0, 0};
    float amount = 0.0f;  // 0..1
};

class Video {
public:
    Video() = default;
    Video(const Video&) = delete;
    Video& operator=(const Video&) = delete;
    ~Video();

    bool init(const char* title, int window_w, int window_h);
    SDL_Window* window() const { return window_; }

    // Console overlay is drawn when `console` is non-null.
    void present(const Framebuffer& fb, const Palette& pal, ColorShift shift,
                 const Console* console, const std::string& status_text);

    // Saves the 8-bit frame (untinted) as a PNG. Returns the path written, or empty on failure.
    std::filesystem::path save_screenshot(const Framebuffer& fb, const Palette& pal,
                                          const std::filesystem::path& dir);

private:
    void build_lut(const Palette& pal, ColorShift shift);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    std::array<std::uint32_t, kPaletteSize> lut_{};
};

}  // namespace gv
