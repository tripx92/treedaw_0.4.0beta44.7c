// GravFX (эффект 28): интерферометр + гравитационная волна. Проверка физики (доплер от движения плеча, противофаза плеч, поляризация, инклинация),
// режимов LFO/Triggered, резонанса и устойчивости.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
#include "Engine.h"
#include "MultiFx.h"
using namespace mdaw;
static int fails = 0;
#define CK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)
static const float PI_ = 3.14159265f;
static FxCtx ctx{120.0, 0.0};

int main() {
    std::unique_ptr<Effect> up(makeEffect(28)); CK(up && up->type == 28, "makeEffect(28)");
    auto* fx = dynamic_cast<FxGrav*>(up.get()); CK(fx != nullptr, "type");
    if (!fx) return 1;
    const int D0 = (int)std::lround(FxGrav::D0_S * SR);

    // 1) нет события (Triggered, тишина-> нет запуска): выход = вход с задержкой d0 точно (интерферометр в покое)
    {
        fx->reset(); fx->p[0] = 1.f; fx->p[7] = 1.f; fx->p[5] = 0.f;
        std::vector<float> l(4096), r(4096), l0;
        for (int i = 0; i < 4096; i++) l[i] = r[i] = 0.f;   // сигнал ниже порога детектора: шум малой амплитуды 1e-5
        for (int i = 0; i < 4096; i++) l[i] = r[i] = 1e-5f * std::sin(0.05f * i);
        l0 = l;
        for (int o = 0; o < 4096; o += 64) fx->process(&l[o], &r[o], 64, ctx);
        float e = 0; for (int i = D0 + 8; i < 4096; i++) e = std::max(e, std::fabs(l[i] - l0[i - D0]));
        CK(e < 1e-8f, "idle: output = input delayed by d0");
        CK(fx->getExt(8) == 0.f, "idle stage 0");
    }

    // 2) Доплер: вход синус 1 кГц, LFO-режим, f_ring = 300 Гц. Эталон: sin(2 pi f0 (t - d(t))), d = d0 (1 +/- K h) с кусочно-линейной интерполяцией.
    {
        fx->reset(); fx->p[0] = 0.f; fx->p[1] = 0.5566f; fx->p[2] = 0.3f; fx->p[3] = 0.15f; fx->p[4] = 0.f; fx->p[5] = 0.f; fx->p[7] = 1.f; fx->x[0] = 0.f; fx->x[1] = 0.f;
        const int N = 48000; const float f0 = 1000.f, K = 0.9f * 0.15f;
        std::vector<float> l(N), r(N), ol, orr, h(N / 16 + 2);
        for (int i = 0; i < N; i++) l[i] = r[i] = 0.5f * std::sin(2.f * PI_ * f0 * i / SR);
        // блоками по 16: после каждого блока читаем h+ и hx из телеметрии (значения этого блока управления)
        std::vector<float> hp, hx, st; int nb = N / 16;
        for (int b = 0; b < nb; b++) { fx->process(&l[b * 16], &r[b * 16], 16, ctx); hp.push_back(fx->getExt(11)); hx.push_back(fx->getExt(12)); st.push_back(fx->getExt(8)); }
        // эталон (psi = 0): h_ant = h+; d_L(b) = d0(1+K h+), d_R = d0(1-K h+); внутри блока b линейно от d(b-1) к d(b)
        double err = 0, sig = 0; float maxD = 0; int used = 0;
        for (int b = 30; b < nb; b++) for (int k = 0; k < 16; k++) {   // первые ~400 отсчётов - заполнение линии
            const int i = b * 16 + k; const float kk = (k + 1) / 16.f;
            const float dLa = D0 * (1.f + K * hp[b - 1]), dLb = D0 * (1.f + K * hp[b]), dL = dLa + (dLb - dLa) * kk;
            const float dRa = D0 * (1.f - K * hp[b - 1]), dRb = D0 * (1.f - K * hp[b]), dR = dRa + (dRb - dRa) * kk;
            const float refL = 0.5f * std::sin(2.f * PI_ * f0 * (i - dL) / SR), refR = 0.5f * std::sin(2.f * PI_ * f0 * (i - dR) / SR);
            err += (l[i] - refL) * (l[i] - refL) + (r[i] - refR) * (r[i] - refR); sig += refL * refL + refR * refR; used++;
            maxD = std::max(maxD, std::fabs(dL - D0));
        }
        const double rel = std::sqrt(err / sig);
        printf("Doppler: rel. error %.4f, max |dd| %.1f samples\n", rel, maxD);
        CK(rel < 0.02, "output matches sin(2 pi f0 (t - d(t))) with arm delays d0(1 +/- K h)");
        CK(maxD > 3.f, "delay is actually modulated by the wave");
        // противофаза плеч: L и R дают одинаковый |Δ| с разным знаком -> среднее фазы вокруг d0: (dL + dR)/2 = d0 по построению; проверим по сигналу
        double s = 0; int cnt = 0; for (int i = 4000; i < N; i++) { s += (l[i] + r[i]); cnt++; }
        CK(std::fabs(s / cnt) < 0.05, "stereo output finite and balanced");
    }

    // 2b) Причинность: при максимальной глубине скорость плеча < 1 (коэффициент Доплера > 0)
    {
        fx->reset(); fx->p[0] = 0.f; fx->p[1] = 0.9f; fx->p[2] = 0.3f; fx->p[3] = 1.f; fx->p[4] = 0.f; fx->p[5] = 0.f; fx->p[7] = 1.f;
        std::vector<float> l(16), r(16); float mv = 0;
        for (int it = 0; it < 48000 * 3 / 16; it++) { for (int i = 0; i < 16; i++) l[i] = r[i] = 0.3f; fx->process(l.data(), r.data(), 16, ctx); mv = std::max(mv, std::fabs(fx->dNextL - fx->dPrevL) / 16.f); }
        printf("max arm speed %.3f\n", mv); CK(mv <= 0.951f && mv > 0.3f, "arm speed |d(delay)/dt| <= 0.95 at maximum depth");
    }

    // 3) Телеметрия события: стадии 1->2->3->0->1 (LFO), f(t) = GravSynth::freq, амплитуда круговой поляризации = A(f), edge-on: hx = 0
    {
        fx->reset(); fx->p[0] = 0.f; fx->p[1] = 0.5566f; fx->p[2] = 0.3f; fx->p[3] = 0.5f; fx->p[5] = 0.f; fx->x[0] = 0.f; fx->x[1] = 0.f;
        std::vector<float> l(64, 0.f), r(64, 0.f); bool seen[4] = {false, false, false, false}; float maxCircErr = 0; int order_ok = 1; float last = 0;
        int relaunch = 0; float prevStage = 0;
        double cyc = 0, lastHp = 0; int crossings = 0; double intF = 0;
        for (int it = 0; it < 48000 * 6 / 64; it++) {
            fx->process(l.data(), r.data(), 64, ctx);
            const float s = fx->getExt(8); if (s >= 0 && s <= 3) seen[(int)s] = true;
            if (last == 0.f && s == 1.f) relaunch++;
            last = s; prevStage = s;
            if (s == 1.f || s == 2.f) {
                const float hp = fx->getExt(11), hx = fx->getExt(12), fr = fx->getExt(10);
                const float A = std::cbrt(fr * fr);   // (f/f_ring)^(2/3)
                const float m = std::sqrt(hp * hp + hx * hx);
                if (A > 0.05f) maxCircErr = std::max(maxCircErr, std::fabs(m / A - 1.f));
                if (lastHp < 0 && hp >= 0) crossings++;
                lastHp = hp; intF += fx->getExt(13) * 64.0 / SR;
            }
        }
        (void)order_ok; (void)prevStage; (void)cyc;
        CK(seen[0] && seen[1] && seen[2] && seen[3], "LFO visits idle, inspiral, merger, ringdown");
        CK(relaunch >= 2, "LFO relaunches the event");
        printf("face-on |h| vs A(f): max rel err %.4f\n", maxCircErr);
        CK(maxCircErr < 0.02f, "face-on: h+^2 + hx^2 = A(f)^2 (circular polarization)");
        CK(fx->getExt(13) >= 0.f, "f_gw telemetry");
        // edge-on
        fx->reset(); fx->x[1] = 1.f; float mx = 0, mh = 0;
        for (int it = 0; it < 48000 * 3 / 64; it++) { fx->process(l.data(), r.data(), 64, ctx); mx = std::max(mx, std::fabs(fx->getExt(12))); mh = std::max(mh, std::fabs(fx->getExt(11))); }
        CK(mx < 1e-6f && mh > 0.1f, "edge-on: hx = 0, h+ = A/2 only (1+cos^2 i)/2");
        CK(mh < 0.6f, "edge-on amplitude (1+cos^2 i)/2 = 1/2 of the face-on");
        fx->x[1] = 0.f;
    }

    // 4) f_gw в событии монотонно растёт во время инспирала и заканчивается на f_ring
    {
        fx->reset(); fx->p[0] = 0.f; fx->p[1] = 0.5566f; fx->p[2] = 0.3f; fx->x[0] = 0.f;
        std::vector<float> l(64, 0.f), r(64, 0.f); float prev = 0; bool mono = true; float fMax = 0;
        for (int it = 0; it < 48000 * 4 / 64; it++) {
            fx->process(l.data(), r.data(), 64, ctx);
            if (fx->getExt(8) == 1.f) { float f = fx->getExt(13); if (f < prev - 1e-3f) mono = false; prev = f; } else prev = 0;
            fMax = std::max(fMax, fx->getExt(13));
        }
        CK(mono, "inspiral frequency increases monotonically");
        const float fRing = expMap(0.5566f, 40.f, 1500.f);
        printf("f_max %.1f Hz vs f_ring %.1f Hz\n", fMax, fRing);
        CK(std::fabs(fMax / fRing - 1.f) < 0.02f, "event peaks at f_ring");
    }

    // 5) Triggered: всплеск запускает событие, holdoff, по окончании возврат в idle
    {
        fx->reset(); fx->p[0] = 1.f; fx->p[6] = 0.5f; fx->p[2] = 0.05f;   // T ~ 0.17 с
        std::vector<float> l(64, 0.f), r(64, 0.f); int started = 0; float lastS = 0; bool idleAfter = false;
        for (int it = 0; it < 48000 * 3 / 64; it++) {
            const bool burst = it >= 100 && it < 104;
            for (int i = 0; i < 64; i++) l[i] = r[i] = burst ? 0.8f * std::sin(0.3f * (it * 64 + i)) : 0.f;
            fx->process(l.data(), r.data(), 64, ctx);
            const float s = fx->getExt(8); if (lastS == 0.f && s == 1.f) started++; if (it > 100 && lastS > 0.f && s == 0.f) idleAfter = true; lastS = s;
        }
        CK(started == 1, "burst triggers exactly one event");
        CK(idleAfter, "event ends and returns to idle");
    }

    // 6) Resonance: при fb > 0 появляются повторы через d0; при fb = 0 их нет
    auto echo = [&](float res) {
        fx->reset(); fx->p[0] = 1.f; fx->p[7] = 1.f; fx->p[5] = res; fx->p[6] = 1.f;   // порог максимальный: события нет
        std::vector<float> l(2048, 0.f), r(2048, 0.f); l[0] = 1e-3f; r[0] = 1e-3f;
        for (int o = 0; o < 2048; o += 64) fx->process(&l[o], &r[o], 64, ctx);
        float e = 0; for (int i = D0 * 2 - 3; i < 2048; i++) e += l[i] * l[i];
        return e;
    };
    { const float e0 = echo(0.f), e1 = echo(1.f); printf("echo energy fb0 %.3e fb1 %.3e\n", e0, e1); CK(e0 < 1e-12f && e1 > 1e-9f, "Resonance creates a cavity (feedback echoes)"); }

    // 7) Устойчивость: случайные параметры, громкий вход; без NaN, конечный разумный пик
    {
        unsigned s = 12345u; auto rnd = [&]() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.f; };
        bool fin = true; float pk = 0;
        for (int k = 0; k < 40; k++) {
            fx->reset(); for (int i = 0; i < 8; i++) fx->p[i] = rnd(); fx->x[0] = rnd(); fx->x[1] = rnd();
            std::vector<float> l(64), r(64);
            for (int it = 0; it < 48000 * 2 / 64; it++) {
                for (int i = 0; i < 64; i++) l[i] = r[i] = 0.7f * std::sin(0.1f * (it * 64 + i)) * ((it / 20) % 2 ? 1.f : 0.3f);
                fx->process(l.data(), r.data(), 64, ctx);
                for (int i = 0; i < 64; i++) { if (!std::isfinite(l[i]) || !std::isfinite(r[i])) fin = false; pk = std::max(pk, std::max(std::fabs(l[i]), std::fabs(r[i]))); }
            }
        }
        printf("random params peak %.3f\n", pk);
        CK(fin, "no NaN/Inf"); CK(pk < 4.f, "bounded output");
    }

    // 8) Интеграция в Engine
    {
        auto ep = std::make_unique<Engine>(); Engine& e = *ep; std::vector<float> o(1024);
        e.cmd(OP_TRK_CREATE, 0, TT_INST, -1, 0, 0); e.process(o.data(), 512, nullptr, 0); e.setInstrument(0, 13); e.process(o.data(), 512, nullptr, 0);
        CK(e.setEffect(0, 0, 28), "engine accepts FX type 28");
        float nt[4] = {0, 4, 48, 127}; e.setClipNotes(0, 0, nt, 1, 4.f); e.process(o.data(), 512, nullptr, 0);
        e.cmd(OP_LAUNCH, 0, 0, 0, 0, 0); e.cmd(OP_PLAY, 0, 0, 0, 0, 0);
        bool fin = true; float pk = 0; for (int i = 0; i < 300; i++) { e.process(o.data(), 512, nullptr, 0); for (int k = 0; k < 1024; k++) { if (!std::isfinite(o[k])) fin = false; pk = std::max(pk, std::fabs(o[k])); } }
        CK(fin && pk > 0.001f, "engine renders GravSynth -> GravFX");
    }
    printf(fails ? "FAILED\n" : "ALL OK\n"); return fails;
}
