// Playlist, Mixer, efectos de canal y Vocal Studio. Se incluye dentro de struct App.

// ---------- Memoria de grabaciones ----------
void takePath(char* out, size_t cap, uint32_t id) const { snprintf(out, cap, "%s/takes/voz_%u.wav", store.root, id); }
int poolFind(uint32_t id) const { for (int i = 0; i < nfiles; i++) if (files[i].id == id) return i; return -1; }
void initPool() {
    if (pool) return;
    char p[300]; path(p, sizeof p, "takes"); mkdir(p, 0777);
    static const int secs[3] = {300, 180, 60}; for (int sec : secs) { pool = (int16_t*)malloc((size_t)sec * 48000 * 2); if (pool) { poolCap = (size_t)sec * 48000; break; } }
    engine.pool = pool;
}
void path(char* out, size_t cap, const char* leaf) const { store.path(out, cap, leaf); }
// Carga los archivos de audio que usa el proyecto.
void loadTakes() {
    anLen = 0; nfiles = 0; poolUsed = 0; selTake = 0; int missing = 0;
    for (int i = 0; i < proj.song.ntakes; i++) {
        uint32_t id = proj.song.take[i].file;
        if (!pool || poolFind(id) >= 0 || nfiles == 64) continue;
        char p[300]; takePath(p, sizeof p, id); FILE* f = fopen(p, "rb");
        if (!f || fseek(f, 44, SEEK_SET)) { if (f) fclose(f); missing++; continue; }
        size_t n = fread(pool + poolUsed, 2, poolCap - poolUsed, f); fclose(f);
        files[nfiles++] = {id, (uint32_t)poolUsed, (uint32_t)n}; poolUsed += n;
    }
    if (missing) say("Faltan archivos de voz de este proyecto", "Some vocal files of this project are missing");
}
AudioTake resolve(const Take& t) const {
    AudioTake a = {0, 0, t.gain / 10.0f}; int f = poolFind(t.file);
    if (f >= 0 && t.start < files[f].len) { a.offset = files[f].off + t.start; a.len = t.len < files[f].len - t.start ? t.len : files[f].len - t.start; }
    return a;
}

// ---------- Micrófono (capture lo llama el hilo del micrófono) ----------
bool micWanted() const { return __atomic_load_n(&micWant, __ATOMIC_ACQUIRE) != 0; }
void clearMicError() { int two = 2; __atomic_compare_exchange_n(&micState, &two, 0, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); }
void setMicState(int s) { __atomic_store_n(&micState, s, __ATOMIC_RELEASE); }
void micCapture(const int16_t* in, int frames, int channels, int rate) {
    int peak = 0;
    bool rec = __atomic_load_n(&recActive, __ATOMIC_ACQUIRE) != 0;
    size_t len = __atomic_load_n(&recLen, __ATOMIC_RELAXED);
    for (int i = 0; i < frames; i++) {
        float x = channels == 2 ? (in[i * 2] + in[i * 2 + 1]) * 0.5f : in[i];
        int m = (int)fabsf(x); if (m > peak) peak = m;
        // Conversión a 48 kHz por interpolación lineal.
        for (; resPos < 1; resPos += rate / 48000.0) {
            float v = resLast + (x - resLast) * (float)resPos;
            if (rec && recPos + len < poolCap) pool[recPos + len++] = (int16_t)v;
            engine.feedMonitor(v / 32768.0f);
        }
        resPos -= 1; resLast = x;
    }
    __atomic_store_n(&recLen, len, __ATOMIC_RELEASE);
    __atomic_store_n(&micPeak, peak, __ATOMIC_RELAXED);
}
void startRec() {
    if (!pool) { say("No hay memoria para grabar", "No memory to record"); return; }
    if (proj.song.ntakes >= TAKES || proj.song.nclips >= CLIPS) { say("Límite de tomas o clips alcanzado", "Take or clip limit reached"); return; }
    if (poolUsed + 48000 > poolCap) { say("Memoria de grabación llena", "Recording memory full"); return; }
    setMode(0); recPos = poolUsed; recLen = 0; recording_voice = true; recStarted = false; clearMicError();
    say("Abriendo el micrófono...", "Opening the microphone...");
}
void stopRec() {
    if (!recording_voice) return;
    recording_voice = false; __atomic_store_n(&recActive, 0, __ATOMIC_RELEASE); __atomic_store_n(&engine.endless, 0, __ATOMIC_RELAXED); setMode(0);
    size_t len = __atomic_load_n(&recLen, __ATOMIC_ACQUIRE), lag = (size_t)latency * 48;
    if (!recStarted || len < lag + 4800) { say("Grabación demasiado corta: descartada", "Recording too short: discarded"); return; }
    uint32_t id = 1; char p[300];
    for (;; id++) { takePath(p, sizeof p, id); FILE* f = fopen(p, "rb"); if (!f) break; fclose(f); }
    bool saved = writeWav(p, pool + recPos, len, 1, 48000);
    if (nfiles < 64) files[nfiles++] = {id, (uint32_t)recPos, (uint32_t)len};
    poolUsed = recPos + len;
    pushUndo();
    Take t; memset(&t, 0, sizeof t); t.file = id; t.start = (uint32_t)lag; t.len = (uint32_t)(len - lag); t.gain = 10;
    selTake = proj.song.ntakes; proj.song.take[proj.song.ntakes++] = t;
    placeTake(selTake, recBar * 16, vtrack); waveStep = 0; syncAudio();
    say(saved ? "Toma grabada y puesta en la canción" : "Toma grabada, pero NO se pudo guardar el archivo", saved ? "Take recorded and placed in the song" : "Take recorded but the file could NOT be saved");
}
void updateVoice() {
    int st = __atomic_load_n(&micState, __ATOMIC_ACQUIRE);
    if (recording_voice && screen != S_VOCAL) stopRec();
    if (recording_voice && st == 2) { recording_voice = false; monitorOn = false; say("No se pudo abrir el micrófono. ¿Está conectado?", "Could not open the microphone. Is it plugged in?"); }
    if (recording_voice && st == 1 && !recStarted) { // la canción arranca cuando el micrófono ya está listo
        recStarted = true; __atomic_store_n(&engine.endless, 1, __ATOMIC_RELAXED);
        setMode(3); engine.seek(recBar * 16); __atomic_store_n(&recActive, 1, __ATOMIC_RELEASE);
        say("Grabando", "Recording");
    }
    if (recording_voice && recPos + __atomic_load_n(&recLen, __ATOMIC_RELAXED) >= poolCap) stopRec();
    if (!recording_voice && monitorOn && st == 2) { monitorOn = false; say("No se pudo abrir el micrófono. ¿Está conectado?", "Could not open the microphone. Is it plugged in?"); }
    bool mon = monitorOn && screen == S_VOCAL;
    __atomic_store_n(&engine.monitor, mon, __ATOMIC_RELAXED); __atomic_store_n(&engine.monChannel, 5 + vtrack, __ATOMIC_RELAXED);
    __atomic_store_n(&micWant, recording_voice || mon, __ATOMIC_RELEASE);
}

// ---------- Edición de tomas ----------
double stepSamples() const { return 48000.0 * 15.0 / proj.bpm; }
int takeSteps(const Take& t) const { int n = (int)ceil(t.len / stepSamples() - 0.001); return n < 1 ? 1 : n; }
void removeClip(int i) { Song& s = proj.song; for (; i < s.nclips - 1; i++) s.clip[i] = s.clip[i + 1]; memset(&s.clip[--s.nclips], 0, sizeof(Clip)); }
bool laneFree(int lane, int start, int len, int skip = -1) const {
    for (int i = 0; i < proj.song.nclips; i++) { const Clip& c = proj.song.clip[i]; if (i != skip && c.lane == lane && start < c.start + c.len && c.start < start + len) return false; }
    return true;
}
int addClip(const Clip& c) {
    if (proj.song.nclips >= CLIPS) { say("Demasiados clips", "Too many clips"); return -1; }
    proj.song.clip[proj.song.nclips] = c; int need = (c.start + c.len + 15) / 16; if (need > proj.bars) proj.bars = need > MAXBARS ? MAXBARS : need;
    return proj.song.nclips++;
}
void placeTake(int take, int step, int track) {
    Clip c = {(uint16_t)step, (uint16_t)takeSteps(proj.song.take[take]), 0, 0, 1, (uint8_t)take, (uint8_t)track};
    for (int k = 0; k < LANES; k++) { int lane = (4 + track + k) % LANES; if (laneFree(lane, c.start, c.len)) { c.lane = (uint8_t)lane; addClip(c); return; } }
    say("No hay carril libre en la playlist", "No free lane in the playlist");
}
// op 0: quitar lo anterior al cursor; 1: quitar lo posterior; 2: cortar en dos.
void editTake(int op) {
    Song& s = proj.song; if (selTake >= s.ntakes) return;
    int k = waveStep; size_t at = (size_t)(k * stepSamples() + 0.5);
    if (k <= 0 || at >= s.take[selTake].len) { say("Mueve el cursor dentro de la onda", "Move the cursor inside the waveform"); return; }
    if (op == 2 && s.ntakes >= TAKES) { say("Límite de tomas alcanzado", "Take limit reached"); return; }
    pushUndo(); Take& t = s.take[selTake];
    if (op == 1) {
        t.len = (uint32_t)at;
        for (int i = s.nclips - 1; i >= 0; i--) { Clip& c = s.clip[i]; if (!c.kind || c.src != selTake) continue;
            if (c.offset >= k) removeClip(i); else if (c.offset + c.len > k) c.len = (uint16_t)(k - c.offset); }
    } else if (op == 0) {
        t.start += (uint32_t)at; t.len -= (uint32_t)at;
        for (int i = s.nclips - 1; i >= 0; i--) { Clip& c = s.clip[i]; if (!c.kind || c.src != selTake) continue;
            if (c.offset >= k) { c.offset -= k; continue; }
            int cut = k - c.offset; if (cut >= c.len) { removeClip(i); continue; }
            c.start += cut; c.len -= cut; c.offset = 0; }
        waveStep = 0;
    } else {
        Take b = t; b.start += (uint32_t)at; b.len -= (uint32_t)at; t.len = (uint32_t)at; int nb = s.ntakes; s.take[s.ntakes++] = b;
        int n = s.nclips;
        for (int i = 0; i < n; i++) { Clip& c = s.clip[i]; if (!c.kind || c.src != selTake) continue;
            if (c.offset >= k) { c.src = (uint8_t)nb; c.offset -= k; }
            else if (c.offset + c.len > k) { Clip d = c; int first = k - c.offset; d.start = (uint16_t)(c.start + first); d.len = (uint16_t)(c.len - first); d.offset = 0; d.src = (uint8_t)nb; c.len = (uint16_t)first; addClip(d); } }
    }
    syncAudio();
}
void deleteTake() {
    Song& s = proj.song; if (selTake >= s.ntakes) return;
    pushUndo();
    for (int i = s.nclips - 1; i >= 0; i--) { Clip& c = s.clip[i]; if (!c.kind) continue; if (c.src == selTake) removeClip(i); else if (c.src > selTake) c.src--; }
    for (int i = selTake; i < s.ntakes - 1; i++) s.take[i] = s.take[i + 1];
    memset(&s.take[--s.ntakes], 0, sizeof(Take)); if (selTake && selTake >= s.ntakes) selTake--; waveStep = 0; syncAudio();
}
void normalizeTake() {
    Song& s = proj.song; if (selTake >= s.ntakes) return;
    AudioTake a = resolve(s.take[selTake]); int peak = 1;
    for (uint32_t i = 0; i < a.len; i++) { int v = abs(pool[a.offset + i]); if (v > peak) peak = v; }
    pushUndo(); s.take[selTake].gain = (uint8_t)clampi((int)(29000.0 * 10 / peak), 1, 200); syncAudio();
}
void doubleVocal() {
    Song& s = proj.song; int to = (vtrack + 1) % 4, n = s.nclips, made = 0; pushUndo();
    for (int i = 0; i < n; i++) { Clip c = s.clip[i]; if (!c.kind || c.part != vtrack) continue; c.part = (uint8_t)to;
        for (int k = 1; k < LANES; k++) { int lane = (s.clip[i].lane + k) % LANES; if (laneFree(lane, c.start, c.len)) { c.lane = (uint8_t)lane; if (addClip(c) >= 0) made++; break; } } }
    if (made) { s.ch[5 + vtrack].pan = -5; s.ch[5 + to].pan = 5; syncAudio(); say("Pista duplicada y abierta a los lados", "Track doubled and panned apart"); }
    else say("No hay clips en esta pista de voz", "No clips on this vocal track");
}

// ---------- Playlist ----------
int plBars() const { static const int b[3] = {8, 16, 32}; return b[plZoom]; }
int plSnapSteps() const { return plSnap ? 4 : 16; }
void plFollow() {
    plStep = clampi(plStep, 0, MAXBARS * 16 - plSnapSteps()); plLane = clampi(plLane, 0, LANES - 1);
    int vis = plBars() * 16; if (plStep < plView || plStep >= plView + vis) plView = plStep / vis * vis;
}
int clipAt(int step, int lane) const { for (int i = 0; i < proj.song.nclips; i++) { const Clip& c = proj.song.clip[i]; if (c.lane == lane && step >= c.start && step < c.start + c.len) return i; } return -1; }
int brushCount() const { return PATTERNS + proj.song.ntakes; }
void brushName(char* out, size_t cap) const {
    if (brush < PATTERNS) snprintf(out, cap, "%s %c", tr("Patrón", "Pattern"), 'A' + brush); else snprintf(out, cap, "%s %d", tr("Toma", "Take"), brush - PATTERNS + 1);
}
void partName(char* out, size_t cap, int kind, int part) const {
    if (kind) snprintf(out, cap, "%s %d", tr("Voz", "Vocal"), part + 1);
    else if (part == 0) snprintf(out, cap, "%s", tr("Todo", "All")); else if (part == 1) snprintf(out, cap, "%s", tr("Batería", "Drums")); else snprintf(out, cap, "Inst %d", part - 1);
}
Clip brushClip(int step, int lane) const {
    if (brush < PATTERNS) return Clip{(uint16_t)step, (uint16_t)proj.pt[brush].len, 0, (uint8_t)lane, 0, (uint8_t)brush, (uint8_t)brushPart};
    int t = brush - PATTERNS; return Clip{(uint16_t)step, (uint16_t)takeSteps(proj.song.take[t]), 0, (uint8_t)lane, 1, (uint8_t)t, (uint8_t)(brushPart % 4)};
}
int plAdd(const Clip& c) {
    if (c.start + c.len > MAXBARS * 16 || !laneFree(c.lane, c.start, c.len)) { say("No cabe: hay otro clip", "No room: another clip is there"); return -1; }
    pushUndo(); int i = addClip(c); syncAudio(); return i;
}
void plPlace(int i, int step, int lane, int len) { // mover o redimensionar sin solapar
    Clip& c = proj.song.clip[i]; len = clampi(len, plSnapSteps() < c.len ? plSnapSteps() : c.len, MAXBARS * 16);
    step = clampi(step, 0, MAXBARS * 16 - len); lane = clampi(lane, 0, LANES - 1);
    if ((c.start == step && c.lane == lane && c.len == len) || !laneFree(lane, step, len, i)) return;
    if (!editPushed) { pushUndo(); editPushed = true; }
    c.start = (uint16_t)step; c.lane = (uint8_t)lane; c.len = (uint16_t)len;
    int need = (step + len + 15) / 16; if (need > proj.bars) proj.bars = need; syncAudio();
}
void plSplit() {
    int i = clipAt(plStep, plLane);
    if (i < 0 || proj.song.clip[i].start >= plStep) { say("Pon el cursor dentro del clip", "Put the cursor inside the clip"); return; }
    if (proj.song.nclips >= CLIPS) return;
    pushUndo(); Clip b = proj.song.clip[i]; int first = plStep - b.start;
    proj.song.clip[i].len = (uint16_t)first; b.start = (uint16_t)plStep; b.len -= first; b.offset += first; addClip(b); syncAudio();
}
bool hasMarker(int bar) const { return proj.song.marker[bar / 8] & (1 << (bar % 8)); }
void nextMarker() {
    for (int k = 1; k <= MAXBARS; k++) { int b = (plStep / 16 + k) % MAXBARS; if (hasMarker(b)) { plStep = b * 16; plFollow(); return; } }
    say("No hay marcadores", "No markers");
}
void openPlaylist() { moving = -1; drag = 0; go(S_PLAY); for (int i = 0; i < nw; i++) if (wg[i].id == 2000) focus = i; }
void toggleSong() {
    if (!proj.song.nclips) { if (!aPlaying) say("La playlist está vacía: suena el patrón", "Playlist is empty: playing the pattern"); togglePattern(); return; }
    setMode(aPlaying ? 0 : 3);
}

// ---------- Mezcla guardada ----------
void saveMix() {
    char p[300]; static char j[4096]; path(p, sizeof p, "mix.json");
    size_t n = snprintf(j, sizeof j, "{\"format\":\"musicstudio-mix\"");
    n += hexBlock(j + n, sizeof j - n, "mix", proj.song.ch, sizeof proj.song.ch); snprintf(j + n, sizeof j - n, "}\n");
    bool ok = writeFileSafe(p, j); say(ok ? "Mezcla guardada" : "ERROR: no se pudo guardar", ok ? "Mix saved" : "ERROR: could not save");
}
void loadMix() {
    char p[300]; static char j[4096]; path(p, sizeof p, "mix.json");
    if (!readFile(p, j, sizeof j) || !strstr(j, "musicstudio-mix")) { say("Aún no hay una mezcla guardada", "No saved mix yet"); return; }
    pushUndo(); readHex(j, "mix", proj.song.ch, sizeof proj.song.ch); sanitizeSong(proj.song); syncAudio(); say("Mezcla cargada", "Mix loaded");
}

// ---------- Construcción ----------
void buildPlaylist() {
    char v[64], b[32];
    add(60, 170, 150, 56, 2001, 1, aPlaying ? tr("Detener", "Stop") : tr("Tocar", "Play"));
    if (brush >= brushCount()) brush = 0;
    brushName(b, sizeof b); add(220, 170, 340, 56, 2002, 1, tr("Añadir", "Add"), b, true, 2);
    partName(b, sizeof b, brush >= PATTERNS, brush >= PATTERNS ? brushPart % 4 : brushPart); add(570, 170, 290, 56, 2003, 1, tr("Parte", "Part"), b, true, 2);
    add(870, 170, 300, 56, 2004, 1, tr("Ajuste", "Snap"), plSnap ? tr("Tiempo", "Beat") : tr("Compás", "Bar"), true, 2);
    snprintf(v, sizeof v, "%d", plBars()); add(1180, 170, 200, 56, 2005, 1, "Zoom", v, true, 2);
    add(1390, 170, 230, 56, 2006, 1, tr("Bucle", "Loop"), proj.song.loop ? tr("Sí", "On") : "No", true, 2);
    add(1630, 170, 230, 56, 2015, 1, "Mixer");
    add(60, 234, 140, 56, 2007, 2, tr("Copiar", "Copy"));
    add(210, 234, 130, 56, 2008, 2, tr("Pegar", "Paste"));
    add(350, 234, 170, 56, 2009, 2, tr("Duplicar", "Duplicate"));
    add(530, 234, 130, 56, 2010, 2, tr("Cortar", "Split"));
    add(670, 234, 170, 56, 2011, 2, tr("Marcador", "Marker"));
    add(850, 234, 80, 56, 2012, 2, ">>");
    snprintf(v, sizeof v, "%d", proj.bars); add(940, 234, 290, 56, 2016, 2, tr("Compases", "Bars"), v, true, 2);
    add(1240, 234, 340, 56, 2013, 2, "Auto", proj.song.ch[autoCh].name, true, 2);
    int bar = plStep / 16, val = proj.song.autom[autoCh][bar];
    if (val) snprintf(v, sizeof v, "%d", val - 1); else snprintf(v, sizeof v, "-"); add(1590, 234, 270, 56, 2014, 2, tr("Valor", "Value"), v, true, 2);
    add(200, 330, 1660, 480, 2000, 3, "");
}
void buildMixer() {
    char v[64];
    for (int i = 0; i < STRIPS; i++) {
        int x = 60 + i * 182; const Channel& c = proj.song.ch[i];
        add(x, 170, 172, 56, 2100 + i, 1, c.name);
        if (!c.pan) snprintf(v, sizeof v, "C"); else snprintf(v, sizeof v, "%c%d", c.pan < 0 ? 'I' : 'D', abs(c.pan));
        add(x, 236, 172, 52, 2110 + i, 2, "", v, true, 2);
        add(x, 300, 172, 480, 2120 + i, 3, "", "", true, 2);
        add(x, 798, 172, 50, 2130 + i, 4, c.mute ? tr("MUDO", "MUTED") : "Mute");
        if (i < MASTER) add(x, 856, 172, 50, 2140 + i, 5, c.solo ? "SOLO *" : "Solo");
    }
    add(60, 914, 380, 46, 2150, 6, tr("Guardar mezcla", "Save mix"));
    add(452, 914, 380, 46, 2151, 6, tr("Cargar mezcla", "Load mix"));
    add(844, 914, 250, 46, 2152, 6, aPlaying ? tr("Detener", "Stop") : tr("Tocar", "Play"));
}
void buildFx() {
    char v[64]; const Channel& c = proj.song.ch[selCh];
    add(60, 180, 600, 60, 2300, 1, tr("Nombre", "Name"), c.name);
    static const char* colors[8] = {"Azul", "Verde", "Naranja", "Rosa", "Rojo", "Amarillo", "Cian", "Violeta"};
    add(670, 180, 440, 60, 2301, 1, "Color", colors[c.color], true, 2);
    snprintf(v, sizeof v, "%d dB", c.gain); add(1120, 180, 440, 60, 2302, 1, tr("Ganancia", "Gain"), v, true, 2);
    snprintf(v, sizeof v, "%d", c.vol); add(60, 250, 600, 60, 2305, 2, tr("Fader", "Fader"), v, true, 2);
    if (selCh < MASTER) {
        snprintf(v, sizeof v, "%d", c.sendRev); add(670, 250, 440, 60, 2303, 2, tr("Envío reverb", "Reverb send"), v, true, 2);
        snprintf(v, sizeof v, "%d", c.sendDly); add(1120, 250, 440, 60, 2304, 2, tr("Envío delay", "Delay send"), v, true, 2);
        for (int q = 0; q < SLOTS; q++) {
            const Fx& f = c.fx[q]; int y = 380 + q * 110;
            add(60, y, 420, 70, 2310 + q, 3 + q, "FX", kFxNames[f.type], true, 2);
            const uint8_t val[3] = {f.a, f.b, f.c};
            for (int k = 0; k < 3 && f.type != FX_NONE; k++) { snprintf(v, sizeof v, "%d", val[k]); add(500 + k * 455, y, 440, 70, 2320 + k * 10 + q, 3 + q, kFxParams[f.type][k], v, true, 2); }
        }
    }
    add(60, 880, 420, 62, 2350, 8, tr("Volver", "Back"));
    add(500, 880, 420, 62, 2351, 8, aPlaying ? tr("Detener", "Stop") : tr("Tocar", "Play"));
}
void buildVocal() {
    char v[64]; const Song& s = proj.song;
    add(60, 170, 250, 62, 2500, 1, recording_voice ? tr("PARAR", "STOP") : tr("GRABAR", "RECORD"));
    snprintf(v, sizeof v, "%d", recBar + 1); add(320, 170, 280, 62, 2501, 1, tr("Desde", "From bar"), v, true, 2);
    snprintf(v, sizeof v, "%d", vtrack + 1); add(610, 170, 230, 62, 2502, 1, tr("Voz", "Vocal"), v, true, 2);
    add(850, 170, 260, 62, 2503, 1, "Monitor", monitorOn ? tr("Sí", "On") : "No");
    snprintf(v, sizeof v, "%d ms", latency); add(1120, 170, 320, 62, 2504, 1, tr("Latencia", "Latency"), v, true, 2);
    add(1450, 170, 200, 62, 2505, 1, tr("Efectos", "Effects"));
    add(60, 850, 420, 62, 2507, 5, tr("AFINADOR", "TUNER"), "", s.ntakes > 0);
    add(1660, 170, 200, 62, 2506, 1, aPlaying ? tr("Detener", "Stop") : tr("Tocar", "Play"));
    if (selTake >= s.ntakes) selTake = 0;
    int first = selTake / 8 * 8;
    for (int i = first; i < s.ntakes && i < first + 8; i++) {
        char l[32]; snprintf(l, sizeof l, "%s%s %d", i == selTake ? "> " : "", tr("Toma", "Take"), i + 1);
        if (s.take[i].pad[0]) strncat(l, tr(" (af.)", " (tuned)"), sizeof l - strlen(l) - 1);
        snprintf(v, sizeof v, "%.1f s", s.take[i].len / 48000.0); add(60, 300 + (i - first) * 64, 420, 56, 2600 + i, 2, l, v);
    }
    bool has = s.ntakes > 0;
    add(520, 300, 1340, 380, 2550, 3, "", "", has);
    add(520, 700, 250, 60, 2510, 4, tr("Escuchar", "Listen"), "", has);
    add(780, 700, 350, 60, 2511, 4, tr("Recortar inicio", "Trim start"), "", has);
    add(1140, 700, 350, 60, 2512, 4, tr("Recortar final", "Trim end"), "", has);
    add(1500, 700, 360, 60, 2513, 4, tr("Cortar en dos", "Split"), "", has);
    snprintf(v, sizeof v, "%d%%", has ? s.take[selTake].gain * 10 : 100); add(520, 772, 300, 60, 2514, 5, tr("Volumen", "Volume"), v, has, 2);
    add(830, 772, 240, 60, 2515, 5, tr("Normalizar", "Normalize"), "", has);
    add(1080, 772, 250, 60, 2516, 5, tr("A la canción", "To song"), "", has);
    add(1340, 772, 270, 60, 2517, 5, tr("Duplicar voz", "Double"), "", has);
    add(1620, 772, 240, 60, 2518, 5, tr("Borrar toma", "Delete"), "", has);
}

// ---------- Acciones ----------
void studioActivate(int id) {
    Song& s = proj.song;
    if (id == 2001) toggleSong();
    else if (id == 2007) { int i = clipAt(plStep, plLane); if (i >= 0) { clipboard = s.clip[i]; hasClip = true; say("Clip copiado", "Clip copied"); } }
    else if (id == 2008) { if (hasClip) { Clip c = clipboard; c.start = (uint16_t)plStep; c.lane = (uint8_t)plLane; if (!c.kind || c.src < s.ntakes) plAdd(c); } else say("No hay nada copiado", "Nothing copied"); }
    else if (id == 2009) { int i = clipAt(plStep, plLane); if (i >= 0) { Clip c = s.clip[i]; c.start += c.len; if (plAdd(c) >= 0) { plStep = c.start; plFollow(); } } }
    else if (id == 2010) plSplit();
    else if (id == 2011) { pushUndo(); int bar = plStep / 16; s.marker[bar / 8] ^= 1 << (bar % 8); }
    else if (id == 2012) nextMarker();
    else if (id == 2015) go(S_MIX);
    else if (id >= 2002 && id <= 2016) adjust(id, 1);
    else if (id >= 2100 && id < 2100 + STRIPS) { selCh = id - 2100; go(S_FX); }
    else if (id >= 2130 && id < 2130 + STRIPS) { pushUndo(); s.ch[id - 2130].mute ^= 1; syncAudio(); }
    else if (id >= 2140 && id < 2140 + STRIPS) { pushUndo(); s.ch[id - 2140].solo ^= 1; syncAudio(); }
    else if (id == 2150) saveMix();
    else if (id == 2151) loadMix();
    else if (id == 2152 || id == 2351 || id == 2506) { if (recording_voice) stopRec(); else toggleSong(); }
    else if (id == 2300) { nameTarget = 1; snprintf(edit, sizeof edit, "%s", s.ch[selCh].name); editFresh = true; go(S_NAME); }
    else if (id == 2350) go(S_MIX);
    else if (id == 2500) { if (recording_voice) stopRec(); else startRec(); }
    else if (id == 2503) monitorOn = !monitorOn, clearMicError(), say(monitorOn ? "Usa audífonos para evitar acoples" : "Monitor apagado", monitorOn ? "Use headphones to avoid feedback" : "Monitor off");
    else if (id == 2505) { selCh = 5 + vtrack; go(S_FX); }
    else if (id == 2507) openTune();
    else if (id == 2510) { if (s.ntakes) engine.listen(selTake); }
    else if (id >= 2511 && id <= 2513) editTake(id - 2511);
    else if (id == 2515) normalizeTake();
    else if (id == 2516) { if (s.ntakes) { pushUndo(); placeTake(selTake, recBar * 16, vtrack); syncAudio(); say("Toma puesta en la canción", "Take added to the song"); } }
    else if (id == 2517) doubleVocal();
    else if (id == 2518) deleteTake();
    else if (id >= 2600 && id < 2600 + TAKES) { selTake = id - 2600; waveStep = 0; }
    else if (id != 2000 && id != 2550) adjust(id, 1);
}
void studioAdjust(int id, int d) {
    Song& s = proj.song;
    if (id == 2002) brush = (brush + d + brushCount()) % brushCount();
    if (id == 2003) brushPart = (brushPart + d + 6) % 6;
    if (id == 2004) plSnap = !plSnap;
    if (id == 2005) { plZoom = (plZoom + d + 3) % 3; plView = 0; plFollow(); }
    if (id == 2006) s.loop = !s.loop;
    if (id == 2016) proj.bars = clampi(proj.bars + d * 4, 1, MAXBARS);
    if (id == 2013) autoCh = (autoCh + d + CHANNELS) % CHANNELS;
    if (id == 2014) { uint8_t& a = s.autom[autoCh][plStep / 16]; int v = a ? a - 1 : -1; v = v < 0 ? (d > 0 ? s.ch[autoCh].vol : -1) : v + d * 5; a = (uint8_t)(v < 0 ? 0 : clampi(v, 0, 100) + 1); }
    if (id >= 2110 && id < 2110 + STRIPS) { Channel& c = s.ch[id - 2110]; c.pan = (int8_t)clampi(c.pan + d, -10, 10); }
    if (id >= 2120 && id < 2120 + STRIPS) { Channel& c = s.ch[id - 2120]; c.vol = (uint8_t)clampi(c.vol + d * 4, 0, 100); }
    Channel& c = s.ch[selCh];
    if (id == 2301) c.color = (uint8_t)((c.color + d + 8) % 8);
    if (id == 2302) c.gain = (int8_t)clampi(c.gain + d, -12, 12);
    if (id == 2303) c.sendRev = (uint8_t)clampi(c.sendRev + d, 0, 10);
    if (id == 2304) c.sendDly = (uint8_t)clampi(c.sendDly + d, 0, 10);
    if (id == 2305) c.vol = (uint8_t)clampi(c.vol + d * 4, 0, 100);
    if (id >= 2310 && id < 2314) { Fx& f = c.fx[id - 2310]; f = defaultFx((f.type + d + FX_TYPES) % FX_TYPES); }
    if (id >= 2320 && id < 2350) { Fx& f = c.fx[id % 10]; uint8_t* p = id < 2330 ? &f.a : id < 2340 ? &f.b : &f.c; *p = (uint8_t)clampi(*p + d * 5, 0, 100); }
    if (id == 2501) recBar = clampi(recBar + d, 0, MAXBARS - 1);
    if (id == 2502) vtrack = (vtrack + d + 4) % 4;
    if (id == 2504) latency = clampi(latency + d * 10, 0, 500);
    if (id == 2514 && selTake < s.ntakes) s.take[selTake].gain = (uint8_t)clampi(s.take[selTake].gain + d, 0, 200);
}

// ---------- Entrada propia de rejillas, faders y onda ----------
bool studioInput(const RawInput& raw, const RawInput& before, const Events& e, int over) {
    bool down = (raw.mbuttons & 1) || (raw.pad & PAD_TOUCH), wasDown = (before.mbuttons & 1) || (before.pad & PAD_TOUCH);
    int id = over >= 0 ? wg[over].id : -1, fid = nw ? wg[focus].id : -1;
    if (screen == S_MIX) {
        if (!down) fader = -1;
        if (down && !wasDown && id >= 2120 && id < 2120 + STRIPS) { fader = id - 2120; pushUndo(); }
        if (fader >= 0) { int v = clampi((760 - e.py) * 100 / 440, 0, 100); if (proj.song.ch[fader].vol != v) { proj.song.ch[fader].vol = (uint8_t)v; syncAudio(); } return true; }
        return false;
    }
    if (screen == S_VOCAL) {
        if (selTake >= proj.song.ntakes) return false;
        int steps = takeSteps(proj.song.take[selTake]);
        if (down && id == 2550) { waveStep = clampi((int)((e.px - wg[over].x) * (double)proj.song.take[selTake].len / wg[over].w / stepSamples() + 0.5), 0, steps - 1); return true; }
        if (fid != 2550 || e.pointer) return false;
        int d = e.act[A_LEFT] ? -1 : e.act[A_RIGHT] ? 1 : e.act[A_DEC] ? -4 : e.act[A_INC] ? 4 : 0;
        if (d) { waveStep = clampi(waveStep + d, 0, steps - 1); return true; }
        return false;
    }
    // Playlist
    int gi = -1; for (int i = 0; i < nw; i++) if (wg[i].id == 2000) gi = i;
    if (gi < 0) return false;
    const Widget& g = wg[gi]; int vis = plBars() * 16, sn = plSnapSteps();
    int step = plView + clampi((int)((long)(e.px - g.x) * vis / g.w), 0, vis - 1), lane = clampi((e.py - g.y) / (g.h / LANES), 0, LANES - 1);
    if (moving >= proj.song.nclips) { moving = -1; drag = 0; }
    if (drag) {
        if (!down || moving < 0) { drag = 0; moving = -1; return true; }
        const Clip c = proj.song.clip[moving];
        if (drag == 1) plPlace(moving, c.start, c.lane, (step / sn + 1) * sn - c.start);
        else plPlace(moving, (step - dragOff) / sn * sn, lane, c.len);
        plStep = proj.song.clip[moving].start; plLane = proj.song.clip[moving].lane; return true;
    }
    if (over == gi && down && !wasDown) {
        int i = clipAt(step, lane);
        if (i >= 0) { const Clip& c = proj.song.clip[i]; moving = i; editPushed = false; plStep = c.start; plLane = c.lane;
            int endX = g.x + (int)((long)(c.start + c.len - plView) * g.w / vis); drag = e.px > endX - 16 ? 1 : 2; dragOff = step - c.start; }
        else { plStep = step / sn * sn; plLane = lane; plAdd(brushClip(plStep, plLane)); }
        return true;
    }
    if (over == gi && e.rightClick) { int i = clipAt(step, lane); if (i >= 0) { pushUndo(); removeClip(i); syncAudio(); } return true; }
    if (over == gi && e.wheel) { plView = clampi(plView - (e.wheel > 0 ? 16 : -16) * 2, 0, MAXBARS * 16 - vis); plStep = clampi(plStep, plView, plView + vis - sn); return true; }
    if (fid != 2000 || e.pointer || e.click) return false;
    int dx = e.act[A_LEFT] ? -1 : e.act[A_RIGHT] ? 1 : 0, dy = e.act[A_UP] ? -1 : e.act[A_DOWN] ? 1 : 0;
    if (e.act[A_TAB_NEXT]) dx = 64 / sn; if (e.act[A_TAB_PREV]) dx = -64 / sn;
    if (dx || dy) {
        if (moving >= 0) { const Clip c = proj.song.clip[moving]; plPlace(moving, c.start + dx * sn, c.lane + dy, c.len); plStep = proj.song.clip[moving].start; plLane = proj.song.clip[moving].lane; }
        else { plStep = (plStep / sn + dx) * sn; plLane += dy; }
        plFollow(); return true;
    }
    int at = moving >= 0 ? moving : clipAt(plStep, plLane);
    if (e.act[A_ACCEPT]) {
        if (moving >= 0) moving = -1; else if (at >= 0) { moving = at; editPushed = false; plStep = proj.song.clip[at].start; say("Moviendo: flechas, y X o Enter para soltar", "Moving: arrows, then X or Enter to drop"); }
        else plAdd(brushClip(plStep, plLane));
        return true;
    }
    if (e.act[A_DELETE]) { moving = -1; if (at >= 0) { pushUndo(); removeClip(at); syncAudio(); } return true; }
    if (e.act[A_DEC] || e.act[A_INC]) { if (at >= 0) { const Clip c = proj.song.clip[at]; if (moving < 0) editPushed = false; plPlace(at, c.start, c.lane, c.len + (e.act[A_INC] ? sn : -sn)); } return true; }
    if (e.act[A_TOOLS]) { plSplit(); return true; }
    if (e.act[A_BACK] || e.act[A_PANEL]) { moving = -1; focus = 0; return true; }
    return false;
}

// ---------- Dibujo ----------
static uint32_t tint(int i) { static const uint32_t t[8] = {0xFF3C8CFF, 0xFF34B978, 0xFFE8862E, 0xFFD4579B, 0xFFD9534F, 0xFFD8B93A, 0xFF34B6C8, 0xFF8E6CE0}; return t[i & 7]; }
void drawStudio(Canvas& c, const Widget& g, bool focused) const {
    const Song& s = proj.song; char t[64];
    if (focused) c.rect(g.x - 4, g.y - 4, g.w + 8, g.h + 8, 0xFFFFC857);
    if (g.id >= 2120 && g.id < 2120 + STRIPS) {
        int i = g.id - 2120; const Channel& ch = s.ch[i];
        c.rect(g.x, g.y, g.w, g.h, 0xFF1E1F23); c.rect(g.x, g.y, g.w, 8, tint(ch.color));
        c.rect(g.x + 50, 320, 10, 440, 0xFF000000);
        int y = 760 - ch.vol * 440 / 100; c.rect(g.x + 24, y - 10, 62, 20, 0xFFEBEBEB);
        int m = __atomic_load_n(&engine.meter[i], __ATOMIC_RELAXED) * 440 / 1000;
        c.rect(g.x + 116, 320, 24, 440, 0xFF000000); c.rect(g.x + 116, 760 - m, 24, m, m > 400 ? 0xFFFF5050 : 0xFF46C878);
        snprintf(t, sizeof t, "%d", ch.vol); c.text(g.x + 66, g.y + 12, t, 0xFF888B93);
        return;
    }
    if (g.id == 2550) {
        c.rect(g.x, g.y, g.w, g.h, 0xFF1E1F23);
        if (selTake >= s.ntakes) { c.text(g.x + 20, g.y + 20, tr("Aún no hay tomas. Conecta un micrófono y pulsa GRABAR.", "No takes yet. Plug in a microphone and press RECORD."), 0xFF888B93); return; }
        AudioTake a = resolve(s.take[selTake]);
        for (int x = 0; x < g.w && a.len; x++) {
            uint32_t from = (uint32_t)((uint64_t)x * a.len / g.w), to = (uint32_t)((uint64_t)(x + 1) * a.len / g.w), stride = (to - from) / 48 + 1; int peak = 0;
            for (uint32_t i = from; i < to; i += stride) { int v = abs(pool[a.offset + i]); if (v > peak) peak = v; }
            int h = (int)(peak * a.gain / 32768.0f * g.h / 2); if (h > g.h / 2) h = g.h / 2;
            c.rect(g.x + x, g.y + g.h / 2 - h, 1, h * 2 + 1, tint(2));
        }
        if (a.len) { int x = g.x + (int)(waveStep * stepSamples() * g.w / a.len); c.rect(x, g.y, 3, g.h, 0xFFFFFFFF); }
        snprintf(t, sizeof t, "%.2f s", waveStep * stepSamples() / 48000.0); c.text(g.x + 12, g.y + 8, t, 0xFFEBEBEB);
        return;
    }
    // Playlist
    int vis = plBars() * 16, laneH = g.h / LANES;
    auto xOf = [&](int step) { return g.x + (int)((long)(step - plView) * g.w / vis); };
    c.rect(g.x, g.y, g.w, g.h, 0xFF1E1F23);
    for (int l = 0; l < LANES; l++) { snprintf(t, sizeof t, "%s %d", tr("Carril", "Lane"), l + 1); c.text(60, g.y + l * laneH + 16, t, 0xFF888B93); c.rect(g.x, g.y + l * laneH, g.w, 1, 0xFF34363C); }
    for (int b = 0; b <= plBars(); b++) {
        int bar = plView / 16 + b, x = xOf(plView + b * 16);
        c.rect(x, g.y, 1, g.h, b % 4 ? 0xFF34363C : 0xFF55585F);
        if (b < plBars()) { if (plBars() <= 16 || b % 2 == 0) { snprintf(t, sizeof t, "%d", bar + 1); c.text(x + 4, 298, t, bar < proj.bars ? 0xFFEBEBEB : 0xFF55585F); }
            if (bar < MAXBARS && hasMarker(bar)) { c.rect(x - 10, 304, 10, 20, 0xFFD4579B); c.rect(x, g.y, 2, g.h, 0xFFD4579B); } }
    }
    if (proj.bars * 16 >= plView && proj.bars * 16 <= plView + vis) c.rect(xOf(proj.bars * 16), g.y, 4, g.h, 0xFFFF5050);
    for (int i = 0; i < s.nclips; i++) {
        const Clip& k = s.clip[i]; int a = k.start - plView, b = a + k.len; if (b <= 0 || a >= vis) continue;
        int x0 = xOf(plView + (a < 0 ? 0 : a)), x1 = xOf(plView + (b > vis ? vis : b)), y = g.y + k.lane * laneH + 3;
        c.rect(x0 + 1, y, x1 - x0 - 2, laneH - 6, i == moving ? 0xFFFFFFFF : tint(k.kind ? 2 : k.src == 0 ? 0 : k.src == 1 ? 1 : k.src == 2 ? 3 : 7));
        char p[24]; partName(p, sizeof p, k.kind, k.part);
        if (k.kind) snprintf(t, sizeof t, "T%d %s", k.src + 1, p); else snprintf(t, sizeof t, "%c %s", 'A' + k.src, p);
        int room = (x1 - x0 - 8) / 14; if (room < (int)sizeof t && room >= 0) t[room] = 0;
        c.text(x0 + 6, y + 12, t, 0xFF121214);
    }
    if (__atomic_load_n(&aPlaying, __ATOMIC_RELAXED) == 3) { int st = __atomic_load_n(&engine.songStep, __ATOMIC_RELAXED); if (st >= plView && st < plView + vis) c.rect(xOf(st), g.y, 4, g.h, 0xFFFFFFFF); }
    if (focused) { int x0 = xOf(plStep), x1 = xOf(plStep + plSnapSteps()), y = g.y + plLane * laneH;
        if (plStep >= plView && plStep < plView + vis) { c.rect(x0, y, x1 - x0, 4, 0xFFFFC857); c.rect(x0, y + laneH - 4, x1 - x0, 4, 0xFFFFC857); c.rect(x0, y, 4, laneH, 0xFFFFC857); } }
    c.rect(g.x, 830, g.w, 110, 0xFF1E1F23); c.text(60, 870, "Auto", 0xFF888B93);
    for (int b = 0; b < plBars(); b++) { int bar = plView / 16 + b; if (bar >= MAXBARS) break; int v = s.autom[autoCh][bar];
        if (v) c.rect(xOf(plView + b * 16) + 2, 938 - (v - 1), g.w / plBars() - 4, v - 1 + 2, tint(s.ch[autoCh].color)); }
}
void studioHint(Canvas& c, uint32_t col) const {
    const char* h;
    if (screen == S_PLAY) h = device == 0 ? tr("X añadir/mover  Cuadrado borrar  L2/R2 largo  Triángulo cortar  L1/R1 saltar  Círculo menú  R3 tocar", "X add/move  Square delete  L2/R2 length  Triangle split  L1/R1 jump  Circle toolbar  R3 play")
                               : tr("Clic añade, arrastra mueve/alarga, clic derecho borra, rueda desplaza  Enter  - / =  T cortar  Espacio", "Click adds, drag moves/resizes, right click deletes, wheel scrolls  Enter  - / =  T split  Space");
    else if (screen == S_MIX) h = tr("Arrastra un fader, o selecciónalo y usa L2/R2 (- / =). El nombre abre los efectos del canal.", "Drag a fader, or select it and use L2/R2 (- / =). The name opens channel effects.");
    else if (screen == S_FX) h = tr("L2/R2 o - / = ajustan  X/Enter/clic avanzan  Círculo/Esc volver", "L2/R2 or - / = adjust  X/Enter/click advance  Circle/Esc back");
    else h = tr("En la onda: izq/der mueven el cursor (L2/R2 más rápido)  R3/Espacio tocar la canción", "On the waveform: left/right move the cursor (L2/R2 faster)  R3/Space play the song");
    c.text(60, 1032, h, col);
}
