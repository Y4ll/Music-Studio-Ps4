// 12 efectos estéreo por muestra. Cada ranura tiene tres controles de 0 a 100.
#pragma once
#include <math.h>
#include <string.h>
#include "song.h"

enum { FX_NONE, FX_EQ, FX_REVERB, FX_DELAY, FX_COMP, FX_LIMIT, FX_DIST, FX_SAT, FX_CHORUS, FX_FLANGER, FX_PHASER, FX_FILTER, FX_WIDTH };
static const char* kFxNames[FX_TYPES] = {"---", "EQ", "Reverb", "Delay", "Compresor", "Limitador", "Distorsión", "Saturación", "Chorus", "Flanger", "Phaser", "Filtro", "Estéreo"};
static const char* kFxParams[FX_TYPES][3] = {{"-", "-", "-"}, {"Graves", "Medios", "Agudos"}, {"Tamaño", "Brillo", "Mezcla"}, {"Tiempo", "Repetir", "Mezcla"},
    {"Umbral", "Ratio", "Ganancia"}, {"Techo", "Soltar", "Entrada"}, {"Drive", "Tono", "Mezcla"}, {"Drive", "Tono", "Mezcla"}, {"Velocidad", "Profund.", "Mezcla"},
    {"Velocidad", "Profund.", "Realim."}, {"Velocidad", "Profund.", "Realim."}, {"Corte", "Resonan.", "Tipo"}, {"Anchura", "Retardo", "Mezcla"}};
inline Fx defaultFx(int t) {
    static const uint8_t d[FX_TYPES][3] = {{0, 0, 0}, {50, 50, 50}, {60, 60, 30}, {50, 35, 30}, {55, 25, 20}, {90, 40, 50}, {50, 60, 70},
        {35, 70, 100}, {30, 50, 50}, {25, 60, 60}, {30, 70, 50}, {60, 30, 0}, {70, 20, 100}};
    Fx f = {(uint8_t)t, d[t][0], d[t][1], d[t][2]}; return f;
}

#define FX_LEN 48000 // 1 s por lado
struct FxState {
    float buf[2][FX_LEN]; int pos, type; float z[2][8], env, lfo; int idx[2][6];
    void reset(int t) { memset(this, 0, sizeof *this); type = t; }
};

inline float fxRead(const float* b, int pos, float delay) {
    float p = pos - delay; while (p < 0) p += FX_LEN;
    int i = (int)p; float f = p - i; return b[i % FX_LEN] + (b[(i + 1) % FX_LEN] - b[i % FX_LEN]) * f;
}

inline void fxProcess(const Fx& f, FxState& s, float& l, float& r, int bpm) {
    if (f.type == FX_NONE || f.type >= FX_TYPES) return;
    if (s.type != f.type) s.reset(f.type);
    const float SR = 48000, TAU = 6.28318530718f;
    float a = f.a / 100.0f, b = f.b / 100.0f, c = f.c / 100.0f;
    float* x[2] = {&l, &r};
    switch (f.type) {
        case FX_EQ: { float gl = powf(10, (a - 0.5f) * 1.5f), gm = powf(10, (b - 0.5f) * 1.5f), gh = powf(10, (c - 0.5f) * 1.5f);
            for (int n = 0; n < 2; n++) { float in = *x[n]; s.z[n][0] += 0.0322f * (in - s.z[n][0]); s.z[n][1] += 0.41f * (in - s.z[n][1]);
                float lo = s.z[n][0], hi = in - s.z[n][1]; *x[n] = lo * gl + (in - lo - hi) * gm + hi * gh; } } break;
        case FX_REVERB: { static const int comb[2][4] = {{1557, 1617, 1491, 1422}, {1580, 1640, 1514, 1445}}, ap[2][2] = {{556, 441}, {579, 464}};
            float fb = 0.7f + a * 0.27f, damp = 0.75f - b * 0.65f;
            for (int n = 0; n < 2; n++) {
                float in = *x[n] * 0.25f, out = 0; int base = 0;
                for (int k = 0; k < 4; k++) { float* d = s.buf[n] + base; int& i = s.idx[n][k]; float y = d[i];
                    s.z[n][k] = y * (1 - damp) + s.z[n][k] * damp; d[i] = in + s.z[n][k] * fb; if (++i >= comb[n][k]) i = 0; out += y; base += comb[n][k]; }
                for (int k = 0; k < 2; k++) { float* d = s.buf[n] + base; int& i = s.idx[n][4 + k]; float y = d[i];
                    d[i] = out + y * 0.5f; out = y - out; if (++i >= ap[n][k]) i = 0; base += ap[n][k]; }
                *x[n] = *x[n] * (1 - c) + out * c;
            } } break;
        case FX_DELAY: { // sincronizado: 1/16, 1/8, 3/16 o 1/4
            float steps = a < 0.25f ? 1 : a < 0.5f ? 2 : a < 0.75f ? 3 : 4, t = steps * SR * 15.0f / bpm; if (t > FX_LEN - 2) t = FX_LEN - 2;
            for (int n = 0; n < 2; n++) { float y = fxRead(s.buf[n], s.pos, t); s.buf[n][s.pos] = *x[n] + y * b * 0.9f; *x[n] += y * c; }
            s.pos = (s.pos + 1) % FX_LEN; } break;
        case FX_COMP: { float m = fmaxf(fabsf(l), fabsf(r)); s.env += (m > s.env ? 0.01f : 0.0004f) * (m - s.env);
            float db = 20 * log10f(s.env + 1e-6f), th = -40 + a * 40, ratio = 1 + b * 19, cut = db > th ? (th - db) * (1 - 1 / ratio) : 0;
            float g = powf(10, (cut + c * 18) / 20); l *= g; r *= g; } break;
        case FX_LIMIT: { float in = 1 + c * 3, ceil = 0.1f + a * 0.89f; l *= in; r *= in;
            float m = fmaxf(fabsf(l), fabsf(r)); if (m > s.env) s.env = m; else s.env += (m - s.env) * (0.00005f + (1 - b) * 0.002f);
            if (s.env > ceil) { float g = ceil / s.env; l *= g; r *= g; } } break;
        case FX_DIST: case FX_SAT: { float drive = 1 + a * (f.type == FX_DIST ? 30 : 5), k = 0.05f + b * 0.9f;
            for (int n = 0; n < 2; n++) { float in = *x[n] * drive;
                float y = f.type == FX_DIST ? (in > 1 ? 1 : in < -1 ? -1 : in) * 0.6f : tanhf(in) / tanhf(drive > 1 ? drive * 0.6f : 1) * 0.6f;
                s.z[n][0] += k * (y - s.z[n][0]); *x[n] = *x[n] * (1 - c) + s.z[n][0] * c; } } break;
        case FX_CHORUS: case FX_FLANGER: { bool fl = f.type == FX_FLANGER;
            s.lfo += (0.05f + a * (fl ? 1.5f : 3)) / SR; if (s.lfo >= 1) s.lfo -= 1;
            for (int n = 0; n < 2; n++) { float w = 0.5f + 0.5f * sinf(TAU * (s.lfo + n * 0.25f));
                float d = fl ? 24 + w * b * 280 : 700 + w * b * 500, y = fxRead(s.buf[n], s.pos, d);
                s.buf[n][s.pos] = *x[n] + (fl ? y * c * 0.9f : 0); *x[n] = fl ? (*x[n] + y) * 0.7f : *x[n] * (1 - c * 0.5f) + y * c * 0.8f; }
            s.pos = (s.pos + 1) % FX_LEN; } break;
        case FX_PHASER: { s.lfo += (0.05f + a * 2) / SR; if (s.lfo >= 1) s.lfo -= 1;
            for (int n = 0; n < 2; n++) { float w = 0.5f + 0.5f * sinf(TAU * (s.lfo + n * 0.25f)), k = tanf(3.14159265f * (200 + w * b * 3000) / SR), g = (k - 1) / (k + 1);
                float y = *x[n] + s.z[n][7] * c * 0.85f;
                for (int q = 0; q < 4; q++) { float o = g * y + s.z[n][q]; s.z[n][q] = y - g * o; y = o; }
                s.z[n][7] = y; *x[n] = (*x[n] + y) * 0.7f; } } break;
        case FX_FILTER: { float g = tanf(3.14159265f * fminf(30 * powf(2, a * 9.2f), 18000) / SR), k = 2 - 1.9f * b;
            float a1 = 1 / (1 + g * (g + k)), a2 = g * a1;
            for (int n = 0; n < 2; n++) { float in = *x[n], v3 = in - s.z[n][1], v1 = a1 * s.z[n][0] + a2 * v3, v2 = s.z[n][1] + g * v1;
                s.z[n][0] = 2 * v1 - s.z[n][0]; s.z[n][1] = 2 * v2 - s.z[n][1];
                *x[n] = c < 0.34f ? v2 : c < 0.67f ? in - k * v1 - v2 : v1; } } break; // paso bajo, alto o banda
        default: { // estéreo: retardo corto en un lado y control de anchura
            float mid = (l + r) * 0.5f; s.buf[0][s.pos] = mid; float late = fxRead(s.buf[0], s.pos, 1 + b * 1400); s.pos = (s.pos + 1) % FX_LEN;
            float side = (l - r) * 0.5f * (a * 2) + (mid - late) * 0.5f * a;
            l = l * (1 - c) + (mid + side) * c; r = r * (1 - c) + (mid - side) * c; } break;
    }
}
