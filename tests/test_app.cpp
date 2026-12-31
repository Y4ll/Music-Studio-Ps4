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
    app.cfg.lang = 0; app.activate(13); app.go(S_HOME); app.toastT = 0; shot("build/inicio2.ppm");
    puts("Pruebas de la interfaz: OK");
}
