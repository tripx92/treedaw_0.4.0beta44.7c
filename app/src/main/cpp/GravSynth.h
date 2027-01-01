// GravSynth.h - инструмент «Gravitational Wave Engine» (type = 13): слияние двойной системы Inspiral -> Merger -> Ringdown,
// привязанное к высоте MIDI-ноты. Оригинальная реализация, без аллокаций в render().
//
// Физическая модель (t - время с начала ноты, t_m - момент слияния, f_p = f_note, f_s = f_p * 2^-Start):
//   Inspiral:  f(t) = f_p - (f_p - f_s) * u^(3/8),  u = (t_m - t)/t_m  (пост-ньютоновский чирп). На последних 10% (u < 0.1) закон заменён
//              кубическим швом V*(2.625 s^2 - 1.625 s^3), s = u/0.1: значение и наклон совпадают на стыке, а df/dt = 0 при t = t_m,
//              поэтому частота стыкуется с ringdown с C1-непрерывностью. Фаза - строго аккумулятор phi += 2 pi f / SR.
//              Амплитуда A(t) = (f / f_p)^(2/3) (квадрупольное излучение).
//   Merger:    гладкий вес w = smoothstep((t - (t_m - tw)) / 2 tw) перетекает из чирпа в ringdown: оба слагаемых C1, веса C1 -> сумма C1.
//              Sub-thump: затухающая синусоида f_p/2 с падением высоты; Horizon Drive: тот же tanh, но с пиком насыщения в момент слияния
//              и 4x-оверсэмплингом (Hermite-интерполяция + 32-точечный оконный sinc при децимации).
//   Ringdown:  QNM чёрной дыры Керра (фиты Berti-Cardoso-Will для l=2,m=2 / l=3,m=3 / l=2,m=1 от Spin a*):
//              h_rd = A exp(-(t - t_m)/tau) cos(2 pi f_qnm (t - t_m) + phi_merger),  tau = Q / (pi f) * K(Ringdown, Space)
//   Space/Drone: стерео-расстройка (L/R с разным сдвигом), орбитальный пэд из двух синусов с медленной фазовой модуляцией,
//              растянутые QNM-хвосты, стерео-хорус и реверберация.
#pragma once
#include <cstring>
#include "Instruments.h"

namespace mdaw {

// p[0..15]: 0 Chirp Mass, 1 Kerr Spin, 2 Ringdown, 3 Space/Drone, 4 Merger Sub, 5 Horizon Drive, 6 QNM Filter, 7 QNM Bell,
//           8 Attack, 9 Decay, 10 Sustain, 11 Release, 12 Output Gain, 13 Bank (хранится, выбирается из UI), 14 Preset (хранится), 15 Inspiral Time
// ext (OP_INST_SET b = 16 + id): 0 Start (глубина старта вниз, 0..3 окт), 1 Vel Amt; телеметрия (только чтение): 8..14
enum GsExt { GSX_START = 0, GSX_VELAMT, GSX_N, GSX_T_STAGE = 8, GSX_T_PROG, GSX_T_FREQ, GSX_T_HP, GSX_T_HX, GSX_T_SEP, GSX_T_AMP, GSX_T_END };
enum GsStage { GS_INSPIRAL = 0, GS_MERGER = 1, GS_RINGDOWN = 2 };

class GravSynth : public Instrument {
public:
    // ---- чистая физика (используется и тестами)
    static inline float smoothstep(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }
    /** Частота чирпа: t в секундах, tm - слияние, fs/fp - старт и пик. df/dt(tm) = 0. */
    static inline float chirpFreq(float t, float tm, float fs, float fp) {
        if (t >= tm) return fp;
        const float u = clampf((tm - t) / tm, 0.f, 1.f), D = fp - fs, u0 = 0.1f;
        float phi;
        if (u >= u0) phi = D * std::pow(u, 0.375f);                                  // точный закон (t_m - t)^(3/8)
        else { const float sc = u / u0, V = D * std::pow(u0, 0.375f); phi = V * sc * sc * (2.625f - 1.625f * sc); }   // кубический шов: значение и наклон совпадают при u0, наклон 0 при слиянии
        return fp - phi;
    }
    struct Qnm { float f[3], tau[3], amp[3]; };   // моды 220 (основная), 330, 210
    /** QNM Керра: f220 привязана к музыкальной высоте (до +7 полутонов по Spin), остальные - по отношениям физических частот. */
    static inline Qnm qnm(float fp, float spin01, float ringdown01, float space01) {
        const float a = clampf(spin01, 0.f, 1.f) * 0.998f, om = 1.f - a;
        const float w220 = 1.5251f - 1.1568f * std::pow(om, 0.1292f), q220 = 0.7000f + 1.4187f * std::pow(om, -0.4990f);
        const float w330 = 1.8956f - 1.3043f * std::pow(om, 0.1818f), q330 = 0.9000f + 2.3430f * std::pow(om, -0.4810f);
        const float w210 = 0.6000f - 0.2339f * std::pow(om, 0.4175f), q210 = std::max(0.3f, -0.3000f + 2.3561f * std::pow(om, -0.2277f));
        const float w0 = 0.3683f, w1 = 1.0050f, rm = clampf((w220 / w0 - 1.f) / (w1 / w0 - 1.f), 0.f, 1.f);
        Qnm q{};
        q.f[0] = fp * std::exp2(rm * 7.f / 12.f); q.f[1] = q.f[0] * w330 / w220; q.f[2] = q.f[0] * w210 / w220;
        const float K = expMap(ringdown01, 2.f, 300.f) * (1.f + space01 * 30.f), qs[3] = {q220, q330, q210};
        for (int m = 0; m < 3; m++) { q.f[m] = clampf(q.f[m], 8.f, SR * 0.45f); q.tau[m] = qs[m] / (3.14159265f * q.f[m]) * K; }
        q.amp[0] = 1.f; q.amp[1] = 0.15f + 0.45f * a; q.amp[2] = 0.05f + 0.35f * a;
        return q;
    }

private:
    /** Мягкий потолок выхода: линейно до 0.9, выше - гладкое (C1) насыщение к 1.0, чтобы голоса + хвосты не давали > 0 dBFS. */
    static inline float softCeil(float x) { const float a = std::fabs(x); if (a <= 0.9f) return x; const float y = std::min(1.f, 0.9f + 0.1f * tanhf_((a - 0.9f) * 10.f)); return x < 0.f ? -y : y; }
    static inline float tanhf_(float x) { x = clampf(x, -4.f, 4.f); return x * (27.f + x * x) / (27.f + 9.f * x * x); }
    /** 4x-оверсэмплер для насыщения: Hermite-вверх, tanh, 32-точечный Hann-sinc вниз. */
    struct Os4 {
        float x[4] = {0, 0, 0, 0}, hist[32] = {}; int hp = 0;
        static const float* taps() {
            static float h[32]; static bool init = false;
            if (!init) {
                double s = 0; for (int i = 0; i < 32; i++) { const double n = i - 15.5, w = 0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 0.5) / 32.0), c = 0.125;
                    h[i] = (float)((std::fabs(n) < 1e-9 ? 2.0 * c : std::sin(2.0 * M_PI * c * n) / (M_PI * n)) * w); s += h[i]; }
                for (int i = 0; i < 32; i++) h[i] = (float)(h[i] / s);
                init = true;
            }
            return h;
        }
        void reset() { for (auto& v : x) v = 0; for (auto& v : hist) v = 0; hp = 0; }
        inline float proc(float in, float drive, float norm) {
            x[0] = x[1]; x[1] = x[2]; x[2] = x[3]; x[3] = in;
            const float* h = taps();
            for (int k = 0; k < 4; k++) {
                const float y = hermite(x[0], x[1], x[2], x[3], (float)k * 0.25f);
                hist[hp] = tanhf_(y * drive) * norm; hp = (hp + 1) & 31;
            }
            float o = 0.f; for (int i = 0; i < 32; i++) o += h[i] * hist[(hp + i) & 31];
            return o;   // h нормирован на сумму 1: единичное усиление по постоянной составляющей
        }
    };
    struct Svf { float ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 1; void reset() { ic1 = ic2 = 0; }
        void set(float fc, float q) { const float g = std::tan(3.14159265f * clampf(fc, 20.f, SR * 0.45f) / SR); k = 1.f / std::max(0.3f, q); a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2; }
        inline float bp(float x) { const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3; ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2; return k * v1; } };
    struct V {
        bool on = false, gate = false, ring = false; int note = -1; float vel = 0.f; uint32_t age = 0;
        double t = 0.0, ph[2] = {0, 0}, phR[3][2] = {}, phS = 0.0, phB[2] = {0, 0}, phD[2][2] = {};
        float tm = 1.f, fp = 100.f, fs = 25.f; Adsr env; Os4 os[2]; Svf sv[2];
        float lastF = 0.f, lastW = 0.f, lastA = 0.f, lastHp = 0.f, lastHx = 0.f;
        void reset() { t = 0; ring = false; for (auto& a : ph) a = 0; for (auto& r : phR) for (auto& a : r) a = 0; phS = 0; for (auto& a : phB) a = 0; for (auto& r : phD) for (auto& a : r) a = 0;
                       os[0].reset(); os[1].reset(); sv[0].reset(); sv[1].reset(); }
    };
    static constexpr int NV = 6;
    V vs[NV]; uint32_t clock = 0; float ext[GSX_N]; float tele[GSX_T_END] = {};
    Reverb rev; std::vector<float> chL, chR; int chW = 0; double lfo = 0.0; long tailLeft = 0;

    void start(V& x, int note, float vel) {
        x.reset(); x.on = true; x.gate = true; x.note = note; x.vel = vel; x.age = ++clock;
        const float mc = v(0), insp = std::exp2((v(15) - 0.5f) * 2.f);
        x.fp = midiToHz((float)note); x.fs = x.fp * std::exp2(-ext[GSX_START] * 3.f); x.tm = expMap(1.f - mc, 0.10f, 3.0f) * insp;
        x.env.kill(); x.env.on();
    }
public:
    GravSynth() {
        type = 13;
        const float d[16] = {0.5f, 0.6f, 0.5f, 0.f, 0.4f, 0.25f, 0.f, 0.15f, 0.f, 0.6f, 1.f, 0.35f, 0.7f, 0.f, 0.f, 0.5f};
        for (int i = 0; i < 16; i++) p[i] = d[i];
        ext[GSX_START] = 0.667f; ext[GSX_VELAMT] = 0.6f;
        chL.assign(4096, 0.f); chR.assign(4096, 0.f);
    }
    void setExt(int id, float val) override { if (id >= 0 && id < GSX_N) ext[id] = val; }
    float getExt(int id) const override { if (id >= 0 && id < GSX_N) return ext[id]; return (id >= GSX_T_STAGE && id < GSX_T_END) ? tele[id] : 0.f; }
    void noteOn(int note, float vel) override {
        int k = -1; for (int i = 0; i < NV; i++) if (!vs[i].on) { k = i; break; }
        if (k < 0) { uint32_t o = 0; for (int i = 0; i < NV; i++) { const uint32_t a = clock - vs[i].age; if (a >= o) { o = a; k = i; } } }
        start(vs[k], note, vel);
    }
    void noteOff(int note) override { for (auto& x : vs) if (x.on && x.gate && x.note == note) { x.gate = false; x.env.off(); } }
    void allOff() override { for (auto& x : vs) { x.on = false; x.gate = false; x.env.kill(); } }

    void render(float* l, float* r, int n, double bpm) override {
        (void)bpm;
        bool any = false; for (auto& x : vs) if (x.on) any = true;
        if (!any && tailLeft <= 0) return;
        const float spin = v(1), ringV = v(2), space = v(3), msub = v(4), hd = v(5), filt = v(6), bell = v(7);
        const float aT = expMap(v(8), 0.0008f, 2.f), dT = expMap(v(9), 0.02f, 6.f), sus = v(10), rT = expMap(v(11), 0.02f, 8.f);
        const float vol = v(12) * v(12) * 2.f, velAmt = ext[GSX_VELAMT];
        const float det = space * 0.007f, dcs[2] = {1.f + det, 1.f - det};
        Qnm qv[NV]; for (int k = 0; k < NV; k++) if (vs[k].on) { vs[k].env.set(aT, dT, sus, rT); qv[k] = qnm(vs[k].fp, spin, ringV, space); }
        Reverb& rv = rev; rv.room = 0.72f + 0.25f * space; rv.damp = 0.35f; rv.width = 1.f;
        const float wet = space * 0.5f, chMix = space * 0.45f;
        for (int i = 0; i < n; i++) {
            float mixL = 0.f, mixR = 0.f;
            for (int vi = 0; vi < NV; vi++) {
                V& x = vs[vi]; if (!x.on) continue;
                const float t = (float)x.t, tm = x.tm;
                const Qnm& q = qv[vi];
                const float tw = clampf(0.2f * tm, 0.004f, 0.04f);
                const float w = smoothstep((t - (tm - tw)) / (2.f * tw));
                const float f = chirpFreq(t, tm, x.fs, x.fp);
                const float aI = std::cbrt(std::max(f / x.fp, 1e-3f) * std::max(f / x.fp, 1e-3f)) * smoothstep(t / 0.012f);
                const float ts = t - tm, dts = std::max(0.f, ts);
                const float bump = std::exp(-(ts / (tw * 1.5f)) * (ts / (tw * 1.5f)));
                const float drive = 0.4f + hd * 3.6f + hd * 8.f * bump, dn = 1.f / tanhf_(drive * 0.8f + 0.05f);
                const float fcur = f + (q.f[0] - f) * w;
                if (!x.ring && t >= tm - tw) { x.ring = true; for (int m = 0; m < 3; m++) for (int c = 0; c < 2; c++) x.phR[m][c] = x.ph[c]; }
                const float envA = x.env.tick() * (1.f - velAmt + velAmt * x.vel);
                const float rise = ts > -0.003f ? 0.5f - 0.5f * std::cos(3.14159265f * clampf((ts + 0.003f) / 0.006f, 0.f, 1.f)) : 0.f;
                const float subA = msub * 1.2f * rise * std::exp(-dts / 0.14f), fsub = 0.5f * x.fp * (1.f + 0.6f * std::exp(-dts / 0.04f));
                const float padA = space * 0.55f * (1.f - std::exp(-dts / 0.6f)) * w;
                const float bellIdx = 3.f * bell;
                const float dm[3] = {std::exp(-dts / std::max(1e-3f, q.tau[0])), std::exp(-dts / std::max(1e-3f, q.tau[1])), std::exp(-dts / std::max(1e-3f, q.tau[2]))};
                const float bellEnv = std::exp(-dts / std::max(0.02f, q.tau[0] * 0.6f)), bellA = bell * w * bellEnv;
                float out[2];
                for (int c = 0; c < 2; c++) {
                    const float dc = dcs[c];
                    x.ph[c] += (double)f * dc / SR; x.ph[c] -= std::floor(x.ph[c]);
                    const float s0 = std::sin(TWO_PI_F * (float)x.ph[c]);
                    float s = aI * (1.f - w) * s0;
                    if (x.ring) {
                        for (int m = 0; m < 3; m++) {
                            x.phR[m][c] += (double)q.f[m] * dc / SR; x.phR[m][c] -= std::floor(x.phR[m][c]);
                            s += 0.5f * q.amp[m] * w * dm[m] * std::sin(TWO_PI_F * (float)x.phR[m][c]) * (m == 0 ? 2.f : 1.f);
                        }
                        if (bellA > 1e-4f) {
                            x.phB[c] += (double)q.f[0] * 2.76 * dc / SR; x.phB[c] -= std::floor(x.phB[c]);
                            s += bellA * 0.5f * std::sin(TWO_PI_F * (float)x.phR[0][c] + bellIdx * bellEnv * std::sin(TWO_PI_F * (float)x.phB[c]));
                        }
                    }
                    if (subA > 1e-4f) { if (c == 0) x.phS += (double)fsub / SR; x.phS -= std::floor(x.phS); s += subA * std::sin(TWO_PI_F * (float)x.phS); }
                    if (padA > 1e-4f) {
                        const float fd = x.fp * (c ? 1.003f : 0.997f); const float wob = 0.6f * std::sin(TWO_PI_F * (0.17f + 0.04f * c) * t);
                        x.phD[0][c] += (double)fd / SR; x.phD[0][c] -= std::floor(x.phD[0][c]); x.phD[1][c] += (double)fd * 0.5 * (c ? 0.998 : 1.002) / SR; x.phD[1][c] -= std::floor(x.phD[1][c]);
                        s += padA * (0.55f * std::sin(TWO_PI_F * (float)x.phD[0][c] + wob) + 0.45f * std::sin(TWO_PI_F * (float)x.phD[1][c] - wob));
                    }
                    if (filt > 0.002f) {   // QNM Filter: резонансный полосовой SVF, центр следует за мгновенной частотой (x2.. по Spin)
                        if ((i & 7) == 0) x.sv[c].set(fcur * 2.f, 3.f + 14.f * filt);
                        s += filt * 2.4f * x.sv[c].bp(s);
                    }
                    out[c] = x.os[c].proc(s * 0.55f, drive, dn) * envA;
                }
                mixL += out[0]; mixR += out[1];
                x.lastF = f; x.lastW = w; x.lastA = aI * (1.f - w) + w * dm[0];
                x.lastHp = x.lastA * std::cos(TWO_PI_F * (float)x.ph[0]); x.lastHx = x.lastA * std::sin(TWO_PI_F * (float)x.ph[0]);
                x.t += 1.0 / SR;
                if (x.env.st == Adsr::IDLE || (!x.gate && x.env.v < 1e-4f)) x.on = false;
                else if (x.t > tm + 9.0 * std::max(q.tau[0], q.tau[1]) && space < 0.02f && msub < 0.001f + 0.f) x.on = false;   // QNM затухли, дроуна нет - голос освобождается
                else if (x.t > tm + 9.0 * std::max(q.tau[0], q.tau[1]) + 1.5 && space < 0.02f) x.on = false;                         // (Sub-thump к этому моменту давно закончился)
            }
            mixL *= vol; mixR *= vol;
            float oL = mixL, oR = mixR;
            if (space > 0.002f) {
                // стерео-хорус (модулированные линии задержки) + реверберация
                lfo += 1.0 / SR; const float d1 = (0.004f + 0.003f * space * (0.5f + 0.5f * std::sin(TWO_PI_F * 0.31f * (float)lfo))) * SR;
                const float d2 = (0.004f + 0.003f * space * (0.5f + 0.5f * std::sin(TWO_PI_F * 0.23f * (float)lfo + 1.7f))) * SR;
                chL[chW] = mixL; chR[chW] = mixR;
                auto tap = [&](const std::vector<float>& b, float dly) { float pos = (float)chW - dly; while (pos < 0.f) pos += 4096.f; const int i0 = (int)pos; const float fr = pos - i0;
                    return b[i0 & 4095] * (1.f - fr) + b[(i0 + 1) & 4095] * fr; };
                const float cl = tap(chL, d1), cr = tap(chR, d2);
                chW = (chW + 1) & 4095;
                oL = mixL * (1.f - 0.4f * chMix) + cr * chMix; oR = mixR * (1.f - 0.4f * chMix) + cl * chMix;
                float wl, wr; rv.proc(oL, oR, wl, wr); oL += wl * wet; oR += wr * wet;
            }
            l[i] += softCeil(oL); r[i] += softCeil(oR);
        }
        // телеметрия новейшего голоса (для UI): стадия, прогресс, частота, h+ / hx, разделение орбиты, амплитуда
        const V* nv = nullptr; for (auto& x : vs) if (x.on && (!nv || x.age > nv->age)) nv = &x;
        if (nv) {
            const float t = (float)nv->t; tele[GSX_T_STAGE] = t < nv->tm ? (float)GS_INSPIRAL : (nv->lastW < 0.999f ? (float)GS_MERGER : (float)GS_RINGDOWN);
            tele[GSX_T_PROG] = clampf(t / nv->tm, 0.f, 1.f); tele[GSX_T_FREQ] = nv->lastF / nv->fp; tele[GSX_T_HP] = nv->lastHp; tele[GSX_T_HX] = nv->lastHx;
            tele[GSX_T_SEP] = std::pow(std::max(nv->lastF / nv->fp, 1e-3f), -2.f / 3.f); tele[GSX_T_AMP] = nv->lastA;
        }
        if (any) tailLeft = (long)(space * 4.f * SR); else tailLeft -= n;
        if (!any && tailLeft <= 0) { rv.reset(); std::fill(chL.begin(), chL.end(), 0.f); std::fill(chR.begin(), chR.end(), 0.f); }
    }
};

}  // namespace mdaw
