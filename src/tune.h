// Corrección de afinación vocal: detección YIN y cambio de tono TD-PSOLA (conserva los formantes).
// Trabaja sobre una toma ya grabada (48 kHz mono); no es un efecto en directo.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "song.h"

#define TUNE_HOP 256 // 5,3 ms

// Fundamental en Hz en la posición dada, o 0 si no hay voz con tono claro.
inline float detectPitch(const int16_t* in, long n, long at, int range) {
    static const float lo[4] = {70, 100, 160, 70}, hi[4] = {350, 600, 1000, 1000};
    const int W = 512, maxLag = (int)(12000 / lo[range & 3]) + 1, minLag = (int)(12000 / hi[range & 3]);
    float x[W + 200]; double energy = 0;
    long start = at - (W + maxLag) * 2; // ventana centrada
    for (int i = 0; i < W + maxLag; i++) { // a 12 kHz para que sea rápido
        float s = 0; for (int k = 0; k < 4; k++) { long j = start + i * 4 + k; if (j >= 0 && j < n) s += in[j]; }
        x[i] = s / (4 * 32768.0f); if (i < W) energy += x[i] * x[i];
    }
    if (sqrt(energy / W) < 0.006) return 0;
    float d[202]; d[0] = 1; double sum = 0;
    for (int lag = 1; lag <= maxLag; lag++) {
        float s = 0; for (int i = 0; i < W; i++) { float e = x[i] - x[i + lag]; s += e * e; }
        sum += s; d[lag] = sum > 0 ? (float)(s * lag / sum) : 1;
    }
    int best = 0;
    for (int lag = minLag < 2 ? 2 : minLag; lag < maxLag; lag++)
        if (d[lag] < 0.15f) { while (lag + 1 < maxLag && d[lag + 1] < d[lag]) lag++; best = lag; break; }
    if (!best) return 0;
    // Afinado del período a 48 kHz.
    int c = best * 4; float err[11]; int bi = 5;
    for (int k = 0; k < 11; k++) {
        int lag = c + k - 5; float s = 0;
        for (long i = at - 1024; i < at + 1024; i += 2) { long a = i - lag / 2, b = a + lag; if (a < 0 || b >= n || lag < 1) continue; float e = (float)in[a] - in[b]; s += e * e; }
        err[k] = s; if (s < err[bi]) bi = k;
    }
    float lag = (float)(c + bi - 5);
    if (bi > 0 && bi < 10) { float a = err[bi - 1], b = err[bi], q = err[bi + 1], den = a - 2 * b + q; if (den > 0) lag += 0.5f * (a - q) / den; }
    return 48000.0f / lag;
}
inline int tuneFrames(long n) { return (int)(n / TUNE_HOP) + 1; }
inline void analyzePitch(const int16_t* in, long n, int range, float* f0) {
    int m = tuneFrames(n);
    for (int i = 0; i < m; i++) f0[i] = detectPitch(in, n, (long)i * TUNE_HOP, range);
    // Mediana de 5 para quitar saltos de octava sueltos.
    float h[2] = {0, 0};
    for (int i = 0; i < m; i++) {
        float w[5] = {h[0], h[1], f0[i], i + 1 < m ? f0[i + 1] : 0, i + 2 < m ? f0[i + 2] : 0};
        h[0] = h[1]; h[1] = f0[i];
        for (int a = 1; a < 5; a++) for (int b = a; b > 0 && w[b] < w[b - 1]; b--) { float t = w[b]; w[b] = w[b - 1]; w[b - 1] = t; }
        f0[i] = w[2];
    }
}
inline float midiOf(float hz) { return 69 + 12 * log2f(hz / 440.0f); }

inline bool inKey(int midi, int tonic, int scale) {
    static const uint16_t m[5] = {0xAB5, 0x5AD, 0xFFF, 0x9AD, 0xAAD};
    return m[scale] & (1 << ((midi - tonic + 120) % 12));
}
inline int nearestNote(float midi, int tonic, int scale) {
    int best = (int)lroundf(midi); float bd = 99;
    for (int k = (int)midi - 2; k <= (int)midi + 3; k++) if (inKey(k, tonic, scale) && fabsf(k - midi) < bd) { bd = fabsf(k - midi); best = k; }
    return best;
}

// Calcula, cuadro a cuadro, la nota de salida (MIDI) a partir de la detectada. 0 = sin voz.
inline void tuneCurve(const float* f0, int m, const TuneParams& p, int tonic, int scale, float* out) {
    float corr = 0; int note = -1, held = 0; const float frameMs = TUNE_HOP / 48.0f;
    for (int i = 0; i < m; i++) {
        if (f0[i] <= 0) { out[i] = 0; note = -1; held = 0; corr = 0; continue; }
        float midi = midiOf(f0[i]); int n = nearestNote(midi, tonic, scale);
        // Histéresis: no saltar de nota por quedar justo en medio.
        if (note >= 0 && n != note && fabsf(midi - note) < fabsf(midi - n) + 0.2f && inKey(note, tonic, scale)) n = note;
        held = n == note ? held + 1 : 0; note = n;
        float want = (n - midi) * p.amount / 100.0f;
        // Flex: lo que está lejos de la nota (deslizamientos) se corrige menos.
        float window = 1.2f - p.flex / 100.0f, dist = fabsf(n - midi);
        if (p.flex && dist > window) want *= window / dist * window / dist;
        // Humanize: las notas largas se corrigen más despacio y conservan el vibrato.
        float tau = p.speed * 2.0f + (held * frameMs > 120 ? p.humanize * 4.0f : 0);
        corr += (want - corr) * (tau > 0 ? 1 - expf(-frameMs / tau) : 1);
        out[i] = midi + corr + p.shift;
    }
}

// Reconstruye el audio con el tono de 'target'. Devuelve false si no hay memoria.
inline bool psola(const int16_t* in, long n, const float* f0, const float* target, int16_t* out) {
    const int UNV = 240, RING = 16384;
    long cap = n / 40 + 8; int32_t* mark = (int32_t*)malloc(cap * sizeof(int32_t)); int16_t* per = (int16_t*)malloc(cap * sizeof(int16_t));
    float* acc = (float*)calloc(RING, sizeof(float)); float* wgt = (float*)calloc(RING, sizeof(float));
    if (!mark || !per || !acc || !wgt) { free(mark); free(per); free(acc); free(wgt); return false; }
    // Marcas de período: en voz, sobre el pico de cada ciclo.
    long nm = 0; int m = tuneFrames(n); bool prevVoiced = false;
    for (long pos = 0; pos < n && nm < cap;) {
        int fr = (int)(pos / TUNE_HOP); if (fr >= m) fr = m - 1;
        bool voiced = f0[fr] > 0; int T = voiced ? (int)(48000 / f0[fr] + 0.5f) : UNV;
        if (T < 40) T = 40; if (T > 1200) T = 1200;
        long at = pos;
        if (voiced) {
            long from = prevVoiced ? pos - T / 8 : pos, to = prevVoiced ? pos + T / 8 : pos + T;
            int top = -40000; for (long i = from; i <= to; i++) if (i >= 0 && i < n && in[i] > top) { top = in[i]; at = i; }
            if (nm && at <= mark[nm - 1]) at = mark[nm - 1] + T;
        }
        mark[nm] = (int32_t)at; per[nm++] = (int16_t)T; pos = at + T; prevVoiced = voiced;
    }
    long done = 0, k = 0;
    for (double ts = nm ? mark[0] : 0; done < n;) {
        long upto;
        if (ts < n + 1200 && nm) {
            while (k + 1 < nm && fabs(mark[k + 1] - ts) <= fabs(mark[k] - ts)) k++;
            int T = per[k]; int fr = (int)(ts / TUNE_HOP); if (fr >= m) fr = m - 1; if (fr < 0) fr = 0;
            double ratio = 1;
            if (f0[fr] > 0 && target[fr] > 0) ratio = pow(2.0, (target[fr] - midiOf(f0[fr])) / 12.0);
            if (ratio < 0.4) ratio = 0.4; if (ratio > 2.5) ratio = 2.5;
            long c = (long)(ts + 0.5);
            for (int i = -T; i <= T; i++) {
                long src = mark[k] + i, dst = c + i; if (src < 0 || src >= n || dst < done || dst >= n) continue;
                float w = 0.5f + 0.5f * cosf(3.14159265f * i / T);
                acc[dst % RING] += w * in[src]; wgt[dst % RING] += w;
            }
            ts += T / ratio; upto = (long)ts - 1300;
        } else upto = n;
        for (; done < upto && done < n; done++) {
            int r = (int)(done % RING); float w = wgt[r];
            float v = w > 0 ? acc[r] / (w > 0.5f ? w : 0.5f) : 0;
            out[done] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            acc[r] = wgt[r] = 0;
        }
    }
    free(mark); free(per); free(acc); free(wgt); return true;
}

// Tonalidad más probable (mayor o menor) según el tiempo cantado en cada nota.
inline bool detectKey(const float* f0, int m, int* tonic, int* scale) {
    static const float prof[2][12] = {{6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f},
                                      {6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f}};
    float h[12] = {0}; int used = 0;
    for (int i = 0; i < m; i++) if (f0[i] > 0) { h[((int)lroundf(midiOf(f0[i])) % 12 + 12) % 12] += 1; used++; }
    if (used < 100) return false;
    float best = -1e9f;
    for (int s = 0; s < 2; s++) for (int t = 0; t < 12; t++) {
        float mh = 0, mp = 0; for (int i = 0; i < 12; i++) { mh += h[i] / 12; mp += prof[s][i] / 12; }
        float a = 0, b = 0, c = 0;
        for (int i = 0; i < 12; i++) { float x = h[(i + t) % 12] - mh, y = prof[s][i] - mp; a += x * y; b += x * x; c += y * y; }
        float r = b > 0 ? a / sqrtf(b * c) : 0;
        if (r > best) { best = r; *tonic = t; *scale = s; }
    }
    return true;
}
