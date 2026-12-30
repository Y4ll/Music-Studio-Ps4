// Declaraciones que el SDK OpenOrbis no trae completas. Se declaran aquí a partir de
// código de terceros y NO están verificadas en hardware: este diagnóstico las prueba.
#pragma once
#include <stdint.h>

extern "C" {
// Firma usada por el puerto OpenOrbis de openal-soft.
int32_t sceAudioInOpen(int32_t user, int32_t type, int32_t index, uint32_t grain, uint32_t freq, uint32_t format);
int32_t sceAudioInHqOpen(int32_t user, int32_t type, int32_t index, uint32_t grain, uint32_t freq, uint32_t format);
int32_t sceAudioInInput(int32_t handle, void* dest);
int32_t sceAudioInClose(int32_t handle);

// Estructuras tomadas del módulo de ratón de emuladores de PS4 (40 bytes).
struct MouseData {
    uint64_t timestamp; uint8_t connected; uint8_t pad[3]; uint32_t buttons;
    int32_t x, y, wheel, tilt; uint8_t reserved[8];
};
struct MouseOpenParam { uint8_t behavior; uint8_t reserved[7]; };
int32_t sceMouseInit(void);
int32_t sceMouseOpen(int32_t user, int32_t type, int32_t index, const MouseOpenParam* p);
int32_t sceMouseRead(int32_t handle, MouseData* data, int32_t num);

struct KbData {
    uint32_t timestamp; uint8_t padding[12]; int32_t unk1; int32_t nkeys;
    uint32_t locks; uint32_t mods; uint16_t keycodes[32];
};
int32_t sceKeyboardInit(void);
int32_t sceKeyboardOpen(int32_t user, int32_t type, int32_t index, void* param);
int32_t sceKeyboardReadState(int32_t handle, KbData* data);
}
static_assert(sizeof(MouseData) == 40, "MouseData");
