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

    // Instrumentos: los 14 suenan, con todo el rango de filtro, y se apagan al soltar.
    { static Synth sy; for (int i = 0; i < INSTRUMENTS; i++) for (int cut = 0; cut <= 100; cut += 50) {
          Patch pa = presetPatch(i); pa.vol = 10; if (cut != 50) { pa.cut = (uint8_t)cut; pa.res = 100; }
          sy.noteOn(pa, 0, i >= 4 && i <= 6 ? 36 : 60, 127, 72000);
          float peak = 0; for (int k = 0; k < 48000 * 30 && sy.active(); k++) { float x = sy.next(); assert(x == x && fabsf(x) < 4); if (fabsf(x) > peak) peak = fabsf(x); }
          assert(!sy.active()); if (cut > 0) assert(peak > 0.02f); } }

    // Piano Roll: añadir, mover, alargar, fuerza, borrar, deshacer.
    app.create(0); key(40); app.go(S_HOME); focusId(61); pad(PAD_CROSS); assert(app.screen == S_PIANO && app.wg[app.focus].id == 1000);
    Pattern& pt = app.pattern();
    app.curStep = 0; app.curPitch = 60; pad(PAD_CROSS); assert(pt.count[0] == 1 && pt.note[0][0].pitch == 60 && pt.note[0][0].len == 2);
    pad(PAD_R2); assert(pt.note[0][0].len == 3);
    pad(PAD_TRIANGLE); assert(pt.note[0][0].vel == 127);
    pad(PAD_CROSS); pad(PAD_UP); pad(PAD_RIGHT); pad(PAD_CROSS); assert(pt.note[0][0].pitch == 61 && pt.note[0][0].start == 1 && app.moving < 0);
    pad(PAD_SQUARE); assert(pt.count[0] == 0);
    key(29, 1); assert(pt.count[0] == 1 && pt.note[0][0].pitch == 61);
    pad(PAD_R1); assert(app.curPitch == 73);

    // Ratón: arrastrar para alargar, mover una nota y clic derecho para borrar.
    { auto cell = [&](int st, int pitch, int& x, int& y) { x = 200 + st * (1660 / app.cols()) + 30; y = 350 + (app.viewLow + app.rows() - 1 - pitch) * (520 / app.rows()) + 10; };
      int x, y, p = app.viewLow + 2; RawInput r;
      auto to = [&](int st, int pitch, uint32_t b) { cell(st, pitch, x, y); r = RawInput(); r.mdx = x - app.input.px; r.mdy = y - app.input.py; r.mbuttons = b; frame(r); };
      to(4, p, 0); to(4, p, 1); to(7, p, 1); to(7, p, 0);
      int i = app.noteAt(4, p); assert(i >= 0 && app.pattern().note[0][i].len == 4);
      to(5, p, 1); to(9, p + 1, 1); to(9, p + 1, 0); i = app.noteAt(9, p + 1); assert(i >= 0 && app.pattern().note[0][i].start == 8);
      to(9, p + 1, 2); to(9, p + 1, 0); assert(app.noteAt(9, p + 1) < 0); }

    // Cuantizar, copiar y pegar el compás en el siguiente.
    app.activate(1012); app.addNote(3, 60, 2); app.snapIdx = 2; app.activate(1010); assert(app.pattern().note[0][0].start == 4 && app.pattern().note[0][0].len == 4);
    app.curStep = 0; app.activate(1007); app.adjust(702, 1); app.curStep = 16; app.activate(1009);
    assert(app.pattern().count[0] == 2 && app.pattern().note[0][1].start == 20);

    // El secuenciador toca las notas; el proyecto las conserva al guardar.
    app.pattern().count[0] = 0; app.snapIdx = 0; app.activate(1011); assert(app.pattern().count[0] == 8);
    app.togglePattern(); memset(m, 0, sizeof m); app.audio(m, 6000); assert(peakOf(m, 12000) > 1000 && app.engine.synth.active() > 0);
    app.togglePattern(); for (int i = 0; i < 100; i++) { memset(m, 0, sizeof m); app.audio(m, 6000); } assert(!app.engine.synth.active());
    shot("build/piano.ppm");
    app.adjust(1002, 1); assert(app.proj.patch[0].inst == 1);
    app.activate(1008); assert(app.screen == S_SOUND); app.adjust(1105, -3); assert(app.proj.patch[0].cut == presetPatch(1).cut - 15); shot("build/sonido.ppm");
    { static char js[JSON_MAX]; static Project a2; projectToJson(app.proj, js, sizeof js);
      assert(projectFromJson(js, &a2) && !memcmp(a2.pt, app.proj.pt, sizeof a2.pt) && !memcmp(a2.patch, app.proj.patch, sizeof a2.patch)); }
    { static Project big = app.proj, a2; static char js[JSON_MAX];
      for (int i = 0; i < PATTERNS; i++) for (int t = 0; t < ITRACKS; t++) { big.pt[i].count[t] = NOTES; for (int k = 0; k < NOTES; k++) big.pt[i].note[t][k] = Note{63, 64, 108, 127}; }
      projectToJson(big, js, sizeof js); assert(strlen(js) < JSON_MAX - 1 && projectFromJson(js, &a2) && a2.pt[3].count[3] == NOTES); }

    // Solo y duplicar patrón.
    app.go(S_BEAT); app.track = 1; app.activate(713); assert(app.proj.solo[1]);
    app.activate(714); assert(app.proj.pat == 1 && !memcmp(&app.proj.pt[0], &app.proj.pt[1], sizeof(Pattern))); app.activate(713);
    app.toastT = 0; shot("build/beat.ppm");
    app.openPads(); shot("build/pads.ppm");

    app.cfg.lang = 0; app.go(S_HOME); app.toastT = 0; shot("build/inicio2.ppm");
    puts("Pruebas de la interfaz: OK");
}
