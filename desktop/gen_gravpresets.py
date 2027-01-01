#!/usr/bin/env python3
"""Генератор банков пресетов GravSynth (370) и GravFX (50): app/src/main/cpp/GravPresets.h. Детерминированный: результат зависит только от этого файла.
Запуск из корня репозитория:  python3 desktop/gen_gravpresets.py
Параметры задаются в физических единицах (q, спин, секунды) и переводятся в нормализованные 0..1 по тем же формулам, что в GravSynth.h / GravFx.h."""
import math, os, sys

def inv_exp(x, lo, hi): return min(1.0, max(0.0, math.log(x / lo) / math.log(hi / lo)))
def clamp(x, a=0.0, b=1.0): return min(b, max(a, x))
GOLD = 0.6180339887498949
def jit(i, k): return (i * GOLD * (k + 1) + 0.137 * k) % 1.0   # низкодисперсная последовательность 0..1

D = dict(q=0.8, a=0.6, ring=0.35, space=0.0, sub=0.25, drive=0.3, filt=0.0, bell=0.0, atk=0.004, dec=1.2, sus=0.8, rel=0.5, gain=0.7, T=0.5, anchor=0, root=48)

def pvec(d):
    """физические значения -> p[0..15] (0 Chirp Mass/q, 1 Spin, 2 Ringdown, 3 Space, 4 Sub, 5 Drive, 6 Filter, 7 Bell, 8 A, 9 D, 10 S, 11 R, 12 Gain, 13 Bank, 14 Preset, 15 T)"""
    return [inv_exp(clamp(d['q'], 0.02, 1.0), 0.02, 1.0), clamp(d['a'] / 0.998), clamp(d['ring']), clamp(d['space']), clamp(d['sub']), clamp(d['drive']), clamp(d['filt']),
            clamp(d['bell']), inv_exp(clamp(d['atk'], 0.0008, 2.0), 0.0008, 2.0), inv_exp(clamp(d['dec'], 0.02, 6.0), 0.02, 6.0), clamp(d['sus']),
            inv_exp(clamp(d['rel'], 0.02, 8.0), 0.02, 8.0), clamp(d['gain']), 0.0, 0.0, inv_exp(clamp(d['T'], 0.15, 8.0), 0.15, 8.0)]

def build(base, archs, variants):
    out = []
    for ai, (an, ad) in enumerate(archs):
        for vi, (vn, vd) in enumerate(variants):
            d = dict(D); d.update(base); d.update(ad)
            for k, v in vd.items():
                if k.endswith('*'): d[k[:-1]] *= v
                elif k.endswith('+'): d[k[:-1]] += v
                else: d[k] = v
            # детерминированное микро-разнообразие (+-) чтобы пресеты одного варианта не совпадали
            j = jit(ai * 13 + vi, 1) - 0.5
            d['a'] = clamp(d['a'] + 0.06 * j, 0.0, 0.998); d['drive'] = clamp(d['drive'] + 0.08 * j)
            out.append((f"{an} - {vn}", d))
    return out

def drop(**kw): return kw

# ------------------------------------------------------------------ банки
BANKS = []
BANKS.append(("Binary Mergers", build(dict(root=48, anchor=0, sus=0.85, dec=1.5, rel=0.9, gain=0.72, sub=0.3, drive=0.35), [
    ("Equal Mass", drop(q=1.0, a=0.69)), ("GW150914", drop(q=0.8, a=0.67, drive=0.4)), ("Heavy Spinner", drop(q=1.0, a=0.95, ring=0.5)),
    ("Low Spin", drop(q=0.9, a=0.10, ring=0.3)), ("Mass Ratio 1:3", drop(q=0.33, a=0.6, sub=0.35)), ("Mass Ratio 1:10", drop(q=0.10, a=0.5, sub=0.4)),
    ("Extreme Ratio", drop(q=0.03, a=0.7, ring=0.55)), ("Kicked Remnant", drop(q=0.5, a=0.3, drive=0.5)), ("Stellar Pair", drop(q=0.95, a=0.7, root=60, ring=0.4)),
    ("Start Anchor", drop(q=0.85, a=0.65, anchor=1, root=36, T=1.0)),
], [
    ("Snap", drop(T=0.3, dec=0.8)), ("Quick", drop(T=0.6)), ("Swift", drop(T=1.0)), ("Long", drop(T=2.0, ring=0.45)), ("Slow", drop(T=3.5, ring=0.5, space=0.15)),
    ("Epic", drop(T=5.5, ring=0.55, space=0.25, rel=1.5)), ("Eternal", drop(T=8.0, ring=0.6, space=0.4, rel=2.5)),
])))
BANKS.append(("Event Horizon Bass", build(dict(root=24, anchor=0, sus=0.92, dec=2.0, rel=0.35, gain=0.75, sub=0.6, drive=0.5, T=0.25, ring=0.75, q=1.0, a=0.6, atk=0.002), [
    ("Horizon Sub", drop()), ("Singularity", drop(sub=0.85, drive=0.35, a=0.3)), ("Schwarzschild", drop(a=0.0, q=1.0, drive=0.3)), ("Kerr Drive", drop(a=0.95, drive=0.7)),
    ("Tidal Lock", drop(q=0.5, T=0.18, drive=0.45)), ("Accretion", drop(q=0.7, drive=0.8, filt=0.4)), ("Photon Ring", drop(bell=0.3, drive=0.4, root=28)),
    ("Neutron Growl", drop(q=0.3, drive=0.85, filt=0.55, sub=0.5)), ("Redshift", drop(T=0.6, q=0.6, root=26)), ("Hawking", drop(a=0.5, drive=0.25, space=0.1, sub=0.7)),
], [
    ("Clean", drop(drive=0.15)), ("Warm", drop(drive=0.3, filt=0.15)), ("Gritty", drop(drive=0.65)), ("Heavy", drop(sub=0.8, drive=0.55)),
    ("Vicious", drop(drive=0.9, filt=0.5, ring=0.6)), ("Wide", drop(space=0.2, drive=0.4)), ("Tight", drop(dec=0.5, rel=0.12, ring=0.4)),
])))
BANKS.append(("Cosmic Drones & Pads", build(dict(root=36, anchor=0, atk=0.9, dec=4.0, sus=1.0, rel=4.5, gain=0.62, space=0.7, sub=0.1, drive=0.15, ring=0.8, T=5.0, q=0.9, a=0.6), [
    ("Orbital Choir", drop(q=1.0, bell=0.35)), ("Event Bloom", drop(q=0.7, atk=1.4)), ("Dark Matter", drop(a=0.2, sub=0.3, filt=0.3, root=30)), ("Gravity Well", drop(q=0.5, T=8.0, sub=0.3)),
    ("Cosmic Web", drop(bell=0.5, space=0.9)), ("Quasar Glass", drop(a=0.95, bell=0.4, root=48)), ("Neutron Lattice", drop(q=0.2, bell=0.3, root=42)),
    ("Pulsar Mist", drop(space=0.95, drive=0.05, root=55)), ("Tidal Ocean", drop(q=0.6, filt=0.25, atk=1.6)), ("Void Cathedral", drop(q=1.0, space=1.0, rel=6.0, root=28)),
], [
    ("Dark", drop(filt=0.35, drive=0.1)), ("Warm", drop(drive=0.25)), ("Glassy", drop(bell=0.45, drive=0.05)), ("Vast", drop(space=1.0, rel=6.5)),
    ("Frozen", drop(atk=1.9, dec=6.0, ring=0.9)), ("Shimmer", drop(bell=0.6, space=0.85)), ("Deep", drop(sub=0.4, root=24)),
])))
BANKS.append(("Spacetime Leads & Plucks", build(dict(root=60, anchor=0, atk=0.002, dec=0.45, sus=0.55, rel=0.3, gain=0.7, T=0.22, ring=0.3, sub=0.05, drive=0.3, bell=0.25, q=0.8, a=0.7), [
    ("Chirp Lead", drop(T=0.35, sus=0.9, ring=0.5)), ("Merger Pluck", drop(dec=0.25, sus=0.0, T=0.18)), ("Ring Bell", drop(bell=0.7, ring=0.6, dec=1.5, sus=0.3)), ("Spin Saw", drop(a=0.98, drive=0.6, sus=0.9)),
    ("Photon Pluck", drop(q=0.4, dec=0.3, sus=0.0, filt=0.3)), ("Quasar Lead", drop(drive=0.55, sus=0.9, filt=0.2, T=0.3)), ("Lensing Arp", drop(T=0.16, dec=0.2, sus=0.0, root=67)),
    ("Doppler Lead", drop(T=0.6, sus=0.85, q=0.6)), ("Graviton Keys", drop(bell=0.55, dec=0.9, sus=0.2, drive=0.1)), ("Pulsar Stab", drop(T=0.15, dec=0.18, sus=0.0, drive=0.5, root=64)),
], [
    ("Tight", drop()), ("Bright", drop(bell=0.4, filt=0.0, drive=0.4)), ("Wide", drop(space=0.3)), ("Soft", drop(drive=0.1, atk=0.01, bell=0.15)),
    ("Hard", drop(drive=0.7, atk=0.001)), ("Air", drop(space=0.5, rel=1.2, bell=0.3)),
])))
BANKS.append(("Relativistic FX & Risers", build(dict(root=48, anchor=1, atk=0.3, dec=2.5, sus=0.85, rel=1.5, gain=0.66, T=4.0, ring=0.6, space=0.35, sub=0.25, drive=0.4, q=0.9, a=0.7), [
    ("Inspiral Riser", drop(atk=2.0, T=6.0, sus=1.0)), ("Chirp Sweep", drop(T=3.0, atk=0.05)), ("Doppler Fall", drop(T=2.0, root=72, atk=0.003, sus=0.0, dec=1.6)),
    ("Redshift Drop", drop(T=2.5, root=60, atk=0.003, sus=0.0, dec=2.2, sub=0.5)), ("Lensing Rise", drop(T=5.0, atk=1.5, bell=0.4, root=55)), ("Shockwave", drop(T=0.6, atk=0.001, dec=1.0, sus=0.0, drive=0.7, sub=0.7, root=36)),
    ("Merger Hit", drop(T=1.0, atk=0.001, sus=0.0, dec=1.4, sub=0.8, drive=0.6, root=40)), ("Ringdown Tail", drop(T=0.4, ring=1.0, atk=0.001, sus=0.0, dec=6.0, rel=6.0, space=0.7)),
    ("Spacetime Tear", drop(T=1.5, drive=0.9, filt=0.5, bell=0.5, root=64)), ("Sirens", drop(T=2.0, a=0.95, bell=0.3, root=72, atk=0.4)),
], [
    ("Short", drop(T=1.0)), ("Mid", drop(T=2.5)), ("Long", drop(T=5.0)), ("Huge", drop(T=8.0, space=0.6, rel=3.0)), ("Dark", drop(filt=0.4, root=36)), ("Bright", drop(bell=0.4, root=72)),
])))
BANKS.append(("Gravitational Percussion", build(dict(root=36, anchor=0, atk=0.001, dec=0.25, sus=0.0, rel=0.12, gain=0.78, T=0.16, ring=0.25, sub=0.7, drive=0.55, q=1.0, a=0.5), [
    ("Horizon Kick", drop(root=33, sub=0.9, dec=0.35)), ("Merger Snare", drop(root=52, q=0.6, drive=0.7, bell=0.2, sub=0.2, T=0.18)), ("Neutron Tom", drop(root=43, dec=0.4, sub=0.5)),
    ("Quasar Hat", drop(root=84, T=0.15, dec=0.06, drive=0.8, sub=0.0, ring=0.05, filt=0.0)), ("Pulsar Clap", drop(root=62, T=0.2, dec=0.12, drive=0.85, q=0.3, sub=0.1)),
    ("Graviton Rim", drop(root=70, T=0.15, dec=0.05, bell=0.5, sub=0.0, drive=0.4)), ("Tidal Crash", drop(root=76, T=0.3, dec=1.2, ring=0.7, drive=0.6, space=0.4, sub=0.0)), ("Singularity Boom", drop(root=28, sub=1.0, dec=0.9, T=0.25, drive=0.5)),
], [
    ("Tight", drop(dec=0.6, ring=0.6)), ("Punch", drop(drive=0.4, sub=0.5)), ("Boom", drop(dec=1.6, ring=1.5)), ("Crunch", drop(drive=0.95)), ("Air", drop(space=0.35, bell=0.3)),
])))
# ----- значения-множители: ring/dec/etc с '*' не используются выше; (зарезервировано для будущих банков)

# ------------------------------------------------------------------ GravFX: p[0..7] = Mode, Mass, Chirp Time, Depth, Polarization, Resonance, Threshold, Mix; q, edge-on
def fx(mode, fring, T, depth, pol, res, thr, mix, q=0.8, edge=0.0):
    return dict(p=[mode, inv_exp(fring, 40.0, 1500.0), inv_exp(T, 0.1, 8.0), depth, pol, res, thr, mix], q=q, edge=edge)
FXB = []
FA = [("Doppler Bloom", dict(mode=0.0, fring=220, T=1.5, depth=0.35, res=0.0, mix=0.55)), ("Interferometer", dict(mode=0.0, fring=120, T=2.5, depth=0.22, res=0.2, mix=0.6)),
      ("Kick Trigger", dict(mode=1.0, fring=90, T=0.4, depth=0.3, res=0.0, thr=0.45, mix=0.8)), ("Snare Tear", dict(mode=1.0, fring=600, T=0.25, depth=0.4, res=0.1, thr=0.5, mix=0.85)),
      ("Pulsar Cavity", dict(mode=0.0, fring=300, T=0.8, depth=0.15, res=0.7, mix=0.5)), ("Polarized Sweep", dict(mode=0.0, fring=400, T=3.0, depth=0.3, res=0.1, mix=0.6, pol=0.5)),
      ("Edge-On Shimmer", dict(mode=0.0, fring=700, T=2.0, depth=0.2, res=0.3, mix=0.5, edge=1.0)), ("Lensing Vocal", dict(mode=1.0, fring=260, T=0.7, depth=0.18, res=0.15, thr=0.4, mix=0.6, q=0.4)),
      ("Tidal Wobble", dict(mode=0.0, fring=60, T=4.0, depth=0.5, res=0.0, mix=0.7)), ("Ring Cavity", dict(mode=1.0, fring=440, T=1.0, depth=0.12, res=0.8, thr=0.5, mix=0.55))]
FV = [("Subtle", dict(mix=0.35, depth_m=0.7)), ("Medium", dict()), ("Deep", dict(depth_m=1.5, mix_m=1.15)), ("Fast", dict(T_m=0.5)), ("Slow", dict(T_m=2.0, depth_m=1.1))]
for ai, (an, ad) in enumerate(FA):
    for vi, (vn, vd) in enumerate(FV):
        d = dict(mode=0.0, fring=200, T=1.0, depth=0.3, pol=0.0, res=0.0, thr=0.5, mix=0.6, q=0.8, edge=0.0); d.update(ad)
        if 'mix' in vd: d['mix'] = vd['mix']
        d['depth'] = clamp(d['depth'] * vd.get('depth_m', 1.0)); d['T'] = clamp(d['T'] * vd.get('T_m', 1.0), 0.1, 8.0); d['mix'] = clamp(d['mix'] * vd.get('mix_m', 1.0))
        FXB.append((f"{an} - {vn}", fx(d['mode'], d['fring'], d['T'], d['depth'], d['pol'], d['res'], d['thr'], d['mix'], d['q'], d['edge'])))

def load_gain():
    g = {}
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'gravpresets_gain.csv')
    if os.path.exists(p):
        for l in open(p):
            l = l.strip()
            if l and not l.startswith('#'):
                b, i, v = l.split(','); g[(int(b), int(i))] = float(v)
    return g

def main():
    GAIN = load_gain()
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = os.path.join(root, 'app', 'src', 'main', 'cpp', 'GravPresets.h')
    L = ['// GravPresets.h - АВТОГЕНЕРАЦИЯ (desktop/gen_gravpresets.py). Не править руками.',
         '// 6 банков GravSynth (370 пресетов) + банк GravFX Processors (50 пресетов) = 420. Значения p[] нормализованы 0..1 (как параметры инструмента/эффекта).',
         '#pragma once', 'namespace mdaw {', 'struct GsPreset { const char* name; int root; int anchor; float p[16]; };',
         'struct GfPreset { const char* name; float p[8]; float q, edge; };', f'constexpr int GS_BANKS = {len(BANKS)};']
    names = ', '.join('"%s"' % b[0] for b in BANKS)
    L.append(f'static const char* const GS_BANK_NAMES[GS_BANKS] = {{{names}}};')
    L.append('static const char* const GF_BANK_NAME = "GravFX Processors";')
    counts = []
    for bi, (bn, lst) in enumerate(BANKS):
        assert len(set(n for n, _ in lst)) == len(lst), 'duplicate names in ' + bn
        counts.append(len(lst)); L.append(f'static const GsPreset GS_BANK{bi}[{len(lst)}] = {{')
        for pi, (n, d) in enumerate(lst):
            p = pvec(d); p[12] = GAIN.get((bi, pi), p[12]); p[13] = bi / max(1, len(BANKS) - 1); p[14] = pi / max(1, len(lst) - 1)
            L.append('  {"%s", %d, %d, {%s}},' % (n, d['root'], d['anchor'], ', '.join('%.5ff' % x for x in p)))
        L.append('};')
    L.append('constexpr int GS_BANK_COUNT[GS_BANKS] = {%s};' % ', '.join(map(str, counts)))
    L.append('static const GsPreset* const GS_BANK_PTR[GS_BANKS] = {%s};' % ', '.join(f'GS_BANK{i}' for i in range(len(BANKS))))
    L.append('inline const GsPreset* gsPreset(int bank, int idx) { if (bank < 0 || bank >= GS_BANKS || idx < 0 || idx >= GS_BANK_COUNT[bank]) return nullptr; return &GS_BANK_PTR[bank][idx]; }')
    assert len(set(n for n, _ in FXB)) == len(FXB)
    L.append(f'constexpr int GF_COUNT = {len(FXB)};'); L.append(f'static const GfPreset GF_PRESETS[{len(FXB)}] = {{')
    for n, d in FXB: L.append('  {"%s", {%s}, %.3ff, %.3ff},' % (n, ', '.join('%.5ff' % x for x in d['p']), d['q'], d['edge']))
    L.append('};'); L.append('inline const GfPreset* gfPreset(int idx) { return idx < 0 || idx >= GF_COUNT ? nullptr : &GF_PRESETS[idx]; }')
    L.append('}  // namespace mdaw'); open(out, 'w', encoding='utf-8').write('\n'.join(L) + '\n')
    kt = os.path.join(root, 'app', 'src', 'main', 'java', 'com', 'minidaw', 'app', 'GravPresetNames.kt')
    K = ['package com.minidaw.app', '', '/** АВТОГЕНЕРАЦИЯ (desktop/gen_gravpresets.py): имена банков и пресетов GravSynth / GravFX для UI. Порядок совпадает с GravPresets.h. */', 'object GravPresetNames {',
         '    val banks: List<String> = listOf(' + ', '.join('"%s"' % b[0] for b in BANKS) + ')']
    K.append('    val synth: List<List<String>> = listOf(')
    for bn, lst in BANKS: K.append('        listOf(' + ', '.join('"%s"' % n for n, _ in lst) + '),')
    K.append('    )'); K.append('    val roots: List<List<Int>> = listOf(')
    for bn, lst in BANKS: K.append('        listOf(' + ', '.join(str(d['root']) for _, d in lst) + '),')
    K.append('    )'); K.append('    const val FX_BANK = "GravFX Processors"')
    K.append('    val fx: List<String> = listOf(' + ', '.join('"%s"' % n for n, _ in FXB) + ')'); K.append('}')
    open(kt, 'w', encoding='utf-8').write('\n'.join(K) + '\n')
    print('synth', sum(counts), counts, 'fx', len(FXB), 'total', sum(counts) + len(FXB))
main()
