// Список команд рисования: интерфейс между экранами (C++ виджеты) и бэкендами (программный растеризатор сейчас, GLES/GL позже).
#pragma once
#include <string>
#include <vector>
#include "Geom.h"
namespace tdui {
enum class Op : uint8_t { Rect, RoundRect, StrokeRect, Line, Tri, Text, ClipPush, ClipPop };
struct Cmd {
    Op op{}; Color col; Rect r; Vec2 p0, p1, p2; float w = 1, radius = 0, size = 8; uint32_t textOff = 0, textLen = 0; int align = 0;
};
class DrawList {
public:
    std::vector<Cmd> cmds; std::string pool;
    void clear() { cmds.clear(); pool.clear(); }
    void rect(Rect r, Color c) { Cmd m; m.op = Op::Rect; m.col = c; m.r = r; cmds.push_back(m); }
    void roundRect(Rect r, float radius, Color c) { Cmd m; m.op = Op::RoundRect; m.col = c; m.r = r; m.radius = radius; cmds.push_back(m); }
    void strokeRect(Rect r, float width, Color c) { Cmd m; m.op = Op::StrokeRect; m.col = c; m.r = r; m.w = width; cmds.push_back(m); }
    void line(Vec2 a, Vec2 b, float width, Color c) { Cmd m; m.op = Op::Line; m.col = c; m.p0 = a; m.p1 = b; m.w = width; cmds.push_back(m); }
    void tri(Vec2 a, Vec2 b, Vec2 c2, Color c) { Cmd m; m.op = Op::Tri; m.col = c; m.p0 = a; m.p1 = b; m.p2 = c2; cmds.push_back(m); }
    /** align: 0 слева, 1 по центру, 2 справа; (x, y) - левый верх строки (для 1/2 - опорная X). */
    void text(float x, float y, const std::string& s, float size, Color c, int align = 0) {
        Cmd m; m.op = Op::Text; m.col = c; m.p0 = {x, y}; m.size = size; m.align = align; m.textOff = (uint32_t)pool.size(); m.textLen = (uint32_t)s.size(); pool += s; cmds.push_back(m);
    }
    void clipPush(Rect r) { Cmd m; m.op = Op::ClipPush; m.r = r; cmds.push_back(m); }
    void clipPop() { Cmd m; m.op = Op::ClipPop; cmds.push_back(m); }
};
}  // namespace tdui
