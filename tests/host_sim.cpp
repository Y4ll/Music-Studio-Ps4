// Simulador para PC: sustituye las llamadas de PS4 para ejecutar la app entera,
// pulsar botones en orden y guardar una captura. No demuestra nada sobre el hardware.
#include <stdlib.h>
#include <unistd.h>
#define REPORT_PATH "build/diagnostico.txt"
#define WAV16_PATH  "build/mic_16k.wav"
#define WAV48_PATH  "build/mic_48k.wav"
#define main app_main
#include "../src/main.cpp"
#undef main

static void* fb[2]; static int frameNo = 0, flipped = 0, grain = 256, micRate = 16000, micCh = 1;
static int64_t lastArg = -1;
static void shot() {
    FILE* f = fopen("build/pantalla.ppm", "wb"); fprintf(f, "P6 %d %d 255\n", W, H);
    uint32_t* p = (uint32_t*)fb[flipped];
    for (int i = 0; i < W * H; i++) { unsigned char c[3] = {(unsigned char)(p[i] >> 16), (unsigned char)(p[i] >> 8), (unsigned char)p[i]}; fwrite(c, 1, 3, f); }
    fclose(f);
}
extern "C" {
int sceKernelGetSystemSwVersion(OrbisKernelSwVersion* v) { strcpy(v->VersionString, "SIMULADO (PC)"); return 0; }
size_t sceKernelGetDirectMemorySize() { return (size_t)5 << 30; }
int32_t sceKernelIsNeoMode() { return 0; }
int32_t sceKernelAllocateDirectMemory(off_t, off_t, size_t, size_t, int32_t, off_t* o) { *o = 0; return 0; }
int32_t sceKernelMapDirectMemory(void** a, size_t n, int32_t, int32_t, off_t, size_t) { *a = calloc(1, n); return 0; }
int32_t sceKernelUsleep(uint32_t us) { usleep(us); return 0; }
uint64_t sceKernelGetProcessTime() { static uint64_t t = 0; return t += 5000000; }
int32_t sceUserServiceInitialize(void*) { return 0; }
int32_t sceUserServiceGetInitialUser(int32_t* u) { *u = 1; return 0; }
int32_t sceSysmoduleLoadModule(enum OrbisSysModule) { return 0; }
int32_t sceVideoOutOpen(OrbisUserServiceUserId, int32_t, int32_t, const void*) { return 1; }
void sceVideoOutSetBufferAttribute(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
int32_t sceVideoOutRegisterBuffers(int32_t, int32_t, void* const* a, int32_t, const OrbisVideoOutBufferAttribute*) { fb[0] = a[0]; fb[1] = a[1]; return 0; }
int32_t sceVideoOutSetFlipRate(int32_t, int32_t) { return 0; }
int32_t sceVideoOutSubmitFlip(int32_t, int32_t i, uint32_t, int64_t arg) { flipped = i; lastArg = arg; return 0; }
int32_t sceVideoOutGetFlipStatus(int32_t, OrbisVideoOutFlipStatus* s) { s->flipArg = lastArg; usleep(2000); return 0; }
int32_t sceAudioOutInit() { return 0; }
int32_t sceAudioOutOpen(OrbisUserServiceUserId, enum OrbisAudioOutPort, int32_t, uint32_t, uint32_t, uint32_t) { return 2; }
int32_t sceAudioOutOutput(int32_t, const void*) { usleep(5333); return 256; }
int32_t scePadInit() { return 0; }
int32_t scePadOpen(int32_t, int32_t, int32_t, void*) { return 3; }
int32_t scePadReadState(int32_t, OrbisPadData* d) {
    static const struct { int at; uint32_t b; } script[] = {{5, 0x4000}, {20, 0x8000}, {150, 0x2000}, {170, 0x400}, {190, 0x800}, {210, 0x1000}, {330, 0x8}};
    memset(d, 0, sizeof *d); d->leftStick.x = d->leftStick.y = d->rightStick.x = d->rightStick.y = 128;
    frameNo++;
    for (auto& s : script) if (s.at == frameNo) d->buttons = s.b;
    if (frameNo == 345) { shot(); exit(0); }
    return 0;
}
int32_t sceAudioInOpen(int32_t, int32_t, int32_t, uint32_t g, uint32_t r, uint32_t) { grain = g; micRate = r; micCh = 1; return 4; }
int32_t sceAudioInHqOpen(int32_t, int32_t, int32_t, uint32_t g, uint32_t r, uint32_t) { grain = g; micRate = r; micCh = 2; return 5; }
int32_t sceAudioInInput(int32_t, void* d) { for (int i = 0; i < grain * micCh; i++) ((int16_t*)d)[i] = (int16_t)(8000 * sin(i * 0.1)); usleep(500); return grain; }
int32_t sceAudioInClose(int32_t) { return 0; }
int32_t sceMouseInit() { return 0; }
int32_t sceMouseOpen(int32_t, int32_t, int32_t, const MouseOpenParam*) { return 6; }
int32_t sceMouseRead(int32_t, MouseData* m, int32_t) { memset(m, 0, sizeof *m); m->connected = 1; return 1; }
int32_t sceKeyboardInit() { return 0; }
int32_t sceKeyboardOpen(int32_t, int32_t, int32_t, void*) { return 7; }
int32_t sceKeyboardReadState(int32_t, KbData* k) { memset(k, 0, sizeof *k); return 0; }
}
int main() { return app_main(); }
