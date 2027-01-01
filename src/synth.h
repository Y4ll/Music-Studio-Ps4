// Sintetizador portable: 14 instrumentos con ADSR, filtro resonante y afinación.
// Son timbres sintetizados (no grabaciones de instrumentos reales).
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

#define INSTRUMENTS 14
#define SVOICES 24
#define KS_LEN 2048

static const char* kInstNames[INSTRUMENTS] = {"Grand Piano", "Electric Piano", "Piano", "Synth", "Bass", "808 Bass", "Sub Bass",
                                              "Strings", "Pad", "Lead", "Organ", "Pluck", "Bell", "Guitar"};

// Valores 0..100 salvo volumen (0..10) y pitch (semitonos).
struct Patch { uint8_t inst, vol, att, dec, sus, rel, cut, res; int8_t pitch; };

inline Patch presetPatch(int i) {
    static const uint8_t p[INSTRUMENTS][6] = { // att dec sus rel cut res
        {0, 70, 0, 30, 85, 5},   {0, 65, 15, 32, 75, 5},  {0, 58, 0, 25, 92, 8},   {4, 45, 70, 25, 72, 30},
        {0, 40, 60, 12, 52, 25}, {0, 75, 40, 30, 80, 0},  {3, 40, 90, 15, 40, 0},  {40, 50, 85, 48, 70, 8},
        {55, 60, 80, 62, 55, 20},{3, 35, 80, 18, 78, 35}, {2, 10, 100, 8, 90, 0},  {0, 30, 0, 22, 62, 40},
        {0, 80, 0, 65, 95, 0},   {0, 70, 30, 25, 80, 10}};
    Patch r; memset(&r, 0, sizeof r); r.inst = (uint8_t)i; r.vol = 7;
    r.att = p[i][0]; r.dec = p[i][1]; r.sus = p[i][2]; r.rel = p[i][3]; r.cut = p[i][4]; r.res = p[i][5];
    return r;
}

inline float envSeconds(int v) { float x = v / 100.0f; return 0.002f + x * x * 4.0f; }

struct SVoice {
    bool on = false; int inst = 0, track = 0, stage = 0; long gate = 0; uint32_t age = 0;
    float freq = 440, p1 = 0, p2 = 0, p3 = 0, t = 0, env = 0, amp = 0, aInc = 0, dCoef = 0, sus = 0, rCoef = 0;
    float g = 0, k = 2, ic1 = 0, ic2 = 0; int ksLen = 0, ksPos = 0; float ks[KS_LEN];
};

// Corrige el escalón de sierra y cuadrada para reducir el aliasing.
inline float polyBlep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1; }
    if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
    return 0;
}
inline float sawWave(float ph, float dt) { return 2 * ph - 1 - polyBlep(ph, dt); }
inline float sineWave(float ph) { return sinf(6.28318530718f * ph); }

struct Synth {
    SVoice v[SVOICES]; uint32_t clock = 0;

    void noteOn(const Patch& pa, int track, int midi, int vel, long gate) {
        SVoice* s = &v[0];
        for (SVoice& c : v) { if (!c.on) { s = &c; break; } if (c.age < s->age) s = &c; }
        s->on = true; s->inst = pa.inst; s->track = track; s->stage = 0; s->gate = gate; s->age = ++clock;
        s->freq = 440.0f * powf(2.0f, (midi + pa.pitch - 69) / 12.0f);
        if (s->freq > 8000) s->freq = 8000;
        if (s->freq < 25) s->freq = 25;
        s->p1 = s->p2 = s->p3 = s->t = s->env = s->ic1 = s->ic2 = 0;
        s->amp = vel / 127.0f * pa.vol / 10.0f * 0.32f;
        s->aInc = 1.0f / (envSeconds(pa.att) * 48000);
        s->dCoef = expf(-5.0f / (envSeconds(pa.dec) * 48000));
        s->sus = pa.sus / 100.0f;
        s->rCoef = expf(-5.0f / (envSeconds(pa.rel) * 48000));
        float hz = 40.0f * powf(2.0f, pa.cut / 100.0f * 9.0f); if (hz > 18000) hz = 18000;
        s->g = tanf(3.14159265f * hz / 48000); s->k = 2.0f - 1.9f * pa.res / 100.0f;
        if (s->inst == 13) { // cuerda pulsada (Karplus-Strong)
            s->ksLen = (int)(48000 / s->freq); if (s->ksLen >= KS_LEN) s->ksLen = KS_LEN - 1; if (s->ksLen < 2) s->ksLen = 2;
            uint32_t seed = 22222u + midi; float last = 0;
            for (int i = 0; i < s->ksLen; i++) { seed = seed * 1664525u + 1013904223u; float n = (seed >> 8) / 8388608.0f - 1; last = 0.5f * (last + n); s->ks[i] = last * 1.6f; }
            s->ksPos = 0;
        }
    }
    void releaseAll() { for (SVoice& s : v) if (s.on) s.gate = 0; }
    void silence(int track) { for (SVoice& s : v) if (s.track == track) s.gate = 0; }
    int active() const { int n = 0; for (const SVoice& s : v) if (s.on) n++; return n; }

    static void advance(float& ph, float d) { ph += d; if (ph >= 1) ph -= (int)ph; }
    static float osc(SVoice& s) {
        float d = s.freq / 48000.0f, x = 0;
        switch (s.inst) {
            case 0: case 2: { // piano: armónicos que se apagan antes cuanto más agudos
                int n = s.inst == 0 ? 7 : 5;
                for (int h = 1; h <= n && s.freq * h < 20000; h++)
                    x += sineWave(s.p1 * h - (int)(s.p1 * h)) * expf(-s.t * (h - 1) * (s.inst == 0 ? 1.6f : 1.1f)) / (s.inst == 0 ? h * h * 0.6f + 0.4f : h);
                advance(s.p1, d); x *= 0.6f; } break;
            case 1: x = sineWave(s.p1 + 0.28f * expf(-s.t * 3) * sineWave(s.p2)); advance(s.p1, d); advance(s.p2, d); break;
            case 3: x = 0.5f * (sawWave(s.p1, d * 1.006f) + sawWave(s.p2, d * 0.994f)); advance(s.p1, d * 1.006f); advance(s.p2, d * 0.994f); break;
            case 4: x = 0.6f * sawWave(s.p1, d) + 0.45f * (s.p2 < 0.5f ? 1 : -1); advance(s.p1, d); advance(s.p2, d * 0.5f); break;
            case 5: x = tanhf(2.2f * sineWave(s.p1)); advance(s.p1, d * (1 + 0.6f * expf(-s.t * 30))); break;
            case 6: x = sineWave(s.p1); advance(s.p1, d); break;
            case 7: case 8: {
                float det = s.inst == 7 ? 0.004f : 0.009f;
                x = (sawWave(s.p1, d) + sawWave(s.p2, d * (1 + det)) + sawWave(s.p3, d * (1 - det))) * 0.33f;
                advance(s.p1, d); advance(s.p2, d * (1 + det)); advance(s.p3, d * (1 - det)); } break;
            case 9: { float vib = 1 + (s.t > 0.25f ? 0.006f * sineWave(s.p3) : 0);
                x = 0.7f * ((s.p1 < 0.5f ? 1 : -1) + polyBlep(s.p1, d) - polyBlep(s.p1 < 0.5f ? s.p1 + 0.5f : s.p1 - 0.5f, d));
                advance(s.p1, d * vib); advance(s.p3, 5.5f / 48000); } break;
            case 10: { static const float m[5] = {0.5f, 1, 2, 3, 4}, a[5] = {0.5f, 1, 0.6f, 0.35f, 0.25f};
                for (int h = 0; h < 5; h++) x += a[h] * sineWave(s.p1 * m[h] * 2 - (int)(s.p1 * m[h] * 2));
                advance(s.p1, d * 0.5f); x *= 0.42f; } break;
            case 11: x = sawWave(s.p1, d) * (0.35f + 0.65f * expf(-s.t * 9)); advance(s.p1, d); break;
            case 12: x = sineWave(s.p1 + 0.5f * expf(-s.t * 1.5f) * sineWave(s.p2)); advance(s.p1, d); advance(s.p2, d * 3.5f); break;
            default: { int nx = (s.ksPos + 1) % s.ksLen; x = s.ks[s.ksPos];
                s.ks[s.ksPos] = 0.498f * (s.ks[s.ksPos] + s.ks[nx]); s.ksPos = nx; } break;
        }
        return x;
    }
    void next(float* out) { // out[4]: una salida por pista
        for (SVoice& s : v) {
            if (!s.on) continue;
            if (s.gate > 0) s.gate--; else if (s.stage != 3) s.stage = 3;
            if (s.stage == 0) { s.env += s.aInc; if (s.env >= 1) { s.env = 1; s.stage = 1; } }
            else if (s.stage == 1) { s.env = s.sus + (s.env - s.sus) * s.dCoef; }
            else if (s.stage == 3) { s.env *= s.rCoef; if (s.env < 0.001f) { s.on = false; continue; } }
            if (s.stage == 1 && s.sus == 0 && s.env < 0.001f) { s.on = false; continue; }
            float in = osc(s);
            // Filtro paso bajo de variable de estado (estable en todo el rango).
            float a1 = 1.0f / (1 + s.g * (s.g + s.k)), a2 = s.g * a1, v3 = in - s.ic2;
            float v1 = a1 * s.ic1 + a2 * v3, v2 = s.ic2 + s.g * v1;
            s.ic1 = 2 * v1 - s.ic1; s.ic2 = 2 * v2 - s.ic2;
            out[s.track & 3] += v2 * s.env * s.amp; s.t += 1.0f / 48000;
        }
    }
};
