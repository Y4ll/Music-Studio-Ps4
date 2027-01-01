// Pantalla del afinador. Se incluye dentro de struct App.
void tunePreset(int mode) {
    TuneParams& p = proj.song.tune; int8_t shift = p.shift; uint8_t range = p.range;
    p = mode ? TuneParams{1, 0, 0, 0, 100, range, shift} : TuneParams{0, 30, 50, 40, 85, range, shift};
}
// Analiza la toma elegida (para la gráfica y para afinar). Se guarda hasta que cambie.
bool tuneAnalyze() {
    if (selTake >= proj.song.ntakes) return false;
    AudioTake a = resolve(proj.song.take[selTake]); if (!a.len) return false;
    int m = tuneFrames(a.len);
    if (a.offset == anOffset && a.len == anLen && proj.song.tune.range == anRange) return true;
    free(anF0); free(anOut); anF0 = (float*)malloc(m * sizeof(float)); anOut = (float*)malloc(m * sizeof(float));
    if (!anF0 || !anOut) { free(anF0); free(anOut); anF0 = anOut = 0; anLen = 0; say("Sin memoria para analizar", "Not enough memory to analyze"); return false; }
    analyzePitch(pool + a.offset, a.len, proj.song.tune.range, anF0);
    anOffset = a.offset; anLen = a.len; anRange = proj.song.tune.range; return true;
}
// Crea una toma nueva afinada y la pone en la canción en lugar de la original.
void tuneApply() {
    Song& s = proj.song; if (!tuneAnalyze()) { say("No hay toma que afinar", "No take to tune"); return; }
    AudioTake a = resolve(s.take[selTake]);
    if (s.ntakes >= TAKES || nfiles >= 64) { say("Límite de tomas alcanzado", "Take limit reached"); return; }
    if (poolUsed + a.len > poolCap) { say("No queda memoria de audio", "No audio memory left"); return; }
    int m = tuneFrames(a.len); bool voiced = false; for (int i = 0; i < m; i++) voiced = voiced || anF0[i] > 0;
    if (!voiced) { say("No detecto una voz con tono en esta toma", "No pitched voice found in this take"); return; }
    tuneCurve(anF0, m, s.tune, proj.tonic, proj.scale, anOut);
    if (!psola(pool + a.offset, a.len, anF0, anOut, pool + poolUsed)) { say("Sin memoria para afinar", "Not enough memory to tune"); return; }
    uint32_t id = 1; char p[300];
    for (;; id++) { takePath(p, sizeof p, id); FILE* f = fopen(p, "rb"); if (!f) break; fclose(f); }
    bool saved = writeWav(p, pool + poolUsed, a.len, 1, 48000);
    files[nfiles++] = {id, (uint32_t)poolUsed, a.len}; poolUsed += a.len;
    pushUndo();
    Take t = s.take[selTake]; t.file = id; t.start = 0; t.len = a.len; t.pad[0] = 1;
    int old = selTake, nt = s.ntakes; s.take[s.ntakes++] = t;
    for (int i = 0; i < s.nclips; i++) if (s.clip[i].kind && s.clip[i].src == old) s.clip[i].src = (uint8_t)nt;
    tuneSource = old; selTake = nt; syncAudio();
    say(saved ? "Toma afinada creada; la original se conserva" : "Afinada, pero NO se pudo guardar el archivo", saved ? "Tuned take created; original kept" : "Tuned but the file could NOT be saved");
}
void openTune() { tuneSource = selTake; anLen = 0; tuneWait = 2; go(S_TUNE); say("Analizando la voz...", "Analyzing the voice..."); }
// El trabajo largo espera a que el aviso se haya dibujado.
void updateTune() {
    if (screen != S_TUNE || !tuneWait || --tuneWait) return;
    if (tuneJob == 1) tuneApply();
    else if (tuneAnalyze()) {
        if (tuneJob == 2) { int t, sc; if (detectKey(anF0, tuneFrames(anLen), &t, &sc)) { pushUndo(); proj.tonic = t; proj.scale = sc; syncAudio();
                snprintf(toast, sizeof toast, "%s: %s %s", tr("Tonalidad detectada (aplicada al proyecto)", "Detected key (applied to project)"), kNotes[t], kScales[cfg.lang][sc]); toastT = 4; }
            else say("No hay suficiente voz para detectar la tonalidad", "Not enough voice to detect the key"); }
        else toastT = 0;
    }
    tuneJob = 0;
}
void buildTune() {
    char v[64]; const TuneParams& p = proj.song.tune;
    static const char* ranges[4] = {"Grave", "Medio", "Agudo", "Todo"};
    snprintf(v, sizeof v, "%d / %d", selTake + 1, proj.song.ntakes); add(60, 170, 300, 60, 3001, 1, tr("Toma", "Take"), v, true, 2);
    add(370, 170, 360, 60, 3002, 1, tr("Modo", "Mode"), p.mode ? "Hard" : "Natural", true, 2);
    add(740, 170, 360, 60, 22, 1, tr("Tonalidad", "Key"), kNotes[proj.tonic], true, 2);
    add(1110, 170, 440, 60, 23, 1, tr("Escala", "Scale"), kScales[cfg.lang][proj.scale], true, 2);
    add(1560, 170, 300, 60, 3003, 1, tr("Detectar", "Detect key"));
    snprintf(v, sizeof v, "%d ms", p.speed * 2); add(60, 240, 440, 60, 3004, 2, tr("Velocidad", "Retune speed"), v, true, 2);
    snprintf(v, sizeof v, "%d", p.humanize); add(510, 240, 360, 60, 3005, 2, "Humanize", v, true, 2);
    snprintf(v, sizeof v, "%d", p.flex); add(880, 240, 300, 60, 3006, 2, "Flex", v, true, 2);
    snprintf(v, sizeof v, "%d%%", p.amount); add(1190, 240, 360, 60, 3007, 2, tr("Cantidad", "Amount"), v, true, 2);
    snprintf(v, sizeof v, "%+d", p.shift); add(1560, 240, 300, 60, 3008, 2, "Pitch", v, true, 2);
    add(200, 320, 1660, 500, 3000, 3, "");
    add(60, 850, 360, 62, 3009, 4, tr("Rango", "Range"), ranges[p.range], true, 2);
    add(430, 850, 400, 62, 3010, 4, tr("AFINAR TOMA", "TUNE TAKE"));
    add(840, 850, 340, 62, 3011, 4, tr("Oír original", "Play original"), "", tuneSource < proj.song.ntakes);
    add(1190, 850, 340, 62, 3012, 4, tr("Oír elegida", "Play selected"));
    add(1540, 850, 320, 62, 3013, 4, tr("Volver", "Back"));
}
void tuneActivate(int id) {
    if (id == 3003) { tuneJob = 2; tuneWait = 2; say("Detectando tonalidad...", "Detecting key..."); }
    else if (id == 3010) { tuneJob = 1; tuneWait = 2; say("Afinando...", "Tuning..."); }
    else if (id == 3011) { if (tuneSource < proj.song.ntakes) engine.listen(tuneSource); }
    else if (id == 3012) { if (proj.song.ntakes) engine.listen(selTake); }
    else if (id == 3013) go(S_VOCAL);
    else if (id != 3000) adjust(id, 1);
}
void tuneAdjust(int id, int d) {
    TuneParams& p = proj.song.tune;
    if (id == 3001 && proj.song.ntakes) { selTake = (selTake + d + proj.song.ntakes) % proj.song.ntakes; tuneSource = selTake; waveStep = 0; tuneWait = 2; say("Analizando la voz...", "Analyzing the voice..."); }
    if (id == 3002) tunePreset(!p.mode);
    if (id == 3004) p.speed = (uint8_t)clampi(p.speed + d * 5, 0, 100);
    if (id == 3005) p.humanize = (uint8_t)clampi(p.humanize + d * 10, 0, 100);
    if (id == 3006) p.flex = (uint8_t)clampi(p.flex + d * 10, 0, 100);
    if (id == 3007) p.amount = (uint8_t)clampi(p.amount + d * 5, 0, 100);
    if (id == 3008) p.shift = (int8_t)clampi(p.shift + d, -12, 12);
    if (id == 3009) { p.range = (uint8_t)((p.range + d + 4) % 4); tuneWait = 2; }
}
// Cursor de la gráfica: ratón, táctil o flechas.
bool tuneInput(const RawInput& raw, const Events& e, int over) {
    bool down = (raw.mbuttons & 1) || (raw.pad & PAD_TOUCH);
    if (down && over >= 0 && wg[over].id == 3000) { tuneCursor = clampi((e.px - wg[over].x) * 1000 / wg[over].w, 0, 1000); return true; }
    if (!nw || wg[focus].id != 3000 || e.pointer) return false;
    int d = e.act[A_LEFT] ? -5 : e.act[A_RIGHT] ? 5 : e.act[A_DEC] ? -50 : e.act[A_INC] ? 50 : 0;
    if (d) { tuneCursor = clampi(tuneCursor + d, 0, 1000); return true; }
    return false;
}
// Gráfica: en gris lo cantado, en color la afinación que se aplicaría.
void drawTune(Canvas& c, const Widget& g, uint32_t acc, bool focused) const {
    if (focused) c.rect(g.x - 4, g.y - 4, g.w + 8, g.h + 8, 0xFFFFC857);
    c.rect(g.x, g.y, g.w, g.h, 0xFF1E1F23);
    if (!anLen || !anF0) { c.text(g.x + 20, g.y + 20, proj.song.ntakes ? tr("Analizando...", "Analyzing...") : tr("Primero graba una toma en Vocal Studio.", "Record a take in Vocal Studio first."), 0xFF888B93); return; }
    int m = tuneFrames(anLen), n = 0; float sum = 0;
    for (int i = 0; i < m; i++) if (anF0[i] > 0) { sum += midiOf(anF0[i]); n++; }
    if (!n) { c.text(g.x + 20, g.y + 20, tr("No se detecta una voz con tono en esta toma.", "No pitched voice detected in this take."), 0xFF888B93); return; }
    int low = (int)(sum / n) - 9; const int span = 19, rowH = g.h / span;
    auto yOf = [&](float midi) { return g.y + g.h - (int)((midi - low + 0.5f) * rowH); };
    for (int k = low; k < low + span; k++) {
        bool in = inKey(k, proj.tonic, proj.scale); c.rect(g.x, yOf((float)k), g.w, 1, in ? 0xFF4A4D55 : 0xFF2A2C32);
        char s[16]; snprintf(s, sizeof s, "%s%d", kNotes[(k % 12 + 12) % 12], k / 12 - 1);
        if (in) c.text(60, yOf((float)k) - 14, s, 0xFF888B93);
    }
    static float curve[60000]; int mm = m < 60000 ? m : 60000;
    tuneCurve(anF0, mm, proj.song.tune, proj.tonic, proj.scale, curve);
    for (int x = 0; x < g.w; x += 2) {
        int i = (int)((long)x * mm / g.w); if (anF0[i] <= 0) continue;
        int y = yOf(midiOf(anF0[i])); if (y > g.y && y < g.y + g.h - 4) c.rect(g.x + x, y - 2, 3, 4, 0xFFB0B3BA);
        y = yOf(curve[i]); if (y > g.y && y < g.y + g.h - 4) c.rect(g.x + x, y - 2, 3, 4, acc);
    }
    int i = (int)((long)tuneCursor * (mm - 1) / 1000);
    c.rect(g.x + tuneCursor * (g.w - 3) / 1000, g.y, 3, g.h, 0xFFFFFFFF);
    if (anF0[i] > 0) { // indicador de afinación respecto a la nota de la escala
        float midi = midiOf(anF0[i]); int note = nearestNote(midi, proj.tonic, proj.scale), cents = (int)lroundf((midi - note) * 100);
        char s[80]; snprintf(s, sizeof s, "%s%d  %+d cents", kNotes[(note % 12 + 12) % 12], note / 12 - 1, cents);
        c.rect(g.x + g.w - 440, g.y + 6, 430, 60, 0xFF000000);
        c.text(g.x + g.w - 420, g.y + 10, s, abs(cents) < 10 ? 0xFF46C878 : 0xFFFFC857);
        c.rect(g.x + g.w - 420, g.y + 48, 390, 8, 0xFF2A2C32); c.rect(g.x + g.w - 225, g.y + 44, 2, 16, 0xFFEBEBEB);
        c.rect(g.x + g.w - 225 + clampi(cents, -100, 100) * 19 / 10 - 4, g.y + 46, 8, 12, abs(cents) < 10 ? 0xFF46C878 : 0xFFFFC857);
    } else c.text(g.x + g.w - 260, g.y + 10, tr("sin tono", "unvoiced"), 0xFF888B93);
}
