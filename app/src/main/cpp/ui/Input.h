// Ввод и распознавание жестов: мышь и мультитач приводятся к одним событиям (Tap, DoubleTap, LongPress, Drag*, Pinch*).
#pragma once
#include <map>
#include <vector>
#include "Geom.h"
namespace tdui {
enum class EvType : uint8_t { Down, Move, Up, Cancel, Wheel, KeyDown, KeyUp };
enum Mod { MOD_SHIFT = 1, MOD_CTRL = 2, MOD_ALT = 4 };
struct Event {
    EvType type = EvType::Move; int id = 0; float x = 0, y = 0; int button = 0;   // 0 левая/касание, 1 правая, 2 средняя
    float dx = 0, dy = 0; int key = 0; int mods = 0; double t = 0; bool touch = false;
};
enum class G : uint8_t { Tap, DoubleTap, LongPress, DragStart, Drag, DragEnd, PinchStart, Pinch, PinchEnd };
struct GestureEv {
    G kind{}; Vec2 pos, start, delta, total, center; float sx = 1, sy = 1; int button = 0; int mods = 0; bool afterLong = false, canceled = false, touch = false;
};

class Gesture {
public:
    double slop = 8.0, longPressSec = 0.45, doubleTapSec = 0.30, doubleTapDist = 24.0, minPinchSep = 24.0;
    std::vector<GestureEv> out;   // события накапливаются; потребитель забирает и очищает
    std::vector<GestureEv> take() { std::vector<GestureEv> r; r.swap(out); return r; }

    void feed(const Event& e) {
        switch (e.type) {
            case EvType::Down: down(e); break;
            case EvType::Move: move(e); break;
            case EvType::Up: up(e, false); break;
            case EvType::Cancel: up(e, true); break;
            default: break;
        }
    }
    /** Вызывать периодически (кадр UI) для длинного нажатия. */
    void tick(double now) {
        if (st == St::Pending && !pinching && now - t0 >= longPressSec) {
            GestureEv g = base(G::LongPress, p0); g.mods = mods0; out.push_back(g); st = St::Long;
        }
    }
    bool dragging() const { return st == St::Drag; }
    bool active() const { return st != St::Idle; }

private:
    enum class St { Idle, Pending, Long, Drag, Pinch, Dead };
    St st = St::Idle; std::map<int, Vec2> ptr; int mainId = -1, id2 = -1; Vec2 p0, last, cur; double t0 = 0; int btn0 = 0, mods0 = 0; bool touch0 = false, long0 = false, pinching = false;
    Vec2 pinchStart0, pinchStart1; double lastTapT = -1e9; Vec2 lastTapP;
    GestureEv base(G k, Vec2 pos) { GestureEv g; g.kind = k; g.pos = pos; g.start = p0; g.button = btn0; g.mods = mods0; g.touch = touch0; return g; }

    void down(const Event& e) {
        ptr[e.id] = {e.x, e.y};
        if (st == St::Idle) { st = St::Pending; mainId = e.id; p0 = last = cur = {e.x, e.y}; t0 = e.t; btn0 = e.button; mods0 = e.mods; touch0 = e.touch; long0 = false; pinching = false; return; }
        if (e.touch && id2 < 0 && st != St::Dead && st != St::Pinch && ptr.size() == 2) {   // второй палец: переход в щипок
            if (st == St::Drag) { GestureEv g = base(G::DragEnd, cur); g.canceled = true; g.total = {cur.x - p0.x, cur.y - p0.y}; out.push_back(g); }
            id2 = e.id; st = St::Pinch; pinching = true; pinchStart0 = ptr[mainId]; pinchStart1 = ptr[id2];
            GestureEv g = base(G::PinchStart, center()); g.center = center(); out.push_back(g);
        }
    }
    Vec2 center() const { const Vec2 a = ptr.at(mainId), b = ptr.at(id2); return {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}; }
    void move(const Event& e) {
        auto it = ptr.find(e.id); if (it == ptr.end()) return; it->second = {e.x, e.y};
        if (st == St::Pinch) {
            if (e.id != mainId && e.id != id2) return;
            const Vec2 a = ptr[mainId], b = ptr[id2];
            const float sx0 = std::max((float)minPinchSep, std::fabs(pinchStart1.x - pinchStart0.x)), sy0 = std::max((float)minPinchSep, std::fabs(pinchStart1.y - pinchStart0.y));
            const float sx1 = std::max((float)minPinchSep, std::fabs(b.x - a.x)), sy1 = std::max((float)minPinchSep, std::fabs(b.y - a.y));
            GestureEv g = base(G::Pinch, center()); g.center = center(); g.sx = sx1 / sx0; g.sy = sy1 / sy0; out.push_back(g); return;
        }
        if (e.id != mainId) return;
        cur = {e.x, e.y};
        if (st == St::Pending || st == St::Long) {
            const float dx = cur.x - p0.x, dy = cur.y - p0.y;
            if (std::sqrt(dx * dx + dy * dy) >= slop) {
                long0 = (st == St::Long); st = St::Drag; last = p0;
                GestureEv g = base(G::DragStart, p0); g.afterLong = long0; out.push_back(g);
            } else return;
        }
        if (st == St::Drag) {
            GestureEv g = base(G::Drag, cur); g.delta = {cur.x - last.x, cur.y - last.y}; g.total = {cur.x - p0.x, cur.y - p0.y}; g.afterLong = long0; out.push_back(g); last = cur;
        }
    }
    void up(const Event& e, bool cancel) {
        auto it = ptr.find(e.id); if (it == ptr.end()) return;
        const Vec2 pos = {e.x, e.y}; ptr.erase(it);
        if (st == St::Pinch) {
            if (e.id == mainId || e.id == id2) { GestureEv g = base(G::PinchEnd, pos); g.canceled = cancel; out.push_back(g); st = St::Dead; pinching = false; }
        } else if (e.id == mainId) {
            if (st == St::Pending) {
                if (!cancel) {
                    GestureEv g = base(G::Tap, pos);
                    const double dt = e.t - lastTapT; const float dx = pos.x - lastTapP.x, dy = pos.y - lastTapP.y;
                    if (btn0 == 0 && dt <= doubleTapSec && std::sqrt(dx * dx + dy * dy) <= doubleTapDist) { g.kind = G::DoubleTap; lastTapT = -1e9; } else { lastTapT = e.t; lastTapP = pos; }
                    out.push_back(g);
                }
            } else if (st == St::Drag) {
                GestureEv g = base(G::DragEnd, pos); g.total = {pos.x - p0.x, pos.y - p0.y}; g.canceled = cancel; g.afterLong = long0; out.push_back(g);
            }
            st = St::Dead;
        }
        if (ptr.empty()) { st = St::Idle; mainId = id2 = -1; pinching = false; }
    }
};
}  // namespace tdui
