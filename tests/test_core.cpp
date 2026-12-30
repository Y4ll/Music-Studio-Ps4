#include <assert.h>
#include <stdlib.h>
#include "../src/core.h"
int main() {
    // Tono: 440 Hz durante 1 s y sin saltos.
    static int16_t t[48000 * 2]; Tone tone; tone.render(t, 48000, true);
    int cross = 0; for (int i = 1; i < 48000; i++) { if (t[(i-1)*2] < 0 && t[i*2] >= 0) cross++; assert(abs(t[i*2] - t[(i-1)*2]) < 600); }
    assert(cross >= 439 && cross <= 441);
    // Remuestreo 16 kHz -> 48 kHz: 100 muestras duran 300.
    int16_t rec[100]; for (int i = 0; i < 100; i++) rec[i] = 1000;
    int16_t out[1024] = {0}; double pos = 0;
    assert(!mixRecording(out, 512, rec, 100, 1, 16000, &pos));
    int n = 0; for (int i = 0; i < 512; i++) if (out[i*2]) n++; assert(n >= 299 && n <= 301);
    // Saturación sin desbordar.
    int16_t hot[2] = {32000, 32000}, loud[2] = {32000, 32000}; pos = 0;
    mixRecording(hot, 1, loud, 1, 2, 48000, &pos); assert(hot[0] == 32767);
    // Cabecera WAV.
    assert(writeWav("build/t.wav", rec, 100, 1, 16000));
    FILE* f = fopen("build/t.wav", "rb"); unsigned char h[44]; assert(fread(h, 1, 44, f) == 44);
    fseek(f, 0, SEEK_END); assert(ftell(f) == 244); fclose(f);
    assert(!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVEfmt ", 8) && h[24] == 0x80 && h[25] == 0x3E);
    puts("Pruebas del nucleo: OK");
}
