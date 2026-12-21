#include "platform/video.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#include "core/console.h"
#include "core/png.h"

namespace gv {

Video::~Video() {
    if (texture_) SDL_DestroyTexture(texture_);
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
}

bool Video::init(const char* title, int window_w, int window_h) {
    if (!SDL_CreateWindowAndRenderer(title, window_w, window_h, SDL_WINDOW_RESIZABLE, &window_,
                                     &renderer_)) {
        SDL_Log("SDL_CreateWindowAndRenderer failed: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderVSync(renderer_, 1);
    // Pixels stay square and sharp: integer upscale, letterboxed.
    SDL_SetRenderLogicalPresentation(renderer_, kScreenWidth, kScreenHeight,
                                     SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                 kScreenWidth, kScreenHeight);
    if (!texture_) {
        SDL_Log("SDL_CreateTexture failed: %s", SDL_GetError());
        return false;
    }
    SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
    return true;
}

void Video::build_lut(const Palette& pal, ColorShift shift) {
    const float a = std::clamp(shift.amount, 0.0f, 1.0f);
    for (std::size_t i = 0; i < lut_.size(); ++i) {
        const Rgb c = pal.colors[i];
        const auto mix = [a](std::uint8_t from, std::uint8_t to) {
            return static_cast<std::uint32_t>(static_cast<float>(from) +
                                              (static_cast<float>(to) - from) * a);
        };
        lut_[i] = 0xFF000000u | (mix(c.r, shift.color.r) << 16) | (mix(c.g, shift.color.g) << 8) |
                  mix(c.b, shift.color.b);
    }
}

void Video::present(const Framebuffer& fb, const Palette& pal, ColorShift shift,
                    const Console* console, const std::string& status_text) {
    build_lut(pal, shift);

    void* raw = nullptr;
    int pitch = 0;
    if (SDL_LockTexture(texture_, nullptr, &raw, &pitch)) {
        auto* base = static_cast<std::uint8_t*>(raw);
        for (int y = 0; y < fb.height; ++y) {
            auto* dst = reinterpret_cast<std::uint32_t*>(base + static_cast<std::ptrdiff_t>(y) * pitch);
            const std::uint8_t* src = fb.pixels.data() + static_cast<std::size_t>(y) * fb.width;
            for (int x = 0; x < fb.width; ++x) dst[x] = lut_[src[x]];
        }
        SDL_UnlockTexture(texture_);
    }

    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    SDL_RenderTexture(renderer_, texture_, nullptr, nullptr);

    // Text uses SDL's built-in 8x8 debug font in logical 320x240 space, so it scales
    // with the frame. A palettized bitmap font replaces this with the HUD later.
    if (!status_text.empty()) {
        SDL_SetRenderDrawColor(renderer_, 230, 200, 140, 255);
        const float x = static_cast<float>(kScreenWidth) - 8.0f * static_cast<float>(status_text.size()) - 2.0f;
        SDL_RenderDebugText(renderer_, x, 2.0f, status_text.c_str());
    }

    if (console) {
        constexpr float kHeight = kScreenHeight / 2.0f;
        constexpr int kRows = static_cast<int>(kHeight / 8.0f) - 1;
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 30, 18, 10, 220);
        const SDL_FRect bg{0, 0, static_cast<float>(kScreenWidth), kHeight};
        SDL_RenderFillRect(renderer_, &bg);
        SDL_SetRenderDrawColor(renderer_, 140, 80, 30, 255);
        SDL_RenderLine(renderer_, 0, kHeight, static_cast<float>(kScreenWidth), kHeight);

        SDL_SetRenderDrawColor(renderer_, 220, 180, 120, 255);
        const auto& lines = console->scrollback();
        const int count = static_cast<int>(lines.size());
        const int first = std::max(0, count - (kRows - 1));
        int row = 0;
        constexpr std::size_t kCols = kScreenWidth / 8;
        for (int i = first; i < count; ++i, ++row) {
            const std::string& l = lines[static_cast<std::size_t>(i)];
            SDL_RenderDebugText(renderer_, 2.0f, 2.0f + 8.0f * static_cast<float>(row),
                                l.substr(0, kCols).c_str());
        }
        // Prompt with a blinking cursor; scroll horizontally if the line is long.
        std::string prompt = "]" + console->input;
        if ((SDL_GetTicks() / 300) % 2 == 0) prompt += '_';
        if (prompt.size() > kCols) prompt = prompt.substr(prompt.size() - kCols);
        SDL_SetRenderDrawColor(renderer_, 255, 220, 150, 255);
        SDL_RenderDebugText(renderer_, 2.0f, kHeight - 10.0f, prompt.c_str());
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    }

    SDL_RenderPresent(renderer_);
}

std::filesystem::path Video::save_screenshot(const Framebuffer& fb, const Palette& pal,
                                             const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::filesystem::path path;
    for (int i = 0; i < 10000; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "gv%04d.png", i);
        path = dir / name;
        if (!std::filesystem::exists(path)) break;
    }

    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(fb.width * fb.height * 3));
    for (std::size_t i = 0; i < fb.pixels.size(); ++i) {
        const Rgb c = pal.colors[fb.pixels[i]];
        rgb[i * 3 + 0] = c.r;
        rgb[i * 3 + 1] = c.g;
        rgb[i * 3 + 2] = c.b;
    }
    const bool ok = write_png_rgb(path, fb.width, fb.height, rgb);
    return ok ? path : std::filesystem::path{};
}

}  // namespace gv
