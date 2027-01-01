// TreeDAW UI toolkit (namespace tdui): базовая геометрия и цвет. Оригинальная реализация, без внешних зависимостей.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace tdui {

struct Vec2 { float x = 0, y = 0; };
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    float r() const { return x + w; }
    float b() const { return y + h; }
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    Rect inset(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    Rect intersect(const Rect& o) const {
        const float x0 = std::max(x, o.x), y0 = std::max(y, o.y), x1 = std::min(r(), o.r()), y1 = std::min(b(), o.b());
        return {x0, y0, std::max(0.f, x1 - x0), std::max(0.f, y1 - y0)};
    }
};
/** Цвет RGBA 8 бит (не предумноженный). */
struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    static constexpr Color hex(uint32_t rgb, uint8_t a = 255) { return {uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb), a}; }
    Color alpha(float k) const { return {r, g, b, uint8_t(std::clamp(a * k, 0.f, 255.f) + 0.5f)}; }
    static Color mix(Color p, Color q, float t) {
        t = std::clamp(t, 0.f, 1.f);
        auto m = [t](int u, int v) { return uint8_t(u + (v - u) * t + 0.5f); };
        return {m(p.r, q.r), m(p.g, q.g), m(p.b, q.b), m(p.a, q.a)};
    }
};
}  // namespace tdui
