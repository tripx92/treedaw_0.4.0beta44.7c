// GravSynth (type 13): физика чирпа (C1 на слиянии), частоты QNM, амплитуда ~ f^(2/3), Sub-thump, Space/Drone, границы уровня, интеграция в движок.
#include "Engine.h"
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
using namespace mdaw;
static int fails = 0;
#define CK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)

static void setP(GravSynth& g, float mc, float spin, float ring, float space, float sub, float drive, float filt, float bell) {
    g.p[0] = mc; g.p[1] = spin; g.p[2] = ring; g.p[3] = space; g.p[4] = sub; g.p[5] = drive; g.p[6] = filt; g.p[7] = bell;
}
static void render(GravSynth& g, std::vector<float>& L, std::vector<float>& R, int frames, int offAt = -1, int note = -1) {
    L.assign(frames, 0.f); R.assign(frames, 0.f);
    for (int pos = 0; pos < frames; pos += 256) {
        const int n = std::min(256, frames - pos);
        if (offAt >= pos && offAt < pos + n && note >= 0) g.noteOff(note);
        g.render(L.data() + pos, R.data() + pos, n, 120.0);
    }
}
static float zc(const std::vector<float>& s, int a, int b) { int c = 0; for (int i = a + 1; i < b; i++) if (s[i - 1] <= 0 && s[i] > 0) c++; return c * (float)SR / (float)(b - a); }
static float rms(const std::vector<float>& s, int a, int b) { double q = 0; for (int i = a; i < b; i++) q += (double)s[i] * s[i]; return (float)std::sqrt(q / std::max(1, b - a)); }
static float peak(const std::vector<float>& s) { float m = 0; for (float x : s) m = std::max(m, std::fabs(x)); return m; }
static bool finite(const std::vector<float>& s) { for (float x : s) if (!std::isfinite(x)) return false; return true; }
static float binMag(const std::vector<float>& s, int a, int n, float f) { double re = 0, im = 0; for (int i = 0; i < n; i++) { double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / n), ph = 2 * M_PI * f * (a + i) / SR; re += w * s[a + i] * std::cos(ph); im += w * s[a + i] * std::sin(ph); } return (float)std::sqrt(re * re + im * im) / n; }

int main() {
    // 1) формула чирпа: границы, монотонность, df/dt = 0 при t = t_m (C1 со стороны ringdown), рост ускоряется
    { const float tm = 0.5f, fs = 55.f, fp = 220.f;
      CK(std::fabs(GravSynth::chirpFreq(0.f, tm, fs, fp) - fs) < 0.01f, "chirp starts at f_start");
      CK(std::fabs(GravSynth::chirpFreq(tm, tm, fs, fp) - fp) < 0.01f, "chirp reaches f_peak at merger");
      bool mono = true; float prev = 0; for (int i = 0; i <= 1000; i++) { const float f = GravSynth::chirpFreq(tm * i / 1000.f, tm, fs, fp); if (f < prev - 1e-4f) mono = false; prev = f; }
      CK(mono, "chirp is monotonic");
      const float h = 1e-4f, s0 = (GravSynth::chirpFreq(tm - h, tm, fs, fp) - GravSynth::chirpFreq(tm - 2 * h, tm, fs, fp)) / h;
      const float sMid = (GravSynth::chirpFreq(0.5f * tm + h, tm, fs, fp) - GravSynth::chirpFreq(0.5f * tm, tm, fs, fp)) / h;
      printf("slope near merger %.1f Hz/s, mid %.1f Hz/s\n", s0, sMid); CK(std::fabs(s0) < 0.35f * sMid + 1.f, "df/dt -> 0 at merger (C1 join)");
      // закон 3/8: вдали от слияния f_p - f ~ u^(3/8): отношение при u и 8u
      const float d1 = fp - GravSynth::chirpFreq(tm * (1.f - 0.6f), tm, fs, fp), d2 = fp - GravSynth::chirpFreq(tm * (1.f - 0.2f), tm, fs, fp);   // u = 0.6 и 0.2 (выше шва u0 = 0.1)
      const float expo = std::log(d1 / d2) / std::log(3.f); printf("effective exponent %.3f (want 0.375)\n", std::fabs(expo)); CK(std::fabs(std::fabs(expo) - 0.375f) < 0.01f, "post-Newtonian 3/8 law (u >= 0.1)");
      // C1 на стыке закона и шва (u0 = 0.1): значение и наклон непрерывны
      const float tj = tm * 0.9f, dd = 1e-5f, fl = GravSynth::chirpFreq(tj - dd, tm, fs, fp), fr = GravSynth::chirpFreq(tj + dd, tm, fs, fp), f0 = GravSynth::chirpFreq(tj, tm, fs, fp);
      const float sl = (f0 - fl) / dd, sr = (fr - f0) / dd; printf("seam slopes %.2f / %.2f\n", sl, sr); CK(std::fabs(f0 - fl) < 0.05f && std::fabs(sl - sr) < 0.03f * std::fabs(sl), "C1 seam between 3/8 law and merger ease");
    }
    // 2) QNM Керра: частоты, добротность, обертоны
    { auto a = GravSynth::qnm(220.f, 0.f, 0.5f, 0.f), b = GravSynth::qnm(220.f, 1.f, 0.5f, 0.f);
      printf("QNM a=0: %.1f %.1f %.1f Hz tau %.3f   a=.998: %.1f %.1f %.1f Hz tau %.3f\n", a.f[0], a.f[1], a.f[2], a.tau[0], b.f[0], b.f[1], b.f[2], b.tau[0]);
      CK(std::fabs(a.f[0] - 220.f) < 0.5f, "spin 0: f220 = f_peak"); CK(std::fabs(b.f[0] / 220.f - std::exp2(7.f / 12.f)) < 0.01f, "spin max: +7 semitones");
      CK(a.f[1] / a.f[0] > 1.4f && a.f[1] / a.f[0] < 1.8f, "l=3,m=3 mode ratio (a=0)"); CK(b.f[1] / b.f[0] > 1.3f && b.f[1] / b.f[0] < 1.6f, "l=3,m=3 mode ratio (a->1)");
      CK(a.f[2] < a.f[0] && b.f[2] < b.f[0], "l=2,m=1 below fundamental"); CK(b.tau[0] > a.tau[0] * 1.5f, "higher spin = longer ring (higher Q)");
      CK(b.amp[1] > a.amp[1] && b.amp[2] > a.amp[2], "overtones grow with spin");
      auto s = GravSynth::qnm(220.f, 0.5f, 1.f, 0.f), s0 = GravSynth::qnm(220.f, 0.5f, 0.f, 0.f), sp = GravSynth::qnm(220.f, 0.5f, 0.5f, 1.f), sn = GravSynth::qnm(220.f, 0.5f, 0.5f, 0.f);
      CK(s.tau[0] > s0.tau[0] * 20.f, "Ringdown control stretches decay"); CK(sp.tau[0] > sn.tau[0] * 10.f, "Space/Drone stretches QNM tails"); }
    // 3) рендер голой физики (без drive/sub/bell/filter/space): частота инспирала и ringdown, рост амплитуды, отсутствие щелчка на слиянии
    { GravSynth g; setP(g, 0.5f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f); g.p[8] = 0.f; g.p[10] = 1.f; g.p[12] = 0.7f; g.setExt(GSX_START, 0.667f);
      const float fp = midiToHz(57.f), tm = expMap(0.5f, 0.10f, 3.0f);   // mc = .5, Inspiral Time = .5 (x1)
      std::vector<float> L, R; const int N = (int)(1.6f * SR); g.noteOn(57, 1.f); render(g, L, R, N);
      CK(finite(L) && finite(R), "finite"); const int im = (int)(tm * SR);
      const float fEarly = zc(L, (int)(0.04f * SR), (int)(0.14f * SR)), fLate = zc(L, im - (int)(0.04f * SR), im - (int)(0.005f * SR)), fRing = zc(L, im + (int)(0.15f * SR), im + (int)(0.45f * SR));
      printf("tm %.3f fp %.1f: early %.1f, pre-merger %.1f, ringdown %.1f Hz\n", tm, fp, fEarly, fLate, fRing);
      CK(fEarly > 40.f && fEarly < fLate * 0.8f, "inspiral frequency rises"); CK(fLate > fp * 0.75f && fLate < fp * 1.1f, "frequency approaches f_peak at merger");
      CK(std::fabs(fRing - fp) < fp * 0.1f, "ringdown at f_qnm (spin 0 => f_peak)");
      const float aE = rms(L, (int)(0.04f * SR), (int)(0.12f * SR)), aL = rms(L, im - (int)(0.04f * SR), im - (int)(0.005f * SR)); printf("rms early %.4f late %.4f\n", aE, aL);
      CK(aL > aE * 1.4f, "amplitude grows with f^(2/3)");
      float d2max = 0; for (int i = im - (int)(0.006f * SR); i < im + (int)(0.006f * SR); i++) d2max = std::max(d2max, std::fabs(L[i + 1] - 2 * L[i] + L[i - 1]));
      printf("merger max |d2| %.5f\n", d2max); CK(d2max < 0.02f, "no click at merger (C1 join)");
      CK(rms(L, im + (int)(1.2f * SR), N) < rms(L, im + (int)(0.1f * SR), im + (int)(0.3f * SR)) * 0.6f, "ringdown decays"); }
    // 4) Chirp Mass: больше масса - быстрее слияние
    { float t[2];
      for (int k = 0; k < 2; k++) { GravSynth g; setP(g, k ? 0.9f : 0.2f, 0.3f, 0.2f, 0.f, 0.f, 0.f, 0.f, 0.f); std::vector<float> L, R; g.noteOn(57, 1.f); render(g, L, R, SR * 4);
        int pk = 0; float m = 0; for (int i = 0; i + 480 < (int)L.size(); i += 480) { float r = rms(L, i, i + 480); if (r > m) { m = r; pk = i; } } t[k] = (float)pk / SR; }
      printf("peak at %.2f s (light) vs %.2f s (heavy)\n", t[0], t[1]); CK(t[1] < t[0] * 0.6f, "Chirp Mass speeds up the inspiral"); }
    // 5) Merger Sub: энергия на f_p/2 после слияния
    { float m[2];
      for (int k = 0; k < 2; k++) { GravSynth g; setP(g, 0.7f, 0.2f, 0.f, 0.f, k ? 1.f : 0.f, 0.f, 0.f, 0.f); const float fp = midiToHz(45.f); const float tm = expMap(0.3f, 0.1f, 3.f);
        std::vector<float> L, R; g.noteOn(45, 1.f); render(g, L, R, SR * 2); const int a = (int)((tm + 0.03f) * SR); m[k] = binMag(L, a, 8192, fp * 0.5f * 1.1f) + binMag(L, a, 8192, fp * 0.5f); }
      printf("sub energy %.5f -> %.5f\n", m[0], m[1]); CK(m[1] > m[0] * 3.f && m[1] > 0.002f, "Merger Sub adds a sub-harmonic thump"); }
    // 6) Space/Drone: стерео-декорреляция, дроун держится при Sustain, хвост; без Space - тишина после Release
    { float corr[2], tailRms[2], droneRms[2];
      for (int k = 0; k < 2; k++) { GravSynth g; setP(g, 0.7f, 0.5f, 0.4f, k ? 1.f : 0.f, 0.f, 0.1f, 0.f, 0.f); g.p[11] = 0.1f;
        std::vector<float> L, R; g.noteOn(48, 1.f); const int off = SR * 4; render(g, L, R, SR * 7, off, 48);
        double lr = 0, ll = 0, rr = 0; for (int i = (int)(SR * 0.7); i < (int)(SR * 1.4); i++) { lr += (double)L[i] * R[i]; ll += (double)L[i] * L[i]; rr += (double)R[i] * R[i]; }
        corr[k] = (float)(lr / std::sqrt(ll * rr + 1e-12)); droneRms[k] = rms(L, SR * 3, SR * 4); tailRms[k] = rms(L, off + SR / 2, off + SR); CK(finite(L) && finite(R), "space finite"); }
      printf("L/R corr %.3f -> %.3f, sustained rms %.4f -> %.4f, tail %.6f -> %.6f\n", corr[0], corr[1], droneRms[0], droneRms[1], tailRms[0], tailRms[1]);
      CK(corr[0] > 0.98f, "no Space: mono-compatible"); CK(corr[1] < 0.95f, "Space decorrelates L/R"); CK(droneRms[1] > 0.02f && droneRms[1] > droneRms[0] * 3.f, "Space/Drone sustains a pad after the merger");
      CK(tailRms[0] < 1e-4f && tailRms[1] > 1e-4f, "reverb tail only with Space"); }
    // 7) границы уровня и конечность на экстремальных параметрах (случайный перебор), полифония, allOff
    { uint32_t s = 12345; auto rnd = [&]() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) / 16777216.f; };
      float worst = 0; bool ok = true;
      for (int it = 0; it < 60; it++) { GravSynth g; for (int i = 0; i < 16; i++) g.p[i] = (it & 1) ? (rnd() > 0.5f ? 1.f : 0.f) : rnd(); g.p[12] = std::min(g.p[12], 0.75f);
        std::vector<float> L, R; const int note = 24 + (int)(rnd() * 80); g.noteOn(note, 0.3f + 0.7f * rnd()); g.noteOn(note + 7, 1.f); g.noteOn(note + 12, 1.f);
        render(g, L, R, SR * 2 + 777, SR, note); ok = ok && finite(L) && finite(R); worst = std::max({worst, peak(L), peak(R)}); }
      printf("random params: finite=%d worst peak %.3f\n", (int)ok, worst); CK(ok, "no NaN/Inf over random parameter sets"); CK(worst <= 1.0001f, "output never exceeds 0 dBFS over random parameter sets");
      GravSynth g; std::vector<float> L, R; for (int i = 0; i < 12; i++) g.noteOn(40 + i, 1.f); render(g, L, R, 4800); CK(finite(L) && rms(L, 2000, 4800) > 0.001f, "polyphony steals voices without glitches");
      g.allOff(); render(g, L, R, 9600); CK(rms(L, 4800, 9600) < 1e-4f, "allOff silences"); }
    // 8) детерминизм
    { std::vector<float> a, b, r; for (int k = 0; k < 2; k++) { GravSynth g; setP(g, 0.6f, 0.7f, 0.6f, 0.4f, 0.5f, 0.5f, 0.3f, 0.4f); g.noteOn(50, 0.9f); render(g, k ? b : a, r, SR); }
      bool same = true; for (size_t i = 0; i < a.size(); i++) if (a[i] != b[i]) same = false; CK(same, "deterministic render"); }
    // 9) интеграция: тип 13 в движке, параметры через OP_INST_SET, телеметрия
    { CK(INST_COUNT == 14, "INST_COUNT"); std::unique_ptr<Instrument> in(makeInstrument(13)); CK(in && in->type == 13, "makeInstrument(13)");
      auto ep = std::make_unique<Engine>(); Engine& e = *ep; std::vector<float> o(1024);
      e.cmd(OP_TRK_CREATE, 0, TT_INST, -1, 0, 0); e.process(o.data(), 512, nullptr, 0); e.setInstrument(0, 13); e.process(o.data(), 512, nullptr, 0);
      e.cmd(OP_INST_SET, 0, 0, 0, 0.9f, 0); e.cmd(OP_NOTE_ON, 0, 48, 110, 0, 0); float pk = 0; for (int i = 0; i < 40; i++) { e.process(o.data(), 512, nullptr, 0); for (float x : o) pk = std::max(pk, std::fabs(x)); }
      printf("engine peak %.3f\n", pk); CK(pk > 0.02f && pk <= 1.5f && std::isfinite(pk), "GravSynth audible through the engine"); }
    // 10) телеметрия: стадии INSPIRAL -> MERGER -> RINGDOWN
    { GravSynth g; setP(g, 0.5f, 0.5f, 0.5f, 0.f, 0.f, 0.f, 0.f, 0.f); std::vector<float> L, R; g.noteOn(57, 1.f); const float tm = expMap(0.5f, 0.1f, 3.f);
      render(g, L, R, (int)(0.3f * tm * SR)); const float s1 = g.getExt(GSX_T_STAGE), f1 = g.getExt(GSX_T_FREQ);
      render(g, L, R, (int)(0.7f * tm * SR) + (int)(0.5f * SR)); const float s3 = g.getExt(GSX_T_STAGE);
      printf("stages %.0f -> %.0f, f/fp early %.2f\n", s1, s3, f1); CK(s1 == (float)GS_INSPIRAL && s3 == (float)GS_RINGDOWN && f1 < 0.7f, "telemetry reports stage and frequency"); }
    printf(fails ? "FAILED %d\n" : "ALL OK\n", fails); return fails ? 1 : 0;
}
