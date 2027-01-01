// GravFx.h - эффект «GravFX» (type = 28): цифровой лазерный интерферометр, через который проходит гравитационная волна.
// Оригинальная реализация; без аллокаций в process(). Физика та же, что у GravSynth (GravSynth::Phys / freq / amp / qnm).
//
// ФИЗИКА:
//  - Интерферометр с двумя перпендикулярными плечами. Волна h(t) = (h+, hx) меняет длину плеч: dL_x/L = +h_ant/2, dL_y/L = -h_ant/2,
//    где h_ant = h+ cos 2psi + hx sin 2psi, psi - угол поляризации (для + и x плечи реагируют на разные комбинации, поворот на 45 градусов меняет + на x).
//  - Звук в плече - это линия задержки: задержка = L/c. Канал L = плечо X, канал R = плечо Y; задержки d0 (1 +/- K h_ant) движутся в противофазе.
//    Изменение задержки во времени даёт эффект Доплера (df/f = -d(delay)/dt), плавающий сдвиг высоты и фазовую модуляцию; дробная задержка - кубическая интерполяция Катмулла-Рома.
//  - Форма волны: h+ = A(f) (1 + cos^2 i)/2 cos phi, hx = A(f) cos i sin phi, phi = int 2 pi f dt; f(t) - инспираль PN -> plunge -> ringdown (GravSynth),
//    A ~ f^(2/3), после слияния экспонента exp(-t/tau_220). Наклон i: Incl (ext 1) = 0 - face-on, 1 - edge-on.
//  - Resonance: обратная связь плеча (резонатор Фабри-Перо), тон - однополюсный ФНЧ в петле, ограничение softClip.
//  - Причинность: скорость плеча |d(delay)/dt| ограничена 0.95 (коэффициент Доплера f_out/f_in = 1 - d(delay)/dt > 0).
// Режимы: LFO (событие Inspiral -> Merger -> Ringdown повторяется), Triggered (детектор перепадов входа запускает событие).
// ext: 16 Preset (запись: номер 0..49 загружает пресет GF_PRESETS; чтение: текущий или -1), 0 Mass Ratio q (0 = по умолчанию 0.8), 1 Edge-on (0 face-on .. 1 edge-on); телеметрия (чтение): 8 стадия (0 idle, 1 inspiral, 2 merger, 3 ringdown), 9 progress 0..1,
//      10 f/f_ring, 11 h+, 12 hx, 13 f_gw Гц.
#pragma once
#include <atomic>
#include <cstring>
#include "Effects.h"
#include "GravPresets.h"
#include "GravSynth.h"

namespace mdaw {

struct FxGrav : Effect {
    using G = GravSynth;
    static constexpr int DL = 2048, CTL = 16;
    enum { T_STAGE = 8, T_PROG, T_FRAC, T_HP, T_HX, T_FREQ };
    static constexpr float D0_S = 0.003f;   // базовая длина плеча (задержка), с
    static constexpr float SPIN = 0.69f;

    float inb[2][DL] = {}, cav[2][DL] = {};
    int w = 0;
    float lpY[2] = {0, 0};
    float dPrevL = D0_S * SR, dPrevR = D0_S * SR, dNextL = D0_S * SR, dNextR = D0_S * SR;   // задержки плеч: линейная интерполяция внутри блока управления
    // событие
    G::Phys ph; G::Qnm qn; bool active = false;
    double tev = 0.0, phi = 0.0, gap = 0.0;
    float curF = 0.f, curA = 0.f, hp = 0.f, hx = 0.f, stageV = 0.f;
    // детектор
    float envF = 0.f, envS = 0.f; int hold = 0;
    std::atomic<float> tele[6];

    FxGrav() {
        p[0] = 0.f; p[1] = 0.45f; p[2] = 0.45f; p[3] = 0.5f; p[4] = 0.f; p[5] = 0.f; p[6] = 0.5f; p[7] = 0.6f;
        for (auto& t : tele) t.store(0.f);
    }
    void reset() override {
        std::memset(inb, 0, sizeof inb); std::memset(cav, 0, sizeof cav);
        w = 0; lpY[0] = lpY[1] = 0.f; dPrevL = dPrevR = dNextL = dNextR = D0_S * SR; active = false; tev = 0; phi = 0; gap = 0; hp = hx = 0.f; envF = envS = 0.f; hold = 0;
        for (auto& t : tele) t.store(0.f);
    }
    int presetIdx = -1;
    /** Пресет GravFX (0..GF_COUNT-1) из GravPresets.h: p[0..7], q, наклон. */
    bool loadPreset(int idx) {
        const GfPreset* q = gfPreset(idx); if (!q) return false;
        for (int i = 0; i < 8; i++) p[i] = q->p[i];
        x[0] = q->q; x[1] = q->edge; presetIdx = idx; return true;
    }
    void setExt(int i, float val) override { if (i == 16) loadPreset((int)val); else Effect::setExt(i, val); }
    float getExt(int i) const override {
        if (i == 16) return (float)presetIdx;
        if (i >= T_STAGE && i <= T_FREQ) return tele[i - T_STAGE].load(std::memory_order_relaxed);
        return Effect::getExt(i);
    }

    // Кубическая интерполяция Катмулла-Рома: значение на расстоянии d (в отсчётах, 2 <= d < DL-3) назад; newest = b[wpos-1] (задержка 0).
    static inline float rd(const float* b, int wpos, float d) {
        const int id = (int)d; const float u = d - (float)id;
        const float p0 = b[(wpos - id) & (DL - 1)], p1 = b[(wpos - id - 1) & (DL - 1)], p2 = b[(wpos - id - 2) & (DL - 1)], p3 = b[(wpos - id - 3) & (DL - 1)];
        return p1 + 0.5f * u * ((p2 - p0) + u * ((2.f * p0 - 5.f * p1 + 4.f * p2 - p3) + u * (3.f * (p1 - p2) + p3 - p0)));
    }

    void setup() {
        const float q = x[0] > 0.001f ? clampf(x[0], 0.02f, 1.f) : 0.8f;
        const float fRing = expMap(v(1), 40.f, 1500.f), T = expMap(v(2), 0.1f, 8.f);
        ph = G::fromRing(fRing, G::etaFromQ(q), SPIN, T);
        qn = G::qnm(ph, 0.5f, 0.f);
    }
    void launch() { setup(); active = true; tev = 0.0; phi = 0.0; }

    // параметры сигнала на момент t (с от начала инспирала): f, амплитуда, стадия
    void control(float dt) {
        if (!active) { hp = hx = 0.f; curF = 0.f; stageV = 0.f; return; }
        const float t = (float)tev, tm = ph.tMerge();
        float f, a;
        if (t < tm) { f = G::freq(ph, t); a = G::amp(ph, f); stageV = t < ph.T ? 1.f : 2.f; }
        else { f = qn.f[0]; a = std::exp(-(t - tm) / std::max(qn.tau[0], 1e-4f)) * G::amp(ph, ph.fRing); stageV = 3.f; }
        curF = f; curA = a;
        tev += dt; phi += (double)(TWO_PI_F * f) * dt;
        if (t > tm + 9.f * std::max(qn.tau[0], 1e-4f) || (a < 1e-4f && t >= tm)) { active = false; gap = 0.25; hp = hx = 0.f; }
    }

    void process(float* l, float* r, int n, const FxCtx&) override {
        const bool trig = v(0) >= 0.5f;
        const float K = 0.9f * v(3), psi2 = v(4) * 3.14159265f;      // 2 psi = 0..pi: + -> x -> -+
        const float cp = std::cos(psi2), sp = std::sin(psi2);
        const float ci = 1.f - x[1], plusAmp = 0.5f * (1.f + ci * ci), crossAmp = ci;
        const float fb = v(5) * 0.85f, tone = 0.15f + 0.8f * (1.f - v(5) * 0.5f), mix = v(7);
        const float thr = std::pow(10.f, (-48.f + v(6) * 42.f) / 20.f);
        const float aA = 1.f - std::exp(-1.f / (0.001f * SR)), rA = 1.f - std::exp(-1.f / (0.040f * SR)), sA = 1.f - std::exp(-1.f / (0.200f * SR));
        const float d0 = D0_S * SR;
        float* A[2] = {l, r};
        const float dt = 1.f / (float)SR;
        for (int i = 0; i < n; i++) {
            if ((i & (CTL - 1)) == 0) {
                if (!trig && !active) { gap -= (double)CTL * dt; if (gap <= 0.0) launch(); }
                control(CTL * dt);
                if (active) {
                    const float ph0 = (float)std::fmod(phi, 6.283185307179586), c = std::cos(ph0), s = std::sin(ph0);
                    hp = curA * plusAmp * c; hx = curA * crossAmp * s;
                } else hp = hx = 0.f;
                const float h = hp * cp + hx * sp;
                dPrevL = dNextL; dPrevR = dNextR;
                // причинность: скорость движения плеча |d(delay)/dt| < 1 (иначе время в линии «идёт назад»); ограничиваем шаг за блок управления
                const float lim = 0.95f * CTL;
                dNextL = dPrevL + clampf(d0 * (1.f + K * h) - dPrevL, -lim, lim); dNextR = dPrevR + clampf(d0 * (1.f - K * h) - dPrevR, -lim, lim);
                tele[0].store(active ? stageV : 0.f, std::memory_order_relaxed);
                tele[1].store(active ? clampf((float)tev / (ph.tMerge() + 9.f * qn.tau[0]), 0.f, 1.f) : 0.f, std::memory_order_relaxed);
                tele[2].store(active ? curF / std::max(ph.fRing, 1.f) : 0.f, std::memory_order_relaxed);
                tele[3].store(hp, std::memory_order_relaxed); tele[4].store(hx, std::memory_order_relaxed);
                tele[5].store(active ? curF : 0.f, std::memory_order_relaxed);
            }
            if (trig) {
                const float m = std::max(std::fabs(l[i]), std::fabs(r[i]));
                envF += (m > envF ? aA : rA) * (m - envF); envS += sA * (m - envS);
                if (hold > 0) hold--;
                else if (envF > thr && envF > 2.f * envS + 1e-4f) { launch(); hold = (int)(0.15f * SR); }
            }
            float outv[2];
            for (int c = 0; c < 2; c++) {
                const float xin = A[c][i];
                inb[c][w] = xin;
                cav[c][w] = xin + softClip(fb * lpY[c]);   // петля ограничена по амплитуде; при fb = 0 тракт строго линеен
                const int wp = (w + 1) & (DL - 1);
                const float k = (float)((i & (CTL - 1)) + 1) * (1.f / CTL), dd = c == 0 ? dPrevL + (dNextL - dPrevL) * k : dPrevR + (dNextR - dPrevR) * k;
                const float wet = rd(cav[c], wp, dd), dry = rd(inb[c], wp, d0);
                lpY[c] += tone * (wet - lpY[c]);
                outv[c] = dry + (wet - dry) * mix;
            }
            w = (w + 1) & (DL - 1);
            l[i] = outv[0]; r[i] = outv[1];
        }
    }
};

}  // namespace mdaw
