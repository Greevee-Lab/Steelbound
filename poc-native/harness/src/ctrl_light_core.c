/* ctrl_light_core.c - W789 CTRL-LIGHT-OVERLAY (GitHub #244): reiner Kern (Lampentabelle, Filter, Vorrang, Entprellen,
 * Tastentext, Platz). Beschreibung in ctrl_light_core.h; keine Spielzugriffe, keine Fenster, keine Eingaben. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "ctrl_light_core.h"

/* ------------------------------------------------------------------ Lampentabelle
 * Nur Lampen, die das Spiel als Aufforderung pulsieren laesst (Modus 3) und die einem neuen Spieler eine Handlung
 * abverlangen. Belege (eigene Disassembly EU-default.xbe bzw. LoC-Decompile, BERICHT_M2 W789 §1):
 *  SB Hinweis-Block 0x3F39E (je Tick, VT online [0x53831C] = 1):
 *   Eject (Taste 7)       Panzerung des eigenen VT = 0 (word [VT + 0])
 *   Extinguisher (0x20)   Brand [0x346F2C] != 0
 *   Chaff (0x0D)          Rakete im Anflug (0x181BB0(VT) != 0)
 *   Washing (0x23)        Verschmutzung [0x347844] > 8
 *   Magazine (0x00)       Magazin der Hauptwaffe leer, Vorrat > 0
 *   Main Weapon C. (0x0B) Magazin und Vorrat der Hauptwaffe leer
 *   Sub Weapon C. (0x0A)  Nebenwaffe leer
 *   Tank Detach (0x37)    Zusatztank montiert und leer
 *  SB Startsequenz (0x8C888/0x8EB86/0x8F3DA Luke, 0x8C9FC/0x8EE06/0x90237 Zuendung, 0x8A1BB/0x8AA26/0x46795 Start).
 *  LoC FUN_000B2200 (eigener VT): Eject (VT zerstoert), Extinguisher (VT+0x94 Bit 0), Chaff (VT+0x9C Bit 30),
 *   Washing ([0x306F44] >= 6), Magazine/Main/Sub (Magazin bzw. Vorrat leer), Tank Detach; Startsequenz wie SB.
 * Ausgefiltert (bewusst): Status-Lampen mit Modus 1 (FSS, Manipulator, Override, Night Scope), Gang-LEDs, Comm 1-5
 * (Funkruf, keine Pflichthandlung), F1-F3 und Open/Close (VT-abhaengige Sonderfunktionen, Bedeutung nicht sicher). */
static const cl_lamp_t kLamps[] = {
    { 0, 3, CL_GAME_SB | CL_GAME_LOC, 100, CL_TONE_ALERT, "ovl.cl_ev_eject", "ovl.cl_bt_eject" },
    { 14, 17, CL_GAME_SB | CL_GAME_LOC, 90, CL_TONE_ALERT, "ovl.cl_ev_fire", "ovl.cl_bt_exting" },
    { 15, 18, CL_GAME_SB | CL_GAME_LOC, 80, CL_TONE_ALERT, "ovl.cl_ev_missile", "ovl.cl_bt_chaff" },
    { 24, 27, CL_GAME_SB | CL_GAME_LOC, 60, CL_TONE_WARN, "ovl.cl_ev_reload", "ovl.cl_bt_magazine" },
    { 22, 25, CL_GAME_SB | CL_GAME_LOC, 55, CL_TONE_WARN, "ovl.cl_ev_mainempty", "ovl.cl_bt_mainwc" },
    { 23, 26, CL_GAME_SB | CL_GAME_LOC, 54, CL_TONE_WARN, "ovl.cl_ev_subempty", "ovl.cl_bt_subwc" },
    { 16, 19, CL_GAME_SB | CL_GAME_LOC, 50, CL_TONE_WARN, "ovl.cl_ev_tank", "ovl.cl_bt_tank" },
    { 13, 16, CL_GAME_SB | CL_GAME_LOC, 40, CL_TONE_WARN, "ovl.cl_ev_wash", "ovl.cl_bt_washing" },
    { 1, 4, CL_GAME_SB | CL_GAME_LOC, 30, CL_TONE_START, "ovl.cl_ev_hatch", "ovl.cl_bt_hatch" },
    { 2, 5, CL_GAME_SB | CL_GAME_LOC, 29, CL_TONE_START, "ovl.cl_ev_ignition", "ovl.cl_bt_ignition" },
    { 3, 6, CL_GAME_SB | CL_GAME_LOC, 28, CL_TONE_START, "ovl.cl_ev_start", "ovl.cl_bt_start" },
};

int cl_lamp_count(void)
{
    return (int)(sizeof kLamps / sizeof kLamps[0]);
}

const cl_lamp_t *cl_lamp_at(int i)
{
    return i >= 0 && i < cl_lamp_count() ? &kLamps[i] : NULL;
}

const cl_lamp_t *cl_lamp_find(int slot, unsigned game)
{
    int i;
    for (i = 0; i < cl_lamp_count(); i++)
        if (kLamps[i].slot == slot && (kLamps[i].games & game)) return &kLamps[i];
    return NULL;
}

/* ------------------------------------------------------------------ Filter, Vorrang, Entprellen */
void cl_reset(cl_state_t *s)
{
    memset(s, 0, sizeof *s);
    s->cur = -1;
}

static int cl_prio(int slot, unsigned game)
{
    const cl_lamp_t *l = cl_lamp_find(slot, game);
    return l ? l->prio : -1;
}

int cl_step(cl_state_t *s, const cl_sample_t *in, uint32_t now, unsigned game)
{
    int k, best = -1, bp = -1;
    if (!now) now = 1u;
    for (k = 0; k < CL_SLOTS; k++) {
        int live, pulse;
        if (in->lvl_ok) {
            if (s->have_prev && in->lvl[k] != s->lvl_prev[k]) s->lvl_chg[k] = now;
            s->lvl_prev[k] = in->lvl[k];
        }
        live = !in->lvl_ok || (s->lvl_chg[k] && now - s->lvl_chg[k] <= CL_LIVE_MS);
        pulse = in->ctx_ok && in->mode[k] == CL_MODE_PULSE && live && cl_lamp_find(k, game) != NULL;
        if (pulse) {
            if (!s->since[k]) s->since[k] = now;
            s->last_on[k] = now;
        } else {
            s->since[k] = 0;
        }
    }
    if (in->lvl_ok) s->have_prev = 1;
    if (!in->ctx_ok) { /* Menue, Pause, Karte, Film: sofort weg */
        s->cur = -1;
        return -1;
    }
    for (k = 0; k < CL_SLOTS; k++) { /* Kandidaten: pulsieren seit mindestens CL_ON_MS */
        int p;
        if (!s->since[k] || now - s->since[k] < CL_ON_MS) continue;
        p = cl_prio(k, game);
        if (p > bp) {
            bp = p;
            best = k;
        }
    }
    if (s->cur >= 0) {
        int c = s->cur, cp = cl_prio(c, game);
        int alive = (s->since[c] && now - s->since[c] >= CL_ON_MS) || (s->last_on[c] && now - s->last_on[c] < CL_OFF_MS);
        int young = now - s->cur_since < CL_MIN_SHOW_MS;
        if (best >= 0 && bp > cp) { /* wichtigere Aufforderung loest sofort ab */
            s->cur = best;
            s->cur_since = now;
        } else if (!alive && !young) { /* Lampe aus (und Mindestanzeige um): naechste oder nichts */
            s->cur = best;
            s->cur_since = now;
        }
        return s->cur;
    }
    if (best >= 0) {
        s->cur = best;
        s->cur_since = now;
    }
    return s->cur;
}

int cl_level(const cl_state_t *s, int slot)
{
    return slot >= 0 && slot < CL_SLOTS ? s->lvl_prev[slot] & 15 : 0;
}

/* ------------------------------------------------------------------ Tastentext */
static int cl_vk_mod(int vk)
{
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return 1;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return 2;
    case VK_MENU: case VK_LMENU: case VK_RMENU: return 4;
    default: return 0;
    }
}

/* Eingebaute Kurznamen (wie die Replay-Bedienhilfe W457: feste Namen statt Tastatursprache). 0 = unbekannt. */
static int cl_vk_builtin(int vk, wchar_t *o, int cap)
{
    const wchar_t *t = NULL;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return _snwprintf_s(o, cap, _TRUNCATE, L"%c", vk);
    if (vk >= VK_F1 && vk <= VK_F24) return _snwprintf_s(o, cap, _TRUNCATE, L"F%d", vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return _snwprintf_s(o, cap, _TRUNCATE, L"Num%d", vk - VK_NUMPAD0);
    switch (vk) {
    case VK_LEFT: t = L"\x2190"; break;
    case VK_UP: t = L"\x2191"; break;
    case VK_RIGHT: t = L"\x2192"; break;
    case VK_DOWN: t = L"\x2193"; break;
    case VK_PRIOR: t = L"PgUp"; break;
    case VK_NEXT: t = L"PgDn"; break;
    case VK_SPACE: t = L"Space"; break;
    case VK_BACK: t = L"Backspace"; break;
    case VK_RETURN: t = L"Enter"; break;
    case VK_TAB: t = L"Tab"; break;
    case VK_ESCAPE: t = L"Esc"; break;
    case VK_INSERT: t = L"Ins"; break;
    case VK_DELETE: t = L"Del"; break;
    case VK_HOME: t = L"Home"; break;
    case VK_END: t = L"End"; break;
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: t = L"Shift"; break;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: t = L"Ctrl"; break;
    case VK_MENU: case VK_LMENU: case VK_RMENU: t = L"Alt"; break;
    case VK_CAPITAL: t = L"Caps"; break;
    case VK_MULTIPLY: t = L"Num*"; break;
    case VK_ADD: t = L"Num+"; break;
    case VK_SUBTRACT: t = L"Num-"; break;
    case VK_DIVIDE: t = L"Num/"; break;
    case VK_DECIMAL: t = L"Num."; break;
    default: break;
    }
    if (!t) return 0;
    wcsncpy_s(o, cap, t, _TRUNCATE);
    return (int)wcslen(o);
}

int cl_atom_dev(const imap_atom_t *a)
{
    switch (a->kind) {
    case IMAP_A_KEY: return a->code > 0 && a->code < 256 ? CL_DEV_KBM : -1; /* >= 256: Replay-Virtuals */
    case IMAP_A_MOUSEBTN: return a->code >= 0 && a->code <= 8 ? CL_DEV_KBM : -1;
    case IMAP_A_PADBTN: case IMAP_A_PADDPAD: case IMAP_A_PADTRIG: return CL_DEV_PAD;
    case IMAP_A_SBC: return CL_DEV_SBC;
    case IMAP_A_JOY: return CL_DEV_JOY;
    default: return -1;
    }
}

static int cl_atom_text(const imap_atom_t *a, wchar_t *o, int cap, cl_vkname_fn vkname)
{
    static const wchar_t *const kMouse[9] = { L"Mouse L", L"Mouse R", L"Mouse M", L"Mouse 4", L"Mouse 5",
                                              L"Wheel \x2191", L"Wheel \x2193", L"Wheel \x2190", L"Wheel \x2192" };
    o[0] = 0;
    switch (a->kind) {
    case IMAP_A_KEY:
        if (cl_vk_builtin(a->code, o, cap) > 0) return 1;
        if (vkname && vkname(a->code, o, cap) > 0) return 1;
        _snwprintf_s(o, cap, _TRUNCATE, L"0x%02X", a->code);
        return 1;
    case IMAP_A_MOUSEBTN:
        if (a->code < 0 || a->code > 8) return 0;
        wcsncpy_s(o, cap, kMouse[a->code], _TRUNCATE);
        return 1;
    case IMAP_A_PADBTN: {
        const wchar_t *t = a->code == IMAP_PAD_A ? L"A" : a->code == IMAP_PAD_B ? L"B" : a->code == IMAP_PAD_X ? L"X"
                         : a->code == IMAP_PAD_Y ? L"Y" : a->code == IMAP_PAD_LB ? L"LB" : a->code == IMAP_PAD_RB ? L"RB"
                         : a->code == IMAP_PAD_BACK ? L"Back" : a->code == IMAP_PAD_START ? L"Start"
                         : a->code == IMAP_PAD_L3 ? L"LS" : a->code == IMAP_PAD_R3 ? L"RS" : NULL;
        if (!t) return 0;
        wcsncpy_s(o, cap, t, _TRUNCATE);
        return 1;
    }
    case IMAP_A_PADDPAD: {
        const wchar_t *t = a->code == IMAP_PAD_DU ? L"D-Pad \x2191" : a->code == IMAP_PAD_DD ? L"D-Pad \x2193"
                         : a->code == IMAP_PAD_DL ? L"D-Pad \x2190" : a->code == IMAP_PAD_DR ? L"D-Pad \x2192" : NULL;
        if (!t) return 0;
        wcsncpy_s(o, cap, t, _TRUNCATE);
        return 1;
    }
    case IMAP_A_PADTRIG:
        wcsncpy_s(o, cap, a->code ? L"RT" : L"LT", _TRUNCATE);
        return 1;
    case IMAP_A_JOY: {
        int sl = IMAP_JOY_SLOT(a->code), ty = IMAP_JOY_TYP(a->code), ix = IMAP_JOY_IDX(a->code);
        wchar_t j[8];
        static const wchar_t kDir[4] = { 0x2191, 0x2192, 0x2193, 0x2190 };
        if (sl) _snwprintf_s(j, 8, _TRUNCATE, L"Joy%d", sl + 1);
        else wcscpy_s(j, 8, L"Joy");
        if (ty == 0) _snwprintf_s(o, cap, _TRUNCATE, L"%ls B%d", j, ix + 1);
        else if (ty == 1) _snwprintf_s(o, cap, _TRUNCATE, L"%ls POV%d %c", j, ix / 4 + 1, kDir[ix & 3]);
        else _snwprintf_s(o, cap, _TRUNCATE, L"%ls Axis %d", j, ix + 1);
        return 1;
    }
    case IMAP_A_SBC:
        wcsncpy_s(o, cap, L"SBC", _TRUNCATE);
        return 1;
    default:
        return 0;
    }
}

static int cl_chord_text(const imap_chord_t *c, wchar_t *o, int cap, cl_vkname_fn vkname)
{
    wchar_t a[40], b[40], pre[16];
    pre[0] = 0;
    if (!cl_atom_text(&c->a, a, 40, vkname)) return 0;
    if (c->chord && !cl_atom_text(&c->b, b, 40, vkname)) return 0;
    if (c->cond == 1) { /* nur mit gehaltener Umschalttaste */
        int has_shift = (c->a.kind == IMAP_A_KEY && cl_vk_mod(c->a.code) == 1) ||
                        (c->chord && c->b.kind == IMAP_A_KEY && cl_vk_mod(c->b.code) == 1);
        if (!has_shift) wcscpy_s(pre, 16, L"Shift+");
    }
    if (!c->chord) {
        _snwprintf_s(o, cap, _TRUNCATE, L"%ls%ls", pre, a);
    } else {
        int ma = c->a.kind == IMAP_A_KEY ? cl_vk_mod(c->a.code) : 0, mb = c->b.kind == IMAP_A_KEY ? cl_vk_mod(c->b.code) : 0;
        if (mb && !ma) _snwprintf_s(o, cap, _TRUNCATE, L"%ls%ls+%ls", pre, b, a); /* F8+SHIFT -> Shift+F8 */
        else _snwprintf_s(o, cap, _TRUNCATE, L"%ls%ls+%ls", pre, a, b);
    }
    return 1;
}

static int cl_chord_dev(const imap_chord_t *c)
{
    int da = cl_atom_dev(&c->a), db;
    if (da < 0 || !c->chord) return da;
    db = cl_atom_dev(&c->b);
    return db == da ? da : -1; /* gemischte Akkorde (selten) nur im zweiten Durchgang */
}

int cl_bind_text(const imap_bind_t *b, int dev, wchar_t *o, int cap, cl_vkname_fn vkname)
{
    int pass, i;
    if (!o || cap <= 0) return 0;
    o[0] = 0;
    if (!b || dev == CL_DEV_SBC) return 0;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < b->n && i < IMAP_MAX_ALT; i++) {
            const imap_chord_t *c = &b->alt[i];
            int d = cl_chord_dev(c);
            if (pass == 0 && d != dev) continue;
            if (pass == 1) {
                int da = cl_atom_dev(&c->a);
                if (da < 0 || da == CL_DEV_SBC || (c->chord && cl_atom_dev(&c->b) < 0)) continue;
            }
            if (cl_chord_text(c, o, cap, vkname)) return 1;
        }
    }
    o[0] = 0;
    return 0;
}

/* ------------------------------------------------------------------ Platz */
static int cl_r(float v)
{
    return (int)(v + (v >= 0.0f ? 0.5f : -0.5f));
}

int cl_max_w(const cl_rect *box)
{
    int w = cl_r(CL_W_MAX * (float)box->h);
    return w > box->w - 8 ? box->w - 8 : w;
}

int cl_place(const cl_rect *box, int sw, int sh, int w, int h, cl_rect *o)
{
    int y1;
    if (!box || !o || w <= 0 || h <= 0 || box->w < 64 || box->h < 48) return 0;
    if (w > cl_max_w(box) || h > cl_r(CL_H_MAX * (float)box->h)) return 0;
    y1 = box->y + cl_r(CL_BOTTOM * (float)box->h);
    o->w = w;
    o->h = h;
    o->x = box->x + (box->w - w) / 2;
    o->y = y1 - h;
    if (o->x < 0 || o->y < 0 || o->x + w > sw || o->y + h > sh) return 0;
    return 1;
}

static void cl_zone(cl_rect *z, int *n, int max, const cl_rect *b, float x0, float x1, float y0, float y1)
{
    float cx = (float)b->x + (float)b->w * 0.5f, H = (float)b->h;
    if (*n >= max) return;
    z[*n].x = cl_r(cx + x0 * H);
    z[*n].w = cl_r(cx + x1 * H) - z[*n].x;
    z[*n].y = b->y + cl_r(y0 * H);
    z[*n].h = b->y + cl_r(y1 * H) - z[*n].y;
    (*n)++;
}

/* Lagen in Spielbild-Hoehen um die Bildmitte (Hor+: 4:3, 16:9, 21:9 gleich), gemessen in SB- und LoC-Bildern
 * (W787 Bilder 06/11/12, W789): Untermonitor-Bild SB bis 0,93 H (Rahmen und Blende mit vier Loechern darunter). */
int cl_zones(const cl_rect *box, int ctx, unsigned game, cl_rect *z, int max)
{
    int n = 0;
    cl_zone(z, &n, max, box, -0.24f, 0.24f, 0.30f, 0.72f); /* Zielkreuz/Bildmitte */
    if (ctx == CL_CTX_COCKPIT) {
        cl_zone(z, &n, max, box, -0.40f, 0.40f, 0.0f, 0.62f); /* Hauptmonitor */
        if (game == CL_GAME_SB) cl_zone(z, &n, max, box, -0.15f, 0.15f, 0.68f, 0.932f); /* Untermonitor-Bild */
    } else {
        cl_zone(z, &n, max, box, -0.50f, 0.50f, 0.78f, 0.935f);  /* Kompass/Waffenleiste */
        cl_zone(z, &n, max, box, -0.60f, -0.22f, 0.65f, 0.95f); /* FRONT VIEW */
    }
    return n;
}

long cl_overlap(const cl_rect *a, const cl_rect *b)
{
    int x0 = a->x > b->x ? a->x : b->x, y0 = a->y > b->y ? a->y : b->y;
    int x1 = a->x + a->w < b->x + b->w ? a->x + a->w : b->x + b->w;
    int y1 = a->y + a->h < b->y + b->h ? a->y + a->h : b->y + b->h;
    return x1 > x0 && y1 > y0 ? (long)(x1 - x0) * (long)(y1 - y0) : 0L;
}
