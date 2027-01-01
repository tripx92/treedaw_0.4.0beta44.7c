package com.minidaw.app

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.math.*

/** Расширенные параметры GravSynth (совпадают с enum GsExt / телеметрией в GravSynth.h). */
internal object Gs {
    const val EXT_ANCHOR = 0; const val EXT_PRESET = 2
    const val T_HEAD = 15; const val T_DT = 16; const val T_FRING = 17; const val T_MTOT = 18; const val T_ETA = 19
    const val RING0 = 100; const val RING_N = 96; const val RING_F = 5; const val WRAP = RING_N * 10000
    const val BANKS = 6
}

private const val TAU = 6.2831855f

internal fun UiState.loadGravPreset(t: TrackUi, code: Int) {
    setExt(t, Gs.EXT_PRESET, code.toFloat())
    scope.launch { delay(80); refreshTrack(t); refreshExt(t) }
}

internal fun UiState.loadGravFxPreset(t: TrackUi, slot: Int, idx: Int) {
    Native.c(Native.OP_FX_EXT, t.id, slot, 16, idx.toFloat())
    scope.launch { delay(80); refreshTrack(t) }
}

/** Текст значений ручек GravFX. */
internal fun gravFxText(i: Int, v: Float): String? {
    val us = java.util.Locale.US
    return when (i) {
        0 -> if (v >= 0.5f) "Trig" else "LFO"
        1 -> String.format(us, "%.0f Hz", 40f * (1500f / 40f).pow(v.coerceIn(0f, 1f)))
        2 -> String.format(us, "%.2f s", 0.1f * 80f.pow(v.coerceIn(0f, 1f)))
        3 -> String.format(us, "%.0f %%", v * 100f)
        4 -> String.format(us, "\u03C8 %.0f\u00B0", v * 90f)
        6 -> String.format(us, "%.0f dB", -48f + v * 42f)
        else -> String.format(us, "%.0f %%", v * 100f)
    }
}

/** Текст значений ручек GravSynth (физические единицы). */
internal fun gravInstText(i: Int, v: Float): String? {
    val us = java.util.Locale.US
    fun em(lo: Float, hi: Float) = lo * (hi / lo).pow(v.coerceIn(0f, 1f))
    return when (i) {
        0 -> String.format(us, "q %.2f", em(0.02f, 1f))
        1 -> String.format(us, "a* %.2f", v.coerceIn(0f, 1f) * 0.998f)
        2 -> String.format(us, "\u00D7%.0f", em(1f, 300f))
        8 -> em(0.0008f, 2f).let { if (it < 1f) String.format(us, "%.0f ms", it * 1000f) else String.format(us, "%.2f s", it) }
        9 -> String.format(us, "%.2f s", em(0.02f, 6f))
        11 -> String.format(us, "%.2f s", em(0.02f, 8f))
        12 -> String.format(us, "%.1f dB", 20f * log10((v * v * 2f).coerceAtLeast(1e-4f)))
        13 -> GravPresetNames.banks.getOrNull((v * (Gs.BANKS - 1)).roundToInt()) ?: "-"
        14 -> "#${(v * 69f).roundToInt() + 1}"
        15 -> String.format(us, "%.2f s", em(0.15f, 8f))
        else -> null
    }
}

// ----------------------------------------------------------------------------------------------------------------------------------------
// Телеметрия и визуальная модель
// ----------------------------------------------------------------------------------------------------------------------------------------

/** Состояние визуализации: опрос кольцевого буфера движка (lock-free), визуальная орбита, история для запаздывающего времени, следы чёрных дыр. */
internal class GravVis {
    companion object { const val HN = 512; const val NB = 56; const val TR = 110; const val R = 17f; const val VPROP = 8.5f }
    private val buf = FloatArray(Wt.N)
    var head = -1; var seen = 0; private var lastChange = 0L; private var lastNs = 0L
    var live = false
    // кадры кольца (старый -> новый)
    val fPh = FloatArray(Gs.RING_N); val fF = FloatArray(Gs.RING_N); val fA = FloatArray(Gs.RING_N); val fSt = FloatArray(Gs.RING_N); val fR = FloatArray(Gs.RING_N)
    var n = 0; var frameDt = 512f / 48000f
    var fRing = 100f; var mTot = 0f; var eta = 0.25f
    // текущее
    var stage = -1f; var fN = 0f; var amp = 0f; var fHz = 0f; var sepRaw = 16f
    var idleT = 0f; var orb = 0.0; var rS = 16f; var merged = false; var mergeT = 0f; var flash = 0f; var shock = 0f
    var m1 = 0.5f; var m2 = 0.5f
    // история для запаздывающего времени (t - r/c): визуальный угол орбиты и амплитуда
    private val hTh = DoubleArray(HN); private val hA = FloatArray(HN); private val hDt = FloatArray(HN); private var hi = 0; private var hCount = 0
    val binTh = FloatArray(NB); val binA = FloatArray(NB)
    // следы тел
    val tr1x = FloatArray(TR); val tr1y = FloatArray(TR); val tr2x = FloatArray(TR); val tr2y = FloatArray(TR); var trI = 0; var trN = 0
    var b1x = 0f; var b1y = 0f; var b2x = 0f; var b2y = 0f
    var readout = ""; private var roCnt = 0

    fun poll(trackId: Int, ns: Long) {
        val dt = if (lastNs == 0L) 0.016f else ((ns - lastNs) / 1e9f).coerceIn(0.001f, 0.1f); lastNs = ns
        val ok = Native.instExt(trackId, buf)
        if (ok) {
            val h = buf[Gs.T_HEAD].toInt()
            if (head < 0) { seen = min(Gs.RING_N, h); head = h; lastChange = ns }
            else if (h != head) { val d = ((h - head) % Gs.WRAP + Gs.WRAP) % Gs.WRAP; seen = min(Gs.RING_N, seen + d); head = h; lastChange = ns }
            frameDt = buf[Gs.T_DT].takeIf { it > 0f } ?: frameDt
            fRing = buf[Gs.T_FRING].coerceAtLeast(1f); mTot = buf[Gs.T_MTOT]; eta = buf[Gs.T_ETA].coerceIn(0.001f, 0.25f)
            n = seen
            for (j in 0 until n) {
                val slot = ((h - n + j) % Gs.RING_N + Gs.RING_N) % Gs.RING_N; val o = Gs.RING0 + slot * Gs.RING_F
                fPh[j] = buf[o]; fF[j] = buf[o + 1]; fA[j] = buf[o + 2]; fSt[j] = buf[o + 3]; fR[j] = buf[o + 4]
            }
        }
        live = ok && n > 0 && ns - lastChange < 450_000_000L
        // массы компонент: eta = q/(1+q)^2, q = m2/m1 <= 1
        val disc = sqrt((1f - 4f * eta).coerceAtLeast(0f)); val q = if (eta > 0.2499f) 1f else ((1f - 2f * eta) - disc) / (2f * eta)
        m1 = 1f / (1f + q); m2 = q / (1f + q)
        if (live) { stage = fSt[n - 1]; fHz = fF[n - 1]; fN = (fHz / fRing).coerceIn(0f, 1.5f); amp = fA[n - 1]; sepRaw = fR[n - 1] }
        else { stage = -1f; fHz = 0f; fN = 0.15f; amp = amp * exp(-dt / 0.25f); sepRaw = 16f }
        // стадия слияния
        if (live) idleT = 0f else idleT += dt
        if (live && stage >= 1f) { if (!merged) { merged = true; mergeT = 0f; flash = 1f; shock = 0f } }
        else if ((live && stage < 0.5f) || idleT > 2.5f) merged = false   // после стоп-паузы сцена возвращается к двойной системе
        if (merged) { mergeT += dt; shock += dt }
        flash *= exp(-dt / 0.35f)
        // визуальная орбита (замедленная): относительный темп пропорционален f_gw (угол = фаза GW / 2)
        val rate = if (live) 0.25f + 2.6f * fN.coerceAtLeast(0f).pow(0.7f) else 0.12f
        orb += (TAU * rate * dt).toDouble()
        val target = if (!merged) sepRaw.coerceIn(2.2f, 16f) else sepRaw.coerceIn(0.1f, 16f) * exp(-mergeT / 0.07f)
        rS += (target - rS) * min(1f, dt * 14f)
        val c = cos(orb).toFloat(); val s = sin(orb).toFloat()
        b1x = m2 * rS * c; b1y = m2 * rS * s; b2x = -m1 * rS * c; b2y = -m1 * rS * s
        trI = (trI + 1) % TR; tr1x[trI] = b1x; tr1y[trI] = b1y; tr2x[trI] = b2x; tr2y[trI] = b2y; trN = min(TR, trN + 1)
        // история (запаздывающее время)
        hTh[hi] = orb; hA[hi] = amp; hDt[hi] = dt; hi = (hi + 1) % HN; hCount = min(HN, hCount + 1)
        buildBins()
        if (++roCnt >= 6) {
            roCnt = 0
            val us = java.util.Locale.US; val st = when { !live -> "STANDBY"; stage < 0.5f -> "INSPIRAL"; stage < 1.5f -> "MERGER"; else -> "RINGDOWN" }
            readout = if (live) String.format(us, "%s  f_gw %.1f Hz (%.0f%% f_ring)  r = %.1f M  M = %.2f ms  \u03B7 %.3f", st, fHz, fN * 100f, sepRaw, mTot * 1000f, eta) else "STANDBY  \u2013  play a note"
        }
    }

    /** Для каждого радиального бина: угол орбиты и амплитуда в момент t - r / c_vis (обход истории один раз, от нового к старому). */
    private fun buildBins() {
        var acc = 0f; var idx = (hi - 1 + HN) % HN; var steps = 0
        val rMax = R * 1.5f
        for (b in 0 until NB) {
            val tau = (b + 0.5f) / NB * rMax / VPROP
            while (acc + hDt[idx] < tau && steps < hCount - 1) { acc += hDt[idx]; idx = (idx - 1 + HN) % HN; steps++ }
            val prev = (idx - 1 + HN) % HN
            val span = hDt[idx].coerceAtLeast(1e-4f); val u = ((tau - acc) / span).coerceIn(0f, 1f)
            if (steps >= hCount - 1 && acc + hDt[idx] < tau) { binTh[b] = (hTh[idx] % TAU).toFloat(); binA[b] = 0f }
            else {
                val th = hTh[idx] + (hTh[prev] - hTh[idx]) * u.toDouble()   // u=0 -> idx (более новый), u=1 -> prev (старее)
                binTh[b] = (th % TAU).toFloat(); binA[b] = hA[idx] + (hA[prev] - hA[idx]) * u
            }
        }
    }

    // ---- поле пространства-времени в точке (x, y): результаты в fx, fy, fz
    var fx = 0f; var fy = 0f; var fz = 0f
    private fun sm(x: Float): Float { val u = x.coerceIn(0f, 1f); return u * u * (3f - 2f * u) }
    private fun well(mf: Float, dx: Float, dy: Float, s: Float): Float = mf / sqrt(dx * dx + dy * dy + s * s)
    fun sample(x: Float, y: Float) {
        val r = sqrt(x * x + y * y)
        val wm = if (merged) sm(mergeT / 0.10f) else 0f
        val rs1 = 2f * m1; val rs2 = 2f * m2; val rsF = 1.9f
        val zw = well(m1, x - b2x, y - b2y, rs1 * 0.9f + 0.3f) + well(m2, x - b1x, y - b1y, rs2 * 0.9f + 0.3f)   // тело 1 (масса m1) в (b2), тело 2 (m2) в (b1)
        val zr = well(0.95f, x, y, rsF * 0.9f + 0.3f)
        var z = -9f * ((1f - wm) * zw + wm * zr)
        val bf = (r / (R * 1.5f) * NB - 0.5f).coerceIn(0f, NB - 1.001f); val b0 = bf.toInt(); val u = bf - b0
        var dth = binTh[b0] - binTh[b0 + 1]; if (dth > 3.1415927f) dth -= TAU else if (dth < -3.1415927f) dth += TAU
        val th = binTh[b0] - dth * u; val a = binA[b0] + (binA[b0 + 1] - binA[b0]) * u
        val theta = atan2(y, x); val d2 = 2f * (th - theta)
        val g = 4f / (r + 4f) * sm(r / 2.5f)
        z += 1.7f * a * g * cos(d2)
        val dr = 0.5f * a * g * sin(d2)
        if (r > 1e-3f) { fx = x + x / r * dr; fy = y + y / r * dr } else { fx = x; fy = y }
        fz = z
    }

    fun waveAt(x: Float, y: Float): Float { sample(x, y); return fz }
}

// ----------------------------------------------------------------------------------------------------------------------------------------
// Рисование сцены (Compose Canvas, без платформенных API)
// ----------------------------------------------------------------------------------------------------------------------------------------

private val cTrough = Color(0xFFFF764D); private val cMid = Color(0xFF2E7FC8); private val cCrest = Color(0xFFCFF6FF)
private fun lerpC(a: Color, b: Color, t: Float): Color = androidx.compose.ui.graphics.lerp(a, b, t.coerceIn(0f, 1f))

private fun DrawScope.drawGravScene(v: GravVis) {
    val w = size.width; val h = size.height
    drawRect(Brush.radialGradient(listOf(Color(0xFF101722), Color(0xFF05070B)), Offset(w * 0.5f, h * 0.55f), w * 0.62f), size = size)
    val elev = 0.95f; val ce = cos(elev); val se = sin(elev); val fLen = 55f
    val s = w / (2.2f * GravVis.R); val cx = w * 0.5f; val cy = h * 0.60f
    fun px(X: Float, Y: Float, Z: Float): Offset { val dep = Y * ce - Z * se; val p = fLen / (fLen + dep); return Offset(cx + X * p * s, cy - (Y * se + Z * ce) * p * s) }
    fun pf(Y: Float, Z: Float): Float = fLen / (fLen + (Y * ce - Z * se))
    val NL = 31; val NS = 42; val step = 2f * GravVis.R / (NL - 1); val sampleStep = 2f * GravVis.R / (NS - 1)
    val xs = FloatArray(NS); val ys = FloatArray(NS); val zz = FloatArray(NS); val ox = FloatArray(NS); val oy = FloatArray(NS)
    for (dir in 0..1) {
        for (li in 0 until NL) {
            val c0 = -GravVis.R + li * step
            for (k in 0 until NS) {
                val a = -GravVis.R + k * sampleStep
                val gx = if (dir == 0) a else c0; val gy = if (dir == 0) c0 else a
                v.sample(gx, gy); xs[k] = v.fx; ys[k] = v.fy; zz[k] = v.fz; val o = px(v.fx, v.fy, v.fz); ox[k] = o.x; oy[k] = o.y
            }
            val axis = li == NL / 2
            for (k in 0 until NS - 1) {
                val rr = sqrt(xs[k] * xs[k] + ys[k] * ys[k]); val edge = (1f - rr / (GravVis.R * 1.25f)).coerceIn(0f, 1f)
                val zt = (zz[k] * 0.5f + 1.2f).coerceIn(-1f, 1f)   // глубина колодцев и гребни волн
                val col = if (zt >= 0f) lerpC(cMid, cCrest, zt * 0.9f) else lerpC(cMid, cTrough, -zt * 0.9f)
                drawLine(col.copy(alpha = (0.10f + 0.62f * edge.pow(0.6f)) * (if (axis) 1f else 0.85f)), Offset(ox[k], oy[k]), Offset(ox[k + 1], oy[k + 1]), if (axis) 1.6f else 1.0f)
            }
        }
    }
    // следы тел (спираль): линии, затухающие по возрасту
    if (!v.merged || v.mergeT < 0.4f) for (tr in 0..1) {
        val ax = if (tr == 0) v.tr1x else v.tr2x; val ay = if (tr == 0) v.tr1y else v.tr2y
        for (k in 1 until v.trN) {
            val i0 = ((v.trI - k) % GravVis.TR + GravVis.TR) % GravVis.TR; val i1 = ((v.trI - k + 1) % GravVis.TR + GravVis.TR) % GravVis.TR
            val al = (1f - k / v.trN.toFloat()).pow(1.6f) * 0.85f
            val z0 = v.waveAt(ax[i0], ay[i0]); val z1 = v.waveAt(ax[i1], ay[i1])
            drawLine((if (tr == 0) Color(0xFFFFB84D) else Color(0xFF7FDBFF)).copy(alpha = al), px(ax[i0], ay[i0], z0), px(ax[i1], ay[i1], z1), 2.0f)
        }
    }
    // чёрные дыры (дальние первыми)
    data class Body(val x: Float, val y: Float, val rs: Float, val a: Float)
    val wm = if (v.merged) (v.mergeT / 0.10f).coerceIn(0f, 1f) else 0f
    val bodies = ArrayList<Body>(3)
    if (wm < 1f) { bodies.add(Body(v.b2x, v.b2y, 2f * v.m1, 1f - wm)); bodies.add(Body(v.b1x, v.b1y, 2f * v.m2, 1f - wm)) }
    if (wm > 0f) {
        val wob = 1f + 0.07f * v.amp * cos(2f * v.orb.toFloat())   // ringdown: горизонт «дышит» на частоте кольца (+ поляризация)
        bodies.add(Body(0f, 0f, 1.9f * wob, wm))
    }
    bodies.sortByDescending { it.y }
    for (b in bodies) {
        v.sample(b.x, b.y); val z = v.fz; val c = px(b.x, b.y, z); val p = pf(b.y, z); val rr = b.rs * s * p
        val glowR = rr * 3.4f
        drawCircle(Brush.radialGradient(listOf(Color(0xFFFFC46B).copy(alpha = 0.80f * b.a), Color(0xFFFF764D).copy(alpha = 0.32f * b.a), Color.Transparent), c, glowR), glowR, c)
        drawCircle(Color.Black.copy(alpha = b.a.coerceAtLeast(0.15f)), rr, c)
        drawCircle(Color(0xFFFFE2A8).copy(alpha = 0.95f * b.a), rr * 1.16f, c, style = Stroke(1.5f))
        drawCircle(Color(0xFFFF9A4D).copy(alpha = 0.55f * b.a), rr * 1.5f, c, style = Stroke(1.0f))
    }
    // вспышка слияния и ударное кольцо
    if (v.flash > 0.01f) {
        val c0 = px(0f, 0f, v.waveAt(0f, 0f)); val rf = 9f * s * pf(0f, 0f)
        drawCircle(Brush.radialGradient(listOf(Color.White.copy(alpha = 0.9f * v.flash), Color(0xFFFFD27F).copy(alpha = 0.45f * v.flash), Color.Transparent), c0, rf), rf, c0)
        val sr = (0.6f + v.shock * 34f) * s * pf(0f, 0f)
        if (sr < w) drawCircle(Color.White.copy(alpha = 0.55f * v.flash), sr, c0, style = Stroke(2.0f))
        drawRect(Color.White.copy(alpha = 0.10f * v.flash), size = size)
    }
}

/** Осциллограмма h+/hx (восстановление формы волны между кадрами по фазе и f), справа - хирп f(t) в логарифмической шкале. */
private fun DrawScope.drawGravScope(v: GravVis) {
    val w = size.width; val h = size.height; val gap = 8f; val wl = w * 0.62f
    drawRect(Color(0xFF0A0D12), size = size)
    drawLine(Color.White.copy(alpha = 0.12f), Offset(0f, h * 0.5f), Offset(wl, h * 0.5f), 1f)
    drawLine(Color.White.copy(alpha = 0.12f), Offset(wl + gap * 0.5f, 0f), Offset(wl + gap * 0.5f, h), 1f)
    if (v.n < 3) return
    val win = 0.25f; val dt = v.frameDt; val tEnd = (v.n - 1) * dt
    var amax = 0.2f; val kStart = max(0, v.n - 1 - (win / dt).toInt()); for (k in kStart until v.n) amax = max(amax, v.fA[k])
    val pathPx = max(2, wl.toInt())
    var px0 = 0f; var py0 = 0f; var qy0 = 0f; var have = false
    for (i in 0 until pathPx) {
        val t = tEnd - win + win * i / (pathPx - 1f); if (t < 0f) continue
        val k = min(v.n - 2, (t / dt).toInt()); val d = t - k * dt
        val f0 = v.fF[k]; val f1 = v.fF[k + 1]; val ph = v.fPh[k] + f0 * d + 0.5f * (f1 - f0) / dt * d * d
        val a = v.fA[k] + (v.fA[k + 1] - v.fA[k]) * (d / dt)
        val hp = a * cos(TAU * ph) / amax; val hx = a * sin(TAU * ph) / amax
        val x = i.toFloat(); val y1 = h * 0.5f - hp * h * 0.42f; val y2 = h * 0.5f - hx * h * 0.42f
        if (have) { drawLine(Color(0xFFFF764D), Offset(px0, py0), Offset(x, y1), 1.6f); drawLine(Color(0xFF3FD0FF).copy(alpha = 0.8f), Offset(px0, qy0), Offset(x, y2), 1.3f) }
        px0 = x; py0 = y1; qy0 = y2; have = true
    }
    // f(t): весь буфер (~1 с), лог-шкала по f_ring
    var fmin = Float.MAX_VALUE; var fmax = 1f; for (k in 0 until v.n) { if (v.fF[k] > 1f) fmin = min(fmin, v.fF[k]); fmax = max(fmax, v.fF[k]) }
    if (fmin == Float.MAX_VALUE) return
    val l0 = ln(max(1f, fmin * 0.9f)); val l1 = ln(fmax * 1.1f).coerceAtLeast(l0 + 0.3f)
    var lx = 0f; var ly = 0f; val x0 = wl + gap
    for (k in 0 until v.n) {
        val x = x0 + (w - x0 - 2f) * k / (Gs.RING_N - 1f); val y = h - 4f - (ln(max(1f, v.fF[k])) - l0) / (l1 - l0) * (h - 8f)
        if (k > 0 && v.fF[k] > 1f && v.fF[k - 1] > 1f) drawLine(Color(0xFFFFB84D), Offset(lx, ly), Offset(x, y), 1.8f)
        lx = x; ly = y
    }
}

// ----------------------------------------------------------------------------------------------------------------------------------------
// Панель GravSynth: пресеты (банк, поиск, < >), сцена, осциллограмма, ручки
// ----------------------------------------------------------------------------------------------------------------------------------------

private val gravFlat: List<Pair<Int, Int>> by lazy { GravPresetNames.synth.flatMapIndexed { b, l -> l.indices.map { b to it } } }

@Composable
internal fun GravSynthPanel(ui: UiState, t: TrackUi, bindCol: androidx.compose.ui.graphics.Color?) {
    val vis = remember(t.id) { GravVis() }
    var frameNs by remember { mutableLongStateOf(0L) }
    var ro by remember { mutableStateOf("") }
    LaunchedEffect(t.id) {
        while (true) { withFrameNanos { ns -> vis.poll(t.id, ns); frameNs = ns; if (vis.readout != ro) ro = vis.readout } }
    }
    val code = t.wtX.getOrElse(Gs.EXT_PRESET) { -1f }.toInt()
    var bank by remember(t.id) { mutableIntStateOf(if (code >= 0) (code shr 7).coerceIn(0, Gs.BANKS - 1) else 0) }
    var query by remember(t.id) { mutableStateOf("") }
    val curIdx = if (code >= 0 && (code shr 7) == bank) code and 127 else -1
    fun load(b: Int, i: Int) { bank = b; ui.loadGravPreset(t, b * 128 + i) }
    fun stepPreset(d: Int) {
        val cur = if (code >= 0) gravFlat.indexOf((code shr 7) to (code and 127)) else -1
        val nx = if (cur < 0) 0 else ((cur + d) % gravFlat.size + gravFlat.size) % gravFlat.size
        val (b, i) = gravFlat[nx]; load(b, i)
    }
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Row(horizontalArrangement = Arrangement.spacedBy(3.dp), verticalAlignment = Alignment.CenterVertically) {
            Chooser(GravPresetNames.banks, bank, { bank = it }, Modifier.width(150.dp))
            Btn("\u25C0", false, Modifier.width(24.dp).height(22.dp)) { stepPreset(-1) }
            Chooser(GravPresetNames.synth[bank], curIdx, { load(bank, it) }, Modifier.weight(1f))
            Btn("\u25B6", false, Modifier.width(24.dp).height(22.dp)) { stepPreset(1) }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(3.dp), verticalAlignment = Alignment.CenterVertically) {
            val anchor = t.wtX.getOrElse(Gs.EXT_ANCHOR) { 0f } >= 0.5f
            Text(L("Якорь ноты:", "Note anchor:"), fontSize = 10.sp, color = Pal.dim)
            Btn("Ring (f220 = note)", !anchor, Modifier.width(112.dp).height(22.dp)) { ui.setExt(t, Gs.EXT_ANCHOR, 0f) }
            Btn("Start (f_low = note)", anchor, Modifier.width(120.dp).height(22.dp)) { ui.setExt(t, Gs.EXT_ANCHOR, 1f) }
        }
        Box(Modifier.fillMaxWidth().height(22.dp).background(Pal.field, RoundedCornerShape(3.dp)).border(1.dp, Pal.line, RoundedCornerShape(3.dp)).padding(horizontal = 6.dp), contentAlignment = Alignment.CenterStart) {
            if (query.isEmpty()) Text(L("Поиск по 370 пресетам…", "Search 370 presets…"), fontSize = 10.sp, color = Pal.dim)
            BasicTextField(query, { query = it }, singleLine = true, textStyle = TextStyle(color = Pal.text, fontSize = 11.sp), cursorBrush = SolidColor(Pal.orange), modifier = Modifier.fillMaxWidth())
        }
        if (query.isNotBlank()) {
            val q = query.trim().lowercase()
            val hits = gravFlat.filter { (b, i) -> GravPresetNames.synth[b][i].lowercase().contains(q) || GravPresetNames.banks[b].lowercase().contains(q) }.take(7)
            Column(Modifier.fillMaxWidth().background(Pal.panel2, RoundedCornerShape(3.dp)).border(1.dp, Pal.line, RoundedCornerShape(3.dp))) {
                if (hits.isEmpty()) Text(L("Ничего не найдено", "No matches"), fontSize = 10.sp, color = Pal.dim, modifier = Modifier.padding(6.dp))
                for ((b, i) in hits) Text("${GravPresetNames.synth[b][i]}   \u00B7   ${GravPresetNames.banks[b]}", fontSize = 11.sp, color = Pal.text, maxLines = 1,
                    modifier = Modifier.fillMaxWidth().clickable { load(b, i); query = "" }.padding(horizontal = 6.dp, vertical = 3.dp))
            }
        }
        Box(Modifier.fillMaxWidth().height(208.dp).clip(RoundedCornerShape(3.dp)).border(1.dp, Pal.line, RoundedCornerShape(3.dp))) {
            Canvas(Modifier.fillMaxSize()) { frameNs; drawGravScene(vis) }
            Text(ro, fontSize = 9.sp, color = Color(0xFFCFF6FF), maxLines = 1, modifier = Modifier.align(Alignment.TopStart).background(Color.Black.copy(alpha = 0.55f)).padding(horizontal = 5.dp, vertical = 2.dp))
        }
        Box(Modifier.fillMaxWidth().height(64.dp).clip(RoundedCornerShape(3.dp)).border(1.dp, Pal.line, RoundedCornerShape(3.dp))) {
            Canvas(Modifier.fillMaxSize()) { frameNs; drawGravScope(vis) }
            Text("h+", fontSize = 9.sp, color = Color(0xFFFF764D), modifier = Modifier.align(Alignment.TopStart).padding(start = 4.dp))
            Text("h\u00D7", fontSize = 9.sp, color = Color(0xFF3FD0FF), modifier = Modifier.align(Alignment.BottomStart).padding(start = 4.dp))
            Text("f(t)", fontSize = 9.sp, color = Color(0xFFFFB84D), modifier = Modifier.align(Alignment.TopEnd).padding(end = 4.dp))
        }
        Text(L("Сцена: сетка = квадрупольный (m=2) паттерн запаздывающих волн h(t\u2212r/c), BH \u2013 по кеплеровскому r(f); время замедлено, орбита\u2013фаза GW/2.", "Scene: grid = retarded quadrupole (m=2) pattern h(t\u2212r/c); bodies follow Kepler r(f); time slowed, orbit = GW phase/2."), fontSize = 8.sp, color = Pal.dim)
        RichInstPanel(ui, t, bindCol)
    }
}

// ----------------------------------------------------------------------------------------------------------------------------------------
// Панель GravFX: пресеты + схема интерферометра
// ----------------------------------------------------------------------------------------------------------------------------------------

@Composable
internal fun GravFxPanel(ui: UiState, t: TrackUi, slot: Int) {
    val buf = remember(t.id, slot) { FloatArray(136) }
    var frameNs by remember { mutableLongStateOf(0L) }
    val hist = remember(t.id, slot) { FloatArray(220) }; val hist2 = remember(t.id, slot) { FloatArray(220) }
    var stageTxt by remember { mutableStateOf("IDLE") }
    var preset by remember(t.id, slot) { mutableIntStateOf(-1) }
    LaunchedEffect(t.id, slot) {
        var cnt = 0
        while (true) withFrameNanos { ns ->
            Native.fxExt(t.id, slot, buf)
            for (i in 0 until hist.size - 1) { hist[i] = hist[i + 1]; hist2[i] = hist2[i + 1] }
            hist[hist.size - 1] = buf[11]; hist2[hist2.size - 1] = buf[12]; frameNs = ns
            if (++cnt % 6 == 0) {
                val st = buf[8].toInt(); val tx = when (st) { 1 -> "INSPIRAL"; 2 -> "MERGER"; 3 -> "RINGDOWN"; else -> "IDLE" }
                val s = if (st == 0) tx else String.format(java.util.Locale.US, "%s  f_gw %.0f Hz  %.0f%%", tx, buf[13], buf[9] * 100f); if (s != stageTxt) stageTxt = s
                val pi = buf[16].toInt(); if (pi != preset) preset = pi
            }
        }
    }
    val pol = t.cfg[fxParamIdx(slot, 4)]
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Row(horizontalArrangement = Arrangement.spacedBy(3.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("GravFX", fontSize = 10.sp, color = Pal.dim, modifier = Modifier.width(44.dp))
            Btn("\u25C0", false, Modifier.width(24.dp).height(22.dp)) { ui.loadGravFxPreset(t, slot, if (preset <= 0) GravPresetNames.fx.size - 1 else preset - 1) }
            Chooser(GravPresetNames.fx, preset, { ui.loadGravFxPreset(t, slot, it) }, Modifier.weight(1f))
            Btn("\u25B6", false, Modifier.width(24.dp).height(22.dp)) { ui.loadGravFxPreset(t, slot, (preset + 1) % GravPresetNames.fx.size) }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically) {
            val q = t.cfg[fxExtIdx(slot, 0)]; val edge = t.cfg[fxExtIdx(slot, 1)]
            val qShow = if (q > 0.001f) q else 0.8f
            Knob("Mass Ratio", qShow, String.format(java.util.Locale.US, "q %.2f", qShow), Pal.yellow, { x: Float -> ui.setFxExt(t, slot, 0, x.coerceIn(0.02f, 1f)) }, knob = 40.dp)
            Knob("Incl.", edge, if (edge < 0.05f) "face-on" else if (edge > 0.95f) "edge-on" else String.format(java.util.Locale.US, "%.0f\u00B0", acos(1f - edge) * 57.29578f), Pal.yellow, { x: Float -> ui.setFxExt(t, slot, 1, x) }, knob = 40.dp)
        }
        Box(Modifier.fillMaxWidth().height(118.dp).clip(RoundedCornerShape(3.dp)).border(1.dp, Pal.line, RoundedCornerShape(3.dp))) {
            Canvas(Modifier.fillMaxSize()) { frameNs; drawInterferometer(buf, hist, hist2, pol) }
            Text(stageTxt, fontSize = 9.sp, color = Color(0xFFCFF6FF), maxLines = 1, modifier = Modifier.align(Alignment.TopStart).background(Color.Black.copy(alpha = 0.55f)).padding(horizontal = 5.dp, vertical = 2.dp))
        }
    }
}

private fun DrawScope.drawInterferometer(b: FloatArray, h1: FloatArray, h2: FloatArray, pol: Float) {
    val w = size.width; val h = size.height
    drawRect(Color(0xFF05070B), size = size)
    val psi2 = pol * 3.1415927f
    val hant = b[11] * cos(psi2) + b[12] * sin(psi2)
    val cx = w * 0.30f; val cy = h * 0.66f; val L0 = min(w * 0.36f, h * 0.9f)
    val ex = cx + L0 * (1f + 0.14f * hant); val ey = cy - L0 * 0.8f * (1f - 0.14f * hant)
    // волновые фронты (поляризация: эллипс h+ / hx)
    val ph = b[9] * 40f
    for (k in 0 until 4) { val rr = ((ph + k * 22f) % 88f); drawCircle(Color(0xFF3FA2FF).copy(alpha = (1f - rr / 88f) * 0.18f * (if (b[8] > 0f) 1f else 0.3f)), rr * 1.6f, Offset(w * 0.78f, h * 0.35f), style = Stroke(1.2f)) }
    // лазер, делитель, плечи
    drawLine(Color(0xFFFF3B30).copy(alpha = 0.9f), Offset(cx - L0 * 0.45f, cy), Offset(cx, cy), 2.2f)
    drawLine(Color(0xFFFF3B30).copy(alpha = 0.85f), Offset(cx, cy), Offset(ex, cy), 1.8f)
    drawLine(Color(0xFFFF3B30).copy(alpha = 0.85f), Offset(cx, cy), Offset(cx, ey), 1.8f)
    drawRect(Color(0xFF8DC5FF), Offset(cx - 6f, cy - 6f), androidx.compose.ui.geometry.Size(12f, 12f), style = Stroke(1.6f))   // делитель луча
    drawRect(Color(0xFFCFF6FF), Offset(ex - 2f, cy - 10f), androidx.compose.ui.geometry.Size(4f, 20f))                      // зеркало X
    drawRect(Color(0xFFCFF6FF), Offset(cx - 10f, ey - 2f), androidx.compose.ui.geometry.Size(20f, 4f))                      // зеркало Y
    drawCircle(Color(0xFFFFB84D), 5f, Offset(cx, cy + L0 * 0.35f))                                                      // фотодиод
    drawLine(Color(0xFFFF3B30).copy(alpha = 0.5f), Offset(cx, cy), Offset(cx, cy + L0 * 0.35f), 1.2f)
    // график h+ / hx (последние ~220 кадров)
    val gx0 = w * 0.56f; val gw = w * 0.42f; val gy = h * 0.82f
    drawLine(Color.White.copy(alpha = 0.12f), Offset(gx0, gy), Offset(gx0 + gw, gy), 1f)
    for (i in 1 until h1.size) {
        val x0 = gx0 + gw * (i - 1) / (h1.size - 1f); val x1 = gx0 + gw * i / (h1.size - 1f)
        drawLine(Color(0xFFFF764D), Offset(x0, gy - h1[i - 1] * h * 0.22f), Offset(x1, gy - h1[i] * h * 0.22f), 1.4f)
        drawLine(Color(0xFF3FD0FF).copy(alpha = 0.8f), Offset(x0, gy - h2[i - 1] * h * 0.22f), Offset(x1, gy - h2[i] * h * 0.22f), 1.2f)
    }
}
