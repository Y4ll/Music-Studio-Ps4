// Entrada portable: traduce mando, teclado y ratón a acciones, puntero y texto.
#pragma once
#include <stdint.h>
#include <string.h>

enum Action { A_UP, A_DOWN, A_LEFT, A_RIGHT, A_ACCEPT, A_BACK, A_DELETE, A_TOOLS, A_TAB_PREV, A_TAB_NEXT,
              A_DEC, A_INC, A_MENU, A_PLAY, A_SAVE, A_UNDO, A_REDO, A_PANEL, A_COUNT };

enum { PAD_L3 = 0x2, PAD_R3 = 0x4, PAD_OPTIONS = 0x8, PAD_UP = 0x10, PAD_RIGHT = 0x20, PAD_DOWN = 0x40,
       PAD_LEFT = 0x80, PAD_L2 = 0x100, PAD_R2 = 0x200, PAD_L1 = 0x400, PAD_R1 = 0x800, PAD_TRIANGLE = 0x1000,
       PAD_CIRCLE = 0x2000, PAD_CROSS = 0x4000, PAD_SQUARE = 0x8000, PAD_TOUCH = 0x100000 };
enum { MOD_CTRL = 1, MOD_SHIFT = 2 };

struct Binding { uint32_t pad; uint16_t key; uint16_t mods; };

// Códigos de tecla USB HID.
inline void defaultBindings(Binding* b) {
    static const Binding d[A_COUNT] = {
        {PAD_UP, 82, 0}, {PAD_DOWN, 81, 0}, {PAD_LEFT, 80, 0}, {PAD_RIGHT, 79, 0},
        {PAD_CROSS, 40, 0}, {PAD_CIRCLE, 41, 0}, {PAD_SQUARE, 76, 0}, {PAD_TRIANGLE, 23, 0},
        {PAD_L1, 75, 0}, {PAD_R1, 78, 0}, {PAD_L2, 45, 0}, {PAD_R2, 46, 0},
        {PAD_OPTIONS, 16, 0}, {PAD_R3, 44, 0}, {0, 22, MOD_CTRL}, {0, 29, MOD_CTRL}, {0, 28, MOD_CTRL}, {0, 43, 0}};
    memcpy(b, d, sizeof d);
}

struct RawInput {
    uint32_t pad = 0; uint8_t lx = 128, ly = 128;
    int fingers = 0, tx = 0, ty = 0;              // panel táctil
    uint16_t keys[8] = {0}; int nkeys = 0; uint32_t mods = 0; // mods en formato HID
    int mdx = 0, mdy = 0, wheel = 0; uint32_t mbuttons = 0;
};

struct Events {
    bool act[A_COUNT] = {false};
    int px = 960, py = 540; bool pointer = false, click = false, rightClick = false; int wheel = 0;
    char typed[9] = {0}; int ntyped = 0; bool backspace = false;
    int newKey = 0, newMods = 0; uint32_t newPad = 0; // para reasignar controles
    int device = 0; // 0 mando, 1 teclado, 2 ratón
};

struct Input {
    Binding bind[A_COUNT];
    RawInput prev; float held[A_COUNT] = {0}; float optionsHeld = 0; bool optionsFired = false;
    float px = 960, py = 540, pointerAge = 0; int sensitivity = 5, device = 1;
    Input() { defaultBindings(bind); }

    static bool hasKey(const RawInput& r, int k) { for (int i = 0; i < r.nkeys && i < 8; i++) if (r.keys[i] == k) return true; return false; }
    static int modsOf(uint32_t hid) { return ((hid & 0x11) ? MOD_CTRL : 0) | ((hid & 0x22) ? MOD_SHIFT : 0); }

    Events update(const RawInput& r, float dt) {
        Events e;
        int mods = modsOf(r.mods);
        uint32_t stick = 0;
        if (r.ly < 48) stick |= PAD_UP; if (r.ly > 208) stick |= PAD_DOWN;
        if (r.lx < 48) stick |= PAD_LEFT; if (r.lx > 208) stick |= PAD_RIGHT;
        uint32_t pad = r.pad | stick;
        for (int a = 0; a < A_COUNT; a++) {
            const Binding& b = bind[a];
            bool fromPad = b.pad && (pad & b.pad);
            bool fromKey = b.key && hasKey(r, b.key) && mods == b.mods;
            // OPTIONS: pulsación corta = menú; mantenida = guardar.
            if (b.pad == PAD_OPTIONS) fromPad = false;
            if (fromPad || fromKey) {
                if (held[a] == 0) { e.act[a] = true; device = fromKey ? 1 : 0; }
                float before = held[a];
                held[a] += dt > 0 ? dt : 0.001f;
                bool repeats = a <= A_RIGHT || a == A_DEC || a == A_INC;
                if (repeats && held[a] > 0.4f && (int)((held[a] - 0.4f) / 0.08f) != (int)((before - 0.4f) / 0.08f)) e.act[a] = true;
            } else held[a] = 0;
        }
        if (r.pad & PAD_OPTIONS) {
            optionsHeld += dt; device = 0;
            if (optionsHeld >= 0.7f && !optionsFired) { e.act[A_SAVE] = true; optionsFired = true; }
        } else {
            if ((prev.pad & PAD_OPTIONS) && !optionsFired) e.act[A_MENU] = true;
            optionsHeld = 0; optionsFired = false;
        }
        // Puntero: ratón y panel táctil.
        pointerAge += dt;
        float mx = r.mdx * sensitivity / 5.0f, my = r.mdy * sensitivity / 5.0f;
        if (r.fingers && prev.fingers) { mx += (r.tx - prev.tx) * sensitivity / 5.0f; my += (r.ty - prev.ty) * sensitivity / 5.0f; }
        if (mx || my) { px += mx; py += my; pointerAge = 0; e.pointer = true; device = (r.mdx || r.mdy) ? 2 : 0; }
        px = px < 0 ? 0 : px > 1919 ? 1919 : px; py = py < 0 ? 0 : py > 1079 ? 1079 : py;
        e.click = ((r.mbuttons & 1) && !(prev.mbuttons & 1)) || ((r.pad & PAD_TOUCH) && !(prev.pad & PAD_TOUCH));
        e.rightClick = (r.mbuttons & 2) && !(prev.mbuttons & 2);
        e.wheel = r.wheel;
        if (e.click || e.rightClick || r.wheel) { pointerAge = 0; if (r.mbuttons || r.wheel) device = 2; }
        e.px = (int)px; e.py = (int)py;
        // Teclas nuevas: texto y reasignación.
        for (int i = 0; i < r.nkeys && i < 8; i++) {
            int k = r.keys[i];
            if (!k || hasKey(prev, k)) continue;
            e.newKey = k; e.newMods = mods; device = 1;
            char c = 0;
            if (k >= 4 && k <= 29) c = (char)(((r.mods & 0x22) ? 'A' : 'a') + k - 4);
            else if (k >= 30 && k <= 38) c = (char)('1' + k - 30);
            else if (k == 39 || k == 98) c = '0';
            else if (k >= 89 && k <= 97) c = (char)('1' + k - 89); // teclado numérico
            else if (k == 44) c = ' ';
            else if (k == 45) c = (r.mods & 0x22) ? '_' : '-';
            else if (k == 42) e.backspace = true;
            if (c && !(mods & MOD_CTRL) && e.ntyped < 8) e.typed[e.ntyped++] = c;
        }
        uint32_t fresh = r.pad & ~prev.pad;
        e.newPad = fresh & (~fresh + 1); // un solo botón
        e.device = device;
        prev = r;
        return e;
    }
};
