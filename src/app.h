// La aplicación: pantallas, navegación y metrónomo. No llama a la PS4.
#pragma once
#include <unistd.h>
#include <stdlib.h>
#include "core.h"
#include "project.h"
#include "tune.h"

enum Screen { S_HOME, S_PROJECT, S_SETTINGS, S_OPEN, S_TEMPLATES, S_CONTROLS, S_NAME, S_CONFIRM, S_BEAT, S_PADS, S_PIANO, S_SOUND, S_PLAY, S_MIX, S_FX, S_VOCAL, S_TUNE };
struct Widget { int x, y, w, h, id, group; bool enabled; int adjust; // 1: flechas y L2/R2; 2: solo L2/R2, clic y rueda
    char label[64], value[64]; };
struct Template { const char* es; const char* en; int bpm, tonic, scale, bars; };
static const Template kTemplates[] = {{"Vacío", "Empty", 120, 0, 0, 16}, {"Trap", "Trap", 140, 6, 1, 32},
    {"Drill", "Drill", 142, 1, 1, 32}, {"Reggaetón", "Reggaeton", 95, 9, 1, 32}, {"R&B", "R&B", 80, 3, 0, 24}, {"Pop", "Pop", 110, 7, 0, 32}};
enum { CONFIRM_DISCARD, CONFIRM_DELETE, CONFIRM_OVERWRITE };

struct App {
    Storage store; Settings cfg; Input input; Project proj;
    Project undo[32], redo[32]; int nUndo = 0, nRedo = 0;
    Screen screen = S_HOME, back = S_HOME;
    Widget wg[200]; int nw = 0, focus = 0;
    Engine engine; int track = 0, gridPage = 0; bool recording = false, recPushed = false; float flash[DRUMS] = {0};
    bool dirty = false, hasRecovery = false;
    int page = 0, confirmKind = 0, confirmArg = 0, pending = -1, capture = -1;
    char edit[NAME_MAX_LEN + 1] = {0};
    bool editFresh = false; // el nombre propuesto se sustituye al empezar a escribir
    char toast[120] = {0};
    // Piano Roll: pista, cursor, vista y edición.
    int itrack = 0, curStep = 0, curPitch = 60, viewStep = 0, viewLow = 53, zoomH = 0, zoomV = 0, snapIdx = 0;
    bool editPushed = false;
    int noteLen = 2, noteVel = 100, moving = -1, drag = 0, dragOff = 0, clipN = 0; Note clip[NOTES] = {}; float toastT = 0, autosaveT = 0;
    int px = 960, py = 540; bool showPointer = true; int device = 1; // teclado y ratón por defecto
    // Playlist, mixer y voces.
    EngineState es; // copia que se publica al motor (demasiado grande para la pila)
    struct TakeFile { uint32_t id, off, len; };
    TakeFile files[64]; int nfiles = 0; int16_t* pool = 0; size_t poolCap = 0, poolUsed = 0;
    int micWant = 0, micState = 0, micPeak = 0, recActive = 0; size_t recLen = 0, recPos = 0; double resPos = 0; float resLast = 0;
    bool recording_voice = false, recStarted = false, monitorOn = false;
    int selTake = 0, waveStep = 0, recBar = 0, vtrack = 0, latency = 40;
    int plStep = 0, plLane = 0, plView = 0, plZoom = 0, plSnap = 0, brush = 0, brushPart = 0, autoCh = 0, selCh = 0, fader = -1, nameTarget = 0;
    Clip clipboard = {}; bool hasClip = false;
    // Afinador: análisis de la toma elegida.
    float* anF0 = 0; float* anOut = 0; uint32_t anOffset = 0, anLen = 0; int anRange = 0, tuneSource = 0, tuneCursor = 0, tuneWait = 0, tuneJob = 0;
    // Compartido con el hilo de audio (accesos atómicos).
    int aPlaying = 0, aBpm = 120, aVolume = 8, aBeat = 0;
    double aPos = 0; float aEnv = 0, aPhase = 0, aFreq = 880;

    const char* tr(const char* es, const char* en) const { return cfg.lang ? en : es; }

    void init(const char* dir) {
        store.init(dir);
        store.loadSettings(&cfg, input.bind);
        proj = makeProject("Proyecto 1", 120, 0, 0, 16);
        if (store.count) store.load(store.names[0], &proj);
        Project r; hasRecovery = store.loadRecovery(&r);
        buildKits(); initPool(); loadTakes();
        input.sensitivity = cfg.sensitivity; input.device = 1; input.pointerAge = 0; syncAudio(); build();
    }
    void syncAudio() {
        es.bpm = proj.bpm; es.swing = proj.swing; es.kit = proj.kit; es.tonic = proj.tonic; es.cur = proj.pat; es.bars = proj.bars;
        memcpy(es.vol, proj.vol, sizeof es.vol); memcpy(es.mute, proj.mute, sizeof es.mute); memcpy(es.pan, proj.pan, sizeof es.pan); memcpy(es.solo, proj.solo, sizeof es.solo);
        memcpy(es.patch, proj.patch, sizeof es.patch); memcpy(es.pat, proj.pt, sizeof es.pat); es.song = proj.song;
        for (int i = 0; i < TAKES; i++) es.take[i] = i < proj.song.ntakes ? resolve(proj.song.take[i]) : AudioTake{0, 0, 0};
        engine.publish(es);
        __atomic_store_n(&aBpm, proj.bpm, __ATOMIC_RELAXED); __atomic_store_n(&aVolume, cfg.volume, __ATOMIC_RELAXED);
    }

    // Metrónomo a 48 kHz estéreo; el primer pulso del compás es más agudo.
    void audio(int16_t* out, int frames) {
        int mode = __atomic_load_n(&aPlaying, __ATOMIC_ACQUIRE); // 0 parado, 1 metrónomo, 2 patrón
        bool on = mode == 1; // 3 canción
        int bpm = __atomic_load_n(&aBpm, __ATOMIC_RELAXED), vol = __atomic_load_n(&aVolume, __ATOMIC_RELAXED);
        if (!on) { aPos = 0; aEnv = 0; __atomic_store_n(&aBeat, 0, __ATOMIC_RELAXED); }
        for (int i = 0; i < frames; i++) {
            if (on) {
                double beat = 48000.0 * 60.0 / bpm;
                if (aPos <= 0) {
                    int b = __atomic_load_n(&aBeat, __ATOMIC_RELAXED) + 1;
                    __atomic_store_n(&aBeat, b, __ATOMIC_RELAXED);
                    aFreq = (b - 1) % 4 == 0 ? 1760.0f : 880.0f; aEnv = 1; aPhase = 0; aPos += beat;
                }
                aPos -= 1;
            }
            int16_t s = (int16_t)(sinf(aPhase) * aEnv * vol * 1600);
            aPhase += 6.28318530718f * aFreq / 48000.0f; if (aPhase > 6.28318530718f) aPhase -= 6.28318530718f;
            aEnv *= 0.998f;
            out[i * 2] = out[i * 2 + 1] = s;
        }
        engine.render(out, frames, mode >= 2 ? mode : 0, vol / 10.0f * 0.8f);
        if (mode >= 2) __atomic_store_n(&aBeat, (mode == 2 ? __atomic_load_n(&engine.position, __ATOMIC_RELAXED) / 4000 : __atomic_load_n(&engine.songStep, __ATOMIC_RELAXED) / 4) + 1, __ATOMIC_RELAXED);
    }

    void say(const char* es, const char* en) { snprintf(toast, sizeof toast, "%s", tr(es, en)); toastT = 3; }
    void go(Screen s) { screen = s; focus = 0; page = 0; capture = -1; build(); }

    void pushUndo() {
        if (nUndo == 32) { memmove(undo, undo + 1, sizeof(Project) * 31); nUndo--; }
        undo[nUndo++] = proj; nRedo = 0; dirty = true;
    }
    void doUndo(bool forward) {
        Project* from = forward ? redo : undo; Project* to = forward ? undo : redo;
        int& nf = forward ? nRedo : nUndo; int& nt = forward ? nUndo : nRedo;
        if (!nf) { say("No hay más cambios", "Nothing left"); return; }
        if (nt < 32) to[nt++] = proj;
        proj = from[--nf]; dirty = true; moving = -1; drag = 0; syncAudio();
    }
    void save() {
        if (store.save(proj)) { dirty = false; store.clearRecovery(); hasRecovery = false; say("Proyecto guardado", "Project saved"); }
        else say("ERROR: no se pudo guardar", "ERROR: could not save");
    }
    void setProject(const Project& p, bool isDirty) { stopRec(); setMode(0); proj = p; dirty = isDirty; nUndo = nRedo = 0; plStep = plView = selTake = waveStep = recBar = 0; hasClip = false; loadTakes(); syncAudio(); }
    void freeName(char* out, size_t cap) {
        for (int i = 1; i <= MAX_PROJECTS + 1; i++) {
            snprintf(out, cap, "%s %d", tr("Proyecto", "Project"), i);
            if (store.find(out) < 0) return;
        }
    }
    // Abre la pantalla del nombre, lista para escribir; "Aceptar" queda seleccionado.
    void askName() {
        nameTarget = 0; snprintf(edit, sizeof edit, "%s", proj.name); editFresh = true; go(S_NAME);
        for (int i = 0; i < nw; i++) if (wg[i].id == 402) focus = i;
    }
    // Ritmo inicial de cada plantilla ('x' golpe, 'X' acento).
    static void fillBeat(Project& p, int t) {
        static const char* beats[6][DRUMS] = {
            {0},
            {"X......x..X.....", "", "........X.......", "x.x.x.x.x.x.xxxx", "", "", "", "X......x..X....."},
            {"X.........x..x..", "........X......X", "", "x..x..x.x..x..x.", "", "", "..x.......x.....", "X.........x..x.."},
            {"X...X...X...X...", "...X..X....X..X.", "", "x.x.x.x.x.x.x.x.", "", "", "", ""},
            {"X......x..x.....", "", "....X.......X...", "x.x.x.x.x.x.x.x.", "", "", "", "X......x..x....."},
            {"X.......X.x.....", "....X.......X...", "", "x.x.x.x.x.x.x.x.", "..............x.", "", "", ""}};
        static const int kit[6] = {0, 0, 1, 2, 0, 3}, swing[6] = {0, 0, 0, 0, 20, 0};
        p.kit = kit[t]; p.swing = swing[t];
        for (int d = 0; d < DRUMS; d++) for (int i = 0; beats[t][d] && beats[t][d][i]; i++)
            p.pt[0].step[d][i] = beats[t][d][i] == 'X' ? 2 : beats[t][d][i] == 'x' ? 1 : 0;
    }
    void create(int t) {
        char n[NAME_MAX_LEN + 1]; freeName(n, sizeof n);
        const Template& k = kTemplates[t];
        Project p = makeProject(n, k.bpm, k.tonic, k.scale, k.bars); fillBeat(p, t);
        setProject(p, true);
        askName(); say("Proyecto creado: escribe su nombre", "Project created: type its name");
    }
    void openProject(int i) {
        Project p;
        if (store.load(store.names[i], &p)) { setProject(p, false); go(S_PROJECT); say("Proyecto abierto", "Project opened"); }
        else say("ERROR: archivo dañado o ilegible", "ERROR: damaged or unreadable file");
    }
    // Acciones que perderían cambios sin guardar piden confirmación.
    void guarded(int id) {
        if (dirty) { pending = id; confirmKind = CONFIRM_DISCARD; back = screen; go(S_CONFIRM); }
        else perform(id);
    }
    void perform(int id) { if (id >= 300) create(id - 300); else if (id >= 200) openProject(id - 200); }

    void rename() {
        if (!validName(edit)) { say("Nombre no válido", "Invalid name"); return; }
        if (nameTarget) { pushUndo(); snprintf(proj.song.ch[selCh].name, 13, "%.12s", edit); syncAudio(); go(S_FX); return; }
        if (strcmp(edit, proj.name) && store.find(edit) >= 0) { say("Ya existe un proyecto con ese nombre", "That name already exists"); return; }
        if (strcmp(edit, proj.name)) { pushUndo(); snprintf(proj.name, sizeof proj.name, "%s", edit); }
        go(S_PROJECT);
    }
    void type(char c) {
        if (!nameChar(c)) return;
        if (editFresh) { edit[0] = 0; editFresh = false; }
        size_t n = strlen(edit); if (n < NAME_MAX_LEN) { edit[n] = c; edit[n + 1] = 0; }
    }
    void erase() { editFresh = false; size_t n = strlen(edit); if (n) edit[n - 1] = 0; }

    void setMode(int m) { __atomic_store_n(&aPlaying, m, __ATOMIC_RELEASE); }
    void togglePattern() { setMode(aPlaying == 2 ? 0 : 2); }
    Pattern& pattern() { return proj.pt[proj.pat]; }
    void setStep(int d, int i, int v) {
        if (pattern().step[d][i] == v) return;
        pushUndo(); pattern().step[d][i] = (uint8_t)v; syncAudio();
    }
    // Golpe en directo; si se está grabando, se anota en el paso más cercano.
    void playPad(int d) {
        int skipStep = -1; flash[d] = 0.15f; track = d;
        if (recording && aPlaying == 2) {
            int pos = __atomic_load_n(&engine.position, __ATOMIC_RELAXED), len = pattern().len;
            bool ahead = pos % 1000 >= 500; int i = (pos / 1000 + (ahead ? 1 : 0)) % len;
            if (!recPushed) { pushUndo(); recPushed = true; }
            pattern().step[d][i] = 1; if (ahead) skipStep = i; syncAudio();
        }
        engine.hit(d, 2, skipStep);
    }
    void toggleRecord() {
        recording = !recording; recPushed = false;
        if (recording && aPlaying != 2) setMode(2);
    }
    void openPads() { recording = false; go(S_PADS); }

    void activate(int id) {
        if (id < 3) { go((Screen)id); return; }
        if (id == 10) go(S_TEMPLATES);
        else if (id == 11) go(S_OPEN);
        else if (id == 12) save();
        else if (id == 13) setMode(aPlaying ? 0 : 1);
        else if (id >= 3000) tuneActivate(id);
        else if (id >= 2000) studioActivate(id);
        else if (id == 60) go(S_BEAT);
        else if (id == 62) openPlaylist();
        else if (id == 63) go(S_MIX);
        else if (id == 64) go(S_VOCAL);
        else if (id == 61) openPiano();
        else if (id == 713) { pushUndo(); proj.solo[track] = !proj.solo[track]; syncAudio(); }
        else if (id == 714) { int to = (proj.pat + 1) % PATTERNS; pushUndo(); proj.pt[to] = proj.pt[proj.pat]; proj.pat = to; syncAudio();
                              snprintf(toast, sizeof toast, "%s %c", tr("Patrón duplicado en", "Pattern duplicated to"), 'A' + to); toastT = 3; }
        else if (id == 715) { pushUndo(); int len = pattern().len; memset(&pattern(), 0, sizeof(Pattern)); pattern().len = len; syncAudio(); say("Patrón borrado", "Pattern cleared"); }
        else if (id >= 1000 && id < 1200) pianoActivate(id);
        else if (id == 700 || id == 912) togglePattern();
        else if (id >= 701 && id <= 706) adjust(id, 1);
        else if (id == 707) openPads();
        else if (id == 708 || id == 709) adjust(id, 1);
        else if (id == 710) { pushUndo(); proj.mute[track] = !proj.mute[track]; syncAudio(); }
        else if (id == 711) { pushUndo(); memset(pattern().step[track], 0, STEPS); syncAudio(); say("Pista vaciada", "Track cleared"); }
        else if (id >= 720 && id < 720 + DRUMS) engine.hit(id - 720, 2);
        else if (screen == S_BEAT && id >= 800 && id < 800 + DRUMS * 16) {
            int d = (id - 800) / 16, i = gridPage * 16 + (id - 800) % 16, v = (pattern().step[d][i] + 1) % 3;
            setStep(d, i, v); if (v && aPlaying != 2) engine.hit(d, v);
        }
        else if (id >= 900 && id < 900 + DRUMS) playPad(id - 900);
        else if (id == 910) toggleRecord();
        else if (id == 911) go(S_BEAT);
        else if (id == 14) { Project r; if (store.loadRecovery(&r)) { setProject(r, true); hasRecovery = false; go(S_PROJECT); say("Proyecto recuperado: guárdalo", "Recovered: save it"); } }
        else if (id == 20) askName();
        else if (id >= 21 && id <= 24) adjust(id, 1);
        else if (id >= 30 && id <= 33) adjust(id, 1);
        else if (id == 34) go(S_CONTROLS);
        else if (id == 40) { if (page > 0) page--; }
        else if (id == 41) { if ((page + 1) * 8 < store.count) page++; }
        else if (id == 50) { defaultBindings(input.bind); store.saveSettings(cfg, input.bind); say("Controles restaurados", "Controls restored"); }
        else if (id >= 100 && id < 100 + A_COUNT) capture = id - 100;
        else if (id >= 200 && id < 200 + MAX_PROJECTS) guarded(id);
        else if (id >= 300 && id < 310) guarded(id);
        else if (id == 400) erase();
        else if (id == 401) type(' ');
        else if (id == 402) rename();
        else if (id >= 500 && id < 600) type((char)(id - 500 + 32));
        else if (id == 600) {
            if (confirmKind == CONFIRM_DISCARD) { dirty = false; store.clearRecovery(); perform(pending); }
            else if (confirmKind == CONFIRM_DELETE) { store.erase(confirmArg); go(S_OPEN); say("Proyecto borrado", "Project deleted"); }
        } else if (id == 601) go(back);
    }
    void adjust(int id, int d) {
        Project before = proj;
        if (id == 701 || id == 702) { moving = -1; drag = 0; }
        if (id == 21) proj.bpm = clampi(proj.bpm + d, 40, 240);
        if (id == 22) proj.tonic = (proj.tonic + d + 12) % 12;
        if (id == 23) proj.scale = (proj.scale + d + 5) % 5;
        if (id == 24) proj.bars = clampi(proj.bars + d * 4, 4, 512);
        if (id == 706) proj.bpm = clampi(proj.bpm + d, 40, 240);
        if (id == 701) { proj.pat = (proj.pat + d + PATTERNS) % PATTERNS; gridPage = 0; before.pat = proj.pat; } // elegir no es un cambio
        if (id == 702) { int n = pattern().len; pattern().len = d > 0 ? (n == 16 ? 32 : n == 32 ? 64 : 16) : (n == 64 ? 32 : n == 32 ? 16 : 64); }
        if (id == 703) { int n = pattern().len / 16; gridPage = (gridPage + d + n) % n; }
        if (id == 704) proj.swing = clampi(proj.swing + d * 5, 0, 60);
        if (id == 705) { proj.kit = (proj.kit + d + KITS) % KITS; engine.hit(0, 2); }
        if (id == 708) proj.vol[track] = (uint8_t)clampi(proj.vol[track] + d, 0, 10);
        if (id == 709) proj.pan[track] = (int8_t)clampi(proj.pan[track] + d, -10, 10);
        adjustPiano(id, d);
        if (id >= 2000 && id < 3000) studioAdjust(id, d);
        if (id >= 3000) tuneAdjust(id, d);
        if (memcmp(&before, &proj, sizeof proj)) { Project after = proj; proj = before; pushUndo(); proj = after; }
        if (id >= 30 && id <= 33) {
            if (id == 30) cfg.lang = !cfg.lang;
            if (id == 31) cfg.volume = clampi(cfg.volume + d, 0, 10);
            if (id == 32) input.sensitivity = cfg.sensitivity = clampi(cfg.sensitivity + d, 1, 10);
            if (id == 33) cfg.theme = (cfg.theme + d + 3) % 3;
            store.saveSettings(cfg, input.bind);
        }
        syncAudio();
    }
    void contextual(int id) {
        if (screen == S_BEAT && id >= 800) setStep((id - 800) / 16, gridPage * 16 + (id - 800) % 16, 0);
        else if (screen == S_BEAT && id >= 720 && id < 720 + DRUMS) { track = id - 720; activate(710); }
        else if (screen == S_OPEN && id >= 200) { confirmArg = id - 200; confirmKind = CONFIRM_DELETE; back = S_OPEN; go(S_CONFIRM); }
        else if (screen == S_NAME) erase();
        else if (screen == S_CONTROLS && id >= 100 && id < 100 + A_COUNT) {
            input.bind[id - 100] = Binding{0, 0, 0}; defaultOne(id - 100); store.saveSettings(cfg, input.bind); say("Control restaurado", "Control restored");
        }
    }
    void defaultOne(int a) { Binding d[A_COUNT]; defaultBindings(d); input.bind[a] = d[a]; }

    // ---------- Construcción de la pantalla actual ----------
    void add(int x, int y, int w, int h, int id, int group, const char* label, const char* value = "", bool enabled = true, int adj = 0) {
        if (nw == 200) return;
        Widget& g = wg[nw++]; g = Widget{x, y, w, h, id, group, enabled, adj, {0}, {0}};
        snprintf(g.label, sizeof g.label, "%s", label); snprintf(g.value, sizeof g.value, "%s", value);
    }
    static const char* keyName(int k, char* b) {
        if (!k) return "-";
        if (k >= 4 && k <= 29) { b[0] = (char)('A' + k - 4); b[1] = 0; return b; }
        if (k >= 30 && k <= 39) { b[0] = "1234567890"[k - 30]; b[1] = 0; return b; }
        static const struct { int k; const char* n; } t[] = {{40, "Enter"}, {41, "Esc"}, {42, "Borrar"}, {43, "Tab"}, {44, "Espacio"}, {45, "-"}, {46, "="},
            {75, "RePág"}, {76, "Supr"}, {78, "AvPág"}, {79, "Derecha"}, {80, "Izquierda"}, {81, "Abajo"}, {82, "Arriba"}};
        for (auto& e : t) if (e.k == k) return e.n;
        snprintf(b, 16, "#%d", k); return b;
    }
    static const char* padName(uint32_t m) {
        static const struct { uint32_t m; const char* n; } t[] = {{PAD_CROSS, "X"}, {PAD_CIRCLE, "Círculo"}, {PAD_SQUARE, "Cuadrado"}, {PAD_TRIANGLE, "Triángulo"},
            {PAD_UP, "D-Arriba"}, {PAD_DOWN, "D-Abajo"}, {PAD_LEFT, "D-Izq"}, {PAD_RIGHT, "D-Der"}, {PAD_L1, "L1"}, {PAD_R1, "R1"}, {PAD_L2, "L2"}, {PAD_R2, "R2"},
            {PAD_L3, "L3"}, {PAD_R3, "R3"}, {PAD_OPTIONS, "OPTIONS"}, {PAD_TOUCH, "Táctil"}};
        for (auto& e : t) if (e.m == m) return e.n;
        return "-";
    }
    void buildBeat() {
        char v[64]; const Pattern& pt = pattern(); int pages = pt.len / 16;
        if (gridPage >= pages) gridPage = 0;
        add(60, 170, 200, 62, 700, 1, aPlaying == 2 ? tr("Detener", "Stop") : tr("Tocar", "Play"));
        snprintf(v, sizeof v, "%c", 'A' + proj.pat); add(280, 170, 240, 62, 701, 1, tr("Patrón", "Pattern"), v, true, 2);
        snprintf(v, sizeof v, "%d", pt.len); add(540, 170, 230, 62, 702, 1, tr("Pasos", "Steps"), v, true, 2);
        snprintf(v, sizeof v, "%d/%d", gridPage + 1, pages); add(790, 170, 230, 62, 703, 1, tr("Pág.", "Page"), v, pages > 1, 2);
        snprintf(v, sizeof v, "%d", proj.bpm); add(1040, 170, 230, 62, 706, 1, "BPM", v, true, 2);
        snprintf(v, sizeof v, "%d%%", proj.swing); add(1290, 170, 250, 62, 704, 1, "Swing", v, true, 2);
        add(1560, 170, 300, 62, 705, 1, "Kit", kKitNames[proj.kit], true, 2);
        for (int d = 0; d < DRUMS; d++) {
            int y = 286 + d * 57;
            add(60, y, 290, 50, 720 + d, 2, kDrumNames[cfg.lang][d], proj.solo[d] ? "S" : proj.mute[d] ? "M" : "");
            for (int c = 0; c < 16; c++) add(370 + c * 92 + (c / 4) * 8, y, 84, 50, 800 + d * 16 + c, 3, "");
        }
        snprintf(v, sizeof v, "%d", proj.vol[track]); add(260, 870, 230, 62, 708, 4, tr("Volumen", "Volume"), v, true, 2);
        if (!proj.pan[track]) snprintf(v, sizeof v, "C"); else snprintf(v, sizeof v, "%c%d", proj.pan[track] < 0 ? 'I' : 'D', abs(proj.pan[track]));
        add(500, 870, 210, 62, 709, 4, tr("Paneo", "Pan"), v, true, 2);
        add(720, 870, 170, 62, 710, 4, proj.mute[track] ? tr("Activar", "Unmute") : tr("Silenciar", "Mute"));
        add(900, 870, 110, 62, 713, 4, "Solo", proj.solo[track] ? "*" : "");
        add(1020, 870, 200, 62, 711, 4, tr("Vaciar pista", "Clear track"));
        add(1230, 870, 240, 62, 714, 4, tr("Duplicar patrón", "Duplicate"));
        add(1480, 870, 220, 62, 715, 4, tr("Borrar patrón", "Clear pattern"));
        add(1710, 870, 150, 62, 707, 4, "Pads");
    }
    void buildPads() {
        // Misma disposición que la cruceta y los botones del DS4.
        static const int at[DRUMS][2] = {{100, 460}, {380, 640}, {660, 460}, {380, 280}, {1020, 460}, {1300, 640}, {1580, 460}, {1300, 280}, {690, 240}, {990, 240}};
        static const char* pads[DRUMS] = {"D-Izq  A", "D-Abajo  S", "D-Der  D", "D-Arriba  F", "Cuadrado  J", "X  K", "Círculo  L", "Triángulo  Ñ", "L2  G", "R2  H"};
        for (int d = 0; d < DRUMS; d++) add(at[d][0], at[d][1], 240, 160, 900 + d, 1, kDrumNames[cfg.lang][d], pads[d]);
        add(60, 870, 420, 62, 911, 2, tr("Volver (L1 / Esc)", "Back (L1 / Esc)"));
        add(750, 870, 420, 62, 912, 2, aPlaying == 2 ? tr("Detener (R3)", "Stop (R3)") : tr("Tocar (R3)", "Play (R3)"));
        add(1440, 870, 420, 62, 910, 2, recording ? tr("Dejar de grabar (R1)", "Stop recording (R1)") : tr("Grabar (R1 / R)", "Record (R1 / R)"));
    }
#include "piano_ui.h"
#include "studio_ui.h"
#include "tune_ui.h"

    void build() {
        nw = 0;
        char v[64];
        if (screen == S_BEAT) buildBeat();
        if (screen == S_PADS) buildPads();
        if (screen == S_PIANO) buildPiano();
        if (screen == S_SOUND) buildSound();
        if (screen == S_PLAY) buildPlaylist();
        if (screen == S_MIX) buildMixer();
        if (screen == S_FX) buildFx();
        if (screen == S_VOCAL) buildVocal();
        if (screen == S_TUNE) buildTune();
        const char* tabs[3] = {tr("Inicio", "Home"), tr("Proyecto", "Project"), tr("Configuración", "Settings")};
        if (screen <= S_SETTINGS) for (int i = 0; i < 3; i++) add(60 + i * 330, 100, 310, 56, i, 0, tabs[i]);
        if (screen == S_HOME) {
            add(60, 200, 560, 70, 10, 1, tr("Crear proyecto / Plantillas", "New project / Templates"));
            add(60, 284, 560, 70, 11, 1, tr("Abrir proyecto / Recientes", "Open project / Recent"));
            add(60, 368, 560, 70, 12, 1, tr("Guardar", "Save"));
            add(60, 452, 560, 70, 13, 1, aPlaying ? tr("Detener metrónomo", "Stop metronome") : tr("Reproducir metrónomo", "Play metronome"));
            if (hasRecovery) add(60, 536, 560, 70, 14, 1, tr("Recuperar cambios sin guardar", "Recover unsaved changes"));
            const char* mods[6] = {"Beat Maker", "Piano Roll", "Playlist", "Mixer", "Vocal Studio", tr("Sonidos", "Sounds")};
            const char* when[6] = {"", "", "", "", "", "Fase 10"};
            for (int i = 0; i < 6; i++) add(60 + (i % 3) * 610, 760 + (i / 3) * 90, 580, 74, 60 + i, 2, mods[i], when[i], i < 5);
        } else if (screen == S_PROJECT) {
            add(60, 200, 900, 70, 20, 1, tr("Nombre", "Name"), proj.name);
            snprintf(v, sizeof v, "%d", proj.bpm); add(60, 284, 900, 70, 21, 1, "BPM", v, true, true);
            add(60, 368, 900, 70, 22, 1, tr("Tonalidad", "Key"), kNotes[proj.tonic], true, true);
            add(60, 452, 900, 70, 23, 1, tr("Escala", "Scale"), kScales[cfg.lang][proj.scale], true, true);
            snprintf(v, sizeof v, "%d", proj.bars); add(60, 536, 900, 70, 24, 1, tr("Compases", "Bars"), v, true, true);
            add(60, 640, 440, 70, 13, 2, aPlaying ? tr("Detener", "Stop") : tr("Metrónomo", "Metronome"));
            add(520, 640, 440, 70, 12, 2, tr("Guardar", "Save"));
        } else if (screen == S_SETTINGS) {
            add(60, 200, 900, 70, 30, 1, "Idioma / Language", cfg.lang ? "English" : "Español", true, true);
            snprintf(v, sizeof v, "%d / 10", cfg.volume); add(60, 284, 900, 70, 31, 1, tr("Volumen general", "Master volume"), v, true, true);
            snprintf(v, sizeof v, "%d / 10", cfg.sensitivity); add(60, 368, 900, 70, 32, 1, tr("Sensibilidad del ratón", "Mouse speed"), v, true, true);
            const char* th[3] = {tr("Azul", "Blue"), tr("Verde", "Green"), tr("Naranja", "Orange")};
            add(60, 452, 900, 70, 33, 1, tr("Color del tema", "Theme colour"), th[cfg.theme], true, true);
            add(60, 536, 900, 70, 34, 1, tr("Controles y atajos", "Controls and shortcuts"));
        } else if (screen == S_TEMPLATES) {
            for (int i = 0; i < 6; i++) {
                const Template& k = kTemplates[i];
                snprintf(v, sizeof v, "%d BPM  %s %s", k.bpm, kNotes[k.tonic], kScales[cfg.lang][k.scale]);
                add(60, 200 + i * 84, 1200, 70, 300 + i, 1, cfg.lang ? k.en : k.es, v);
            }
        } else if (screen == S_OPEN) {
            for (int i = page * 8; i < store.count && i < page * 8 + 8; i++)
                add(60, 200 + (i - page * 8) * 84, 1200, 70, 200 + i, 1, store.names[i]);
            if (store.count > 8) { add(60, 890, 590, 60, 40, 2, tr("Página anterior", "Previous page")); add(670, 890, 590, 60, 41, 2, tr("Página siguiente", "Next page")); }
        } else if (screen == S_CONTROLS) {
            const char* es[A_COUNT] = {"Arriba", "Abajo", "Izquierda", "Derecha", "Aceptar", "Volver", "Borrar", "Herramientas", "Pestaña anterior", "Pestaña siguiente", "Bajar valor", "Subir valor", "Menú", "Reproducir", "Guardar", "Deshacer", "Rehacer", "Cambiar panel"};
            const char* en[A_COUNT] = {"Up", "Down", "Left", "Right", "Accept", "Back", "Delete", "Tools", "Previous tab", "Next tab", "Decrease", "Increase", "Menu", "Play", "Save", "Undo", "Redo", "Next panel"};
            for (int i = 0; i < A_COUNT; i++) {
                char kb[16]; const Binding& b = input.bind[i];
                snprintf(v, sizeof v, "%s | %s%s%s", padName(b.pad), (b.mods & MOD_CTRL) ? "Ctrl+" : "", (b.mods & MOD_SHIFT) ? "Mayús+" : "", keyName(b.key, kb));
                add(60 + (i / 9) * 910, 190 + (i % 9) * 76, 890, 64, 100 + i, 1 + i / 9, cfg.lang ? en[i] : es[i], v);
            }
            add(60, 890, 900, 60, 50, 3, tr("Restaurar todos", "Restore all"));
        } else if (screen == S_NAME) {
            const char* rows[4] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM_"};
            for (int r = 0; r < 4; r++) for (int i = 0; rows[r][i]; i++) {
                char l[2] = {rows[r][i], 0};
                add(360 + i * 120, 360 + r * 100, 104, 84, 500 + rows[r][i] - 32, 1, l);
            }
            add(360, 780, 360, 70, 401, 2, tr("Espacio", "Space"));
            add(740, 780, 360, 70, 400, 2, tr("Borrar", "Erase"));
            add(1120, 780, 424, 70, 402, 2, tr("Aceptar nombre", "Confirm name"));
        } else if (screen == S_CONFIRM) {
            add(460, 560, 480, 80, 601, 1, tr("Cancelar", "Cancel"));
            add(980, 560, 480, 80, 600, 1, confirmKind == CONFIRM_DELETE ? tr("Borrar proyecto", "Delete project") : tr("Descartar cambios", "Discard changes"));
        }
        if (focus >= nw) focus = nw - 1;
        if (focus < 0) focus = 0;
        if (nw && !wg[focus].enabled) focus = 0;
    }

    // Elige el control activo más cercano en la dirección pedida.
    void move(int dx, int dy) {
        if (!nw) return;
        const Widget& c = wg[focus]; int best = -1; long bestScore = 0;
        for (int i = 0; i < nw; i++) {
            const Widget& g = wg[i]; if (i == focus || !g.enabled) continue;
            long ax = (g.x + g.w / 2) - (c.x + c.w / 2), ay = (g.y + g.h / 2) - (c.y + c.h / 2);
            long ahead = ax * dx + ay * dy, side = labs(ax * dy) + labs(ay * dx);
            if (ahead <= 0) continue;
            long score = ahead + side * 3;
            if (best < 0 || score < bestScore) { best = i; bestScore = score; }
        }
        if (best >= 0) focus = best;
    }
    void nextPanel() {
        if (!nw) return;
        int g = wg[focus].group;
        for (int k = 1; k <= nw; k++) { int i = (focus + k) % nw; if (wg[i].enabled && wg[i].group != g) { focus = i; return; } }
    }

    void update(const RawInput& raw, float dt) {
        const RawInput before = input.prev;
        Events e = input.update(raw, dt);
        for (float& f : flash) if (f > 0) f -= dt;
        updateVoice(); updateTune();
        if (__atomic_load_n(&engine.ended, __ATOMIC_ACQUIRE)) { __atomic_store_n(&engine.ended, 0, __ATOMIC_RELEASE); if (aPlaying == 3) setMode(0); }
        px = e.px; py = e.py; showPointer = input.pointerAge < 4; device = e.device;
        if (toastT > 0) toastT -= dt;
        autosaveT += dt;
        if (autosaveT >= 30) { autosaveT = 0; if (dirty) store.saveRecovery(proj); }
        build();
        if (capture >= 0) { // esperando un botón o tecla nuevos
            if (e.newKey == 41) capture = -1;
            else if (e.newKey || e.newPad) {
                Binding& b = input.bind[capture];
                for (int i = 0; i < A_COUNT; i++) if (i != capture) {
                    Binding& o = input.bind[i];
                    if (e.newPad && o.pad == e.newPad) o.pad = b.pad;
                    if (e.newKey && o.key == e.newKey && o.mods == e.newMods) { o.key = b.key; o.mods = b.mods; }
                }
                if (e.newPad) b.pad = e.newPad; else { b.key = (uint16_t)e.newKey; b.mods = (uint16_t)e.newMods; }
                capture = -1; store.saveSettings(cfg, input.bind); say("Control asignado", "Control assigned");
                memset(input.held, 0, sizeof input.held); for (int i = 0; i < A_COUNT; i++) input.held[i] = 0.001f;
            }
            build(); return;
        }
        int over = -1;
        for (int i = 0; i < nw; i++) { const Widget& g = wg[i]; if (g.enabled && e.px >= g.x && e.px < g.x + g.w && e.py >= g.y && e.py < g.y + g.h) over = i; }
        if (over >= 0 && (e.pointer || e.click || e.rightClick || e.wheel)) focus = over;
        if (screen == S_PADS) { padsInput(raw, before, e, over); build(); return; }

        if (screen == S_NAME && (e.ntyped || e.backspace || e.newKey == 40 || e.newKey == 88 || e.newKey == 41)) {
            // Con teclado físico, las letras escriben en vez de activar atajos.
            for (int i = 0; i < e.ntyped; i++) type(e.typed[i]);
            if (e.backspace) erase();
            if (e.newKey == 40 || e.newKey == 88) rename(); else if (e.newKey == 41) go(nameTarget ? S_FX : S_PROJECT);
            build(); return;
        }
        if (screen == S_PIANO && pianoInput(raw, before, e, over)) { build(); return; }
        if ((screen == S_PLAY || screen == S_MIX || screen == S_VOCAL) && studioInput(raw, before, e, over)) { build(); return; }
        if (screen == S_TUNE && tuneInput(raw, e, over)) { build(); return; }
        int id = nw ? wg[focus].id : -1; int adj = nw ? wg[focus].adjust : 0;
        if (e.act[A_UP]) move(0, -1);
        else if (e.act[A_DOWN]) move(0, 1);
        else if (e.act[A_LEFT]) { if (adj == 1) adjust(id, -1); else move(-1, 0); }
        else if (e.act[A_RIGHT]) { if (adj == 1) adjust(id, 1); else move(1, 0); }
        else if (e.act[A_PANEL]) nextPanel();
        else if (e.click) { if (over >= 0) { if (adj) adjust(id, e.px < wg[over].x + wg[over].w - 90 ? -1 : 1); else activate(id); } }
        else if (e.rightClick) { if (over >= 0) contextual(id); }
        else if (e.wheel) { if (adj && over >= 0) adjust(id, e.wheel > 0 ? 1 : -1); else move(0, e.wheel > 0 ? -1 : 1); }
        else if (e.act[A_ACCEPT]) activate(id);
        else if (e.act[A_DELETE]) contextual(id);
        else if (e.act[A_DEC] || e.act[A_INC]) { if (adj) adjust(id, (e.act[A_INC] ? 1 : -1) * (id == 21 ? 5 : 1)); }
        else if (e.act[A_BACK]) {
            if (screen == S_NAME) go(nameTarget ? S_FX : S_PROJECT); else if (screen == S_FX) go(S_MIX); else if (screen == S_TUNE) go(S_VOCAL); else if (screen == S_CONTROLS) go(S_SETTINGS);
            else if (screen == S_CONFIRM) go(back); else if (screen == S_SOUND) openPiano(); else go(S_HOME);
        }
        else if (e.act[A_MENU]) go(S_HOME);
        else if (screen == S_BEAT && e.act[A_TOOLS]) openPads();
        else if (screen == S_BEAT && (e.act[A_TAB_PREV] || e.act[A_TAB_NEXT])) adjust(703, e.act[A_TAB_NEXT] ? 1 : -1);
        else if (e.act[A_TOOLS]) go(S_SETTINGS);
        else if ((e.act[A_TAB_PREV] || e.act[A_TAB_NEXT]) && screen <= S_SETTINGS) go((Screen)((screen + (e.act[A_TAB_NEXT] ? 1 : 2)) % 3));
        else if (e.act[A_PLAY]) {
            if (screen == S_BEAT || screen == S_PIANO || screen == S_SOUND) togglePattern();
            else if (screen == S_PLAY || screen == S_MIX || screen == S_FX || screen == S_VOCAL || screen == S_TUNE) activate(2152);
            else activate(13);
        }
        else if (e.act[A_SAVE]) save();
        else if (e.act[A_UNDO]) doUndo(false);
        else if (e.act[A_REDO]) doUndo(true);
        build();
        if (screen == S_BEAT && nw) {
            int f = wg[focus].id, was = track;
            if (f >= 720 && f < 720 + DRUMS) track = f - 720; else if (f >= 800) track = (f - 800) / 16;
            if (was != track) build();
        }
    }

    void padsInput(const RawInput& raw, const RawInput& before, const Events& e, int over) {
        static const uint32_t bits[DRUMS] = {PAD_LEFT, PAD_DOWN, PAD_RIGHT, PAD_UP, PAD_SQUARE, PAD_CROSS, PAD_CIRCLE, PAD_TRIANGLE, PAD_L2, PAD_R2};
        static const int keys[DRUMS] = {4, 22, 7, 9, 13, 14, 15, 51, 10, 11};
        uint32_t fresh = raw.pad & ~before.pad;
        for (int d = 0; d < DRUMS; d++) {
            if (fresh & bits[d]) playPad(d);
            for (int k = 0; k < 2; k++) {
                int code = k ? 30 + d : keys[d]; // 1-9 y 0
                if (!(raw.mods & 0x11) && Input::hasKey(raw, code) && !Input::hasKey(before, code)) playPad(d);
            }
        }
        if (e.click && over >= 0) activate(wg[over].id);
        if ((fresh & PAD_R1) || e.newKey == 21) toggleRecord();
        if ((fresh & PAD_R3) || e.newKey == 44) togglePattern();
        if ((fresh & PAD_L1) || e.newKey == 41 || e.act[A_MENU]) { recording = false; go(S_BEAT); }
        if (e.act[A_SAVE]) save();
        if (e.act[A_UNDO]) { doUndo(false); recPushed = false; }
        if (aPlaying != 2) recording = false;
    }

    void drawStep(Canvas& c, const Widget& g, uint32_t acc) const {
        int d = (g.id - 800) / 16, col = (g.id - 800) % 16, i = gridPage * 16 + col;
        const Pattern& pt = proj.pt[proj.pat]; int v = pt.step[d][i];
        bool head = __atomic_load_n(&aPlaying, __ATOMIC_RELAXED) == 2 && __atomic_load_n(&engine.position, __ATOMIC_RELAXED) / 1000 == i;
        uint32_t base = (col / 4) % 2 ? 0xFF24262B : 0xFF303238;
        c.rect(g.x, g.y, g.w, g.h, head ? 0xFF6A6E78 : base);
        if (v) c.rect(g.x + 8, g.y + 8, g.w - 16, g.h - 16, v == 2 ? 0xFFFFFFFF : acc);
    }

    void draw(Canvas& c) const {
        static const uint32_t accents[3] = {0xFF3C8CFF, 0xFF34B978, 0xFFE8862E};
        const uint32_t BG = 0xFF121214, PANEL = 0xFF1E1F23, BTN = 0xFF2A2C32, FG = 0xFFEBEBEB, DIM = 0xFF888B93, ACC = accents[cfg.theme];
        char s[200];
        c.rect(0, 0, 1920, 1080, BG);
        c.text(60, 28, "MUSIC STUDIO PS4", FG, 2);
        const char* dev[3] = {tr("Mando", "Controller"), tr("Teclado", "Keyboard"), tr("Ratón", "Mouse")};
        c.text(1620, 40, dev[device], DIM);
        if (screen == S_HOME) {
            c.rect(660, 200, 1200, 500, PANEL);
            c.text(690, 220, tr("PROYECTO ACTUAL", "CURRENT PROJECT"), ACC);
            c.text(690, 270, proj.name, FG, 2);
            int d = durationSeconds(proj);
            snprintf(s, sizeof s, "BPM: %d", proj.bpm); c.text(690, 360, s, FG);
            snprintf(s, sizeof s, "%s: %s %s", tr("Tonalidad", "Key"), kNotes[proj.tonic], kScales[cfg.lang][proj.scale]); c.text(690, 408, s, FG);
            snprintf(s, sizeof s, "%s: %d:%02d  (%d %s)", tr("Duración", "Length"), d / 60, d % 60, proj.bars, tr("compases", "bars")); c.text(690, 456, s, FG);
            int used = 0; for (int t = 0; t < DRUMS; t++) { bool any = false; for (int p = 0; p < PATTERNS; p++) for (int i = 0; i < STEPS; i++) any = any || proj.pt[p].step[t][i]; used += any; }
            snprintf(s, sizeof s, "%s: %d", tr("Pistas", "Tracks"), used); c.text(690, 504, s, FG);
            c.text(690, 552, dirty ? tr("Cambios sin guardar", "Unsaved changes") : store.find(proj.name) >= 0 ? tr("Guardado", "Saved") : tr("Nuevo, sin guardar", "New, not saved"), dirty ? 0xFFFFC857 : ACC);
            c.text(60, 720, tr("Módulos (llegan en las fases indicadas)", "Modules (arriving in the phases shown)"), DIM);
        }
        const char* title = screen == S_TEMPLATES ? tr("Elige una plantilla", "Choose a template") : screen == S_OPEN ? tr("Abrir proyecto", "Open project")
                          : screen == S_CONTROLS ? tr("Controles (mando | teclado)", "Controls (controller | keyboard)") : screen == S_NAME ? tr("Nombre del proyecto", "Project name")
                          : screen == S_BEAT ? "Beat Maker" : screen == S_PADS ? tr("Modo pads", "Pad mode")
                          : screen == S_TUNE ? tr("Afinador", "Pitch correction") : screen == S_PLAY ? "Playlist" : screen == S_MIX ? "Mixer" : screen == S_VOCAL ? "Vocal Studio" : screen == S_FX ? proj.song.ch[selCh].name
                          : screen == S_PIANO ? "Piano Roll" : screen == S_SOUND ? tr("Sonido del instrumento", "Instrument sound") : 0;
        if (title) c.text(60, 110, title, ACC, 2);
        if (screen == S_OPEN && !store.count) c.text(60, 220, tr("Aún no hay proyectos guardados. Pulsa Volver.", "No saved projects yet. Press Back."), DIM);
        if (screen == S_NAME) { c.rect(360, 230, 1184, 84, PANEL); snprintf(s, sizeof s, "%s_", edit); c.text(384, 244, s, editFresh ? DIM : FG, 2);
            c.text(360, 180, tr("Escribe con el teclado y pulsa Enter, o usa el ratón o el mando", "Type on the keyboard and press Enter, or use mouse or controller"), DIM);
        }
        if (screen == S_BEAT) {
            snprintf(s, sizeof s, "%s%s", proj.name, dirty ? " *" : ""); c.text(420, 124, s, DIM);
            c.text(60, 887, kDrumNames[cfg.lang][track], ACC);
            for (int i = 0; i < 16; i++) { snprintf(s, sizeof s, "%d", gridPage * 16 + i + 1); c.text(370 + i * 92 + (i / 4) * 8 + 28, 252, s, i % 4 ? DIM : FG); }
        }
        if (screen == S_PADS) c.text(60, 190, recording ? tr("GRABANDO: tus golpes se añaden al patrón", "RECORDING: your hits are added to the pattern")
                                                          : tr("Toca con el mando, el teclado o el ratón", "Play with controller, keyboard or mouse"), recording ? 0xFFFF5050 : DIM);
        if (screen == S_VOCAL) {
            c.text(520, 862, tr("Nivel del micrófono", "Mic level"), DIM); c.rect(820, 866, 1040, 20, PANEL);
            c.rect(820, 866, __atomic_load_n(&micPeak, __ATOMIC_RELAXED) * 1040 / 32768, 20, 0xFF46C878);
            snprintf(s, sizeof s, "%s: %.0f s", tr("Memoria libre para grabar", "Free recording memory"), (poolCap - poolUsed) / 48000.0); c.text(520, 906, s, DIM);
            if (recording_voice) { snprintf(s, sizeof s, "REC %.1f s", __atomic_load_n(&recLen, __ATOMIC_RELAXED) / 48000.0); c.text(60, 250, s, 0xFFFF5050); }
        }
        if (screen == S_CONFIRM) {
            c.rect(420, 360, 1080, 320, PANEL);
            const char* q = confirmKind == CONFIRM_DELETE ? tr("¿Borrar este proyecto? No se puede deshacer.", "Delete this project? This cannot be undone.")
                                                          : tr("Hay cambios sin guardar. ¿Descartarlos?", "There are unsaved changes. Discard them?");
            c.text(460, 420, q, FG);
            if (confirmKind == CONFIRM_DELETE) c.text(460, 480, store.names[confirmArg], ACC);
        }
        for (int i = 0; i < nw; i++) {
            const Widget& g = wg[i];
            bool f = i == focus && screen != S_PADS;
            if (screen == S_PIANO && g.id == 1000) { drawPiano(c, g, ACC, f); continue; }
            if ((screen == S_PLAY && g.id == 2000) || (screen == S_MIX && g.id >= 2120 && g.id < 2130) || (screen == S_VOCAL && g.id == 2550)) { drawStudio(c, g, f); continue; }
            if (screen == S_TUNE && g.id == 3000) { drawTune(c, g, ACC, f); continue; }
            if (f) c.rect(g.x - 4, g.y - 4, g.w + 8, g.h + 8, screen == S_BEAT ? 0xFFFFC857 : ACC);
            if (screen == S_BEAT && g.id >= 800) { drawStep(c, g, ACC); continue; }
            if (screen == S_PADS && g.id >= 900 && g.id < 900 + DRUMS) {
                bool lit = flash[g.id - 900] > 0;
                c.rect(g.x, g.y, g.w, g.h, lit ? ACC : BTN);
                c.text(g.x + 18, g.y + 36, g.label, FG, 1); c.text(g.x + 18, g.y + 104, g.value, lit ? FG : DIM);
                continue;
            }
            c.rect(g.x, g.y, g.w, g.h, !g.enabled ? PANEL : (screen <= S_SETTINGS && g.id == screen) ? 0xFF3A3D45 : BTN);
            c.text(g.x + 18, g.y + (g.h - 28) / 2, g.label, g.enabled ? FG : DIM);
            if (g.value[0]) {
                int chars = 0; for (const char* p = g.value; *p; p++) if (((unsigned char)*p & 0xC0) != 0x80) chars++;
                int vx = g.x + g.w - 18 - chars * 14 - (g.adjust ? 40 : 0);
                c.text(vx, g.y + (g.h - 28) / 2, g.value, g.enabled ? ACC : DIM);
                if (g.adjust) { c.text(vx - 36, g.y + (g.h - 28) / 2, "<", DIM); c.text(g.x + g.w - 40, g.y + (g.h - 28) / 2, ">", DIM); }
            }
        }
        if (capture >= 0) { c.rect(460, 460, 1000, 120, 0xFF000000); c.text(490, 505, tr("Pulsa el nuevo botón o tecla (Esc cancela)", "Press the new button or key (Esc cancels)"), FG); }
        if (__atomic_load_n(&aPlaying, __ATOMIC_RELAXED)) {
            int beat = __atomic_load_n(&aBeat, __ATOMIC_RELAXED);
            for (int i = 0; i < 4; i++) c.rect(1420 + i * 44, 44, 30, 30, beat && (beat - 1) % 4 == i ? ACC : BTN);
        }
        if (toastT > 0) { c.rect(60, 966, 1800, 50, PANEL); c.text(80, 977, toast, ACC); }
        if (screen == S_TUNE) c.text(60, 1032, tr("Gris: lo cantado. Color: afinado. L2/R2 o - / = ajustan. Círculo/Esc volver.", "Grey: sung. Colour: tuned. L2/R2 or - / = adjust. Circle/Esc back."), DIM);
        else if (screen >= S_PLAY) studioHint(c, DIM);
        else if (screen == S_PIANO) pianoHint(c, DIM);
        else if (screen == S_BEAT) c.text(60, 1032, device == 0 ? tr("X poner/acento/quitar  Cuadrado borrar  Triángulo pads  L1/R1 página  L2/R2 ajustar  R3 tocar",
                                                              "X add/accent/remove  Square erase  Triangle pads  L1/R1 page  L2/R2 adjust  R3 play")
                                                          : tr("Clic o Enter: poner/acento/quitar  Clic derecho o Supr: borrar  Espacio tocar  T pads  - / = ajustar",
                                                               "Click or Enter: add/accent/remove  Right click or Del: erase  Space play  T pads  - / = adjust"), DIM);
        else if (screen == S_PADS) c.text(60, 1032, tr("L1 / Esc volver   R1 / R grabar   R3 / Espacio tocar", "L1 / Esc back   R1 / R record   R3 / Space play"), DIM);
        else c.text(60, 1032, device == 0 ? tr("X elegir  Círculo volver  Cuadrado borrar  L1/R1 pestañas  L2/R2 ajustar  R3 reproducir  OPTIONS menú (mantener: guardar)",
                                           "X select  Circle back  Square delete  L1/R1 tabs  L2/R2 adjust  R3 play  OPTIONS menu (hold: save)")
                                        : tr("Enter elegir  Esc volver  Supr borrar  Tab panel  Espacio reproducir  Ctrl+S guardar  Ctrl+Z / Ctrl+Y",
                                             "Enter select  Esc back  Del delete  Tab panel  Space play  Ctrl+S save  Ctrl+Z / Ctrl+Y"), DIM);
        if (showPointer) for (int i = 0; i < 22; i++) { c.rect(px, py + i, i * 2 / 3 + 2, 1, 0xFF000000); c.rect(px + 1, py + i, i * 2 / 3, 1, 0xFFFFFFFF); }
    }
};
