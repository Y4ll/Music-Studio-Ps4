// Music Studio PS4: capa de plataforma (vídeo, audio y entrada).
#include <pthread.h>
#include <sys/stat.h>
#include <orbis/libkernel.h>
#include <orbis/Sysmodule.h>
#include <orbis/UserService.h>
#include <orbis/VideoOut.h>
#include <orbis/AudioOut.h>
#include <orbis/Pad.h>
#include "app.h"
#include "ps4_extra.h"

static const int W = 1920, H = 1080;
static App app;

static void* audioThread(void*) {
    int h = sceAudioOutOpen(0xFF, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, 256, 48000, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    if (h < 0) return 0;
    static int16_t buf[2][512];
    for (int i = 0;; i ^= 1) {
        app.audio(buf[i], 256);
        if (sceAudioOutOutput(h, buf[i]) < 0) return 0;
    }
}

// Micrófono: se abre solo cuando la app lo pide (grabar o monitor) y se cierra al terminar.
static int gUser = -1;
static void* micThread(void*) {
    static int16_t block[2048];
    for (;;) {
        if (!app.micWanted()) { sceKernelUsleep(10000); continue; }
        // Primero 48 kHz estéreo; si no, 16 kHz mono. Puerto general (1) y, si falla, chat de voz (0).
        int h = -1, channels = 2, rate = 48000;
        for (int k = 0; k < 2 && h < 0; k++) h = sceAudioInHqOpen(gUser, k ? 0 : 1, 0, 128, 48000, 2);
        if (h < 0) { channels = 1; rate = 16000; for (int k = 0; k < 2 && h < 0; k++) h = sceAudioInOpen(gUser, k ? 0 : 1, 0, 256, 16000, 0); }
        if (h < 0) { app.setMicState(2); while (app.micWanted()) sceKernelUsleep(10000); continue; }
        app.setMicState(1);
        const int grain = rate == 48000 ? 128 : 256;
        while (app.micWanted()) {
            int n = sceAudioInInput(h, block);
            if (n <= 0) { app.setMicState(2); while (app.micWanted()) sceKernelUsleep(10000); break; }
            app.micCapture(block, n > grain ? grain : n, channels, rate);
        }
        sceAudioInClose(h);
        if (!app.micWanted()) app.setMicState(0);
    }
    return 0;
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

int main() {
    int& user = gUser;
    OrbisUserServiceInitializeParams up; up.priority = 700;
    sceUserServiceInitialize(&up);
    sceUserServiceGetInitialUser(&user);
    if (!videoInit()) for (;;) sceKernelUsleep(1000000);
    app.init("/data/musicstudio");

    int pad = -1;
    if (scePadInit() == 0) pad = scePadOpen(user, 0, 0, 0);
    // Los puertos de ratón y teclado quedan abiertos: se pueden conectar en cualquier momento.
    int mouse = -1, kb = -1;
    if (sceSysmoduleLoadModule(ORBIS_SYSMODULE_MOUSE) >= 0 && sceMouseInit() >= 0) {
        MouseOpenParam p; memset(&p, 0, sizeof p); p.behavior = 1;
        mouse = sceMouseOpen(user, 0, 0, &p);
    }
    sceSysmoduleLoadModule((OrbisSysModule)0x0106);
    if (sceKeyboardInit() >= 0) kb = sceKeyboardOpen(user, 0, 0, 0);

    { pthread_t m; if (!pthread_create(&m, 0, micThread, 0)) pthread_detach(m); }
    if (sceAudioOutInit() >= 0) { pthread_t t; if (!pthread_create(&t, 0, audioThread, 0)) pthread_detach(t); }

    uint64_t last = sceKernelGetProcessTime();
    uint32_t mbuttons = 0;
    for (int frame = 0;; frame++) {
        RawInput r;
        OrbisPadData d; memset(&d, 0, sizeof d);
        if (pad >= 0 && scePadReadState(pad, &d) >= 0 && d.connected) {
            r.pad = d.buttons; r.lx = d.leftStick.x; r.ly = d.leftStick.y;
            struct { uint8_t fingers, pad1[7]; struct { uint16_t x, y; uint8_t id, pad[3]; } t[2]; } tp;
            static_assert(sizeof tp == sizeof d.touch, "tactil");
            memcpy(&tp, &d.touch, sizeof tp);
            r.fingers = tp.fingers; r.tx = tp.t[0].x; r.ty = tp.t[0].y;
        }
        if (mouse >= 0) {
            static MouseData m[64];
            int n = sceMouseRead(mouse, m, 64);
            for (int i = 0; i < n && i < 64; i++) {
                if (!m[i].connected) { mbuttons = 0; continue; }
                r.mdx += m[i].x; r.mdy += m[i].y; r.wheel += m[i].wheel; mbuttons = m[i].buttons;
            }
            r.mbuttons = mbuttons;
        }
        if (kb >= 0) {
            KbData k; memset(&k, 0, sizeof k);
            if (sceKeyboardReadState(kb, &k) >= 0) {
                r.mods = k.mods;
                for (int i = 0; i < k.nkeys && i < 8; i++) r.keys[r.nkeys++] = k.keycodes[i];
            }
        }
        uint64_t now = sceKernelGetProcessTime();
        float dt = (now - last) / 1e6f; last = now;
        app.update(r, dt > 0.1f ? 0.1f : dt);

        Canvas c{gFb[frame & 1], W, H};
        app.draw(c);
        sceVideoOutSubmitFlip(gVideo, frame & 1, ORBIS_VIDEO_OUT_FLIP_VSYNC, frame);
        OrbisVideoOutFlipStatus st;
        for (int i = 0; i < 100; i++) {
            sceVideoOutGetFlipStatus(gVideo, &st);
            if (st.flipArg >= frame) break;
            sceKernelUsleep(1000);
        }
    }
}
