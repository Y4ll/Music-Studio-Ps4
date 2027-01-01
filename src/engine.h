// Motor de audio portable: kits sintetizados, secuenciador exacto por muestra y voces.
// El hilo de interfaz publica copias del patrón y golpes; el hilo de audio nunca espera.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "synth.h"
#include "fx.h"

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

struct Pat { int len; uint8_t step[DRUMS][STEPS]; int count[ITRACKS]; Note note[ITRACKS][NOTES]; };
struct AudioTake { uint32_t offset, len; float gain; }; // posición dentro de la memoria de grabaciones
struct EngineState {
    int bpm = 120, swing = 0, kit = 0, tonic = 0, cur = 0, bars = 16; // cur: patrón en bucle
    uint8_t vol[DRUMS] = {0}, mute[DRUMS] = {0}, solo[DRUMS] = {0};
    int8_t pan[DRUMS] = {0};
    Patch patch[ITRACKS] = {presetPatch(0), presetPatch(4), presetPatch(8), presetPatch(9)};
    Pat pat[4] = {};
    Song song;
    AudioTake take[TAKES] = {};
    EngineState() { defaultSong(song); for (int i = 0; i < 4; i++) pat[i].len = 16; }
};

struct Voice { const float* data = 0; int len = 0, track = 0; double pos = 0, rate = 1; float l = 0, r = 0, fade = 1, fadeStep = 0; };
// pitch >= 0: nota del instrumento "track". pitch -2: escuchar la toma "track". pitch -3: saltar al paso "vel".
struct Hit { int track, vel, skip, pitch; long gate; };

#define MON_LEN 8192
struct Engine {
    EngineState shared, local; char lock = 0; unsigned version = 0, seen = 0;
    Hit ring[64]; unsigned head = 0, tail = 0;
    Voice voice[VOICES]; int skip[DRUMS]; Synth synth;
    bool running = false; int mode = 0, next = 0, cur = 0; double left = 0, dur = 1, time = 0;
    int position = 0;  // paso del patrón * 1000 + fracción
    int songStep = 0;  // paso actual de la canción
    int ended = 0;     // la canción llegó al final sin bucle
    int endless = 0;   // grabando: no parar ni volver al principio
    const int16_t* pool = 0; // memoria de grabaciones (48 kHz mono)
    float mon[MON_LEN]; unsigned monHead = 0, monTail = 0; int monitor = 0, monChannel = 5;
    int previewTake = -1; double previewPos = 0;
    int meter[STRIPS] = {0};
    FxState fx[CHANNELS][SLOTS], sendRev, sendDly;

    Engine() { for (int i = 0; i < DRUMS; i++) skip[i] = -1; for (auto& c : fx) for (auto& f : c) f.reset(0); sendRev.reset(FX_REVERB); sendDly.reset(FX_DELAY); }

    void publish(const EngineState& s) {
        while (__atomic_test_and_set(&lock, __ATOMIC_ACQUIRE)) {}
        shared = s; version++; __atomic_clear(&lock, __ATOMIC_RELEASE);
    }
    void note(int track, int pitch, int vel, long gate = 14400) { push(Hit{track, vel, -1, pitch, gate}); }
    void hit(int track, int vel, int skipStep = -1) { push(Hit{track, vel, skipStep, -1, 0}); }
    void listen(int take) { push(Hit{take, 0, -1, -2, 0}); }
    void seek(int step) { push(Hit{0, step, -1, -3, 0}); }
    void push(const Hit& x) {
        unsigned h = head; if (h - __atomic_load_n(&tail, __ATOMIC_ACQUIRE) >= 64) return;
        ring[h % 64] = x; __atomic_store_n(&head, h + 1, __ATOMIC_RELEASE);
    }
    // Entrada del micrófono para monitorizar (la escribe el hilo del micrófono).
    void feedMonitor(float x) { unsigned h = monHead; if (h - __atomic_load_n(&monTail, __ATOMIC_ACQUIRE) >= MON_LEN) return; mon[h % MON_LEN] = x; __atomic_store_n(&monHead, h + 1, __ATOMIC_RELEASE); }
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
    // part: 0 todo, 1 batería, 2-5 un instrumento.
    void trigger(const Pat& p, int step, int part, double stepLen) {
        if (part <= 1) for (int d = 0; d < DRUMS; d++) {
            if (skip[d] == step) { skip[d] = -1; continue; }
            if (p.step[d][step]) start(d, p.step[d][step]);
        }
        for (int t = 0; t < ITRACKS; t++) {
            if (part && part != t + 2) continue;
            for (int n = 0; n < p.count[t]; n++) { const Note& nt = p.note[t][n]; if (nt.start == step) synth.noteOn(local.patch[t], t, nt.pitch, nt.vel, (long)(nt.len * stepLen) - 48); }
        }
    }
    static float dbGain(int db) { return powf(10.0f, db / 20.0f); }

    // Suma el resultado a 'out' (estéreo 48 kHz). play: 0 parado, 2 patrón, 3 canción. 'master' va de 0 a 1.
    void render(int16_t* out, int frames, int play, float master) {
        if (version != seen && !__atomic_test_and_set(&lock, __ATOMIC_ACQUIRE)) { local = shared; seen = version; __atomic_clear(&lock, __ATOMIC_RELEASE); }
        const double stepLen = 48000.0 * 60.0 / local.bpm / 4.0, sw = local.swing / 200.0;
        bool on = play >= 2;
        if (play != mode) {
            if (mode >= 2) synth.releaseAll();
            if (on) { next = 0; cur = 0; left = 0; time = 0; ended = 0; for (int i = 0; i < DRUMS; i++) skip[i] = -1; }
            mode = play;
        }
        running = on;
        for (unsigned h = __atomic_load_n(&head, __ATOMIC_ACQUIRE); tail != h; __atomic_store_n(&tail, tail + 1, __ATOMIC_RELEASE)) {
            Hit x = ring[tail % 64];
            if (x.pitch == -3) { next = x.vel; left = 0; time = x.vel * stepLen; continue; }
            if (x.pitch == -2) { previewTake = x.track; previewPos = 0; continue; }
            if (x.pitch >= 0) { synth.noteOn(local.patch[x.track], x.track, x.pitch, x.vel, x.gate); continue; }
            start(x.track, x.vel);
            if (x.skip >= 0) skip[x.track] = x.skip;
        }
        const Song& sg = local.song;
        bool anySolo = false; for (int c = 0; c < CHANNELS; c++) anySolo = anySolo || sg.ch[c].solo;
        int bar = mode == 3 ? songStep / 16 : -1;
        float gl[CHANNELS], gr[CHANNELS], peak[STRIPS] = {0};
        for (int c = 0; c < CHANNELS; c++) {
            const Channel& h = sg.ch[c];
            int vol = h.vol; if (bar >= 0 && bar < MAXBARS && sg.autom[c][bar]) vol = sg.autom[c][bar] - 1;
            float g = (vol / 80.0f) * (vol / 80.0f) * dbGain(h.gain), p = h.pan / 10.0f;
            if (h.mute || (anySolo && !h.solo)) g = 0;
            gl[c] = g * (p > 0 ? 1 - p : 1); gr[c] = g * (p < 0 ? 1 + p : 1);
        }
        const Channel& m = sg.ch[MASTER];
        float mg = m.mute ? 0 : (m.vol / 80.0f) * (m.vol / 80.0f) * dbGain(m.gain) * master, mp = m.pan / 10.0f;
        const Fx rev = {FX_REVERB, 60, 55, 100}, dly = {FX_DELAY, 60, 40, 100};
        int monCh = __atomic_load_n(&monChannel, __ATOMIC_RELAXED);
        bool monOn = __atomic_load_n(&monitor, __ATOMIC_RELAXED) != 0;
        // Si el monitor se atrasa, se salta lo viejo para no acumular latencia.
        unsigned mh = __atomic_load_n(&monHead, __ATOMIC_ACQUIRE);
        if (!monOn) __atomic_store_n(&monTail, mh, __ATOMIC_RELEASE);
        else if (mh - monTail > 2048) __atomic_store_n(&monTail, mh - 512, __ATOMIC_RELEASE);

        for (int i = 0; i < frames; i++) {
            if (running) {
                if (left <= 0) {
                    if (mode == 3) {
                        int total = local.bars * 16;
                        if (next >= total && !__atomic_load_n(&endless, __ATOMIC_RELAXED)) {
                            if (sg.loop) { next = 0; time = 0; } else { running = false; __atomic_store_n(&ended, 1, __ATOMIC_RELEASE); }
                        }
                        if (running) { cur = next++; __atomic_store_n(&songStep, cur, __ATOMIC_RELAXED); }
                    } else { int len = local.pat[local.cur].len; cur = next % len; next = (cur + 1) % len; }
                    if (running) {
                        dur = stepLen * (cur % 2 ? 1 - sw : 1 + sw); left += dur;
                        if (mode == 2) trigger(local.pat[local.cur], cur, 0, stepLen);
                        else for (int k = 0; k < sg.nclips; k++) {
                            const Clip& cl = sg.clip[k];
                            if (cl.kind || cur < cl.start || cur >= cl.start + cl.len) continue;
                            const Pat& p = local.pat[cl.src & 3];
                            trigger(p, (cur - cl.start + cl.offset) % p.len, cl.part, stepLen);
                        }
                    }
                }
                left -= 1;
            }
            float bus[CHANNELS][2] = {{0}};
            for (Voice& v : voice) {
                if (!v.data) continue;
                int a = (int)v.pos;
                if (a >= v.len - 1 || v.fade <= 0) { v.data = 0; continue; }
                float f = (float)(v.pos - a), x = (v.data[a] + (v.data[a + 1] - v.data[a]) * f) * v.fade;
                bus[0][0] += x * v.l; bus[0][1] += x * v.r; v.pos += v.rate; v.fade -= v.fadeStep;
            }
            float inst[ITRACKS] = {0}; synth.next(inst);
            for (int t = 0; t < ITRACKS; t++) bus[1 + t][0] = bus[1 + t][1] = inst[t];
            if (running && mode == 3 && pool) {
                for (int k = 0; k < sg.nclips; k++) {
                    const Clip& cl = sg.clip[k]; if (!cl.kind || cl.src >= TAKES) continue;
                    double rel = time - cl.start * stepLen;
                    if (rel < 0 || rel >= cl.len * stepLen) continue;
                    const AudioTake& tk = local.take[cl.src]; long at = (long)(rel + cl.offset * stepLen);
                    if (at >= (long)tk.len) continue;
                    float x = pool[tk.offset + at] / 32768.0f * tk.gain; int c = 5 + (cl.part & 3);
                    bus[c][0] += x; bus[c][1] += x;
                }
                time += 1;
            }
            if (previewTake >= 0) {
                const AudioTake& tk = local.take[previewTake];
                if (!pool || previewPos >= tk.len) previewTake = -1;
                else { float x = pool[tk.offset + (long)previewPos] / 32768.0f * tk.gain; bus[5][0] += x; bus[5][1] += x; previewPos += 1; }
            }
            if (monOn && monTail != __atomic_load_n(&monHead, __ATOMIC_ACQUIRE)) {
                float x = mon[monTail % MON_LEN]; __atomic_store_n(&monTail, monTail + 1, __ATOMIC_RELEASE);
                int c = monCh >= 0 && monCh < CHANNELS ? monCh : 5; bus[c][0] += x; bus[c][1] += x;
            }
            float l = 0, r = 0, rl = 0, rr = 0, dl = 0, dr = 0;
            for (int c = 0; c < CHANNELS; c++) {
                const Channel& h = sg.ch[c];
                float a = bus[c][0], b = bus[c][1];
                for (int q = 0; q < SLOTS; q++) fxProcess(h.fx[q], fx[c][q], a, b, local.bpm);
                a *= gl[c]; b *= gr[c];
                float pk = fmaxf(fabsf(a), fabsf(b)); if (pk > peak[c]) peak[c] = pk;
                l += a; r += b;
                rl += a * h.sendRev / 10.0f; rr += b * h.sendRev / 10.0f; dl += a * h.sendDly / 10.0f; dr += b * h.sendDly / 10.0f;
            }
            fxProcess(rev, sendRev, rl, rr, local.bpm); fxProcess(dly, sendDly, dl, dr, local.bpm);
            float outl = (l + rl + dl) * mg * (mp > 0 ? 1 - mp : 1), outr = (r + rr + dr) * mg * (mp < 0 ? 1 + mp : 1);
            // Limitador suave: lineal hasta 0,7 y sin recorte duro por encima.
            float in[2] = {outl, outr};
            for (int c = 0; c < 2; c++) {
                float x = in[c], a = fabsf(x);
                if (a > 0.7f) x = (x < 0 ? -1 : 1) * (0.7f + 0.3f * tanhf((a - 0.7f) / 0.3f));
                if (fabsf(x) > peak[MASTER]) peak[MASTER] = fabsf(x);
                int sum = out[i * 2 + c] + (int)(x * 32767);
                out[i * 2 + c] = (int16_t)(sum > 32767 ? 32767 : sum < -32768 ? -32768 : sum);
            }
        }
        for (int c = 0; c < STRIPS; c++) {
            int old = meter[c] * 9 / 10, now = (int)(fminf(peak[c], 1) * 1000);
            __atomic_store_n(&meter[c], now > old ? now : old, __ATOMIC_RELAXED);
        }
        int frac = (int)((1 - left / dur) * 1000); frac = frac < 0 ? 0 : frac > 999 ? 999 : frac;
        __atomic_store_n(&position, running ? cur * 1000 + frac : 0, __ATOMIC_RELAXED);
    }
};
