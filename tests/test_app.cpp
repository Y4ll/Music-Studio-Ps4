// Recorre la aplicación en PC con mando, teclado y ratón, y guarda capturas.
#include <assert.h>
#include "../src/app.h"

static App app;
static const float DT = 1.0f / 60;
static void frame(const RawInput& r) { app.update(r, DT); }
static void idle() { frame(RawInput()); }
static void pad(uint32_t b) { RawInput r; r.pad = b; frame(r); idle(); }
static void key(int k, int mods = 0) { RawInput r; r.keys[0] = k; r.nkeys = 1; r.mods = mods; frame(r); idle(); }
static void moveTo(int x, int y) { RawInput r; r.mdx = x - app.input.px; r.mdy = y - app.input.py; frame(r); }
static void click(uint32_t b = 1) { RawInput r; r.mbuttons = b; frame(r); idle(); }
static void focusId(int id) { for (int i = 0; i < app.nw; i++) if (app.wg[i].id == id) { app.focus = i; return; } assert(!"control inexistente"); }
static void shot(const char* name) {
    static uint32_t fb[1920 * 1080]; Canvas c{fb, 1920, 1080}; app.draw(c);
    FILE* f = fopen(name, "wb"); fprintf(f, "P6 1920 1080 255\n");
    for (int i = 0; i < 1920 * 1080; i++) { unsigned char p[3] = {(unsigned char)(fb[i] >> 16), (unsigned char)(fb[i] >> 8), (unsigned char)fb[i]}; fwrite(p, 1, 3, f); }
    fclose(f);
}

int main() {
    assert(!system("rm -rf build/data && mkdir -p build"));
    app.init("build/data");
    shot("build/inicio.ppm");

    // Mando: plantilla Trap, ajustar BPM, deshacer, guardar manteniendo OPTIONS.
    focusId(10); pad(PAD_CROSS); assert(app.screen == S_TEMPLATES);
    pad(PAD_DOWN); pad(PAD_CROSS); assert(app.screen == S_NAME && app.proj.bpm == 140 && app.dirty);
    pad(PAD_CROSS); assert(app.screen == S_PROJECT && !strcmp(app.proj.name, "Proyecto 1")); // X acepta sin escribir
    focusId(21); pad(PAD_RIGHT); pad(PAD_R2); assert(app.proj.bpm == 146);
    key(29, 1); assert(app.proj.bpm == 141); key(28, 1); assert(app.proj.bpm == 146);
    { RawInput r; r.pad = PAD_OPTIONS; for (int i = 0; i < 60; i++) frame(r); idle(); }
    assert(!app.dirty && app.screen == S_PROJECT && app.store.count == 1);
    shot("build/proyecto.ppm");

    // Teclado: cambiar nombre escribiendo y Ctrl+S.
    focusId(20); key(40); assert(app.screen == S_NAME);
    for (int i = 0; i < 30; i++) key(42);
    assert(!app.edit[0]);
    key(23, 0x02); key(21); key(4); key(19); assert(!strcmp(app.edit, "Trap"));
    shot("build/nombre.ppm");
    key(40); assert(app.screen == S_PROJECT && !strcmp(app.proj.name, "Trap"));
    key(22, 1); assert(app.store.count == 2 && !app.dirty);

    // Crear y nombrar solo con teclado: escribir sustituye el nombre propuesto.
    { static App b; assert(!system("rm -rf build/kb && mkdir -p build/kb")); b.init("build/kb"); assert(b.device == 1);
      b.create(0); assert(b.screen == S_NAME);
      RawInput r; r.nkeys = 1; r.keys[0] = 4; b.update(r, DT); b.update(RawInput(), DT); assert(!strcmp(b.edit, "a"));
      r.keys[0] = 89; b.update(r, DT); b.update(RawInput(), DT);
      r.keys[0] = 40; b.update(r, DT); assert(b.screen == S_PROJECT && !strcmp(b.proj.name, "a1")); }

    // Persistencia: otra instancia abre el último proyecto.
    { static App b; b.init("build/data"); assert(!strcmp(b.proj.name, "Trap") && b.proj.bpm == 146); }

    // Ratón: pestaña Configuración, subir volumen, rueda y clic derecho para borrar.
    moveTo(60 + 2 * 330 + 100, 120); click(); assert(app.screen == S_SETTINGS);
    int vol = app.cfg.volume; moveTo(940, 319); click(); assert(app.cfg.volume == vol + 1);
    { RawInput r; r.wheel = -1; frame(r); } assert(app.cfg.volume == vol);
    key(41); assert(app.screen == S_HOME);
    moveTo(300, 310); click(); assert(app.screen == S_OPEN);
    moveTo(300, 320); click(2); assert(app.screen == S_CONFIRM);
    focusId(600); key(40); assert(app.screen == S_OPEN && app.store.count == 1);
    shot("build/abrir.ppm");

    // Reasignar "Aceptar" al botón L3 y restaurar.
    pad(PAD_CIRCLE); pad(PAD_TRIANGLE); assert(app.screen == S_SETTINGS);
    focusId(34); pad(PAD_CROSS); assert(app.screen == S_CONTROLS);
    focusId(100 + A_ACCEPT); pad(PAD_CROSS); assert(app.capture == A_ACCEPT);
    pad(PAD_L3); assert(app.capture < 0 && app.input.bind[A_ACCEPT].pad == PAD_L3);
    shot("build/controles.ppm");
    focusId(50); pad(PAD_L3); assert(app.input.bind[A_ACCEPT].pad == PAD_CROSS);

    // Idioma y recuperación tras cierre inesperado.
    pad(PAD_CIRCLE); focusId(30); pad(PAD_RIGHT); assert(app.cfg.lang == 1);
    pad(PAD_L1); assert(app.screen == S_PROJECT);
    focusId(22); pad(PAD_RIGHT); assert(app.dirty);
    for (int i = 0; i < 2000; i++) idle();
    { static App b; b.init("build/data"); assert(b.hasRecovery); b.activate(14); assert(b.dirty && b.proj.tonic == app.proj.tonic); }

    // Metrónomo: a 120 BPM hay 2 pulsos por segundo.
    app.proj.bpm = 120; app.syncAudio(); app.activate(13);
    static int16_t a[96000]; app.audio(a, 48000); assert(app.aBeat == 2);

    // Archivos dañados y nombres peligrosos.
    Project p; assert(!projectFromJson("{}", &p)); assert(!validName("../x")); assert(!validName(" a"));
    // Beat Maker: poner, acentuar y borrar pasos; deshacer.
    app.activate(13); assert(!app.aPlaying);
    app.cfg.lang = 0; app.create(0); key(40); app.go(S_BEAT);
    focusId(800); pad(PAD_CROSS); assert(app.pattern().step[0][0] == 1);
    pad(PAD_CROSS); assert(app.pattern().step[0][0] == 2);
    pad(PAD_SQUARE); assert(app.pattern().step[0][0] == 0);
    key(29, 1); assert(app.pattern().step[0][0] == 2);
    pad(PAD_RIGHT); assert(app.wg[app.focus].id == 801);
    pad(PAD_DOWN); assert(app.wg[app.focus].id == 817 && app.track == 1);
    moveTo(400, 320); click(); assert(app.pattern().step[0][0] == 0); click(); assert(app.pattern().step[0][0] == 1);
    focusId(702); pad(PAD_R2); assert(app.pattern().len == 32);
    pad(PAD_R1); assert(app.gridPage == 1);
    focusId(800); pad(PAD_CROSS); assert(app.pattern().step[0][16] == 1);
    pad(PAD_L1); assert(app.gridPage == 0);

    // Secuenciador: a 120 BPM un paso son 6000 muestras; suena y avanza.
    app.proj.bpm = 120; app.syncAudio(); pad(PAD_R3); assert(app.aPlaying == 2);
    static int16_t m[2 * 6000 * 5]; memset(m, 0, sizeof m); app.audio(m, 6000 * 4 + 100);
    assert(app.engine.position / 1000 == 4 && peakOf(m, 2000) > 3000);

    // Pads y grabación: el golpe queda en el paso más cercano y no suena dos veces.
    pad(PAD_TRIANGLE); assert(app.screen == S_PADS);
    pad(PAD_R1); assert(app.recording);
    pad(PAD_DOWN); assert(app.pattern().step[1][4] == 1);
    shot("build/pads.ppm");
    memset(m, 0, sizeof m); app.audio(m, 2000);
    key(22); assert(app.pattern().step[1][4] == 1);
    key(41); assert(app.screen == S_BEAT && !app.recording);
    pad(PAD_R3); assert(!app.aPlaying);
    shot("build/beat.ppm");

    // Silencio total con la pista silenciada, y sin recorte con todo sonando a la vez.
    { static Engine en; EngineState st; for (int d = 0; d < DRUMS; d++) { st.vol[d] = 10; st.mute[d] = 1; st.step[d][0] = 2; }
      en.publish(st); memset(m, 0, sizeof m); en.render(m, 6000, true, 1); assert(peakOf(m, 12000) == 0);
      for (int d = 0; d < DRUMS; d++) st.mute[d] = 0;
      en.publish(st); en.render(m, 1, false, 1); memset(m, 0, sizeof m); en.render(m, 6000, true, 1);
      int pk = peakOf(m, 12000); assert(pk > 20000 && pk <= 32767); }

    // Guardado versión 2 y apertura de un proyecto de la versión 1.
    { static char js[JSON_MAX]; Project a1 = app.proj, a2; a1.pan[2] = -7; a1.pt[3].len = 64; a1.pt[3].step[7][63] = 2;
      projectToJson(a1, js, sizeof js); assert(projectFromJson(js, &a2) && !memcmp(&a1.pt, &a2.pt, sizeof a1.pt) && a2.pan[2] == -7);
      assert(projectFromJson("{\"format\":\"musicstudio-project\",\"version\":1,\"name\":\"Viejo\",\"bpm\":90}", &a2) && a2.bpm == 90 && a2.pt[0].len == 16 && a2.vol[0] == 8); }
    app.create(1); key(40); app.go(S_BEAT); app.toastT = 0; shot("build/beat_trap.ppm");

    app.cfg.lang = 0; app.go(S_HOME); app.toastT = 0; shot("build/inicio2.ppm");
    puts("Pruebas de la interfaz: OK");
}
