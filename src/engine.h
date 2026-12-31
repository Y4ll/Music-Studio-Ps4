// Motor de audio portable: kits sintetizados, secuenciador exacto por muestra y voces.
// El hilo de interfaz publica copias del patrón y golpes; el hilo de audio nunca espera.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "synth.h"

#define DRUMS 10
#define ITRACKS 4
#define NOTES 128
#define STEPS 64
#define KITS 4
#define KIT_LEN 72000 // 1,5 s a 48 kHz
#define VOICES 32

static const char* kDrumNames[2][DRUMS] = {
    {"Bombo", "Caja", "Palmada", "Hi-hat", "Hat abierto", "Tom", "Percusión", "808", "Crash", "Platillo"},
    {"Kick", "Snare", "Clap", "Hi-hat", "Open hat", "Tom", "Perc", "808", "Crash", "Cymbal"}};

struct Note { uint8_t start, len, pitch, vel; }; // en pasos de 1/16; pitch MIDI
static const char* kKitNames[KITS] = {"Trap", "Drill", "Reggaetón", "Pop"};

struct KitBank { float s[KITS][DRUMS][KIT_LEN]; int len[KITS][DRUMS]; bool ready; };
inline KitBank& kitBank() { static KitBank b; return b; }

// Todos los sonidos se generan aquí: no hay muestras de terceros.
inline void buildKits() {
    KitBank& b = kitBank(); if (b.ready) return;
    const float SR = 48000, TAU = 6.28318530718f;
    struct K { float kickF, kickDecay, snareF, snareNoise, hatDecay, tomF, subDecay, drive; };
    static const K k[KITS] = {
        {48, 0.32f, 190, 0.17f, 0.030f, 110, 0.80f, 1.8f},  // Trap
        {44, 0.26f, 215, 0.13f, 0.024f, 95, 0.95f, 2.6f},   // Drill
        {62, 0.18f, 235, 0.10f, 0.038f, 160, 0.40f, 1.3f},  // Reggaetón
        {56, 0.22f, 180, 0.15f, 0.048f, 130, 0.50f, 1.1f}}; // Pop
    for (int q = 0; q < KITS; q++) for (int d = 0; d < DRUMS; d++) {
        const K& c = k[q]; uint32_t seed = 12345u + q * 97 + d;
        float phase = 0, last = 0, hp = 0, peak = 0.0001f;
        float* o = b.s[q][d];
        for (int i = 0; i < KIT_LEN; i++) {
            float t = i / SR;
            seed = seed * 1664525u + 1013904223u;
            float noise = (seed >> 8) / 8388608.0f - 1;
            hp = 0.6f * (hp + noise - last); last = noise; // ruido sin graves
            float v = 0, f;
            switch (d) {
                case 0: f = c.kickF + 110 * expf(-t * 40); phase += TAU * f / SR;
                        v = tanhf(sinf(phase) * c.drive) * expf(-t / c.kickDecay); break;
                case 1: phase += TAU * c.snareF / SR;
                        v = sinf(phase) * expf(-t / 0.07f) * 0.6f + hp * expf(-t / c.snareNoise); break;
                case 2: { float e = 0; for (int n = 0; n < 3; n++) { float u = t - n * 0.011f; if (u >= 0 && u < 0.011f) e = expf(-u / 0.004f); }
                          if (t >= 0.033f) e = expf(-(t - 0.033f) / (c.snareNoise * 0.8f));
                          v = hp * e; } break;
                case 3: v = hp * expf(-t / c.hatDecay); break;
                case 4: v = hp * expf(-t / (c.hatDecay * 9)); break;
                case 5: f = c.tomF * (1 + 0.5f * expf(-t * 18)); phase += TAU * f / SR;
                        v = sinf(phase) * expf(-t / 0.22f); break;
                case 6: phase += TAU * (q == 2 ? 900.0f : 1700.0f) / SR;
                        v = (sinf(phase) + 0.3f * hp) * expf(-t / 0.028f); break;
                case 7: f = 65.406f * (1 + 0.6f * expf(-t * 35)); phase += TAU * f / SR; // Do2
                        v = tanhf(sinf(phase) * c.drive) * expf(-t / c.subDecay); break;
                case 8: v = hp * expf(-t / (0.30f + c.hatDecay * 4)); break; // crash
                default: { static const float fr[4] = {523, 847, 1337, 2113}; // platillo (ride)
                    float m = 0; for (int n = 0; n < 4; n++) m += sinf(TAU * fr[n] * (2 + q * 0.11f) * t) > 0 ? 0.25f : -0.25f;
                    v = (m * 0.8f + hp * 0.25f) * expf(-t / 0.45f); } break;
            }
            float attack = i < 24 ? i / 24.0f : 1, tail = i > KIT_LEN - 960 ? (KIT_LEN - i) / 960.0f : 1;
            o[i] = v * attack * tail;
            if (fabsf(o[i]) > peak) peak = fabsf(o[i]);
        }
        static const float level[DRUMS] = {0.95f, 0.75f, 0.65f, 0.38f, 0.38f, 0.70f, 0.50f, 0.85f, 0.50f, 0.35f};
        int len = 1;
        for (int i = 0; i < KIT_LEN; i++) { o[i] *= level[d] / peak; if (fabsf(o[i]) > 0.0005f) len = i + 1; }
        b.len[q][d] = len;
    }
    b.ready = true;
}

struct EngineState {
    int bpm = 120, swing = 0, kit = 0, tonic = 0, len = 16;
    uint8_t step[DRUMS][STEPS] = {{0}}, vol[DRUMS] = {0}, mute[DRUMS] = {0}, solo[DRUMS] = {0};
    int8_t pan[DRUMS] = {0};
    Patch patch[ITRACKS] = {presetPatch(0), presetPatch(4), presetPatch(8), presetPatch(9)};
    int count[ITRACKS] = {0}; Note note[ITRACKS][NOTES] = {};
};

struct Voice { const float* data = 0; int len = 0, track = 0; double pos = 0, rate = 1; float l = 0, r = 0, fade = 1, fadeStep = 0; };
struct Hit { int track, vel, skip, pitch; long gate; }; // pitch >= 0: nota del instrumento "track"

struct Engine {
    EngineState shared, local; char lock = 0;
    Hit ring[64]; unsigned head = 0, tail = 0;
    Voice voice[VOICES]; int skip[DRUMS]; Synth synth;
    bool running = false; int next = 0, cur = 0; double left = 0, dur = 1;
    int position = 0; // paso * 1000 + fracción, para la interfaz

    Engine() { for (int i = 0; i < DRUMS; i++) skip[i] = -1; }

    void publish(const EngineState& s) {
        while (__atomic_test_and_set(&lock, __ATOMIC_ACQUIRE)) {}
        shared = s; __atomic_clear(&lock, __ATOMIC_RELEASE);
    }
    // skipStep: paso que el secuenciador no debe repetir porque ya sonó al grabarlo.
    void note(int track, int pitch, int vel, long gate = 14400) { push(Hit{track, vel, -1, pitch, gate}); }
    void hit(int track, int vel, int skipStep = -1) { push(Hit{track, vel, skipStep, -1, 0}); }
    void push(const Hit& x) {
        unsigned h = head; if (h - __atomic_load_n(&tail, __ATOMIC_ACQUIRE) >= 64) return;
        ring[h % 64] = x; __atomic_store_n(&head, h + 1, __ATOMIC_RELEASE);
    }
    int activeVoices() const { int n = 0; for (const Voice& v : voice) if (v.data) n++; return n; }

    void start(int d, int vel) {
        const EngineState& s = local; KitBank& b = kitBank();
        if (s.mute[d]) return;
        for (int i = 0; i < DRUMS; i++) if (s.solo[i] && !s.solo[d]) return;
        // El hat cerrado corta al abierto; el 808 y cada sonido se cortan a sí mismos.
        for (Voice& v : voice) if (v.data && (v.track == d || (d == 3 && v.track == 4))) v.fadeStep = 1.0f / 240;
        Voice* slot = &voice[0];
        for (Voice& v : voice) { if (!v.data) { slot = &v; break; } if (v.pos > slot->pos) slot = &v; }
        float gain = s.vol[d] / 10.0f * (vel > 1 ? 1.0f : 0.68f), pan = s.pan[d] / 10.0f;
        Voice v; v.data = b.s[s.kit][d]; v.len = b.len[s.kit][d]; v.track = d;
        v.rate = d == 7 ? pow(2.0, s.tonic / 12.0) : 1.0;
        v.l = gain * (pan > 0 ? 1 - pan : 1); v.r = gain * (pan < 0 ? 1 + pan : 1);
        *slot = v;
    }

    // Suma el resultado a 'out' (estéreo 48 kHz). 'master' va de 0 a 1.
    void render(int16_t* out, int frames, bool play, float master) {
        if (!__atomic_test_and_set(&lock, __ATOMIC_ACQUIRE)) { local = shared; __atomic_clear(&lock, __ATOMIC_RELEASE); }
        if (play && !running) { next = 0; cur = 0; left = 0; for (int i = 0; i < DRUMS; i++) skip[i] = -1; }
        if (!play && running) synth.releaseAll();
        running = play;
        for (unsigned h = __atomic_load_n(&head, __ATOMIC_ACQUIRE); tail != h; __atomic_store_n(&tail, tail + 1, __ATOMIC_RELEASE)) {
            Hit x = ring[tail % 64];
            if (x.pitch >= 0) { synth.noteOn(local.patch[x.track], x.track, x.pitch, x.vel, x.gate); continue; }
            start(x.track, x.vel);
            if (x.skip >= 0) skip[x.track] = x.skip;
        }
        const double stepLen = 48000.0 * 60.0 / local.bpm / 4.0, sw = local.swing / 200.0;
        for (int i = 0; i < frames; i++) {
            if (running) {
                if (left <= 0) {
                    cur = next % local.len; next = (cur + 1) % local.len;
                    dur = stepLen * (cur % 2 ? 1 - sw : 1 + sw); left += dur;
                    for (int d = 0; d < DRUMS; d++) {
                        if (skip[d] == cur) { skip[d] = -1; continue; }
                        if (local.step[d][cur]) start(d, local.step[d][cur]);
                    }
                    for (int t = 0; t < ITRACKS; t++) for (int n = 0; n < local.count[t]; n++) {
                        const Note& nt = local.note[t][n];
                        if (nt.start == cur) synth.noteOn(local.patch[t], t, nt.pitch, nt.vel, (long)(nt.len * stepLen) - 48);
                    }
                }
                left -= 1;
            }
            float l = synth.next(), r = l;
            for (Voice& v : voice) {
                if (!v.data) continue;
                int a = (int)v.pos;
                if (a >= v.len - 1 || v.fade <= 0) { v.data = 0; continue; }
                float f = (float)(v.pos - a), x = (v.data[a] + (v.data[a + 1] - v.data[a]) * f) * v.fade;
                l += x * v.l; r += x * v.r; v.pos += v.rate; v.fade -= v.fadeStep;
            }
            // Limitador suave: lineal hasta 0,7 y sin recorte duro por encima.
            float in[2] = {l * master, r * master};
            for (int c = 0; c < 2; c++) {
                float x = in[c], m = fabsf(x);
                if (m > 0.7f) x = (x < 0 ? -1 : 1) * (0.7f + 0.3f * tanhf((m - 0.7f) / 0.3f));
                int sum = out[i * 2 + c] + (int)(x * 32767);
                out[i * 2 + c] = (int16_t)(sum > 32767 ? 32767 : sum < -32768 ? -32768 : sum);
            }
        }
        int frac = (int)((1 - left / dur) * 1000); frac = frac < 0 ? 0 : frac > 999 ? 999 : frac;
        __atomic_store_n(&position, running ? cur * 1000 + frac : 0, __ATOMIC_RELAXED);
    }
};
