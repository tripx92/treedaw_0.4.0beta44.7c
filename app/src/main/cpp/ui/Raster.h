// Программный растеризатор DrawList -> RGBA8 (память R,G,B,A, как Android ARGB_8888). Сглаживание краёв по покрытию; стек клипов; без внешних зависимостей.
#pragma once
#include <cstring>
#include <vector>
#include "DrawList.h"
#include "Font.h"
namespace tdui {

struct Bitmap {
    int w = 0, h = 0; std::vector<uint32_t> px;   // 0xAABBGGRR
    void resize(int nw, int nh) { w = nw; h = nh; px.assign((size_t)nw * nh, 0xFF000000u); }
    uint32_t& at(int x, int y) { return px[(size_t)y * w + x]; }
    uint32_t at(int x, int y) const { return px[(size_t)y * w + x]; }
    Color get(int x, int y) const { const uint32_t v = at(x, y); return {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}; }
    void clear(Color c) { std::fill(px.begin(), px.end(), pack(c)); }
    static uint32_t pack(Color c) { return (uint32_t)c.r | ((uint32_t)c.g << 8) | ((uint32_t)c.b << 16) | ((uint32_t)c.a << 24); }
};

class Raster {
public:
    explicit Raster(Bitmap& b) : bm(b) { clips.push_back({0, 0, b.w, b.h}); }
    struct IRect { int x0, y0, x1, y1; };

    void run(const DrawList& dl) {
        clips.assign(1, IRect{0, 0, bm.w, bm.h});
        for (const Cmd& c : dl.cmds) {
            switch (c.op) {
                case Op::Rect: fillRect(c.r, c.col); break;
                case Op::RoundRect: fillRound(c.r, c.radius, c.col); break;
                case Op::StrokeRect: {
                    const float t = c.w; const Rect r = c.r;
                    fillRect({r.x, r.y, r.w, t}, c.col); fillRect({r.x, r.b() - t, r.w, t}, c.col);
                    fillRect({r.x, r.y + t, t, r.h - 2 * t}, c.col); fillRect({r.r() - t, r.y + t, t, r.h - 2 * t}, c.col); break;
                }
                case Op::Line: line(c.p0, c.p1, c.w, c.col); break;
                case Op::Tri: tri(c.p0, c.p1, c.p2, c.col); break;
                case Op::Text: text(c.p0.x, c.p0.y, dl.pool.data() + c.textOff, (int)c.textLen, c.size, c.col, c.align); break;
                case Op::ClipPush: {
                    const IRect p = clips.back(); IRect n{(int)std::floor(c.r.x), (int)std::floor(c.r.y), (int)std::ceil(c.r.r()), (int)std::ceil(c.r.b())};
                    n = {std::max(n.x0, p.x0), std::max(n.y0, p.y0), std::min(n.x1, p.x1), std::min(n.y1, p.y1)}; if (n.x1 < n.x0) n.x1 = n.x0; if (n.y1 < n.y0) n.y1 = n.y0; clips.push_back(n); break;
                }
                case Op::ClipPop: if (clips.size() > 1) clips.pop_back(); break;
            }
        }
    }

    /** Смешивание одного пикселя: cov 0..1 - покрытие краем. */
    inline void blend(int x, int y, Color c, float cov) {
        const IRect& k = clips.back(); if (x < k.x0 || x >= k.x1 || y < k.y0 || y >= k.y1) return;
        const int a = (int)(c.a * cov + 0.5f); if (a <= 0) return;
        uint32_t& d = bm.px[(size_t)y * bm.w + x];
        if (a >= 255) { d = Bitmap::pack({c.r, c.g, c.b, 255}); return; }
        const int dr = d & 255, dg = (d >> 8) & 255, db = (d >> 16) & 255;
        d = (uint32_t)(dr + (((int)c.r - dr) * a + 127) / 255) | ((uint32_t)(dg + (((int)c.g - dg) * a + 127) / 255) << 8) | ((uint32_t)(db + (((int)c.b - db) * a + 127) / 255) << 16) | 0xFF000000u;
    }

    void fillRect(Rect r, Color c) {
        if (r.w <= 0 || r.h <= 0 || c.a == 0) return;
        const IRect& k = clips.back();
        const float fx0 = std::max(r.x, (float)k.x0), fy0 = std::max(r.y, (float)k.y0), fx1 = std::min(r.r(), (float)k.x1), fy1 = std::min(r.b(), (float)k.y1);
        if (fx1 <= fx0 || fy1 <= fy0) return;
        const int ix0 = (int)std::floor(fx0), iy0 = (int)std::floor(fy0), ix1 = (int)std::ceil(fx1), iy1 = (int)std::ceil(fy1);
        for (int y = iy0; y < iy1; y++) {
            const float cy = std::min(fy1, y + 1.f) - std::max(fy0, (float)y);
            for (int x = ix0; x < ix1; x++) { const float cx = std::min(fx1, x + 1.f) - std::max(fx0, (float)x); blend(x, y, c, cx * cy); }
        }
    }

    void fillRound(Rect r, float rad, Color c) {
        rad = std::min(rad, std::min(r.w, r.h) * 0.5f);
        if (rad <= 0.5f) { fillRect(r, c); return; }
        fillRect({r.x + rad, r.y, r.w - 2 * rad, r.h}, c); fillRect({r.x, r.y + rad, rad, r.h - 2 * rad}, c); fillRect({r.r() - rad, r.y + rad, rad, r.h - 2 * rad}, c);
        const float cxs[2] = {r.x + rad, r.r() - rad}, cys[2] = {r.y + rad, r.b() - rad};
        for (int qy = 0; qy < 2; qy++) for (int qx = 0; qx < 2; qx++) {
            const int x0 = qx ? (int)std::floor(cxs[1]) : (int)std::floor(r.x), x1 = qx ? (int)std::ceil(r.r()) : (int)std::ceil(cxs[0]);
            const int y0 = qy ? (int)std::floor(cys[1]) : (int)std::floor(r.y), y1 = qy ? (int)std::ceil(r.b()) : (int)std::ceil(cys[0]);
            for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
                const float dx = (x + 0.5f) - cxs[qx], dy = (y + 0.5f) - cys[qy];
                if ((qx ? dx < 0 : dx > 0) || (qy ? dy < 0 : dy > 0)) continue;   // внутри прямоугольной части (уже закрашено)
                blend(x, y, c, std::clamp(rad - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.f, 1.f));
            }
        }
    }

    void line(Vec2 a, Vec2 b, float width, Color c) {
        width = std::max(width, 0.f);
        if (a.y == b.y) { fillRect({std::min(a.x, b.x), a.y - width * 0.5f, std::fabs(b.x - a.x), width}, c); return; }
        if (a.x == b.x) { fillRect({a.x - width * 0.5f, std::min(a.y, b.y), width, std::fabs(b.y - a.y)}, c); return; }
        const float hw = width * 0.5f; const IRect& k = clips.back();
        const int x0 = std::max(k.x0, (int)std::floor(std::min(a.x, b.x) - hw - 1)), x1 = std::min(k.x1, (int)std::ceil(std::max(a.x, b.x) + hw + 1));
        const int y0 = std::max(k.y0, (int)std::floor(std::min(a.y, b.y) - hw - 1)), y1 = std::min(k.y1, (int)std::ceil(std::max(a.y, b.y) + hw + 1));
        const float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
            const float px = x + 0.5f - a.x, py = y + 0.5f - a.y; const float t = std::clamp((px * dx + py * dy) / l2, 0.f, 1.f);
            const float ex = px - dx * t, ey = py - dy * t; const float d = std::sqrt(ex * ex + ey * ey);
            const float cov = std::clamp(hw - d + 0.5f, 0.f, 1.f); if (cov > 0.f) blend(x, y, c, cov);
        }
    }

    void tri(Vec2 a, Vec2 b, Vec2 c3, Color c) {
        const float area = (b.x - a.x) * (c3.y - a.y) - (b.y - a.y) * (c3.x - a.x); if (std::fabs(area) < 1e-6f) return;
        const float sgn = area > 0 ? 1.f : -1.f; const Vec2 v[3] = {a, b, c3};
        float nx[3], ny[3], nc[3];   // нормированные внутренние нормали: расстояние до ребра = nx*x + ny*y + nc
        for (int i = 0; i < 3; i++) {
            const Vec2 p = v[i], q = v[(i + 1) % 3]; const float ex = q.x - p.x, ey = q.y - p.y, l = std::sqrt(ex * ex + ey * ey);
            nx[i] = -ey / l * sgn; ny[i] = ex / l * sgn; nc[i] = -(nx[i] * p.x + ny[i] * p.y);
        }
        const IRect& k = clips.back();
        const int x0 = std::max(k.x0, (int)std::floor(std::min({a.x, b.x, c3.x}) - 1)), x1 = std::min(k.x1, (int)std::ceil(std::max({a.x, b.x, c3.x}) + 1));
        const int y0 = std::max(k.y0, (int)std::floor(std::min({a.y, b.y, c3.y}) - 1)), y1 = std::min(k.y1, (int)std::ceil(std::max({a.y, b.y, c3.y}) + 1));
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
            float d = 1e9f; for (int i = 0; i < 3; i++) d = std::min(d, nx[i] * (x + 0.5f) + ny[i] * (y + 0.5f) + nc[i]);
            const float cov = std::clamp(d + 0.5f, 0.f, 1.f); if (cov > 0.f) blend(x, y, c, cov);
        }
    }

    void text(float x, float y, const char* s, int n, float size, Color c, int align) {
        const float sc = textScale(size); if (sc <= 0.f || n <= 0) return;
        const float w = textWidth(s, n, size); if (align == 1) x -= w * 0.5f; else if (align == 2) x -= w;
        for (int i = 0; i < n; i++) {
            const int ch = (unsigned char)s[i]; if (ch < 32 || ch > 126) continue;
            const uint8_t* g = FONT5X7[ch - 32]; const float gx = x + i * 6.f * sc;
            for (int col = 0; col < 5; col++) for (int row = 0; row < 7; row++) if (g[col] & (1 << row)) fillRect({gx + col * sc, y + row * sc, sc, sc}, c);
        }
    }

    Bitmap& bm; std::vector<IRect> clips;
};
}  // namespace tdui
