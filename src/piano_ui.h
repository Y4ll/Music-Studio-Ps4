// Piano Roll y sonido del instrumento. Se incluye dentro de struct App.
int snapSteps() const { static const int s[3] = {1, 2, 4}; return s[snapIdx]; }
int cols() const { return zoomH ? 32 : 16; }
int rows() const { return zoomV ? 25 : 13; }
bool inScale(int midi) const {
    static const uint16_t m[5] = {0xAB5, 0x5AD, 0xFFF, 0x9AD, 0xAAD}; // bit n = semitono n sobre la tónica
    return m[proj.scale] & (1 << ((midi - proj.tonic + 120) % 12));
}
int noteAt(int step, int pitch) const {
    const Pattern& pt = proj.pt[proj.pat];
    for (int i = 0; i < pt.count[itrack]; i++) { const Note& n = pt.note[itrack][i]; if (n.pitch == pitch && step >= n.start && step < n.start + n.len) return i; }
    return -1;
}
void preview(int pitch) { if (aPlaying != 2) engine.note(itrack, pitch, noteVel); }
void follow() {
    int len = pattern().len;
    curStep = clampi(curStep, 0, len - 1); curPitch = clampi(curPitch, 24, 96);
    if (curStep < viewStep) viewStep = curStep / cols() * cols();
    if (curStep >= viewStep + cols()) viewStep = curStep / cols() * cols();
    if (viewStep >= len) viewStep = 0;
    if (curPitch < viewLow) viewLow = curPitch;
    if (curPitch >= viewLow + rows()) viewLow = curPitch - rows() + 1;
}
int addNote(int step, int pitch, int len) {
    Pattern& pt = pattern();
    if (pt.count[itrack] >= NOTES) { say("Pista llena", "Track full"); return -1; }
    pushUndo();
    int i = pt.count[itrack]++; pt.note[itrack][i] = Note{(uint8_t)step, (uint8_t)clampi(len, 1, pt.len - step), (uint8_t)pitch, (uint8_t)noteVel};
    syncAudio(); preview(pitch); return i;
}
void removeNote(int i) {
    Pattern& pt = pattern(); if (i < 0 || i >= pt.count[itrack]) return;
    pushUndo();
    for (; i < pt.count[itrack] - 1; i++) pt.note[itrack][i] = pt.note[itrack][i + 1];
    memset(&pt.note[itrack][--pt.count[itrack]], 0, sizeof(Note)); syncAudio();
}
// Cambios durante un arrastre o movimiento: el "deshacer" se guardó al empezarlo.
void placeNote(int i, int step, int pitch, int len) {
    Note& n = pattern().note[itrack][i];
    step = clampi(step, 0, pattern().len - 1); pitch = clampi(pitch, 24, 96); len = clampi(len, 1, pattern().len - step);
    if (n.start == step && n.pitch == pitch && n.len == len) return;
    bool newPitch = n.pitch != pitch;
    if (!editPushed) { pushUndo(); editPushed = true; } // "n" sigue siendo válida: no cambia de sitio
    n.start = (uint8_t)step; n.pitch = (uint8_t)pitch; n.len = (uint8_t)len; noteLen = len; syncAudio(); if (newPitch) preview(pitch);
}
void copyBar() {
    const Pattern& pt = pattern(); int from = curStep / 16 * 16; clipN = 0;
    for (int i = 0; i < pt.count[itrack]; i++) { Note n = pt.note[itrack][i]; if (n.start >= from && n.start < from + 16) { n.start = (uint8_t)(n.start - from); clip[clipN++] = n; } }
    snprintf(toast, sizeof toast, "%s: %d", tr("Notas copiadas del compás", "Notes copied from bar"), clipN); toastT = 3;
}
void pasteBar() {
    if (!clipN) { say("No hay notas copiadas", "Nothing copied"); return; }
    Pattern& pt = pattern(); int to = curStep / 16 * 16, added = 0; pushUndo();
    for (int i = 0; i < clipN && pt.count[itrack] < NOTES; i++) {
        Note n = clip[i]; n.start = (uint8_t)(n.start + to);
        if (n.start >= pt.len || noteAt(n.start, n.pitch) >= 0) continue;
        n.len = (uint8_t)clampi(n.len, 1, pt.len - n.start); pt.note[itrack][pt.count[itrack]++] = n; added++;
    }
    syncAudio(); snprintf(toast, sizeof toast, "%s: %d", tr("Notas pegadas", "Notes pasted"), added); toastT = 3;
}
void quantize() {
    Pattern& pt = pattern(); int s = snapSteps();
    if (s == 1) { say("Elige rejilla 1/8 o 1/4 para cuantizar", "Choose a 1/8 or 1/4 grid to quantize"); return; }
    pushUndo();
    for (int i = 0; i < pt.count[itrack]; i++) {
        Note& n = pt.note[itrack][i]; int st = (n.start + s / 2) / s * s; if (st >= pt.len) st = pt.len - s;
        int len = (n.len + s / 2) / s * s; if (len < s) len = s;
        n.start = (uint8_t)st; n.len = (uint8_t)clampi(len, 1, pt.len - st);
    }
    syncAudio(); say("Notas cuantizadas", "Notes quantized");
}
// Frase de demostración en la tonalidad del proyecto (solo en una pista vacía).
void demo() {
    if (pattern().count[itrack]) { say("Vacía la pista para poner la demostración", "Clear the track to add the demo"); return; }
    int scale[16], n = 0, inst = proj.patch[itrack].inst, base = (inst >= 4 && inst <= 6) ? 36 + proj.tonic : 60 + proj.tonic;
    for (int m = base; n < 16 && m < base + 36; m++) if (inScale(m)) scale[n++] = m;
    static const uint8_t mel[8] = {0, 2, 4, 2, 5, 4, 2, 0};
    for (int i = 0; i < 8 && i * 2 < pattern().len; i++) addNote(i * 2, scale[mel[i]], 2);
}
void openPiano() { moving = -1; drag = 0; go(S_PIANO); for (int i = 0; i < nw; i++) if (wg[i].id == 1000) focus = i; follow(); }

void buildPiano() {
    char v[64]; const Pattern& pt = pattern();
    add(60, 170, 170, 62, 700, 1, aPlaying == 2 ? tr("Detener", "Stop") : tr("Tocar", "Play"));
    snprintf(v, sizeof v, "%d", itrack + 1); add(240, 170, 220, 62, 1001, 1, tr("Pista", "Track"), v, true, 2);
    add(470, 170, 320, 62, 1002, 1, "", kInstNames[proj.patch[itrack].inst], true, 2);
    add(800, 170, 190, 62, 1008, 1, tr("Sonido", "Sound"));
    snprintf(v, sizeof v, "%c", 'A' + proj.pat); add(1000, 170, 220, 62, 701, 1, tr("Patrón", "Pattern"), v, true, 2);
    snprintf(v, sizeof v, "%d", pt.len); add(1230, 170, 220, 62, 702, 1, tr("Pasos", "Steps"), v, true, 2);
    snprintf(v, sizeof v, "%d", proj.bpm); add(1460, 170, 200, 62, 706, 1, "BPM", v, true, 2);
    add(1670, 170, 190, 62, 1011, 1, "Demo");
    static const char* snaps[3] = {"1/16", "1/8", "1/4"};
    add(60, 242, 290, 62, 1003, 2, tr("Rejilla", "Grid"), snaps[snapIdx], true, 2);
    add(360, 242, 230, 62, 1004, 2, "Zoom H", zoomH ? "32" : "16", true, 2);
    add(600, 242, 230, 62, 1005, 2, "Zoom V", zoomV ? "2" : "1", true, 2);
    int at = noteAt(curStep, curPitch);
    snprintf(v, sizeof v, "%d", at >= 0 ? pt.note[itrack][at].vel : noteVel); add(840, 242, 260, 62, 1006, 2, tr("Fuerza", "Velocity"), v, true, 2);
    add(1110, 242, 170, 62, 1007, 2, tr("Copiar", "Copy"));
    add(1290, 242, 170, 62, 1009, 2, tr("Pegar", "Paste"));
    add(1470, 242, 200, 62, 1010, 2, tr("Cuantizar", "Quantize"));
    add(1680, 242, 180, 62, 1012, 2, tr("Vaciar", "Clear"));
    add(200, 350, 1660, 520, 1000, 3, "");
}
void buildSound() {
    const Patch& a = proj.patch[itrack]; char v[64];
    add(60, 190, 900, 62, 1002, 1, tr("Instrumento", "Instrument"), kInstNames[a.inst], true, true);
    const char* es[8] = {"Volumen", "Attack (ataque)", "Decay (caída)", "Sustain (sostén)", "Release (cola)", "Filtro", "Resonancia", "Pitch (semitonos)"};
    const char* en[8] = {"Volume", "Attack", "Decay", "Sustain", "Release", "Filter", "Resonance", "Pitch (semitones)"};
    int val[8] = {a.vol, a.att, a.dec, a.sus, a.rel, a.cut, a.res, a.pitch};
    for (int i = 0; i < 8; i++) { snprintf(v, sizeof v, "%d", val[i]); add(60, 262 + i * 72, 900, 62, 1100 + i, 1, cfg.lang ? en[i] : es[i], v, true, true); }
    add(60, 870, 440, 62, 1013, 2, tr("Probar sonido", "Try sound"));
    add(520, 870, 440, 62, 1014, 2, tr("Volver al Piano Roll", "Back to Piano Roll"));
}
void pianoActivate(int id) {
    if (id == 1008) go(S_SOUND);
    else if (id == 1007) copyBar();
    else if (id == 1009) pasteBar();
    else if (id == 1010) quantize();
    else if (id == 1011) demo();
    else if (id == 1012) { if (pattern().count[itrack]) { pushUndo(); pattern().count[itrack] = 0; memset(pattern().note[itrack], 0, sizeof pattern().note[itrack]); syncAudio(); say("Pista vaciada", "Track cleared"); } }
    else if (id == 1013) { int base = (proj.patch[itrack].inst >= 4 && proj.patch[itrack].inst <= 6 ? 36 : 60) + proj.tonic;
                           engine.note(itrack, base, 110, 36000); if (base >= 60) { engine.note(itrack, base + 7, 90, 36000); engine.note(itrack, base + 12, 90, 36000); } }
    else if (id == 1014) openPiano();
    else if (id != 1000) adjust(id, 1);
}
void adjustPiano(int id, int d) {
    if (id == 1001) { itrack = (itrack + d + ITRACKS) % ITRACKS; moving = -1; }
    if (id == 1002) { // elegir instrumento carga su preset
        Patch& a = proj.patch[itrack]; int vol = a.vol;
        a = presetPatch((a.inst + d + INSTRUMENTS) % INSTRUMENTS); a.vol = (uint8_t)vol;
        syncAudio(); engine.note(itrack, (a.inst >= 4 && a.inst <= 6 ? 36 : 60) + proj.tonic, 110);
    }
    if (id == 1003) snapIdx = (snapIdx + d + 3) % 3;
    if (id == 1004) { zoomH = !zoomH; viewStep = 0; follow(); }
    if (id == 1005) { zoomV = !zoomV; follow(); }
    if (id == 1006) {
        int at = noteAt(curStep, curPitch);
        noteVel = clampi((at >= 0 ? pattern().note[itrack][at].vel : noteVel) + d * 10, 10, 127);
        if (at >= 0) pattern().note[itrack][at].vel = (uint8_t)noteVel;
    }
    if (id >= 1100 && id < 1108) {
        Patch& a = proj.patch[itrack]; int k = id - 1100;
        if (k == 0) a.vol = (uint8_t)clampi(a.vol + d, 0, 10);
        else if (k == 7) a.pitch = (int8_t)clampi(a.pitch + d, -24, 24);
        else { uint8_t* f[6] = {&a.att, &a.dec, &a.sus, &a.rel, &a.cut, &a.res}; *f[k - 1] = (uint8_t)clampi(*f[k - 1] + d * 5, 0, 100); }
    }
}
// Devuelve true si la rejilla se quedó con la entrada de este fotograma.
bool pianoInput(const RawInput& raw, const RawInput& before, const Events& e, int over) {
    const Widget* grid = 0; for (int i = 0; i < nw; i++) if (wg[i].id == 1000) grid = &wg[i];
    if (!grid) return false;
    bool down = (raw.mbuttons & 1) || (raw.pad & PAD_TOUCH), wasDown = (before.mbuttons & 1) || (before.pad & PAD_TOUCH);
    bool inside = over >= 0 && wg[over].id == 1000;
    int colW = grid->w / cols(), rowH = grid->h / rows();
    int step = viewStep + clampi((e.px - grid->x) / colW, 0, cols() - 1);
    int pitch = viewLow + rows() - 1 - clampi((e.py - grid->y) / rowH, 0, rows() - 1);
    int s = snapSteps(), len = pattern().len;

    if (moving >= pattern().count[itrack]) { moving = -1; drag = 0; }

    // Ratón o panel táctil: clic añade, arrastrar alarga o mueve, clic derecho borra.
    if (drag) {
        if (!down || moving < 0) { drag = 0; moving = -1; return true; }
        Note n = pattern().note[itrack][moving];
        if (drag == 1) placeNote(moving, n.start, n.pitch, (step / s + 1) * s - n.start);
        else placeNote(moving, (step - dragOff) / s * s, pitch, n.len);
        curStep = pattern().note[itrack][moving].start; curPitch = pattern().note[itrack][moving].pitch;
        return true;
    }
    if (inside && down && !wasDown && step < len) {
        int at = noteAt(step, pitch);
        if (at >= 0) {
            Note n = pattern().note[itrack][at]; editPushed = false; moving = at;
            bool edge = step == n.start + n.len - 1 && e.px > grid->x + (step - viewStep) * colW + colW * 2 / 3;
            drag = edge ? 1 : 2; dragOff = step - n.start; curStep = n.start; curPitch = n.pitch; preview(n.pitch);
        } else {
            curStep = step / s * s; curPitch = pitch; moving = addNote(curStep, curPitch, noteLen > s ? noteLen : s); drag = moving >= 0 ? 1 : 0; editPushed = true;
        }
        return true;
    }
    if (inside && e.rightClick) { removeNote(noteAt(step, pitch)); return true; }
    if (inside && e.wheel) { viewLow = clampi(viewLow + (e.wheel > 0 ? 2 : -2), 24, 97 - rows()); curPitch = clampi(curPitch, viewLow, viewLow + rows() - 1); return true; }
    if (wg[focus].id != 1000 || e.pointer || e.click) return false;

    // Mando o teclado con la rejilla seleccionada.
    int dx = e.act[A_LEFT] ? -1 : e.act[A_RIGHT] ? 1 : 0, dy = e.act[A_UP] ? 1 : e.act[A_DOWN] ? -1 : 0;
    if (e.act[A_TAB_NEXT]) dy = 12;
    if (e.act[A_TAB_PREV]) dy = -12;
    if (dx || dy) {
        curStep = dx ? (curStep / s + dx) * s : curStep; curPitch += dy; follow();
        if (moving >= 0) placeNote(moving, curStep, curPitch, pattern().note[itrack][moving].len);
        return true;
    }
    int at = moving >= 0 ? moving : noteAt(curStep, curPitch);
    if (e.act[A_ACCEPT]) {
        if (moving >= 0) moving = -1;
        else if (at >= 0) { editPushed = false; moving = at; curStep = pattern().note[itrack][at].start; say("Moviendo: flechas, y X o Enter para soltar", "Moving: arrows, then X or Enter to drop"); }
        else addNote(curStep, curPitch, noteLen);
        return true;
    }
    if (e.act[A_DELETE]) { moving = -1; removeNote(at); return true; }
    if (e.act[A_DEC] || e.act[A_INC]) {
        if (at >= 0) { Note n = pattern().note[itrack][at]; if (moving < 0) editPushed = false; placeNote(at, n.start, n.pitch, n.len + (e.act[A_INC] ? s : -s)); }
        else noteLen = clampi(noteLen + (e.act[A_INC] ? s : -s), 1, 16);
        return true;
    }
    if (e.act[A_TOOLS]) {
        noteVel = noteVel >= 127 ? 50 : noteVel + 27 > 127 ? 127 : noteVel + 27;
        if (at >= 0) { pushUndo(); pattern().note[itrack][at].vel = (uint8_t)noteVel; syncAudio(); preview(curPitch); }
        return true;
    }
    if (e.act[A_BACK] || e.act[A_PANEL]) { moving = -1; focus = 0; return true; }
    return false;
}
void drawPiano(Canvas& c, const Widget& g, uint32_t acc, bool focused) const {
    const Pattern& pt = proj.pt[proj.pat]; int colW = g.w / cols(), rowH = g.h / rows(); char s[16];
    if (focused) c.rect(g.x - 4, g.y - 4, cols() * colW + 8, rows() * rowH + 8, 0xFFFFC857);
    c.rect(g.x, g.y, cols() * colW, rows() * rowH, 0xFF121214);
    for (int r = 0; r < rows(); r++) {
        int midi = viewLow + rows() - 1 - r, y = g.y + r * rowH;
        bool tonic = (midi - proj.tonic + 120) % 12 == 0, black = strchr(kNotes[midi % 12], '#') != 0;
        c.rect(60, y, 130, rowH - 1, black ? 0xFF2A2C32 : 0xFFD8D8D8);
        snprintf(s, sizeof s, "%s%d", kNotes[midi % 12], midi / 12 - 1);
        if (rowH >= 28 || tonic) c.text(70, y + (rowH - 28) / 2, s, black ? 0xFFEBEBEB : 0xFF121214);
        for (int k = 0; k < cols(); k++) {
            int st = viewStep + k;
            uint32_t col = st >= pt.len ? 0xFF121214 : !inScale(midi) ? 0xFF1B1C20 : tonic ? 0xFF383C48 : 0xFF2A2C32;
            c.rect(g.x + k * colW, y, colW - ((st + 1) % 4 == 0 ? 3 : 1), rowH - 1, col);
        }
    }
    int playStep = __atomic_load_n(&aPlaying, __ATOMIC_RELAXED) == 2 ? __atomic_load_n(&engine.position, __ATOMIC_RELAXED) / 1000 : -1;
    if (playStep >= viewStep && playStep < viewStep + cols()) c.rect(g.x + (playStep - viewStep) * colW, g.y, 4, rows() * rowH, 0xFFFFFFFF);
    c.rect(g.x, 882, g.w, 74, 0xFF1E1F23); c.text(60, 905, tr("Fuerza", "Velocity"), 0xFF888B93);
    for (int i = 0; i < pt.count[itrack]; i++) {
        const Note& n = pt.note[itrack][i];
        int a = n.start - viewStep, b = a + n.len;
        if (a >= 0 && a < cols()) c.rect(g.x + a * colW + 4, 956 - n.vel * 70 / 127, colW / 3, n.vel * 70 / 127, acc);
        if (b <= 0 || a >= cols() || n.pitch < viewLow || n.pitch >= viewLow + rows()) continue;
        if (a < 0) a = 0;
        if (b > cols()) b = cols();
        int y = g.y + (viewLow + rows() - 1 - n.pitch) * rowH;
        c.rect(g.x + a * colW + 2, y + 2, (b - a) * colW - 5, rowH - 5, i == moving ? 0xFFFFFFFF : acc);
        c.rect(g.x + b * colW - 10, y + 5, 3, rowH - 11, 0xFF121214);
    }
    if (focused) { // cursor
        int x = g.x + (curStep - viewStep) * colW, y = g.y + (viewLow + rows() - 1 - curPitch) * rowH;
        if (curStep >= viewStep && curStep < viewStep + cols() && curPitch >= viewLow && curPitch < viewLow + rows()) {
            c.rect(x, y, colW, 3, 0xFFFFC857); c.rect(x, y + rowH - 3, colW, 3, 0xFFFFC857);
            c.rect(x, y, 3, rowH, 0xFFFFC857); c.rect(x + colW - 3, y, 3, rowH, 0xFFFFC857);
        }
    }
    snprintf(s, sizeof s, "%d-%d", viewStep + 1, viewStep + cols()); c.text(60, 314, s, 0xFF888B93);
}
void pianoHint(Canvas& c, uint32_t col) const {
    c.text(60, 1032, device == 0 ? tr("X nota/mover  Cuadrado borrar  L2/R2 largo  L1/R1 octava  Triángulo fuerza  Círculo menú  R3 tocar",
                                       "X note/move  Square delete  L2/R2 length  L1/R1 octave  Triangle velocity  Circle toolbar  R3 play")
                                  : tr("Clic añade, arrastra alarga/mueve, clic derecho borra  Enter nota  - / = largo  T fuerza  Espacio tocar",
                                       "Click adds, drag resizes/moves, right click deletes  Enter note  - / = length  T velocity  Space play"), col);
}
