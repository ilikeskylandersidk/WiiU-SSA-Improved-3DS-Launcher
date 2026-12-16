#pragma once

// The part of GDI+ the Portal of Power menu (host/picker.cpp) draws with, as a
// small software renderer (gdiplus.cpp): round rectangles, ellipses, pictures
// and text, smoothed, over a layout scale.

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

namespace Gdiplus {

struct Color {
    BYTE a = 255, r = 0, g = 0, b = 0;
    constexpr Color() = default;
    constexpr Color(BYTE r, BYTE g, BYTE b) : r(r), g(g), b(b) {}
    constexpr Color(BYTE a, BYTE r, BYTE g, BYTE b) : a(a), r(r), g(g), b(b) {}
    BYTE GetR() const { return r; }
    BYTE GetG() const { return g; }
    BYTE GetB() const { return b; }
};

struct RectF {
    float X = 0, Y = 0, Width = 0, Height = 0;
    RectF() = default;
    RectF(float x, float y, float w, float h) : X(x), Y(y), Width(w), Height(h) {}
    bool Contains(float x, float y) const { return x >= X && x < X + Width && y >= Y && y < Y + Height; }
};

enum StringAlignment { StringAlignmentNear, StringAlignmentCenter, StringAlignmentFar };

// A picture: 8-bit red, green, blue, opacity.
struct Bitmap {
    int width = 0, height = 0;
    std::vector<BYTE> rgba;
};
std::unique_ptr<Bitmap> load_picture(const char* file); // PNG; null if it cannot be read

class Graphics {
public:
    Graphics(Bitmap& target, float scale) : target_(target), scale_(scale) {}
    void Clear(const Color& color);
    void fill_round(const RectF& r, float radius, const Color& color);
    void frame_round(const RectF& r, float radius, const Color& color, float width);
    void ellipse(const RectF& r, const Color& color);
    // With `round`, only the ellipse inside r.
    void picture(const Bitmap& art, const RectF& r, bool round);
    // Wrapped at spaces to r's width, centred in its height.
    void text(const std::wstring& text, const RectF& r, float size, const Color& color, StringAlignment across,
              bool bold);

private:
    template <class Coverage> void blend(const RectF& area, const Color& color, const Coverage& coverage);
    void pixel(int x, int y, const Color& color, float coverage);

    Bitmap& target_;
    float scale_;
};

} // namespace Gdiplus
