// Тулкит UI (этап U0): растеризатор (покрытие, альфа, клип, текст, PNG) и распознавание жестов (тап, двойной тап, долгое нажатие, драг, щипок).
#include <cstdio>
#include "ui/Input.h"
#include "ui/Png.h"
using namespace tdui;
static int fails = 0;
#define CK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)
static bool near(int a, int b, int tol) { return std::abs(a - b) <= tol; }

int main() {
    Bitmap bm; bm.resize(64, 48); bm.clear(Color::hex(0x000000));
    DrawList dl; Raster rs(bm);
    // 1) целочисленный прямоугольник: точные пиксели, снаружи не тронуто
    dl.rect({4, 4, 10, 6}, Color::hex(0xFF0000)); rs.run(dl);
    CK(bm.get(4, 4).r == 255 && bm.get(13, 9).r == 255 && bm.get(14, 9).r == 0 && bm.get(13, 10).r == 0 && bm.get(3, 4).r == 0, "integer rect exact");
    // 2) дробные края: покрытие 50%
    bm.clear(Color::hex(0)); dl.clear(); dl.rect({10.5f, 10, 4, 4}, Color::hex(0xFFFFFF)); rs.run(dl);
    CK(near(bm.get(10, 11).r, 128, 2) && bm.get(11, 11).r == 255 && near(bm.get(14, 11).r, 128, 2), "fractional edge coverage");
    // 3) альфа: 50% красного на чёрном
    bm.clear(Color::hex(0)); dl.clear(); dl.rect({0, 0, 8, 8}, Color::hex(0xFF0000, 128)); rs.run(dl);
    CK(near(bm.get(3, 3).r, 128, 2) && bm.get(3, 3).g == 0, "alpha blend");
    // 4) клип
    bm.clear(Color::hex(0)); dl.clear(); dl.clipPush({10, 10, 5, 5}); dl.rect({0, 0, 64, 48}, Color::hex(0x00FF00)); dl.clipPop(); dl.rect({0, 0, 2, 2}, Color::hex(0x0000FF)); rs.run(dl);
    CK(bm.get(12, 12).g == 255 && bm.get(9, 12).g == 0 && bm.get(15, 12).g == 0 && bm.get(12, 15).g == 0 && bm.get(0, 0).b == 255, "clip stack");
    // 5) горизонтальная и диагональная линия
    bm.clear(Color::hex(0)); dl.clear(); dl.line({2, 20}, {30, 20}, 2, Color::hex(0xFFFFFF)); dl.line({2, 2}, {30, 30}, 2, Color::hex(0xFFFFFF)); rs.run(dl);
    CK(bm.get(10, 19).r == 255 && bm.get(10, 20).r == 255 && bm.get(10, 18).r == 0, "horizontal line width");
    CK(bm.get(16, 16).r > 200 && bm.get(16, 22).r < 30, "diagonal line");
    // 6) скруглённый прямоугольник: угол пуст, центр залит
    bm.clear(Color::hex(0)); dl.clear(); dl.roundRect({8, 8, 30, 20}, 8, Color::hex(0xFFFFFF)); rs.run(dl);
    CK(bm.get(8, 8).r < 40 && bm.get(23, 18).r == 255 && bm.get(23, 8).r > 200, "rounded rect");
    // 7) треугольник
    bm.clear(Color::hex(0)); dl.clear(); dl.tri({4, 4}, {40, 4}, {4, 40}, Color::hex(0xFFFFFF)); rs.run(dl);
    CK(bm.get(10, 10).r == 255 && bm.get(38, 30).r == 0 && bm.get(20, 4).r > 200, "triangle");
    // 8) текст: есть пиксели внутри ожидаемой области, ширина по формуле
    bm.clear(Color::hex(0)); dl.clear(); dl.text(2, 2, "Aa1", 16, Color::hex(0xFFFFFF)); rs.run(dl);
    int lit = 0; for (int y = 0; y < 48; y++) for (int x = 0; x < 64; x++) if (bm.get(x, y).r > 128) lit++;
    CK(lit > 60, "text draws pixels"); CK(std::fabs(textWidth("Aa1", 3, 16) - (3 * 12.f - 2.f)) < 1e-3f, "text width");
    // снимок для визуальной проверки
    { Bitmap s; s.resize(300, 120); s.clear(Color::hex(0x1E1E1E)); DrawList d; Raster r2(s);
      d.rect({10, 10, 120, 24}, Color::hex(0xFF764D)); d.roundRect({140, 10, 100, 24}, 6, Color::hex(0x3FA2FF)); d.text(14, 16, "PIANO ROLL C3 120.0 BPM", 8, Color::hex(0x000000)); d.text(150, 13, "Hello, world", 16, Color::hex(0xFFFFFF));
      d.text(10, 50, "abcdefghijklmnopqrstuvwxyz 0123456789 !?#%&*()", 8, Color::hex(0xE0E0E0)); d.text(10, 64, "ABCDEFGHIJKLMNOPQRSTUVWXYZ [] {} <> + - = / \\ @ ~", 8, Color::hex(0xE0E0E0));
      d.line({10, 100}, {290, 80}, 2.5f, Color::hex(0xFFE2A8)); d.tri({250, 40}, {280, 55}, {250, 70}, Color::hex(0x7FDBFF)); r2.run(d); CK(writePng("/tmp/ui_toolkit.png", s), "png written"); }

    // --- жесты
    auto E = [](EvType t, int id, float x, float y, double tm, bool touch = true, int btn = 0) { Event e; e.type = t; e.id = id; e.x = x; e.y = y; e.t = tm; e.touch = touch; e.button = btn; return e; };
    { Gesture g; g.feed(E(EvType::Down, 1, 100, 100, 0)); g.feed(E(EvType::Up, 1, 101, 100, 0.1)); auto o = g.take(); CK(o.size() == 1 && o[0].kind == G::Tap, "tap"); }
    { Gesture g; g.feed(E(EvType::Down, 1, 100, 100, 0)); g.feed(E(EvType::Up, 1, 100, 100, 0.08)); g.take();
      g.feed(E(EvType::Down, 1, 102, 101, 0.2)); g.feed(E(EvType::Up, 1, 102, 101, 0.25)); auto o = g.take(); CK(o.size() == 1 && o[0].kind == G::DoubleTap, "double tap");
      g.feed(E(EvType::Down, 1, 102, 101, 0.3)); g.feed(E(EvType::Up, 1, 102, 101, 0.35)); o = g.take(); CK(o.size() == 1 && o[0].kind == G::Tap, "third tap is a plain tap"); }
    { Gesture g; g.feed(E(EvType::Down, 1, 100, 100, 0)); g.tick(0.2); CK(g.take().empty(), "no long press early"); g.tick(0.5); auto o = g.take(); CK(o.size() == 1 && o[0].kind == G::LongPress, "long press");
      g.feed(E(EvType::Up, 1, 100, 100, 0.6)); CK(g.take().empty(), "no tap after long press"); }
    { Gesture g; g.feed(E(EvType::Down, 1, 100, 100, 0)); g.feed(E(EvType::Move, 1, 104, 100, 0.05)); CK(g.take().empty(), "below slop: nothing");
      g.feed(E(EvType::Move, 1, 112, 100, 0.08)); g.feed(E(EvType::Move, 1, 130, 110, 0.1)); g.feed(E(EvType::Up, 1, 130, 110, 0.12)); auto o = g.take();
      CK(o.size() == 4 && o[0].kind == G::DragStart && o[1].kind == G::Drag && o[2].kind == G::Drag && o[3].kind == G::DragEnd, "drag sequence");
      CK(o.size() == 4 && near((int)o[1].delta.x, 12, 0) && near((int)o[2].delta.x, 18, 0) && near((int)o[3].total.x, 30, 0) && near((int)o[3].total.y, 10, 0), "drag deltas sum to total"); }
    { Gesture g; g.feed(E(EvType::Down, 1, 100, 100, 0)); g.tick(0.5); g.take(); g.feed(E(EvType::Move, 1, 120, 100, 0.6)); auto o = g.take(); CK(!o.empty() && o[0].kind == G::DragStart && o[0].afterLong, "drag after long press flagged"); }
    { Gesture g; g.feed(E(EvType::Down, 1, 100, 200, 0)); g.feed(E(EvType::Down, 2, 200, 200, 0.01)); auto o = g.take(); CK(o.size() == 1 && o[0].kind == G::PinchStart, "pinch start");
      g.feed(E(EvType::Move, 2, 300, 260, 0.05)); o = g.take(); CK(o.size() == 1 && o[0].kind == G::Pinch && std::fabs(o[0].sx - 2.f) < 1e-4f, "pinch scale X = 2");
      CK(o.size() == 1 && std::fabs(o[0].sy - (60.f / 24.f)) < 1e-3f, "pinch scale Y uses min separation");
      g.feed(E(EvType::Up, 2, 300, 260, 0.1)); o = g.take(); CK(o.size() == 1 && o[0].kind == G::PinchEnd, "pinch end"); g.feed(E(EvType::Move, 1, 150, 200, 0.12)); CK(g.take().empty(), "no events from remaining finger");
      g.feed(E(EvType::Up, 1, 150, 200, 0.2)); g.feed(E(EvType::Down, 1, 10, 10, 0.5)); g.feed(E(EvType::Up, 1, 10, 10, 0.55)); o = g.take(); CK(o.size() == 1 && o[0].kind == G::Tap, "gesture machine resets after pinch"); }
    { Gesture g; g.feed(E(EvType::Down, 1, 100, 100, 0)); g.feed(E(EvType::Move, 1, 140, 100, 0.05)); g.take(); g.feed(E(EvType::Down, 2, 200, 100, 0.06)); auto o = g.take();
      CK(o.size() == 2 && o[0].kind == G::DragEnd && o[0].canceled && o[1].kind == G::PinchStart, "second finger cancels drag, starts pinch"); }
    { Gesture g; g.feed(E(EvType::Down, 1, 50, 50, 0, false, 1)); g.feed(E(EvType::Up, 1, 50, 50, 0.1, false, 1)); auto o = g.take(); CK(o.size() == 1 && o[0].kind == G::Tap && o[0].button == 1, "right-click tap carries button"); }
    printf(fails ? "FAILED\n" : "ALL OK\n"); return fails;
}
