// Lógica portable (sin llamadas a PS4): texto, dibujo, tono, WAV y medidores.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "font_data.h"

struct Canvas {
    uint32_t* px; int w, h;
    void rect(int x, int y, int rw, int rh, uint32_t c) {
        if (x < 0) { rw += x; x = 0; }
        if (y < 0) { rh += y; y = 0; }
        if (x + rw > w) rw = w - x;
        if (y + rh > h) rh = h - y;
        for (int j = 0; j < rh; j++) {
            uint32_t* p = px + (size_t)(y + j) * w + x;
            for (int i = 0; i < rw; i++) p[i] = c;
        }
    }
    // Texto UTF-8 limitado a Latin-1.
    void text(int x, int y, const char* s, uint32_t c, int scale = 1) {
        const unsigned char* p = (const unsigned char*)s;
        while (*p) {
            unsigned ch = *p++;
            if (ch >= 0xC0 && (*p & 0xC0) == 0x80) ch = ((ch & 0x1F) << 6) | (*p++ & 0x3F);
            if (ch < 32 || ch > 255) ch = '?';
            for (int r = 0; r < 28; r++)
                for (int b = 0; b < 14; b++)
                    if (kFont[ch - 32][r] & (1 << b)) rect(x + b * scale, y + r * scale, scale, scale, c);
            x += 14 * scale;
        }
    }
};

// Seno estéreo a 48 kHz con rampa para evitar clics.
struct Tone {
    float phase = 0, gain = 0;
    void render(int16_t* out, int frames, bool on) {
        for (int i = 0; i < frames; i++) {
            gain += ((on ? 0.25f : 0.0f) - gain) * 0.005f;
            int16_t s = (int16_t)(sinf(phase) * gain * 32767.0f);
            out[i * 2] = out[i * 2 + 1] = s;
            phase += 6.28318530718f * 440.0f / 48000.0f;
            if (phase > 6.28318530718f) phase -= 6.28318530718f;
        }
    }
};

inline int peakOf(const int16_t* s, int n) {
    int p = 0;
    for (int i = 0; i < n; i++) { int v = s[i] < 0 ? -s[i] : s[i]; if (v > p) p = v; }
    return p;
}

// Suma a 'out' (48 kHz estéreo) una grabación mono/estéreo de otra frecuencia.
// Devuelve false al llegar al final.
inline bool mixRecording(int16_t* out, int frames, const int16_t* rec, size_t recFrames,
                         int channels, int rate, double* pos) {
    for (int i = 0; i < frames; i++) {
        size_t a = (size_t)*pos;
        if (a >= recFrames) return false;
        size_t b = a + 1 < recFrames ? a + 1 : a;
        float t = (float)(*pos - (double)a);
        for (int c = 0; c < 2; c++) {
            int sc = channels == 2 ? c : 0;
            float v = rec[a * channels + sc] * (1 - t) + rec[b * channels + sc] * t + out[i * 2 + c];
            out[i * 2 + c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        *pos += rate / 48000.0;
    }
    return true;
}

// WAV PCM 16 bits. La PS4 y los PC usados son little-endian.
inline bool writeWav(const char* path, const int16_t* data, size_t frames, int channels, int rate) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    uint32_t bytes = (uint32_t)(frames * channels * 2);
    uint32_t riff = 36 + bytes, fmtLen = 16, sr = (uint32_t)rate, byteRate = (uint32_t)(rate * channels * 2);
    uint16_t pcm = 1, ch = (uint16_t)channels, align = (uint16_t)(channels * 2), bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmtLen, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&byteRate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
    bool ok = fwrite(data, 1, bytes, f) == bytes;
    return fclose(f) == 0 && ok;
}
