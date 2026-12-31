// Proyecto y ajustes: modelo, archivos versionados y lista de proyectos.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "input.h"

#define NAME_MAX_LEN 24
struct Project { char name[NAME_MAX_LEN + 1]; int bpm, tonic, scale, bars; };
struct Settings { int lang = 0, volume = 8, sensitivity = 5, theme = 0; };

static const char* kNotes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char* kScales[2][5] = {{"Mayor", "Menor", "Cromática", "Menor armónica", "Menor melódica"},
                                    {"Major", "Minor", "Chromatic", "Harmonic minor", "Melodic minor"}};

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline Project makeProject(const char* name, int bpm, int tonic, int scale, int bars) {
    Project p; memset(&p, 0, sizeof p); snprintf(p.name, sizeof p.name, "%s", name);
    p.bpm = bpm; p.tonic = tonic; p.scale = scale; p.bars = bars; return p;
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
inline int jsonInt(const char* j, const char* key, int def, int lo, int hi) {
    const char* p = jsonFind(j, key); return p ? clampi(atoi(p), lo, hi) : def;
}

inline void projectToJson(const Project& p, char* out, size_t cap) {
    snprintf(out, cap, "{\"format\":\"musicstudio-project\",\"version\":1,\"name\":\"%s\",\"bpm\":%d,\"tonic\":%d,\"scale\":%d,\"bars\":%d}\n",
             p.name, p.bpm, p.tonic, p.scale, p.bars);
}
inline bool projectFromJson(const char* j, Project* out) {
    if (!strstr(j, "\"musicstudio-project\"") || jsonInt(j, "version", 0, 0, 99) != 1) return false;
    const char* n = jsonFind(j, "name"); if (!n || *n != '"') return false;
    const char* end = strchr(n + 1, '"'); if (!end || end - n - 1 > NAME_MAX_LEN) return false;
    Project p; memset(&p, 0, sizeof p); memcpy(p.name, n + 1, end - n - 1);
    if (!validName(p.name)) return false;
    p.bpm = jsonInt(j, "bpm", 120, 40, 240); p.tonic = jsonInt(j, "tonic", 0, 0, 11);
    p.scale = jsonInt(j, "scale", 0, 0, 4); p.bars = jsonInt(j, "bars", 16, 1, 512);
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
        char p[300], json[300];
        projectPath(p, sizeof p, pr.name, false); mkdir(p, 0777);
        projectPath(p, sizeof p, pr.name, true); projectToJson(pr, json, sizeof json);
        if (!writeFileSafe(p, json)) return false;
        if (at < 0) at = count++;
        for (int i = at; i > 0; i--) memcpy(names[i], names[i - 1], sizeof names[0]);
        snprintf(names[0], sizeof names[0], "%s", pr.name);
        return saveIndex();
    }
    bool load(const char* name, Project* out) const {
        char p[300], json[600]; projectPath(p, sizeof p, name, true);
        return readFile(p, json, sizeof json) && projectFromJson(json, out);
    }
    bool erase(int i) {
        if (i < 0 || i >= count) return false;
        char p[300]; projectPath(p, sizeof p, names[i], true); remove(p);
        projectPath(p, sizeof p, names[i], false); rmdir(p);
        for (; i < count - 1; i++) memcpy(names[i], names[i + 1], sizeof names[0]);
        count--; return saveIndex();
    }
    bool saveRecovery(const Project& pr) const { char p[300], j[300]; path(p, sizeof p, "recovery.json"); projectToJson(pr, j, sizeof j); return writeFileSafe(p, j); }
    bool loadRecovery(Project* out) const { char p[300], j[600]; path(p, sizeof p, "recovery.json"); return readFile(p, j, sizeof j) && projectFromJson(j, out); }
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
