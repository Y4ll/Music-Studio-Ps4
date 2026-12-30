// Music Studio PS4 - Fase 2: diagnóstico de hardware.
#include <stdarg.h>
#include <stdlib.h>
#include <pthread.h>
#include <sys/stat.h>
#include <orbis/libkernel.h>
#include <orbis/Sysmodule.h>
#include <orbis/UserService.h>
#include <orbis/VideoOut.h>
#include <orbis/AudioOut.h>
#include <orbis/Pad.h>
#include "core.h"
#include "ps4_extra.h"

#define DIR_DATA "/data/musicstudio"
#ifndef REPORT_PATH
#define REPORT_PATH DIR_DATA "/diagnostico.txt"
#define WAV16_PATH  DIR_DATA "/mic_16k.wav"
#define WAV48_PATH  DIR_DATA "/mic_48k.wav"
#endif

static const int W = 1920, H = 1080;
static const uint32_t BG = 0xFF121214, PANEL = 0xFF1E1F23, FG = 0xFFEBEBEB, DIM = 0xFF9A9CA3, ACC = 0xFF3C8CFF, OK = 0xFF46C878;

// ---------- Informe (pantalla + archivo, se vacía en cada línea) ----------
static char gLog[14][100];
static int gLogN = 0;
static pthread_mutex_t gLogLock = PTHREAD_MUTEX_INITIALIZER;

static void report(const char* fmt, ...) {
    char line[100];
    va_list a; va_start(a, fmt); vsnprintf(line, sizeof line, fmt, a); va_end(a);
    pthread_mutex_lock(&gLogLock);
    if (gLogN == 14) { memmove(gLog[0], gLog[1], sizeof gLog[0] * 13); gLogN--; }
    memcpy(gLog[gLogN++], line, sizeof line);
    FILE* f = fopen(REPORT_PATH, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
    pthread_mutex_unlock(&gLogLock);
}

// ---------- Estado compartido entre hilos (accesos atómicos) ----------
template <class T> static T load(T* p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
template <class T> static void store(T* p, T v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }

static int gUser = -1;
static int gToneOn = 0, gPlay = 0, gRecording = 0, gMicPeak = 0, gOutBlocks = 0, gOutError = 0;
// La grabación solo se escribe con gRecording=1 y solo se lee con gRecording=0.
static int16_t gRec[48000 * 10 * 2];
static size_t gRecFrames = 0;
static int gRecCh = 1, gRecRate = 16000;

static void* audioThread(void*) {
    int h = sceAudioOutOpen(0xFF, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, 256, 48000, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    if (h < 0) { report("Salida de audio: ERROR al abrir 0x%08X", h); return 0; }
    report("Salida de audio: abierta (48 kHz, 256 muestras)");
    static int16_t buf[2][256 * 2];
    Tone tone; double pos = 0; int i = 0;
    for (;;) {
        tone.render(buf[i], 256, load(&gToneOn) != 0);
        if (load(&gPlay) && !load(&gRecording)) {
            if (load(&gPlay) == 2) { pos = 0; store(&gPlay, 1); }
            if (!mixRecording(buf[i], 256, gRec, gRecFrames, gRecCh, gRecRate, &pos)) store(&gPlay, 0);
        }
        int rc = sceAudioOutOutput(h, buf[i]);
        if (rc < 0) { report("Salida de audio: ERROR 0x%08X", rc); store(&gOutError, rc); return 0; }
        __atomic_add_fetch(&gOutBlocks, 1, __ATOMIC_RELAXED);
        i ^= 1;
    }
}

static void* micThread(void* arg) {
    bool hq = arg != 0;
    const uint32_t grain = hq ? 128 : 256, rate = hq ? 48000 : 16000, format = hq ? 2 : 0;
    const int ch = hq ? 2 : 1;
    const char* name = hq ? "48 kHz" : "16 kHz";
    // 1 = puerto general, 0 = chat de voz.
    const int types[2] = {1, 0};
    int h = -1;
    for (int k = 0; k < 2 && h < 0; k++) {
        report("Mic %s: abriendo puerto tipo %d...", name, types[k]);
        h = hq ? sceAudioInHqOpen(gUser, types[k], 0, grain, rate, format)
               : sceAudioInOpen(gUser, types[k], 0, grain, rate, format);
        if (h < 0) report("Mic %s: ERROR al abrir 0x%08X", name, h);
    }
    if (h < 0) { store(&gRecording, 0); return 0; }

    report("Mic %s: abierto. Grabando 10 s, habla ahora", name);
    size_t want = rate * 10, got = 0;
    int peak = 0, errors = 0;
    static int16_t block[256 * 2];
    uint64_t t0 = sceKernelGetProcessTime();
    while (got < want) {
        int n = sceAudioInInput(h, block);
        if (n <= 0) { report("Mic %s: lectura devolvió 0x%08X", name, n); errors = 1; break; }
        if ((uint32_t)n > grain) n = grain;
        if (got + n > want) n = (int)(want - got);
        memcpy(gRec + got * ch, block, (size_t)n * ch * 2);
        int p = peakOf(block, n * ch);
        if (p > peak) peak = p;
        store(&gMicPeak, p);
        got += n;
    }
    double secs = (sceKernelGetProcessTime() - t0) / 1e6;
    sceAudioInClose(h);
    gRecFrames = got; gRecCh = ch; gRecRate = (int)rate;
    report("Mic %s: %u muestras en %.1f s, pico %d%s", name, (unsigned)got, secs, peak,
           peak < 100 ? " (SILENCIO)" : "");
    if (got && !errors) {
        bool saved = writeWav(hq ? WAV48_PATH : WAV16_PATH, gRec, got, ch, (int)rate);
        report("Mic %s: WAV %s", name, saved ? "guardado en " DIR_DATA : "NO se pudo guardar");
    }
    store(&gMicPeak, 0);
    store(&gRecording, 0);
    return 0;
}

static void startThread(void* (*fn)(void*), void* arg) {
    pthread_t t;
    int rc = pthread_create(&t, 0, fn, arg);
    if (rc) { report("No se pudo crear un hilo: %d", rc); if (fn == micThread) store(&gRecording, 0); }
    else pthread_detach(t);
}

// ---------- Vídeo: dos buffers lineales dibujados por CPU ----------
static int gVideo = -1;
static uint32_t* gFb[2];
static bool videoInit() {
    gVideo = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (gVideo < 0) return false;
    const size_t align = 0x200000, one = ((size_t)W * H * 4 + align - 1) / align * align;
    off_t off; void* mem = 0;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), one * 2, align, 3, &off) < 0) return false;
    if (sceKernelMapDirectMemory(&mem, one * 2, 0x33, 0, off, align) < 0) return false;
    gFb[0] = (uint32_t*)mem; gFb[1] = (uint32_t*)((char*)mem + one);
    OrbisVideoOutBufferAttribute attr;
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1 /* lineal */, 0, W, H, W);
    void* list[2] = {gFb[0], gFb[1]};
    if (sceVideoOutRegisterBuffers(gVideo, 0, list, 2, &attr) < 0) return false;
    sceVideoOutSetFlipRate(gVideo, 0);
    return true;
}

// ---------- Entrada ----------
static int gMouse = -1, gMouseState = 0, gKb = -1, gKbState = 0;
static int gMx = W / 2, gMy = H / 2, gWheel = 0;
static uint32_t gMouseButtons = 0;
static KbData gKbData;

static void mouseInit() {
    report("Ratón: cargando libSceMouse...");
    int rc = sceSysmoduleLoadModule(ORBIS_SYSMODULE_MOUSE);
    if (rc < 0) { report("Ratón: ERROR de módulo 0x%08X", rc); return; }
    rc = sceMouseInit();
    if (rc < 0) { report("Ratón: ERROR init 0x%08X", rc); return; }
    MouseOpenParam p; memset(&p, 0, sizeof p); p.behavior = 1; // combina varios ratones
    gMouse = sceMouseOpen(gUser, 0, 0, &p);
    if (gMouse < 0) report("Ratón: ERROR al abrir 0x%08X", gMouse);
    else { gMouseState = 1; report("Ratón: abierto. Muévelo y haz clic"); }
}
static void keyboardInit() {
    report("Teclado: cargando libSceKeyboard...");
    int rc = sceSysmoduleLoadModule((OrbisSysModule)0x0106);
    if (rc < 0) report("Teclado: aviso, módulo 0x%08X", rc);
    rc = sceKeyboardInit();
    if (rc < 0) { report("Teclado: ERROR init 0x%08X", rc); return; }
    gKb = sceKeyboardOpen(gUser, 0, 0, 0);
    if (gKb < 0) report("Teclado: ERROR al abrir 0x%08X", gKb);
    else { gKbState = 1; report("Teclado: abierto. Pulsa teclas"); }
}

static void buttonNames(uint32_t b, char* out, size_t n) {
    static const struct { uint32_t m; const char* s; } k[] = {
        {0x4000, "X"}, {0x2000, "Círculo"}, {0x8000, "Cuadrado"}, {0x1000, "Triángulo"},
        {0x10, "Arriba"}, {0x40, "Abajo"}, {0x80, "Izq"}, {0x20, "Der"}, {0x400, "L1"}, {0x800, "R1"},
        {0x100, "L2"}, {0x200, "R2"}, {0x2, "L3"}, {0x4, "R3"}, {0x8, "OPTIONS"}, {0x100000, "Panel táctil"}};
    size_t len = 0; out[0] = 0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if ((b & k[i].m) && len < n) len += snprintf(out + len, n - len, "%s ", k[i].s);
}

static void draw(Canvas& c, const OrbisPadData& pad, const char* sys, int frame) {
    char s[160], names[120];
    c.rect(0, 0, W, H, BG);
    c.text(60, 30, "MUSIC STUDIO PS4  -  Diagnóstico", FG, 2);
    c.text(60, 96, sys, DIM);

    c.rect(40, 140, 900, 340, PANEL);
    c.text(60, 155, "PRUEBAS", ACC);
    const char* help[] = {"X          tono de 440 Hz (sí/no)", "Cuadrado   grabar 10 s a 16 kHz",
                          "Triángulo  grabar 10 s a 48 kHz", "Círculo    reproducir la grabación",
                          "L1         probar ratón USB", "R1         probar teclado USB",
                          "OPTIONS    anotar estado en el informe"};
    for (int i = 0; i < 7; i++) c.text(60, 200 + i * 36, help[i], FG);

    c.rect(980, 140, 900, 340, PANEL);
    c.text(1000, 155, "ENTRADAS", ACC);
    buttonNames(pad.buttons, names, sizeof names);
    snprintf(s, sizeof s, "Mando: %s", names); c.text(1000, 200, s, FG);
    snprintf(s, sizeof s, "Stick I %3d,%3d   Stick D %3d,%3d", pad.leftStick.x, pad.leftStick.y, pad.rightStick.x, pad.rightStick.y);
    c.text(1000, 236, s, FG);
    snprintf(s, sizeof s, "L2 %3d   R2 %3d", pad.analogButtons.l2, pad.analogButtons.r2); c.text(1000, 272, s, FG);
    // Copia a una estructura propia: las cabeceras del SDK declaran este campo de formas distintas.
    struct { uint8_t fingers, pad1[7]; struct { uint16_t x, y; uint8_t id, pad[3]; } t[2]; } tp;
    static_assert(sizeof tp == sizeof pad.touch, "tactil");
    memcpy(&tp, &pad.touch, sizeof tp);
    if (tp.fingers) snprintf(s, sizeof s, "Táctil: %u dedo(s) en %u,%u", tp.fingers, tp.t[0].x, tp.t[0].y);
    else snprintf(s, sizeof s, "Táctil: sin contacto");
    c.text(1000, 308, s, FG);
    if (gMouseState) snprintf(s, sizeof s, "Ratón: %d,%d  botones %u  rueda %d", gMx, gMy, gMouseButtons, gWheel);
    else snprintf(s, sizeof s, "Ratón: sin probar (L1)");
    c.text(1000, 344, s, FG);
    if (gKbState) {
        int n = gKbData.nkeys < 0 ? 0 : gKbData.nkeys > 4 ? 4 : gKbData.nkeys;
        int len = snprintf(s, sizeof s, "Teclado: mods %u teclas", gKbData.mods);
        for (int i = 0; i < n; i++) len += snprintf(s + len, sizeof s - len, " %u", gKbData.keycodes[i]);
    } else snprintf(s, sizeof s, "Teclado: sin probar (R1)");
    c.text(1000, 380, s, FG);
    snprintf(s, sizeof s, "Audio: %d bloques  tono %s%s", load(&gOutBlocks), load(&gToneOn) ? "SÍ" : "no", load(&gOutError) ? "  ERROR" : "");
    c.text(1000, 416, s, load(&gOutError) ? ACC : OK);

    int peak = load(&gMicPeak);
    c.text(60, 500, load(&gRecording) ? "GRABANDO" : "Nivel de micrófono", load(&gRecording) ? ACC : DIM);
    c.rect(340, 505, 1500, 18, PANEL);
    c.rect(340, 505, peak * 1500 / 32768, 18, OK);

    c.rect(40, 540, 1840, 520, PANEL);
    c.text(60, 555, "INFORME", ACC);
    pthread_mutex_lock(&gLogLock);
    for (int i = 0; i < gLogN; i++) c.text(60, 600 + i * 32, gLog[i], FG);
    pthread_mutex_unlock(&gLogLock);

    c.rect(1860, 30, 12, 12, (frame / 30) & 1 ? ACC : BG); // latido: la app sigue viva
    if (gMouseState) c.rect(gMx - 6, gMy - 6, 12, 12, ACC);
}

int main() {
    mkdir(DIR_DATA, 0777);
    report("--- Inicio del diagnóstico 0.2 ---");

    OrbisKernelSwVersion v; memset(&v, 0, sizeof v); v.Size = sizeof v;
    char sys[160];
    if (sceKernelGetSystemSwVersion(&v) < 0) strcpy(v.VersionString, "desconocido");
    v.VersionString[sizeof v.VersionString - 1] = 0;
    snprintf(sys, sizeof sys, "Firmware %s   Memoria directa %u MB   Modo Pro: %s", v.VersionString,
             (unsigned)(sceKernelGetDirectMemorySize() >> 20), sceKernelIsNeoMode() ? "sí" : "no");
    report("%s", sys);

    OrbisUserServiceInitializeParams up; up.priority = 700;
    sceUserServiceInitialize(&up);
    if (sceUserServiceGetInitialUser(&gUser) < 0) report("ERROR: no se obtuvo el usuario");

    if (!videoInit()) { report("ERROR: no se pudo iniciar el vídeo"); for (;;) sceKernelUsleep(1000000); }

    int pad = -1;
    if (scePadInit() == 0) pad = scePadOpen(gUser, 0, 0, 0);
    if (pad < 0) report("ERROR: mando 0x%08X", pad);

    if (sceAudioOutInit() < 0) report("Aviso: sceAudioOutInit devolvió error");
    startThread(audioThread, 0);

    uint32_t prev = 0;
    OrbisPadData data; memset(&data, 0, sizeof data);
    for (int frame = 0;; frame++) {
        if (pad >= 0) scePadReadState(pad, &data);
        uint32_t down = data.buttons & ~prev;
        prev = data.buttons;
        bool busy = load(&gRecording) != 0;
        if (down & 0x4000) store(&gToneOn, load(&gToneOn) ? 0 : 1);
        if ((down & (0x8000 | 0x1000)) && !busy) {
            store(&gToneOn, 0); store(&gPlay, 0); store(&gRecording, 1);
            sceKernelUsleep(20000); // deja que el hilo de audio termine de leer la toma anterior
            startThread(micThread, (down & 0x1000) ? (void*)1 : 0);
        }
        if ((down & 0x2000) && !busy) {
            if (gRecFrames) { store(&gPlay, 2); report("Reproduciendo la última grabación"); }
            else report("Todavía no hay grabación");
        }
        if ((down & 0x400) && !gMouseState) mouseInit();
        if ((down & 0x800) && !gKbState) keyboardInit();
        if (down & 0x8)
            report("Estado: bloques %d, ratón %d,%d, teclas %d", load(&gOutBlocks), gMx, gMy, gKbState ? gKbData.nkeys : -1);

        if (gMouseState) {
            MouseData m[16];
            int n = sceMouseRead(gMouse, m, 16);
            for (int i = 0; i < n && i < 16; i++) {
                if (!m[i].connected) continue;
                gMx += m[i].x; gMy += m[i].y; gWheel += m[i].wheel; gMouseButtons = m[i].buttons;
            }
            gMx = gMx < 0 ? 0 : gMx >= W ? W - 1 : gMx;
            gMy = gMy < 0 ? 0 : gMy >= H ? H - 1 : gMy;
        }
        if (gKbState) sceKeyboardReadState(gKb, &gKbData);

        Canvas c{gFb[frame & 1], W, H};
        draw(c, data, sys, frame);
        sceVideoOutSubmitFlip(gVideo, frame & 1, ORBIS_VIDEO_OUT_FLIP_VSYNC, frame);
        OrbisVideoOutFlipStatus st;
        for (int i = 0; i < 100; i++) { // máx. ~100 ms
            sceVideoOutGetFlipStatus(gVideo, &st);
            if (st.flipArg >= frame) break;
            sceKernelUsleep(1000);
        }
    }
}
