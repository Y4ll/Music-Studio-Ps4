// Proyecto y ajustes: modelo, archivos versionados y lista de proyectos.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "input.h"
#include "engine.h"

#define NAME_MAX_LEN 24
#define PATTERNS 4
#define JSON_MAX 98304
typedef Pat Pattern; // pasos: 0 vacío, 1 golpe, 2 acento
struct Project {
    char name[NAME_MAX_LEN + 1]; int bpm, tonic, scale, bars;
    int swing, kit, pat; uint8_t vol[DRUMS], mute[DRUMS], solo[DRUMS]; int8_t pan[DRUMS]; Pattern pt[PATTERNS];
    Patch patch[ITRACKS]; // instrumentos de las 4 pistas melódicas
    Song song;
};
struct Settings { int lang = 0, volume = 8, sensitivity = 5, theme = 0; };

static const char* kNotes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char* kScales[2][5] = {{"Mayor", "Menor", "Cromática", "Menor armónica", "Menor melódica"},
                                    {"Major", "Minor", "Chromatic", "Harmonic minor", "Melodic minor"}};

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline Project makeProject(const char* name, int bpm, int tonic, int scale, int bars) {
    Project p; memset(&p, 0, sizeof p); snprintf(p.name, sizeof p.name, "%s", name);
    p.bpm = bpm; p.tonic = tonic; p.scale = scale; p.bars = bars;
    for (int d = 0; d < DRUMS; d++) p.vol[d] = 8;
    for (int i = 0; i < PATTERNS; i++) p.pt[i].len = 16;
    static const int inst[ITRACKS] = {0, 4, 8, 9};
    for (int t = 0; t < ITRACKS; t++) p.patch[t] = presetPatch(inst[t]);
    defaultSong(p.song);
    return p;
}
inline int durationSeconds(const Project& p) { return p.bars * 4 * 60 / p.bpm; }

// Solo letras, números, espacio, guion y guion bajo: el nombre se usa como carpeta.
inline bool nameChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_';
}
inline bool validName(const char* n) {
    size_t len = strlen(n);
    if (!len || len > NAME_MAX_LEN || n[0] == ' ' || n[len - 1] == ' ') return false;
    for (size_t i = 0; i < len; i++) if (!nameChar(n[i])) return false;
    return true;
}

// Escribe en un temporal y renombra, para no dejar archivos a medias.
inline bool writeFileSafe(const char* path, const char* text) {
    char tmp[300]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "wb"); if (!f) return false;
    bool ok = fputs(text, f) >= 0;
    ok = fclose(f) == 0 && ok;
    return ok && rename(tmp, path) == 0;
}
inline bool readFile(const char* path, char* out, size_t cap) {
    FILE* f = fopen(path, "rb"); if (!f) return false;
    size_t n = fread(out, 1, cap - 1, f); out[n] = 0; fclose(f); return true;
}
inline const char* jsonFind(const char* json, const char* key) {
    char pat[40]; snprintf(pat, sizeof pat, "\"%s\":", key);
    const char* p = strstr(json, pat); if (!p) return 0;
    p += strlen(pat); while (*p == ' ') p++; return p;
}
inline int hexByte(const char* s) {
    int v = 0;
    for (int i = 0; i < 2; i++) {
        char c = s[i]; int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}
inline int jsonInt(const char* j, const char* key, int def, int lo, int hi) {
    const char* p = jsonFind(j, key); return p ? clampi(atoi(p), lo, hi) : def;
}

inline size_t hexBlock(char* out, size_t cap, const char* key, const void* data, size_t len) {
    size_t n = snprintf(out, cap, ",\"%s\":\"", key); const uint8_t* b = (const uint8_t*)data;
    for (size_t i = 0; i < len && n + 4 < cap; i++) { out[n++] = "0123456789abcdef"[b[i] >> 4]; out[n++] = "0123456789abcdef"[b[i] & 15]; }
    out[n++] = '"'; out[n] = 0; return n;
}
inline size_t readHex(const char* j, const char* key, void* data, size_t cap) {
    const char* r = jsonFind(j, key); if (!r || *r != '"') return 0;
    size_t n = 0; int v;
    for (r++; n < cap && (v = hexByte(r)) >= 0; r += 2) ((uint8_t*)data)[n++] = (uint8_t)v;
    return n;
}
// Un archivo editado a mano no debe poder sacar índices fuera de rango.
inline void sanitizeSong(Song& s) {
    for (Channel& c : s.ch) {
        c.name[12] = 0; c.color &= 7; c.vol = (uint8_t)clampi(c.vol, 0, 100); c.pan = (int8_t)clampi(c.pan, -10, 10); c.gain = (int8_t)clampi(c.gain, -12, 12);
        c.sendRev = (uint8_t)clampi(c.sendRev, 0, 10); c.sendDly = (uint8_t)clampi(c.sendDly, 0, 10);
        for (Fx& f : c.fx) { if (f.type >= FX_TYPES) f.type = 0; if (f.a > 100) f.a = 100; if (f.b > 100) f.b = 100; if (f.c > 100) f.c = 100; }
    }
    TuneParams& t = s.tune; t.mode &= 1; t.range &= 3; t.shift = (int8_t)clampi(t.shift, -12, 12);
    uint8_t* v[4] = {&t.speed, &t.humanize, &t.flex, &t.amount}; for (uint8_t* x : v) if (*x > 100) *x = 100;
    s.ntakes = clampi(s.ntakes, 0, TAKES); s.nclips = clampi(s.nclips, 0, CLIPS);
    for (int i = 0; i < s.nclips; i++) {
        Clip& c = s.clip[i]; c.lane &= 7; c.kind &= 1;
        c.src = (uint8_t)(c.kind ? clampi(c.src, 0, TAKES - 1) : c.src & 3); c.part = (uint8_t)clampi(c.part, 0, c.kind ? 3 : 5);
    }
}

// Formato versión 4: añade mezcla, playlist y tomas (3: notas; 2: batería). Esos bloques van en hexadecimal. Las versiones anteriores se abren.
inline void projectToJson(const Project& p, char* out, size_t cap) {
    size_t n = snprintf(out, cap, "{\"format\":\"musicstudio-project\",\"version\":4,\"name\":\"%s\",\"bpm\":%d,\"tonic\":%d,\"scale\":%d,\"bars\":%d,\"swing\":%d,\"kit\":%d,\"pat\":%d",
                        p.name, p.bpm, p.tonic, p.scale, p.bars, p.swing, p.kit, p.pat);
    for (int d = 0; d < DRUMS; d++)
        n += snprintf(out + n, cap - n, ",\"vol%d\":%d,\"pan%d\":%d,\"mute%d\":%d,\"solo%d\":%d", d, p.vol[d], d, p.pan[d], d, p.mute[d], d, p.solo[d]);
    for (int t = 0; t < ITRACKS; t++) { // instrumento, volumen, A, D, S, R, filtro, resonancia, pitch+24
        const Patch& a = p.patch[t];
        n += snprintf(out + n, cap - n, ",\"i%d\":\"%02x%02x%02x%02x%02x%02x%02x%02x%02x\"", t, a.inst, a.vol, a.att, a.dec, a.sus, a.rel, a.cut, a.res, a.pitch + 24);
    }
    for (int i = 0; i < PATTERNS; i++) for (int t = 0; t < ITRACKS; t++) {
        n += snprintf(out + n, cap - n, ",\"n%d_%d\":\"", i, t); // 8 cifras hex por nota
        for (int k = 0; k < p.pt[i].count[t]; k++) { const Note& a = p.pt[i].note[t][k]; n += snprintf(out + n, cap - n, "%02x%02x%02x%02x", a.start, a.len, a.pitch, a.vel); }
        n += snprintf(out + n, cap - n, "\"");
    }
    for (int i = 0; i < PATTERNS; i++) {
        n += snprintf(out + n, cap - n, ",\"len%d\":%d", i, p.pt[i].len);
        for (int d = 0; d < DRUMS; d++) {
            char row[STEPS + 1]; for (int k = 0; k < STEPS; k++) row[k] = (char)('0' + p.pt[i].step[d][k]); row[STEPS] = 0;
            n += snprintf(out + n, cap - n, ",\"s%d_%d\":\"%s\"", i, d, row);
        }
    }
    n += hexBlock(out + n, cap - n, "mix", p.song.ch, sizeof p.song.ch);
    n += hexBlock(out + n, cap - n, "clips", p.song.clip, sizeof(Clip) * p.song.nclips);
    n += hexBlock(out + n, cap - n, "takes", p.song.take, sizeof(Take) * p.song.ntakes);
    n += hexBlock(out + n, cap - n, "marks", p.song.marker, sizeof p.song.marker);
    n += hexBlock(out + n, cap - n, "auto", p.song.autom, sizeof p.song.autom);
    n += hexBlock(out + n, cap - n, "tune", &p.song.tune, sizeof p.song.tune);
    snprintf(out + n, cap - n, ",\"loop\":%d}\n", p.song.loop);
}
inline bool projectFromJson(const char* j, Project* out) {
    int ver = jsonInt(j, "version", 0, 0, 99);
    if (!strstr(j, "\"musicstudio-project\"") || ver < 1 || ver > 4) return false;
    const char* n = jsonFind(j, "name"); if (!n || *n != '"') return false;
    const char* end = strchr(n + 1, '"'); if (!end || end - n - 1 > NAME_MAX_LEN) return false;
    char name[NAME_MAX_LEN + 1] = {0}; memcpy(name, n + 1, end - n - 1);
    if (!validName(name)) return false;
    Project p = makeProject(name, jsonInt(j, "bpm", 120, 40, 240), jsonInt(j, "tonic", 0, 0, 11),
                            jsonInt(j, "scale", 0, 0, 4), jsonInt(j, "bars", 16, 1, 512));
    p.swing = jsonInt(j, "swing", 0, 0, 60); p.kit = jsonInt(j, "kit", 0, 0, KITS - 1); p.pat = jsonInt(j, "pat", 0, 0, PATTERNS - 1);
    char key[16];
    for (int d = 0; d < DRUMS; d++) {
        snprintf(key, sizeof key, "vol%d", d); p.vol[d] = (uint8_t)jsonInt(j, key, 8, 0, 10);
        snprintf(key, sizeof key, "pan%d", d); p.pan[d] = (int8_t)jsonInt(j, key, 0, -10, 10);
        snprintf(key, sizeof key, "mute%d", d); p.mute[d] = (uint8_t)jsonInt(j, key, 0, 0, 1);
        snprintf(key, sizeof key, "solo%d", d); p.solo[d] = (uint8_t)jsonInt(j, key, 0, 0, 1);
    }
    for (int t = 0; t < ITRACKS; t++) {
        snprintf(key, sizeof key, "i%d", t); const char* r = jsonFind(j, key);
        int v[9]; bool ok = r && *r == '"';
        for (int k = 0; ok && k < 9; k++) ok = (v[k] = hexByte(r + 1 + k * 2)) >= 0;
        if (!ok) continue;
        Patch& a = p.patch[t];
        a.inst = (uint8_t)clampi(v[0], 0, INSTRUMENTS - 1); a.vol = (uint8_t)clampi(v[1], 0, 10);
        uint8_t* f[6] = {&a.att, &a.dec, &a.sus, &a.rel, &a.cut, &a.res};
        for (int k = 0; k < 6; k++) *f[k] = (uint8_t)clampi(v[2 + k], 0, 100);
        a.pitch = (int8_t)(clampi(v[8], 0, 48) - 24);
    }
    for (int i = 0; i < PATTERNS; i++) for (int t = 0; t < ITRACKS; t++) {
        snprintf(key, sizeof key, "n%d_%d", i, t); const char* r = jsonFind(j, key);
        if (!r || *r != '"') continue;
        for (const char* q = r + 1; p.pt[i].count[t] < NOTES; q += 8) {
            int v[4]; bool ok = true;
            for (int k = 0; ok && k < 4; k++) ok = (v[k] = hexByte(q + k * 2)) >= 0;
            if (!ok) break;
            p.pt[i].note[t][p.pt[i].count[t]++] = Note{(uint8_t)clampi(v[0], 0, STEPS - 1), (uint8_t)clampi(v[1], 1, STEPS),
                                                       (uint8_t)clampi(v[2], 12, 108), (uint8_t)clampi(v[3], 1, 127)};
        }
    }
    for (int i = 0; i < PATTERNS; i++) {
        snprintf(key, sizeof key, "len%d", i); int len = jsonInt(j, key, 16, 16, 64);
        p.pt[i].len = len >= 64 ? 64 : len >= 32 ? 32 : 16;
        for (int d = 0; d < DRUMS; d++) {
            snprintf(key, sizeof key, "s%d_%d", i, d); const char* r = jsonFind(j, key);
            if (!r || *r != '"') continue;
            for (int k = 0; k < STEPS && r[k + 1] >= '0' && r[k + 1] <= '2'; k++) p.pt[i].step[d][k] = (uint8_t)(r[k + 1] - '0');
        }
    }
    Song& sg = p.song;
    readHex(j, "mix", sg.ch, sizeof sg.ch);
    sg.nclips = (int)(readHex(j, "clips", sg.clip, sizeof sg.clip) / sizeof(Clip));
    sg.ntakes = (int)(readHex(j, "takes", sg.take, sizeof sg.take) / sizeof(Take));
    readHex(j, "marks", sg.marker, sizeof sg.marker); readHex(j, "auto", sg.autom, sizeof sg.autom);
    sg.loop = jsonInt(j, "loop", 1, 0, 1);
    readHex(j, "tune", &sg.tune, sizeof sg.tune);
    sanitizeSong(sg);
    *out = p; return true;
}

#define MAX_PROJECTS 64
struct Storage {
    char root[200];
    char names[MAX_PROJECTS][NAME_MAX_LEN + 1]; int count = 0;

    void path(char* out, size_t cap, const char* leaf) const { snprintf(out, cap, "%s/%s", root, leaf); }
    void init(const char* dir) {
        snprintf(root, sizeof root, "%s", dir); mkdir(root, 0777);
        char p[300]; path(p, sizeof p, "projects"); mkdir(p, 0777);
        loadIndex();
    }
    // La lista se guarda en un índice propio; no depende de recorrer carpetas.
    void loadIndex() {
        char p[300], buf[MAX_PROJECTS * (NAME_MAX_LEN + 2)]; path(p, sizeof p, "index.txt"); count = 0;
        if (!readFile(p, buf, sizeof buf)) return;
        for (char* s = strtok(buf, "\n"); s && count < MAX_PROJECTS; s = strtok(0, "\n"))
            if (validName(s)) snprintf(names[count++], NAME_MAX_LEN + 1, "%s", s);
    }
    bool saveIndex() {
        char p[300], buf[MAX_PROJECTS * (NAME_MAX_LEN + 2)]; size_t len = 0; buf[0] = 0;
        for (int i = 0; i < count; i++) len += snprintf(buf + len, sizeof buf - len, "%s\n", names[i]);
        path(p, sizeof p, "index.txt"); return writeFileSafe(p, buf);
    }
    int find(const char* n) const { for (int i = 0; i < count; i++) if (!strcmp(names[i], n)) return i; return -1; }
    void projectPath(char* out, size_t cap, const char* name, bool file) const {
        snprintf(out, cap, "%s/projects/%s.msproj%s", root, name, file ? "/project.json" : "");
    }
    // El más reciente queda primero.
    bool save(const Project& pr) {
        if (!validName(pr.name)) return false;
        int at = find(pr.name);
        if (at < 0 && count == MAX_PROJECTS) return false;
        char p[300]; static char json[JSON_MAX];
        projectPath(p, sizeof p, pr.name, false); mkdir(p, 0777);
        projectPath(p, sizeof p, pr.name, true); projectToJson(pr, json, sizeof json);
        if (!writeFileSafe(p, json)) return false;
        if (at < 0) at = count++;
        for (int i = at; i > 0; i--) memcpy(names[i], names[i - 1], sizeof names[0]);
        snprintf(names[0], sizeof names[0], "%s", pr.name);
        return saveIndex();
    }
    bool load(const char* name, Project* out) const {
        char p[300]; static char json[JSON_MAX]; projectPath(p, sizeof p, name, true);
        return readFile(p, json, sizeof json) && projectFromJson(json, out);
    }
    bool erase(int i) {
        if (i < 0 || i >= count) return false;
        char p[300]; projectPath(p, sizeof p, names[i], true); remove(p);
        projectPath(p, sizeof p, names[i], false); rmdir(p);
        for (; i < count - 1; i++) memcpy(names[i], names[i + 1], sizeof names[0]);
        count--; return saveIndex();
    }
    bool saveRecovery(const Project& pr) const { char p[300]; static char j[JSON_MAX]; path(p, sizeof p, "recovery.json"); projectToJson(pr, j, sizeof j); return writeFileSafe(p, j); }
    bool loadRecovery(Project* out) const { char p[300]; static char j[JSON_MAX]; path(p, sizeof p, "recovery.json"); return readFile(p, j, sizeof j) && projectFromJson(j, out); }
    void clearRecovery() const { char p[300]; path(p, sizeof p, "recovery.json"); remove(p); }

    bool saveSettings(const Settings& s, const Binding* b) const {
        char p[300], out[2048]; path(p, sizeof p, "settings.json");
        size_t len = snprintf(out, sizeof out, "{\"version\":1,\"lang\":%d,\"volume\":%d,\"sensitivity\":%d,\"theme\":%d",
                              s.lang, s.volume, s.sensitivity, s.theme);
        for (int i = 0; i < A_COUNT; i++)
            len += snprintf(out + len, sizeof out - len, ",\"p%d\":%u,\"k%d\":%u,\"m%d\":%u", i, b[i].pad, i, b[i].key, i, b[i].mods);
        snprintf(out + len, sizeof out - len, "}\n"); return writeFileSafe(p, out);
    }
    void loadSettings(Settings* s, Binding* b) const {
        char p[300], j[2048]; path(p, sizeof p, "settings.json");
        if (!readFile(p, j, sizeof j) || jsonInt(j, "version", 0, 0, 99) != 1) return;
        s->lang = jsonInt(j, "lang", 0, 0, 1); s->volume = jsonInt(j, "volume", 8, 0, 10);
        s->sensitivity = jsonInt(j, "sensitivity", 5, 1, 10); s->theme = jsonInt(j, "theme", 0, 0, 2);
        for (int i = 0; i < A_COUNT; i++) {
            char k[8];
            snprintf(k, sizeof k, "p%d", i); b[i].pad = (uint32_t)jsonInt(j, k, b[i].pad, 0, 0x100000);
            snprintf(k, sizeof k, "k%d", i); b[i].key = (uint16_t)jsonInt(j, k, b[i].key, 0, 255);
            snprintf(k, sizeof k, "m%d", i); b[i].mods = (uint16_t)jsonInt(j, k, b[i].mods, 0, 3);
        }
    }
};
