// La aplicación: pantallas, navegación y metrónomo. No llama a la PS4.
#pragma once
#include <unistd.h>
#include "core.h"
#include "project.h"

enum Screen { S_HOME, S_PROJECT, S_SETTINGS, S_OPEN, S_TEMPLATES, S_CONTROLS, S_NAME, S_CONFIRM };
struct Widget { int x, y, w, h, id, group; bool enabled, adjust; char label[64], value[64]; };
struct Template { const char* es; const char* en; int bpm, tonic, scale, bars; };
static const Template kTemplates[] = {{"Vacío", "Empty", 120, 0, 0, 16}, {"Trap", "Trap", 140, 6, 1, 32},
    {"Drill", "Drill", 142, 1, 1, 32}, {"Reggaetón", "Reggaeton", 95, 9, 1, 32}, {"R&B", "R&B", 80, 3, 0, 24}, {"Pop", "Pop", 110, 7, 0, 32}};
enum { CONFIRM_DISCARD, CONFIRM_DELETE, CONFIRM_OVERWRITE };

struct App {
    Storage store; Settings cfg; Input input; Project proj;
    Project undo[32], redo[32]; int nUndo = 0, nRedo = 0;
    Screen screen = S_HOME, back = S_HOME;
    Widget wg[96]; int nw = 0, focus = 0;
    bool dirty = false, hasRecovery = false;
    int page = 0, confirmKind = 0, confirmArg = 0, pending = -1, capture = -1;
    char edit[NAME_MAX_LEN + 1] = {0};
    bool editFresh = false; // el nombre propuesto se sustituye al empezar a escribir
    char toast[120] = {0}; float toastT = 0, autosaveT = 0;
    int px = 960, py = 540; bool showPointer = true; int device = 1; // teclado y ratón por defecto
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
        input.sensitivity = cfg.sensitivity; input.device = 1; input.pointerAge = 0; syncAudio(); build();
    }
    void syncAudio() { __atomic_store_n(&aBpm, proj.bpm, __ATOMIC_RELAXED); __atomic_store_n(&aVolume, cfg.volume, __ATOMIC_RELAXED); }

    // Metrónomo a 48 kHz estéreo; el primer pulso del compás es más agudo.
    void audio(int16_t* out, int frames) {
        bool on = __atomic_load_n(&aPlaying, __ATOMIC_ACQUIRE);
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
        proj = from[--nf]; dirty = true; syncAudio();
    }
    void save() {
        if (store.save(proj)) { dirty = false; store.clearRecovery(); hasRecovery = false; say("Proyecto guardado", "Project saved"); }
        else say("ERROR: no se pudo guardar", "ERROR: could not save");
    }
    void setProject(const Project& p, bool isDirty) { proj = p; dirty = isDirty; nUndo = nRedo = 0; syncAudio(); }
    void freeName(char* out, size_t cap) {
        for (int i = 1; i <= MAX_PROJECTS + 1; i++) {
            snprintf(out, cap, "%s %d", tr("Proyecto", "Project"), i);
            if (store.find(out) < 0) return;
        }
    }
    // Abre la pantalla del nombre, lista para escribir; "Aceptar" queda seleccionado.
    void askName() {
        snprintf(edit, sizeof edit, "%s", proj.name); editFresh = true; go(S_NAME);
        for (int i = 0; i < nw; i++) if (wg[i].id == 402) focus = i;
    }
    void create(int t) {
        char n[NAME_MAX_LEN + 1]; freeName(n, sizeof n);
        const Template& k = kTemplates[t];
        setProject(makeProject(n, k.bpm, k.tonic, k.scale, k.bars), true);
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

    void activate(int id) {
        if (id < 3) { go((Screen)id); return; }
        if (id == 10) go(S_TEMPLATES);
        else if (id == 11) go(S_OPEN);
        else if (id == 12) save();
        else if (id == 13) { __atomic_store_n(&aPlaying, !aPlaying, __ATOMIC_RELEASE); }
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
        if (id == 21) proj.bpm = clampi(proj.bpm + d, 40, 240);
        if (id == 22) proj.tonic = (proj.tonic + d + 12) % 12;
        if (id == 23) proj.scale = (proj.scale + d + 5) % 5;
        if (id == 24) proj.bars = clampi(proj.bars + d * 4, 4, 512);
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
        if (screen == S_OPEN && id >= 200) { confirmArg = id - 200; confirmKind = CONFIRM_DELETE; back = S_OPEN; go(S_CONFIRM); }
        else if (screen == S_NAME) erase();
        else if (screen == S_CONTROLS && id >= 100 && id < 100 + A_COUNT) {
            input.bind[id - 100] = Binding{0, 0, 0}; defaultOne(id - 100); store.saveSettings(cfg, input.bind); say("Control restaurado", "Control restored");
        }
    }
    void defaultOne(int a) { Binding d[A_COUNT]; defaultBindings(d); input.bind[a] = d[a]; }

    // ---------- Construcción de la pantalla actual ----------
    void add(int x, int y, int w, int h, int id, int group, const char* label, const char* value = "", bool enabled = true, bool adj = false) {
        if (nw == 96) return;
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
    void build() {
        nw = 0;
        char v[64];
        const char* tabs[3] = {tr("Inicio", "Home"), tr("Proyecto", "Project"), tr("Configuración", "Settings")};
        if (screen <= S_SETTINGS) for (int i = 0; i < 3; i++) add(60 + i * 330, 100, 310, 56, i, 0, tabs[i]);
        if (screen == S_HOME) {
            add(60, 200, 560, 70, 10, 1, tr("Crear proyecto / Plantillas", "New project / Templates"));
            add(60, 284, 560, 70, 11, 1, tr("Abrir proyecto / Recientes", "Open project / Recent"));
            add(60, 368, 560, 70, 12, 1, tr("Guardar", "Save"));
            add(60, 452, 560, 70, 13, 1, aPlaying ? tr("Detener metrónomo", "Stop metronome") : tr("Reproducir metrónomo", "Play metronome"));
            if (hasRecovery) add(60, 536, 560, 70, 14, 1, tr("Recuperar cambios sin guardar", "Recover unsaved changes"));
            const char* mods[6] = {"Beat Maker", "Piano Roll", "Playlist", "Mixer", "Vocal Studio", tr("Sonidos", "Sounds")};
            const char* when[6] = {"Fase 5", "Fase 6", "Fase 7", "Fase 7", "Fase 8", "Fase 5"};
            for (int i = 0; i < 6; i++) add(60 + (i % 3) * 610, 760 + (i / 3) * 90, 580, 74, 60 + i, 2, mods[i], when[i], false);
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
        Events e = input.update(raw, dt);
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

        if (screen == S_NAME && (e.ntyped || e.backspace || e.newKey == 40 || e.newKey == 88 || e.newKey == 41)) {
            // Con teclado físico, las letras escriben en vez de activar atajos.
            for (int i = 0; i < e.ntyped; i++) type(e.typed[i]);
            if (e.backspace) erase();
            if (e.newKey == 40 || e.newKey == 88) rename(); else if (e.newKey == 41) go(S_PROJECT);
            build(); return;
        }
        int id = nw ? wg[focus].id : -1; bool adj = nw && wg[focus].adjust;
        if (e.act[A_UP]) move(0, -1);
        else if (e.act[A_DOWN]) move(0, 1);
        else if (e.act[A_LEFT]) { if (adj) adjust(id, -1); else move(-1, 0); }
        else if (e.act[A_RIGHT]) { if (adj) adjust(id, 1); else move(1, 0); }
        else if (e.act[A_PANEL]) nextPanel();
        else if (e.click) { if (over >= 0) { if (adj) adjust(id, e.px < wg[over].x + wg[over].w - 90 ? -1 : 1); else activate(id); } }
        else if (e.rightClick) { if (over >= 0) contextual(id); }
        else if (e.wheel) { if (adj && over >= 0) adjust(id, e.wheel > 0 ? 1 : -1); else move(0, e.wheel > 0 ? -1 : 1); }
        else if (e.act[A_ACCEPT]) activate(id);
        else if (e.act[A_DELETE]) contextual(id);
        else if (e.act[A_DEC] || e.act[A_INC]) { if (adj) adjust(id, (e.act[A_INC] ? 1 : -1) * (id == 21 ? 5 : 1)); }
        else if (e.act[A_BACK]) {
            if (screen == S_NAME) go(S_PROJECT); else if (screen == S_CONTROLS) go(S_SETTINGS);
            else if (screen == S_CONFIRM) go(back); else go(S_HOME);
        }
        else if (e.act[A_MENU]) go(S_HOME);
        else if (e.act[A_TOOLS]) go(S_SETTINGS);
        else if ((e.act[A_TAB_PREV] || e.act[A_TAB_NEXT]) && screen <= S_SETTINGS) go((Screen)((screen + (e.act[A_TAB_NEXT] ? 1 : 2)) % 3));
        else if (e.act[A_PLAY]) activate(13);
        else if (e.act[A_SAVE]) save();
        else if (e.act[A_UNDO]) doUndo(false);
        else if (e.act[A_REDO]) doUndo(true);
        build();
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
            snprintf(s, sizeof s, "%s: 0", tr("Pistas", "Tracks")); c.text(690, 504, s, FG);
            c.text(690, 552, dirty ? tr("Cambios sin guardar", "Unsaved changes") : store.find(proj.name) >= 0 ? tr("Guardado", "Saved") : tr("Nuevo, sin guardar", "New, not saved"), dirty ? 0xFFFFC857 : ACC);
            c.text(60, 720, tr("Módulos (llegan en las fases indicadas)", "Modules (arriving in the phases shown)"), DIM);
        }
        const char* title = screen == S_TEMPLATES ? tr("Elige una plantilla", "Choose a template") : screen == S_OPEN ? tr("Abrir proyecto", "Open project")
                          : screen == S_CONTROLS ? tr("Controles (mando | teclado)", "Controls (controller | keyboard)") : screen == S_NAME ? tr("Nombre del proyecto", "Project name") : 0;
        if (title) c.text(60, 110, title, ACC, 2);
        if (screen == S_OPEN && !store.count) c.text(60, 220, tr("Aún no hay proyectos guardados. Pulsa Volver.", "No saved projects yet. Press Back."), DIM);
        if (screen == S_NAME) { c.rect(360, 230, 1184, 84, PANEL); snprintf(s, sizeof s, "%s_", edit); c.text(384, 244, s, editFresh ? DIM : FG, 2);
            c.text(360, 180, tr("Escribe con el teclado y pulsa Enter, o usa el ratón o el mando", "Type on the keyboard and press Enter, or use mouse or controller"), DIM);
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
            bool f = i == focus;
            if (f) c.rect(g.x - 4, g.y - 4, g.w + 8, g.h + 8, ACC);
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
        c.text(60, 1032, device == 0 ? tr("X elegir  Círculo volver  Cuadrado borrar  L1/R1 pestañas  L2/R2 ajustar  R3 reproducir  OPTIONS menú (mantener: guardar)",
                                           "X select  Circle back  Square delete  L1/R1 tabs  L2/R2 adjust  R3 play  OPTIONS menu (hold: save)")
                                        : tr("Enter elegir  Esc volver  Supr borrar  Tab panel  Espacio reproducir  Ctrl+S guardar  Ctrl+Z / Ctrl+Y",
                                             "Enter select  Esc back  Del delete  Tab panel  Space play  Ctrl+S save  Ctrl+Z / Ctrl+Y"), DIM);
        if (showPointer) for (int i = 0; i < 22; i++) { c.rect(px, py + i, i * 2 / 3 + 2, 1, 0xFF000000); c.rect(px + 1, py + i, i * 2 / 3, 1, 0xFFFFFFFF); }
    }
};
