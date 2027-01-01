// Datos de la canción: canales de mezcla, clips de la playlist, tomas y automatización.
#pragma once
#include <stdint.h>
#include <string.h>

#define CHANNELS 9 // 0 batería, 1-4 instrumentos, 5-8 voces
#define STRIPS 10  // canales + master (índice 9)
#define MASTER 9
#define SLOTS 4
#define LANES 8
#define CLIPS 128
#define TAKES 32
#define MAXBARS 512
#define FX_TYPES 13

struct Fx { uint8_t type, a, b, c; };
struct Channel { char name[13]; uint8_t color, vol; int8_t pan, gain; uint8_t mute, solo, sendRev, sendDly; Fx fx[SLOTS]; };
// start/len/offset en pasos de 1/16. kind 0: patrón (src = A..D, part 0 todo, 1 batería, 2-5 instrumento).
// kind 1: audio (src = toma, part = pista de voz 0-3).
struct Clip { uint16_t start, len, offset; uint8_t lane, kind, src, part; };
// Una toma es un trozo (en muestras) de un archivo de audio; cortar no destruye el original.
struct Take { uint32_t file, start, len; uint8_t gain, pad[3]; };

// Afinador. mode 0 natural, 1 hard; speed*2 = milisegundos; range 0-3.
struct TuneParams { uint8_t mode, speed, humanize, flex, amount, range; int8_t shift; };

struct Song {
    Channel ch[STRIPS];
    Clip clip[CLIPS]; int nclips;
    Take take[TAKES]; int ntakes;
    uint8_t marker[MAXBARS / 8];
    uint8_t autom[CHANNELS][MAXBARS]; // 0 sin dato; si no, volumen + 1
    int loop;
    TuneParams tune;
};

inline void defaultSong(Song& s) {
    memset(&s, 0, sizeof s);
    static const char* names[STRIPS] = {"Batería", "Inst 1", "Inst 2", "Inst 3", "Inst 4", "Voz 1", "Voz 2", "Voz 3", "Voz 4", "Master"};
    for (int i = 0; i < STRIPS; i++) { strncpy(s.ch[i].name, names[i], 12); s.ch[i].vol = 80; s.ch[i].color = (uint8_t)(i == 0 ? 0 : i < 5 ? 1 : i < 9 ? 2 : 3); }
    s.loop = 1;
    s.tune = TuneParams{0, 30, 50, 40, 85, 3, 0};
}
