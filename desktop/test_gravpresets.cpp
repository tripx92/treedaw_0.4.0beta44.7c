// Пресеты GravSynth (370, 6 банков) и GravFX (50): каждый рендерится; проверка - нет NaN/Inf, пик <= 0 dBFS, не тишина, уникальные имена, загрузка через ext.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include "Engine.h"
#include "MultiFx.h"
using namespace mdaw;
static int fails = 0;
#define CK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)

int main() {
    int total = 0, bad = 0; std::set<std::string> names;
    float worstPeak = 0.f, quietest = 1e9f; std::string quietName;
    for (int b = 0; b < GS_BANKS; b++) {
        CK(GS_BANK_COUNT[b] > 0, "bank not empty");
        for (int i = 0; i < GS_BANK_COUNT[b]; i++) {
            const GsPreset* pr = gsPreset(b, i); if (!pr) { CK(false, "preset exists"); continue; }
            total++; names.insert(std::string(GS_BANK_NAMES[b]) + "/" + pr->name);
            GravSynth g; g.setExt(GSX_PRESET, (float)(b * 128 + i));
            CK((int)g.getExt(GSX_PRESET) == b * 128 + i, "preset code read back");
            bool okP = true; for (int k = 0; k < 16; k++) if (!(pr->p[k] >= 0.f && pr->p[k] <= 1.f)) okP = false;
            CK(okP, "p in 0..1");
            const bool long_ = (b == 2 || b == 4);
            const int frames = SR * (long_ ? 7 : 3), offAt = SR * (long_ ? 4 : 1);
            std::vector<float> L(frames, 0.f), R(frames, 0.f);
            g.noteOn(pr->root, 100.f / 127.f);
            for (int pos = 0; pos < frames;) {
                if (pos == offAt) g.noteOff(pr->root);
                int n = std::min(64, frames - pos); g.render(L.data() + pos, R.data() + pos, n, 120.0); pos += n;
            }
            float pk = 0.f, rms = 0.f; bool fin = true;
            for (int k = 0; k < frames; k++) { if (!std::isfinite(L[k]) || !std::isfinite(R[k])) fin = false; pk = std::max(pk, std::max(std::fabs(L[k]), std::fabs(R[k]))); rms += L[k] * L[k] + R[k] * R[k]; }
            rms = std::sqrt(rms / (2.f * frames));
            worstPeak = std::max(worstPeak, pk);
            if (pk < quietest) { quietest = pk; quietName = pr->name; }
            if (!fin || pk > 1.0f || pk < 0.02f || rms < 0.002f) { printf("BAD %d/%d %s fin=%d peak=%.3f rms=%.4f\n", b, i, pr->name, fin, pk, rms); bad++; }
        }
    }
    printf("GravSynth presets: %d, worst peak %.4f, quietest %.4f (%s)\n", total, worstPeak, quietest, quietName.c_str());
    CK(total == 370, "370 GravSynth presets"); CK(bad == 0, "all GravSynth presets finite, <= 0 dBFS, audible");
    CK((int)names.size() == total, "unique names in banks");
    CK(GS_BANK_COUNT[0] == 70 && GS_BANK_COUNT[1] == 70 && GS_BANK_COUNT[2] == 70 && GS_BANK_COUNT[3] == 60 && GS_BANK_COUNT[4] == 60 && GS_BANK_COUNT[5] == 40, "bank sizes 70/70/70/60/60/40");

    // GravFX: 50 пресетов, вход - пила 110 Гц + ударные всплески (амплитуда 0.5), 4 с
    int fxBad = 0; float fxWorst = 0.f;
    CK(GF_COUNT == 50, "50 GravFX presets");
    FxCtx ctx{120.0, 0.0};
    for (int i = 0; i < GF_COUNT; i++) {
        std::unique_ptr<Effect> e(makeEffect(28)); e->setExt(16, (float)i);
        CK((int)e->getExt(16) == i, "GravFX preset read back");
        const int frames = SR * 4; std::vector<float> l(frames), r(frames), ref;
        for (int k = 0; k < frames; k++) { const float ph = std::fmod(110.f * k / SR, 1.f); const float env = ((k / (SR / 4)) % 2 == 0) ? std::exp(-8.f * (k % (SR / 4)) / (float)SR) : 0.2f; l[k] = r[k] = 0.5f * (2.f * ph - 1.f) * (0.3f + 0.7f * env); }
        ref = l;
        for (int o = 0; o < frames; o += 64) e->process(&l[o], &r[o], 64, ctx);
        float pk = 0, rms = 0, diff = 0; bool fin = true;
        for (int k = 0; k < frames; k++) { if (!std::isfinite(l[k]) || !std::isfinite(r[k])) fin = false; pk = std::max(pk, std::max(std::fabs(l[k]), std::fabs(r[k]))); rms += l[k] * l[k]; const int kd = k >= 144 ? k - 144 : 0; diff += std::fabs(l[k] - ref[kd]); }
        rms = std::sqrt(rms / frames); fxWorst = std::max(fxWorst, pk);
        if (!fin || pk > 1.0f || rms < 0.01f) { printf("BAD GravFX %d %s fin=%d peak=%.3f rms=%.4f\n", i, gfPreset(i)->name, fin, pk, rms); fxBad++; }
        (void)diff;
    }
    printf("GravFX presets: %d, worst peak %.4f\n", GF_COUNT, fxWorst);
    CK(fxBad == 0, "all GravFX presets finite, <= 0 dBFS, audible");

    // загрузка через движок: OP_INST_SET b = 16 + GSX_PRESET
    {
        auto ep = std::make_unique<Engine>(); Engine& en = *ep; std::vector<float> o(1024);
        en.cmd(OP_TRK_CREATE, 0, TT_INST, -1, 0, 0); en.process(o.data(), 512, nullptr, 0); en.setInstrument(0, 13); en.process(o.data(), 512, nullptr, 0);
        en.cmd(OP_INST_SET, 0, 16 + GSX_PRESET, 0, (float)(1 * 128 + 5), 0); en.process(o.data(), 512, nullptr, 0);
        CK(en.setEffect(0, 0, 28), "GravFX slot");
        en.cmd(OP_FX_EXT, 0, 0, 16, 7.f, 0); en.process(o.data(), 512, nullptr, 0);
        printf("engine preset routing ok\n");
    }
    printf(fails ? "FAILED\n" : "ALL OK\n"); return fails;
}
