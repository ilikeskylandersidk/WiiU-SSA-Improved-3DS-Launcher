// The drawing behind include/gdiplus.h.

#include <gdiplus.h>

#include "cafe/runtime.h"

#include <SDL3/SDL.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>

namespace Gdiplus {
namespace {

// Distance from a round rectangle's edge (negative inside).
float round_distance(float x, float y, const RectF& r, float radius) {
    const float half_w = r.Width / 2, half_h = r.Height / 2;
    radius = std::min({radius, half_w, half_h});
    const float dx = std::fabs(x - (r.X + half_w)) - (half_w - radius);
    const float dy = std::fabs(y - (r.Y + half_h)) - (half_h - radius);
    return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius;
}

float ellipse_distance(float x, float y, const RectF& r) {
    const float a = r.Width / 2, b = r.Height / 2;
    const float dx = x - (r.X + a), dy = y - (r.Y + b);
    const float k = std::hypot(dx / a, dy / b);
    const float slope = std::hypot(dx / (a * a), dy / (b * b));
    return slope > 0 ? k * (k - 1) / slope : -std::min(a, b);
}

float inside(float distance) { return std::clamp(0.5f - distance, 0.0f, 1.0f); }

// Noto Sans, in fonts/ next to the program (or the launcher's, above it).
FT_Face face(bool bold) {
    static FT_Library library = nullptr;
    static FT_Face faces[2]{};
    static const bool ready = [] {
        if (FT_Init_FreeType(&library) != 0) return false;
        std::error_code error;
        const auto program = std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
        for (int i = 0; i < 2; ++i) {
            const auto file = program / "fonts" / (i ? "NotoSans-Bold.ttf" : "NotoSans-Regular.ttf");
            if (FT_New_Face(library, file.c_str(), 0, &faces[i]) != 0) {
                cafe::log("picker: cannot read the font %s", file.c_str());
            }
        }
        return true;
    }();
    return ready ? (faces[bold] ? faces[bold] : faces[!bold]) : nullptr;
}

} // namespace

std::unique_ptr<Bitmap> load_picture(const char* file) {
    SDL_Surface* read = SDL_LoadPNG(file);
    SDL_Surface* surface = read ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(read);
    if (!surface) return nullptr;
    auto out = std::make_unique<Bitmap>();
    out->width = surface->w;
    out->height = surface->h;
    out->rgba.resize(size_t(surface->w) * surface->h * 4);
    for (int y = 0; y < surface->h; ++y) {
        const auto* row = static_cast<const BYTE*>(surface->pixels) + size_t(y) * surface->pitch;
        std::copy(row, row + size_t(surface->w) * 4, &out->rgba[size_t(y) * surface->w * 4]);
    }
    SDL_DestroySurface(surface);
    return out;
}

void Graphics::pixel(int x, int y, const Color& color, float coverage) {
    const float alpha = coverage * color.a / 255.0f;
    if (alpha <= 0 || x < 0 || y < 0 || x >= target_.width || y >= target_.height) return;
    BYTE* p = &target_.rgba[(size_t(y) * target_.width + x) * 4];
    const auto mix = [&](BYTE under, BYTE over) { return BYTE(std::lround(under + (over - under) * alpha)); };
    p[0] = mix(p[0], color.r);
    p[1] = mix(p[1], color.g);
    p[2] = mix(p[2], color.b);
}

// `area` and the positions handed to `coverage` are in the target's pixels.
template <class Coverage> void Graphics::blend(const RectF& area, const Color& color, const Coverage& coverage) {
    const int x0 = std::max(0, int(area.X) - 1), y0 = std::max(0, int(area.Y) - 1);
    const int x1 = std::min(target_.width, int(area.X + area.Width) + 2);
    const int y1 = std::min(target_.height, int(area.Y + area.Height) + 2);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) pixel(x, y, color, coverage(x + 0.5f, y + 0.5f));
    }
}

namespace {
RectF scaled(const RectF& r, float s) { return {r.X * s, r.Y * s, r.Width * s, r.Height * s}; }
} // namespace

void Graphics::Clear(const Color& color) {
    for (size_t i = 0; i + 3 < target_.rgba.size(); i += 4) {
        target_.rgba[i] = color.r;
        target_.rgba[i + 1] = color.g;
        target_.rgba[i + 2] = color.b;
        target_.rgba[i + 3] = 255;
    }
}

void Graphics::fill_round(const RectF& r, float radius, const Color& color) {
    const RectF area = scaled(r, scale_);
    blend(area, color, [&](float x, float y) { return inside(round_distance(x, y, area, radius * scale_)); });
}

void Graphics::frame_round(const RectF& r, float radius, const Color& color, float width) {
    const RectF area = scaled(r, scale_);
    const float half = width * scale_ / 2;
    const RectF all{area.X - half, area.Y - half, area.Width + 2 * half, area.Height + 2 * half};
    blend(all, color, [&](float x, float y) {
        return inside(std::fabs(round_distance(x, y, area, radius * scale_)) - half);
    });
}

void Graphics::ellipse(const RectF& r, const Color& color) {
    const RectF area = scaled(r, scale_);
    blend(area, color, [&](float x, float y) { return inside(ellipse_distance(x, y, area)); });
}

void Graphics::picture(const Bitmap& art, const RectF& r, bool round) {
    const RectF area = scaled(r, scale_);
    if (art.width <= 0 || art.height <= 0) return;
    // The average of the picture's dots under each of the target's.
    const float step_x = art.width / area.Width, step_y = art.height / area.Height;
    const int n_x = std::clamp(int(std::ceil(step_x)), 1, 8), n_y = std::clamp(int(std::ceil(step_y)), 1, 8);
    const auto at = [&](int x, int y, int c) {
        x = std::clamp(x, 0, art.width - 1);
        y = std::clamp(y, 0, art.height - 1);
        return float(art.rgba[(size_t(y) * art.width + x) * 4 + c]);
    };
    for (int y = std::max(0, int(area.Y)); y < std::min<int>(target_.height, int(area.Y + area.Height) + 1); ++y) {
        for (int x = std::max(0, int(area.X)); x < std::min<int>(target_.width, int(area.X + area.Width) + 1); ++x) {
            const float shape = round ? inside(ellipse_distance(x + 0.5f, y + 0.5f, area))
                                      : inside(round_distance(x + 0.5f, y + 0.5f, area, 0));
            if (shape <= 0) continue;
            float sum[4]{};
            for (int j = 0; j < n_y; ++j) {
                for (int i = 0; i < n_x; ++i) {
                    const float u = (x + (i + 0.5f) / n_x - area.X) * step_x - 0.5f;
                    const float v = (y + (j + 0.5f) / n_y - area.Y) * step_y - 0.5f;
                    const int iu = int(std::floor(u)), iv = int(std::floor(v));
                    const float fu = u - iu, fv = v - iv;
                    const float weight[4] = {(1 - fu) * (1 - fv), fu * (1 - fv), (1 - fu) * fv, fu * fv};
                    for (int k = 0; k < 4; ++k) {
                        const float opacity = weight[k] * at(iu + (k & 1), iv + (k >> 1), 3) / 255.0f;
                        sum[3] += opacity;
                        for (int c = 0; c < 3; ++c) sum[c] += opacity * at(iu + (k & 1), iv + (k >> 1), c);
                    }
                }
            }
            if (sum[3] <= 0) continue;
            const Color color(BYTE(std::lround(sum[0] / sum[3])), BYTE(std::lround(sum[1] / sum[3])),
                              BYTE(std::lround(sum[2] / sum[3])));
            pixel(x, y, color, shape * sum[3] / float(n_x * n_y));
        }
    }
}

void Graphics::text(const std::wstring& text, const RectF& r, float size, const Color& color,
                    StringAlignment across, bool bold) {
    const FT_Face font = face(bold);
    if (!font || text.empty()) return;
    // Noto Sans is a little wider than the Segoe UI the layout was made for.
    FT_Set_Char_Size(font, 0, FT_F26Dot6(size * 0.94f * scale_ * 64), 72, 72);
    const RectF area = scaled(r, scale_);
    const auto width_of = [&](const std::wstring& s) {
        float w = 0;
        for (const wchar_t c : s) {
            if (FT_Load_Char(font, FT_ULong(c), FT_LOAD_NO_HINTING) == 0) w += font->glyph->linearHoriAdvance / 65536.0f;
        }
        return w;
    };
    std::vector<std::wstring> lines{L""};
    for (size_t at = 0; at <= text.size();) {
        const size_t space = std::min(text.find(L' ', at), text.size());
        const std::wstring word = text.substr(at, space - at);
        const std::wstring longer = at == 0 ? word : lines.back() + L" " + word;
        if (at != 0 && width_of(longer) > area.Width) lines.push_back(word);
        else lines.back() = longer;
        at = space + 1;
    }
    const float line_height = size * 1.25f * scale_;
    const float ascent = size * 0.94f * scale_ * 0.72f; // of capital letters
    float top = area.Y + (area.Height - line_height * float(lines.size())) / 2;
    for (const std::wstring& line : lines) {
        const float spare = area.Width - width_of(line);
        float x = area.X + (across == StringAlignmentNear ? 0 : across == StringAlignmentFar ? spare : spare / 2);
        const int baseline = int(std::lround(top + (line_height + ascent) / 2));
        for (const wchar_t c : line) {
            if (FT_Load_Char(font, FT_ULong(c), FT_LOAD_NO_HINTING) != 0) continue;
            const float advance = font->glyph->linearHoriAdvance / 65536.0f;
            FT_Outline_Translate(&font->glyph->outline, FT_Pos((x - std::floor(x)) * 64), 0);
            if (FT_Render_Glyph(font->glyph, FT_RENDER_MODE_NORMAL) == 0) {
                const FT_Bitmap& dots = font->glyph->bitmap;
                for (unsigned j = 0; j < dots.rows; ++j) {
                    for (unsigned i = 0; i < dots.width; ++i) {
                        pixel(int(std::floor(x)) + font->glyph->bitmap_left + int(i),
                              baseline - font->glyph->bitmap_top + int(j), color,
                              dots.buffer[int(j) * dots.pitch + int(i)] / 255.0f);
                    }
                }
            }
            x += advance;
        }
        top += line_height;
    }
}

} // namespace Gdiplus
