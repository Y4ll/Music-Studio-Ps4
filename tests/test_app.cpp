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
    { static Engine en; static EngineState st; for (int d = 0; d < DRUMS; d++) { st.vol[d] = 10; st.mute[d] = 1; st.pat[0].step[d][0] = 2; }
      en.publish(st); memset(m, 0, sizeof m); en.render(m, 6000, 2, 1); assert(peakOf(m, 12000) == 0);
      for (int d = 0; d < DRUMS; d++) st.mute[d] = 0;
      en.publish(st); en.render(m, 1, 0, 1); memset(m, 0, sizeof m); en.render(m, 6000, 2, 1);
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
          float peak = 0; for (int k = 0; k < 48000 * 30 && sy.active(); k++) { float o[4] = {0}; sy.next(o); float x = o[0]; assert(x == x && fabsf(x) < 4); if (fabsf(x) > peak) peak = fabsf(x); }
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

    app.cfg.lang = 0; app.setMode(0);

    // Pads con el ratón (antes sus botones caían en el rango de los pasos).
    { app.create(0); key(40); app.go(S_BEAT); app.openPads(); idle();
      auto clickId = [&](int id) { for (int i = 0; i < app.nw; i++) if (app.wg[i].id == id) { moveTo(app.wg[i].x + 20, app.wg[i].y + 20); click(); return; } assert(!"falta"); };
      clickId(900); assert(app.pattern().step[0][0] == 0 && app.track == 0);
      clickId(910); assert(app.recording); clickId(910); assert(!app.recording); app.setMode(0);
      clickId(911); assert(app.screen == S_BEAT); }

    // Playlist: añadir, mover, alargar, cortar, copiar, pegar, borrar y deshacer.
    app.create(1); key(40); app.go(S_HOME); focusId(62); pad(PAD_CROSS); assert(app.screen == S_PLAY && app.wg[app.focus].id == 2000);
    Song& sg = app.proj.song;
    pad(PAD_CROSS); assert(sg.nclips == 1 && sg.clip[0].len == 16 && sg.clip[0].start == 0);
    pad(PAD_CROSS); pad(PAD_RIGHT); pad(PAD_DOWN); pad(PAD_CROSS); assert(sg.clip[0].start == 16 && sg.clip[0].lane == 1 && app.moving < 0);
    pad(PAD_R2); assert(sg.clip[0].len == 32);
    pad(PAD_RIGHT); pad(PAD_TRIANGLE); assert(sg.nclips == 2 && sg.clip[0].len == 16 && sg.clip[1].start == 32 && sg.clip[1].offset == 16);
    app.activate(2007); app.plStep = 64; app.activate(2008); assert(sg.nclips == 3 && sg.clip[2].start == 64);
    pad(PAD_SQUARE); assert(sg.nclips == 2); key(29, 1); assert(sg.nclips == 3);
    app.plStep = 0; app.plLane = 3; app.activate(2011); assert(app.hasMarker(0)); app.plStep = 64; app.activate(2012); assert(app.plStep == 0);
    { auto at = [&](int step, int lane, uint32_t b) { int x = 200 + step * 1660 / (app.plBars() * 16) + 4, y = 330 + lane * 60 + 30;
          RawInput r; r.mdx = x - app.input.px; r.mdy = y - app.input.py; r.mbuttons = b; frame(r); };
      at(0, 5, 0); at(0, 5, 1); at(0, 5, 0); int i = app.clipAt(0, 5); assert(i >= 0);
      at(4, 5, 1); at(36, 6, 1); at(36, 6, 0); assert(app.clipAt(32, 6) >= 0 && app.clipAt(0, 5) < 0);
      at(36, 6, 2); at(36, 6, 0); assert(app.clipAt(32, 6) < 0); }
    app.toastT = 0; shot("build/playlist.ppm");

    // Canción: suena donde hay clips, respeta los huecos y sin bucle termina.
    app.proj.bpm = 120; sg.loop = 0; app.proj.bars = 6; app.syncAudio(); { static int16_t d[2 * 6000]; for (int i = 0; i < 60; i++) app.audio(d, 6000); } app.toggleSong(); assert(app.aPlaying == 3);
    static int16_t q[2 * 6000]; auto steps = [&](int n) { int peak = 0; for (int i = 0; i < n; i++) { memset(q, 0, sizeof q); app.audio(q, 6000); int p = peakOf(q, 12000); if (p > peak) peak = p; } return peak; };
    assert(steps(8) < 100);                 // el compás 1 está vacío
    assert(steps(16) > 3000);               // el compás 2 tiene el patrón
    steps(100); idle(); assert(app.aPlaying == 0);

    // Mixer: silenciar, fader con el ratón, envíos y los 12 efectos.
    app.go(S_MIX); focusId(2130); pad(PAD_CROSS); assert(sg.ch[0].mute); pad(PAD_CROSS); assert(!sg.ch[0].mute);
    { RawInput r; r.mdx = 146 - app.input.px; r.mdy = 320 - app.input.py; frame(r); r = RawInput(); r.mbuttons = 1; frame(r); r.mdy = 220; frame(r); idle(); assert(sg.ch[0].vol == 50); }
    focusId(2120); pad(PAD_R2); assert(sg.ch[0].vol == 54);
    app.toastT = 0; shot("build/mixer.ppm");
    for (int t = 1; t < FX_TYPES; t++) for (int v = 0; v <= 100; v += 50) {
        static FxState st; st.reset(t); Fx f = {(uint8_t)t, (uint8_t)v, (uint8_t)v, (uint8_t)v};
        for (int i = 0; i < 96000; i++) { float l = sinf(i * 0.05f) * 0.8f, r = l; fxProcess(f, st, l, r, 60); assert(l == l && fabsf(l) < 40 && fabsf(r) < 40); } }
    focusId(2100); pad(PAD_CROSS); assert(app.screen == S_FX);
    app.activate(2310); app.activate(2310); assert(sg.ch[0].fx[0].type == FX_REVERB);
    app.adjust(2303, 5); app.adjust(2330, -2); assert(sg.ch[0].sendRev == 5);
    app.toastT = 0; shot("build/fx.ppm");
    app.activate(2300); for (int i = 0; i < 20; i++) key(42); key(4); key(40); assert(app.screen == S_FX && !strcmp(sg.ch[0].name, "a"));
    app.go(S_MIX); app.activate(2150); app.adjust(2120, -20); app.activate(2151); assert(sg.ch[0].vol == 54 && !strcmp(sg.ch[0].name, "a"));

    // Vocal Studio con un micrófono simulado a 16 kHz.
    app.create(0); key(40); app.go(S_VOCAL); idle();
    app.activate(2500); idle(); assert(app.recording_voice && app.micWanted() && !app.recStarted);
    app.setMicState(1); idle(); assert(app.recStarted && app.aPlaying == 3);
    { static int16_t mic[256]; for (int k = 0; k < 250; k++) { for (int i = 0; i < 256; i++) mic[i] = (int16_t)(8000 * sin((k * 256 + i) * 0.17)); app.micCapture(mic, 256, 1, 16000); } }
    assert(abs((int)app.recLen - 250 * 256 * 3) < 10);
    shot("build/rec.ppm");
    app.activate(2500); idle(); assert(!app.recording_voice && !app.micWanted() && app.aPlaying == 0);
    Song& vs = app.proj.song; assert(vs.ntakes == 1 && vs.nclips == 1 && vs.clip[0].kind == 1 && vs.take[0].len == 250 * 768 - 40 * 48);
    app.toastT = 0; shot("build/voz.ppm");
    app.syncAudio(); app.toggleSong(); assert(steps(4) > 1500); app.toggleSong();
    focusId(2550); for (int i = 0; i < 8; i++) pad(PAD_RIGHT); assert(app.waveStep == 8);
    app.activate(2513); assert(vs.ntakes == 2 && vs.nclips == 2 && vs.clip[0].len == 8 && vs.clip[1].start == 8 && vs.take[0].len == 48000);
    app.selTake = 1; app.waveStep = 4; app.activate(2511); assert(vs.clip[1].start == 12 && vs.take[1].start == 40 * 48 + 48000 + 24000);
    app.activate(2512 ); app.waveStep = 2; app.activate(2512); assert(vs.take[1].len == 12000 && vs.clip[1].len == 2);
    app.activate(2515); assert(vs.take[1].gain > 30);
    app.activate(2517); assert(vs.nclips == 4 && vs.ch[5].pan == -5 && vs.ch[6].pan == 5);
    app.activate(2518); assert(vs.ntakes == 1 && vs.nclips == 2); app.doUndo(false); assert(vs.ntakes == 2 && vs.nclips == 4);
    // Micrófono que no abre.
    app.activate(2500); app.setMicState(2); idle(); assert(!app.recording_voice);
    // Guardar y volver a abrir conserva la canción y el audio.
    app.save(); { static App b; b.init("build/data"); assert(b.proj.song.ntakes == 2 && b.proj.song.nclips == 4 && !memcmp(&b.proj.song, &app.proj.song, sizeof(Song)));
      AudioTake t = b.resolve(b.proj.song.take[0]); assert(t.len == 48000 && abs(b.pool[t.offset + 100]) > 0); }

    // Afinador: un tono desafinado (225 Hz) debe quedar en La3 (220 Hz) en Do mayor.
    { static int16_t in[96000], out[96000]; static float f0[400], cur[400];
      auto gen = [&](double hz) { double ph = 0; for (int i = 0; i < 96000; i++) { ph += hz / 48000; ph -= (int)ph; in[i] = (int16_t)(6000 * (sin(6.2831853 * ph) + 0.5 * sin(12.566370 * ph) + 0.3 * sin(18.849556 * ph))); } };
      auto measure = [&](const int16_t* x) { float s = 0; int n = 0; for (long at = 24000; at < 72000; at += 2400) { float h = detectPitch(x, 96000, at, 3); if (h > 0) { s += h; n++; } } return n ? s / n : 0; };
      static const double hzs[4] = {90.0, 225.0, 480.0, 850.0}; for (double hz : hzs) { gen(hz); assert(fabs(measure(in) - hz) < hz * 0.006); }
      gen(225); analyzePitch(in, 96000, 3, f0); int m = tuneFrames(96000);
      TuneParams hard = {1, 0, 0, 0, 100, 3, 0}; tuneCurve(f0, m, hard, 0, 0, cur); assert(psola(in, 96000, f0, cur, out));
      float got = measure(out); printf("afinador: 225.0 -> %.2f Hz\n", got); assert(fabsf(got - 220) < 1.2f);
      assert(peakOf(out + 24000, 48000) > peakOf(in + 24000, 48000) * 0.7 && peakOf(out, 96000) < peakOf(in, 96000) * 1.3);
      hard.shift = 12; tuneCurve(f0, m, hard, 0, 0, cur); assert(psola(in, 96000, f0, cur, out)); got = measure(out); assert(fabsf(got - 440) < 4);
      hard.shift = -12; tuneCurve(f0, m, hard, 0, 0, cur); assert(psola(in, 96000, f0, cur, out)); got = measure(out); assert(fabsf(got - 110) < 1.5f);
      TuneParams off = {0, 0, 0, 0, 0, 3, 0}; tuneCurve(f0, m, off, 0, 0, cur); assert(psola(in, 96000, f0, cur, out)); assert(fabsf(measure(out) - 225) < 1.2f);
      // Ruido y silencio no se consideran voz y pasan casi sin cambios.
      uint32_t seed = 7; for (int i = 0; i < 96000; i++) { seed = seed * 1664525u + 1013904223u; in[i] = (int16_t)((int)(seed >> 18) - 8192); }
      analyzePitch(in, 96000, 3, f0); int voiced = 0; for (int i = 0; i < m; i++) voiced += f0[i] > 0; assert(voiced < m / 20);
      tuneCurve(f0, m, hard, 0, 0, cur); assert(psola(in, 96000, f0, cur, out));
      double err = 0, ref = 0; for (int i = 1000; i < 95000; i++) { err += (double)(out[i] - in[i]) * (out[i] - in[i]); ref += (double)in[i] * in[i]; } assert(err < ref * 0.1);
      // Detección de tonalidad con una melodía en Sol mayor.
      static float mel[1200]; const int notes[12] = {67, 69, 71, 72, 74, 76, 78, 79, 74, 71, 67, 67};
      for (int i = 0; i < 1200; i++) mel[i] = 440 * powf(2, (notes[i / 100] - 69) / 12.0f);
      int t = -1, sc = -1; assert(detectKey(mel, 1200, &t, &sc) && t == 7 && sc == 0); }

    // Afinador dentro de la app: crea una toma nueva y conserva la original.
    { app.create(0); key(40); app.go(S_VOCAL); idle(); app.activate(2500); idle(); app.setMicState(1); idle();
      static int16_t mic[256]; for (int k = 0; k < 500; k++) { for (int i = 0; i < 256; i++) mic[i] = (int16_t)(8000 * sin((k * 256 + i) * 6.2831853 * 225 / 48000)); app.micCapture(mic, 256, 1, 48000); }
      app.activate(2500); idle(); Song& sg2 = app.proj.song; assert(sg2.ntakes == 1);
      app.activate(2507); assert(app.screen == S_TUNE); idle(); idle(); idle(); assert(app.anLen == sg2.take[0].len);
      app.activate(3002); assert(sg2.tune.mode == 1 && sg2.tune.speed == 0);
      app.activate(3010); idle(); idle(); idle();
      assert(sg2.ntakes == 2 && app.selTake == 1 && sg2.take[1].pad[0] == 1 && sg2.clip[0].src == 1);
      AudioTake a = app.resolve(sg2.take[1]); assert(fabsf(detectPitch(app.pool + a.offset, a.len, 48000, 3) - 220) < 1.5f);
      app.activate(3003); idle(); idle(); idle();
      app.tuneCursor = 500; app.toastT = 0; shot("build/tune.ppm");
      app.doUndo(false); app.doUndo(false); assert(sg2.ntakes == 1 || sg2.clip[0].src == 0); }

    app.cfg.lang = 0; app.go(S_HOME); app.toastT = 0; shot("build/inicio2.ppm");
    puts("Pruebas de la interfaz: OK");
}
