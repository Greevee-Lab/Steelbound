/* ctrl_light_selftest.c - W789 CTRL-LIGHT-OVERLAY: Selbsttest des reinen Kerns (ctrl_light_core.c) ohne Spiel, Fenster
 * oder D3D. Prueft Lampentabelle (nur Aufforderungen, Hintergrund-/Statuslampen ausgefiltert), Filter ueber den Modus
 * und die Lebendigkeit der Helligkeit, Vorrang, Entprellen (kein Flackern), Tastentext je Geraet (Tastatur, Maus, Pad,
 * Joystick, Original-Controller, Akkorde, Umschalt-Bedingung) und den Platz unten mittig in mehreren Layouts
 * (4:3, 4:3 mit Balken, 16:9, 21:9, 4K, kleines Fenster; Cockpit und ohne Cockpit). Nur synthetische Werte. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "ctrl_light_core.h"

static unsigned g_n, g_fail;

static void ck(int ok, const char *what)
{
    g_n++;
    if (!ok) {
        g_fail++;
        printf("FEHLER: %s\n", what);
    }
}

/* ------------------------------------------------------------------ Tabelle */
static void t_table(void)
{
    static const int kFiltered[] = { 4, 5, 6, 7, 8, 9, 10, 11, 12, 17, 18, 19, 20, 21, 25, 26, 27, 28, 29, 30,
                                     31, 32, 33, 34, 35, 36, 37 };
    int i, j, n = cl_lamp_count();
    ck(n == 11, "Tabelle: 11 Lampen (Eject, Brand, Rakete, Nachladen, Haupt-/Nebenwaffe, Tank, Waschen, Start 3)");
    for (i = 0; i < n; i++) {
        const cl_lamp_t *l = cl_lamp_at(i);
        ck(l && l->slot >= 0 && l->slot <= 24, "Tabelle: Lampe 0..24");
        ck(l && l->bi == l->slot + 3, "Tabelle: bi = LED + 3 (Tasten-LEDs 0..24 = bi3..27)");
        ck(l && (l->games & CL_GAME_SB) && (l->games & CL_GAME_LOC), "Tabelle: beide Spiele");
        ck(l && strncmp(l->ev_key, "ovl.cl_ev_", 10) == 0 && strncmp(l->bt_key, "ovl.cl_bt_", 10) == 0,
           "Tabelle: Sprachschluessel");
        for (j = i + 1; j < n; j++) ck(cl_lamp_at(j)->slot != l->slot && cl_lamp_at(j)->prio != l->prio,
                                       "Tabelle: Lampe/Prioritaet eindeutig");
        ck(cl_lamp_find(l->slot, CL_GAME_SB) == l && cl_lamp_find(l->slot, CL_GAME_LOC) == l, "Tabelle: finden");
    }
    for (i = 0; i < (int)(sizeof kFiltered / sizeof kFiltered[0]); i++)
        ck(cl_lamp_find(kFiltered[i], CL_GAME_SB | CL_GAME_LOC) == NULL,
           "Filter: Status-/Gang-/Comm-/Sonderlampen nicht in der Tabelle");
    ck(cl_lamp_find(0, CL_GAME_SB)->prio > cl_lamp_find(14, CL_GAME_SB)->prio &&
       cl_lamp_find(14, CL_GAME_SB)->prio > cl_lamp_find(15, CL_GAME_SB)->prio &&
       cl_lamp_find(15, CL_GAME_SB)->prio > cl_lamp_find(24, CL_GAME_SB)->prio &&
       cl_lamp_find(24, CL_GAME_SB)->prio > cl_lamp_find(13, CL_GAME_SB)->prio &&
       cl_lamp_find(13, CL_GAME_SB)->prio > cl_lamp_find(1, CL_GAME_SB)->prio,
       "Vorrang: Eject > Brand > Rakete > Nachladen > Waschen > Startsequenz");
    ck(cl_lamp_find(14, CL_GAME_SB)->tone == CL_TONE_ALERT && cl_lamp_find(24, CL_GAME_SB)->tone == CL_TONE_WARN &&
       cl_lamp_find(2, CL_GAME_SB)->tone == CL_TONE_START, "Farbe: rot / bernstein / gruen");
}

/* ------------------------------------------------------------------ Filter, Entprellen, Vorrang */
/* Messpunkt: Lampen in on[] pulsieren (Modus 3, Helligkeit laeuft), weitere Modi aus extra. */
static void smp_set(cl_sample_t *s, uint32_t t, const int *on, int non, int ctx)
{
    int k, lvl = (int)((t / 33u) % 16u);
    memset(s, 0, sizeof *s);
    s->ctx_ok = ctx;
    s->lvl_ok = 1;
    lvl = lvl < 8 ? lvl * 2 : (15 - lvl) * 2;
    for (k = 0; k < non; k++) {
        s->mode[on[k]] = CL_MODE_PULSE;
        s->lvl[on[k]] = (uint8_t)(lvl > 15 ? 15 : lvl);
    }
}

/* Lauf ueber [t0, t1) in 33-ms-Schritten (Spiel-Tick); zaehlt Wechsel der Anzeige. */
static int run(cl_state_t *s, uint32_t t0, uint32_t t1, const int *on, int non, int ctx, int *changes, unsigned game)
{
    uint32_t t;
    int r = -2;
    for (t = t0; t < t1; t += 33u) {
        cl_sample_t m;
        int c;
        smp_set(&m, t, on, non, ctx);
        c = cl_step(s, &m, t, game);
        if (changes && r != -2 && c != r) (*changes)++;
        r = c;
    }
    return r;
}

static void t_filter(void)
{
    cl_state_t s;
    cl_sample_t m;
    uint32_t t;
    int k, r = -1;
    /* Hintergrund: Statuslampen Modus 1 (FSS, Override, Night Scope) mit laufender Helligkeit, Gang-LED */
    cl_reset(&s);
    for (t = 1000; t < 4000; t += 33u) {
        memset(&m, 0, sizeof m);
        m.ctx_ok = 1;
        m.lvl_ok = 1;
        m.mode[10] = 1; m.mode[17] = 1; m.mode[18] = 1;
        m.lvl[10] = (uint8_t)((t / 33u) & 15u);
        m.lvl[33] = 15;
        m.mode[33] = 0;
        r = cl_step(&s, &m, t, CL_GAME_SB);
        if (r >= 0) break;
    }
    ck(r == -1, "Filter: Statuslampen (Modus 1) und Gang-LED erscheinen nie");
    /* Tasten-Rueckmeldung: Modus 0, Helligkeit steigt beim Druecken (+4/Bild) und faellt */
    cl_reset(&s);
    for (t = 1000, r = -1; t < 3000; t += 33u) {
        memset(&m, 0, sizeof m);
        m.ctx_ok = 1;
        m.lvl_ok = 1;
        k = (int)((t - 1000) / 33u);
        m.lvl[14] = (uint8_t)(k < 4 ? k * 4 : k < 19 ? 15 - (k - 4) : 0);
        r = cl_step(&s, &m, t, CL_GAME_SB);
        if (r >= 0) break;
    }
    ck(r == -1, "Filter: gedrueckte Taste (Rueckmeldung, Modus 0) erscheint nicht");
    /* Modus 3 auf Comm (Funkruf) und F1: nicht in der Tabelle */
    cl_reset(&s);
    {
        const int on[] = { 25, 26, 19 };
        r = run(&s, 1000, 4000, on, 3, 1, NULL, CL_GAME_SB);
    }
    ck(r == -1, "Filter: Comm-/F1-Pulsieren (keine Pflichthandlung) erscheint nicht");
    /* Modus 3 stehen geblieben, LED-Manager laeuft nicht (Helligkeit steht) */
    cl_reset(&s);
    for (t = 1000, r = -1; t < 4000; t += 33u) {
        memset(&m, 0, sizeof m);
        m.ctx_ok = 1;
        m.lvl_ok = 1;
        m.mode[14] = CL_MODE_PULSE;
        m.lvl[14] = 9;
        r = cl_step(&s, &m, t, CL_GAME_SB);
        if (r >= 0) break;
    }
    ck(r == -1, "Filter: Modus 3 ohne laufende Helligkeit (Manager steht) erscheint nicht");
    /* Helligkeit nicht lesbar: Modus allein entscheidet */
    cl_reset(&s);
    for (t = 1000, r = -1; t < 1400; t += 33u) {
        memset(&m, 0, sizeof m);
        m.ctx_ok = 1;
        m.lvl_ok = 0;
        m.mode[14] = CL_MODE_PULSE;
        r = cl_step(&s, &m, t, CL_GAME_SB);
    }
    ck(r == 14, "Filter: ohne lesbare Helligkeit zeigt Modus 3 die Lampe");
    /* Spieler steuert nicht (Menue, Karte, Film, Wiedergabe) */
    cl_reset(&s);
    {
        const int on[] = { 14 };
        r = run(&s, 1000, 3000, on, 1, 0, NULL, CL_GAME_LOC);
    }
    ck(r == -1, "Filter: ausserhalb der Steuerung nichts");
}

static void t_debounce(void)
{
    cl_state_t s;
    const int fire[] = { 14 };
    int ch = 0, r;
    cl_reset(&s);
    r = run(&s, 1000, 1000 + 165, fire, 1, 1, NULL, CL_GAME_SB);
    ck(r == -1, "Entprellen: unter 200 ms Pulsieren noch nichts");
    r = run(&s, 1165, 1300, fire, 1, 1, NULL, CL_GAME_SB);
    ck(r == 14, "Entprellen: nach 200 ms Brand");
    /* Flackern: Lampe 100 ms aus, wieder an, mehrfach -> eine durchgehende Meldung */
    {
        uint32_t t = 1300;
        int k;
        for (k = 0; k < 6; k++) {
            r = run(&s, t, t + 400, fire, 1, 1, &ch, CL_GAME_SB);
            r = run(&s, t + 400, t + 500, fire, 0, 1, &ch, CL_GAME_SB);
            t += 500;
        }
        ck(r == 14 && ch == 0, "Entprellen: kurze Aussetzer (100 ms) -> kein Flackern");
        r = run(&s, t, t + 700, fire, 0, 1, NULL, CL_GAME_SB);
        ck(r == 14, "Entprellen: 700 ms nach dem Ende noch sichtbar");
        r = run(&s, t + 700, t + 900, fire, 0, 1, NULL, CL_GAME_SB);
        ck(r == -1, "Entprellen: nach 800 ms aus");
    }
    /* Mindestanzeige: sehr kurze Meldung (eben erschienen, dann aus) steht trotzdem 1,5 s */
    cl_reset(&s);
    r = run(&s, 5000, 5350, fire, 1, 1, NULL, CL_GAME_SB);
    ck(r == 14, "Mindestanzeige: Meldung eben erschienen");
    r = run(&s, 5350, 6150, fire, 0, 1, NULL, CL_GAME_SB);
    ck(r == 14, "Mindestanzeige: kurze Meldung steht weiter");
    r = run(&s, 6000, 7000, fire, 0, 1, NULL, CL_GAME_SB);
    ck(r == -1, "Mindestanzeige: danach aus");
    /* Steuerung endet (ESC-Menue) -> sofort weg, danach wieder Entprellen */
    cl_reset(&s);
    r = run(&s, 8000, 8400, fire, 1, 1, NULL, CL_GAME_SB);
    r = run(&s, 8400, 8434, fire, 1, 0, NULL, CL_GAME_SB);
    ck(r == -1, "Menue offen: sofort weg");
    r = run(&s, 8434, 8500, fire, 1, 1, NULL, CL_GAME_SB);
    ck(r == -1, "Menue zu: erst nach erneutem Entprellen");
    r = run(&s, 8500, 8700, fire, 1, 1, NULL, CL_GAME_SB);
    ck(r == 14, "Menue zu: dann wieder Brand");
}

static void t_prio(void)
{
    cl_state_t s;
    const int rel[] = { 24 }, relfire[] = { 24, 14 }, firewash[] = { 14, 13 }, all[] = { 24, 14, 15, 0 };
    int r;
    cl_reset(&s);
    r = run(&s, 1000, 2000, rel, 1, 1, NULL, CL_GAME_LOC);
    ck(r == 24, "Vorrang: Nachladen");
    r = run(&s, 2000, 2233, relfire, 2, 1, NULL, CL_GAME_LOC);
    ck(r == 14, "Vorrang: Brand loest Nachladen sofort ab (nach 200 ms Entprellen)");
    r = run(&s, 2233, 4000, firewash, 2, 1, NULL, CL_GAME_LOC);
    ck(r == 14, "Vorrang: Waschen (niedriger) verdraengt Brand nicht");
    r = run(&s, 4000, 4700, rel, 1, 1, NULL, CL_GAME_LOC);
    ck(r == 14, "Vorrang: Brand aus -> noch 800 ms gehalten");
    r = run(&s, 4700, 5100, rel, 1, 1, NULL, CL_GAME_LOC);
    ck(r == 24, "Vorrang: danach wieder Nachladen");
    r = run(&s, 5100, 5500, all, 4, 1, NULL, CL_GAME_LOC);
    ck(r == 0, "Vorrang: Eject vor allem");
    /* Startsequenz: Luke -> Zuendung -> Start nacheinander */
    cl_reset(&s);
    {
        const int h[] = { 1 }, ig[] = { 2 }, st[] = { 3 };
        r = run(&s, 1000, 3000, h, 1, 1, NULL, CL_GAME_SB);
        ck(r == 1, "Startsequenz: Luke");
        r = run(&s, 3000, 5000, ig, 1, 1, NULL, CL_GAME_SB);
        ck(r == 2, "Startsequenz: Zuendung (Luke aus)");
        r = run(&s, 5000, 7000, st, 1, 1, NULL, CL_GAME_SB);
        ck(r == 3, "Startsequenz: Start");
        r = run(&s, 7000, 9000, st, 0, 1, NULL, CL_GAME_SB);
        ck(r == -1, "Startsequenz: VT laeuft, nichts mehr");
    }
    ck(cl_level(&s, 3) >= 0 && cl_level(&s, 3) <= 15 && cl_level(&s, -1) == 0 && cl_level(&s, 99) == 0,
       "Helligkeit 0..15 fuer das Blinken");
}

/* ------------------------------------------------------------------ Tastentext */
static imap_bind_t bind1(imap_atom_kind_t k, int code, int cond)
{
    imap_bind_t b;
    memset(&b, 0, sizeof b);
    b.n = 1;
    b.alt[0].a.kind = k;
    b.alt[0].a.code = code;
    b.alt[0].cond = cond;
    return b;
}

static void add_alt(imap_bind_t *b, imap_atom_kind_t k, int code, imap_atom_kind_t k2, int code2, int chord)
{
    imap_chord_t *c = &b->alt[b->n++];
    memset(c, 0, sizeof *c);
    c->a.kind = k;
    c->a.code = code;
    if (chord) {
        c->chord = 1;
        c->b.kind = k2;
        c->b.code = code2;
    }
}

static int txt(const imap_bind_t *b, int dev, const wchar_t *want)
{
    wchar_t o[48];
    int r = cl_bind_text(b, dev, o, 48, NULL);
    if (!want) return r == 0 && o[0] == 0;
    if (!r || wcscmp(o, want) != 0) {
        printf("  Tastentext: '%ls' statt '%ls'\n", o, want);
        return 0;
    }
    return 1;
}

static void t_keys(void)
{
    imap_bind_t b, e;
    memset(&e, 0, sizeof e);
    /* Brand: Tastatur P + Pad L3 (wie Profil xbox_pad_default bi17) */
    b = bind1(IMAP_A_KEY, 'P', 0);
    add_alt(&b, IMAP_A_PADBTN, IMAP_PAD_L3, 0, 0, 0);
    ck(txt(&b, CL_DEV_KBM, L"P"), "Taste: Tastatur P");
    ck(txt(&b, CL_DEV_PAD, L"LS"), "Taste: Pad LS (zuletzt Pad benutzt)");
    ck(txt(&b, CL_DEV_JOY, L"P"), "Taste: Joystick ohne eigene Belegung -> erste lesbare");
    ck(txt(&b, CL_DEV_SBC, NULL), "Taste: Original-Controller -> leer (Taste leuchtet selbst)");
    /* Eject: Shift+Entf und Pad Back+Y (Akkorde) */
    b = bind1(IMAP_A_KEY, VK_SHIFT, 0);
    b.alt[0].chord = 1;
    b.alt[0].b.kind = IMAP_A_KEY;
    b.alt[0].b.code = VK_DELETE;
    add_alt(&b, IMAP_A_PADBTN, IMAP_PAD_BACK, IMAP_A_PADBTN, IMAP_PAD_Y, 1);
    ck(txt(&b, CL_DEV_KBM, L"Shift+Del"), "Taste: Akkord Shift+Del");
    ck(txt(&b, CL_DEV_PAD, L"Back+Y"), "Taste: Pad-Akkord Back+Y");
    b = bind1(IMAP_A_KEY, VK_DELETE, 0);
    b.alt[0].chord = 1;
    b.alt[0].b.kind = IMAP_A_KEY;
    b.alt[0].b.code = VK_SHIFT;
    ck(txt(&b, CL_DEV_KBM, L"Shift+Del"), "Taste: Del+Shift -> Shift+Del");
    /* Magazin: Pad LB+RB, Tastatur R */
    b = bind1(IMAP_A_PADBTN, IMAP_PAD_LB, 0);
    b.alt[0].chord = 1;
    b.alt[0].b.kind = IMAP_A_PADBTN;
    b.alt[0].b.code = IMAP_PAD_RB;
    add_alt(&b, IMAP_A_KEY, 'R', 0, 0, 0);
    ck(txt(&b, CL_DEV_KBM, L"R"), "Taste: Tastatur bevorzugt, obwohl Pad zuerst steht");
    ck(txt(&b, CL_DEV_PAD, L"LB+RB"), "Taste: Pad LB+RB");
    /* Maus, Rad, D-Pad, Trigger, Umschalt-Bedingung, Sondertasten */
    ck(txt((b = bind1(IMAP_A_MOUSEBTN, 0, 0), &b), CL_DEV_KBM, L"Mouse L"), "Taste: Maus links");
    ck(txt((b = bind1(IMAP_A_MOUSEBTN, 6, 0), &b), CL_DEV_KBM, L"Wheel \x2193"), "Taste: Mausrad runter");
    ck(txt((b = bind1(IMAP_A_PADDPAD, IMAP_PAD_DU, 0), &b), CL_DEV_PAD, L"D-Pad \x2191"), "Taste: D-Pad hoch");
    ck(txt((b = bind1(IMAP_A_PADTRIG, 1, 0), &b), CL_DEV_PAD, L"RT"), "Taste: Trigger RT");
    ck(txt((b = bind1(IMAP_A_KEY, VK_LEFT, 1), &b), CL_DEV_KBM, L"Shift+\x2190"), "Taste: nur mit Umschalt");
    ck(txt((b = bind1(IMAP_A_KEY, VK_LEFT, 2), &b), CL_DEV_KBM, L"\x2190"), "Taste: ohne Umschalt (kein Zusatz)");
    ck(txt((b = bind1(IMAP_A_KEY, VK_PRIOR, 0), &b), CL_DEV_KBM, L"PgUp"), "Taste: PgUp");
    ck(txt((b = bind1(IMAP_A_KEY, VK_END, 0), &b), CL_DEV_KBM, L"End"), "Taste: End");
    ck(txt((b = bind1(IMAP_A_KEY, VK_F4, 0), &b), CL_DEV_KBM, L"F4"), "Taste: F4");
    ck(txt((b = bind1(IMAP_A_KEY, VK_BACK, 0), &b), CL_DEV_KBM, L"Backspace"), "Taste: Backspace");
    ck(txt((b = bind1(IMAP_A_KEY, VK_NUMPAD7, 0), &b), CL_DEV_KBM, L"Num7"), "Taste: Ziffernblock");
    /* Joystick: Taste, POV, Achsen-Zone */
    ck(txt((b = bind1(IMAP_A_JOY, IMAP_JOY_CODE(0, 0, 4, 0, 0), 0), &b), CL_DEV_JOY, L"Joy B5"), "Taste: Joystick B5");
    ck(txt((b = bind1(IMAP_A_JOY, IMAP_JOY_CODE(1, 1, 0, 0, 0), 0), &b), CL_DEV_JOY, L"Joy2 POV1 \x2191"),
       "Taste: Joystick 2 POV hoch");
    ck(txt((b = bind1(IMAP_A_JOY, IMAP_JOY_CODE(0, 2, 2, 0, 50), 0), &b), CL_DEV_JOY, L"Joy Axis 3"),
       "Taste: Joystick-Achsen-Zone");
    /* Unbelegt / nur Replay-Virtuals / nur Original-Controller-Quelle */
    ck(txt(&e, CL_DEV_KBM, NULL), "Taste: unbelegt -> 0");
    ck(txt((b = bind1(IMAP_A_KEY, 300, 0), &b), CL_DEV_KBM, NULL), "Taste: nur Replay-Virtual -> unbelegt");
    ck(txt((b = bind1(IMAP_A_SBC, 17, 0), &b), CL_DEV_KBM, NULL), "Taste: nur SBC-Quelle -> fuer Tastatur unbelegt");
    {
        imap_atom_t a;
        a.kind = IMAP_A_SBC; a.code = 3;
        ck(cl_atom_dev(&a) == CL_DEV_SBC, "Geraet: SBC-Quelle");
        a.kind = IMAP_A_MOUSEBTN; a.code = 2;
        ck(cl_atom_dev(&a) == CL_DEV_KBM, "Geraet: Maus zaehlt zu Tastatur/Maus");
    }
    {
        wchar_t small[4];
        b = bind1(IMAP_A_KEY, VK_BACK, 0);
        ck(cl_bind_text(&b, CL_DEV_KBM, small, 4, NULL) == 1 && wcslen(small) == 3, "Taste: kurzer Puffer abgeschnitten");
    }
}

/* ------------------------------------------------------------------ Platz */
typedef struct {
    const char *name;
    int sw, sh;
    cl_rect box;
    unsigned game;
} layout_t;

static float scale_for(int bh)
{
    float f = (float)bh / 540.0f, fmax = CL_H_MAX * (float)bh / 20.5f;
    if (f < 1.0f) f = 1.0f;
    return f > fmax ? fmax : f;
}

static void t_place(void)
{
    static const layout_t kL[] = {
        { "SB 4:3 960x720", 960, 720, { 0, 0, 960, 720 }, CL_GAME_SB },
        { "SB 4:3 im 16:9-Fenster 1280x720 (Balken)", 1280, 720, { 160, 0, 960, 720 }, CL_GAME_SB },
        { "SB 4:3 im 21:9 3440x1440", 3440, 1440, { 760, 0, 1920, 1440 }, CL_GAME_SB },
        { "SB 4:3 4K 3840x2160", 3840, 2160, { 480, 0, 2880, 2160 }, CL_GAME_SB },
        { "SB 4:3 klein 640x480", 640, 480, { 0, 0, 640, 480 }, CL_GAME_SB },
        { "SB 4:3 sehr klein 400x300", 400, 300, { 0, 0, 400, 300 }, CL_GAME_SB },
        { "SB 4:3 im 4:3-Fenster mit Balken oben/unten 1024x900", 1024, 900, { 0, 66, 1024, 768 }, CL_GAME_SB },
        { "LoC 16:9 1280x720", 1280, 720, { 0, 0, 1280, 720 }, CL_GAME_LOC },
        { "LoC 16:9 im 21:9 3440x1440", 3440, 1440, { 440, 0, 2560, 1440 }, CL_GAME_LOC },
        { "LoC 4:3 im 16:9-Fenster 1920x1080", 1920, 1080, { 240, 0, 1440, 1080 }, CL_GAME_LOC },
        { "LoC 16:9 4K", 3840, 2160, { 0, 0, 3840, 2160 }, CL_GAME_LOC },
    };
    int i, ctx;
    char msg[160];
    for (i = 0; i < (int)(sizeof kL / sizeof kL[0]); i++) {
        const layout_t *L = &kL[i];
        float f = scale_for(L->box.h);
        int h = (int)(20.0f * f + 0.5f), wmax = cl_max_w(&L->box), widths[3], k;
        widths[0] = (int)(90.0f * f);           /* kurze Meldung ("FIRE  P") */
        widths[1] = (int)(150.0f * f);          /* typisch ("MAIN WEAPON EMPTY  PgUp") */
        widths[2] = wmax;                       /* breiteste erlaubte */
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "Platz %s: Breite hoechstens 0,38 H", L->name);
        ck(wmax <= (int)(CL_W_MAX * (float)L->box.h + 0.5f) && wmax > 0, msg);
        for (k = 0; k < 3; k++) {
            cl_rect o;
            int w = widths[k] > wmax ? wmax : widths[k];
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "Platz %s (Breite %d): passt", L->name, w);
            ck(cl_place(&L->box, L->sw, L->sh, w, h, &o) == 1, msg);
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "Platz %s (Breite %d): im Spielbild, unten mittig", L->name, w);
            ck(o.x >= L->box.x && o.x + o.w <= L->box.x + L->box.w && o.y + o.h <= L->box.y + L->box.h &&
               abs((o.x + o.w / 2) - (L->box.x + L->box.w / 2)) <= 1 &&
               o.y + o.h >= L->box.y + (int)(0.985f * (float)L->box.h), msg);
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "Platz %s (Breite %d): unter dem Untermonitor-Bild (0,932 H)",
                        L->name, w);
            ck(o.y >= L->box.y + (int)(0.932f * (float)L->box.h + 0.5f), msg);
            for (ctx = CL_CTX_COCKPIT; ctx <= CL_CTX_VIEW; ctx++) {
                cl_rect z[8];
                int nz = cl_zones(&L->box, ctx, L->game, z, 8), j;
                long hit = 0;
                for (j = 0; j < nz; j++) hit += cl_overlap(&o, &z[j]);
                _snprintf_s(msg, sizeof msg, _TRUNCATE, "Platz %s (Breite %d, %s): nie ueber Monitorbild/Zielkreuz/HUD",
                            L->name, w, ctx == CL_CTX_COCKPIT ? "Cockpit" : "ohne Cockpit");
                ck(nz >= 2 && hit == 0, msg);
            }
        }
        {
            cl_rect o;
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "Platz %s: zu breit / zu hoch -> abgelehnt", L->name);
            ck(cl_place(&L->box, L->sw, L->sh, wmax + 1, h, &o) == 0 &&
               cl_place(&L->box, L->sw, L->sh, 40, (int)(0.06f * (float)L->box.h) + 2, &o) == 0, msg);
        }
    }
    {
        cl_rect b = { 0, 0, 60, 40 }, o;
        ck(cl_place(&b, 60, 40, 20, 4, &o) == 0, "Platz: winziges Fenster -> abgelehnt");
    }
    {
        cl_rect a = { 0, 0, 10, 10 }, b = { 5, 5, 10, 10 }, c = { 10, 0, 5, 5 };
        ck(cl_overlap(&a, &b) == 25 && cl_overlap(&a, &c) == 0, "Ueberdeckung");
    }
}

int main(void)
{
    t_table();
    t_filter();
    t_debounce();
    t_prio();
    t_keys();
    t_place();
    printf("ctrl_light_selftest: %u Pruefungen, %u Fehler -> %s\n", g_n, g_fail, g_fail ? "FEHLER" : "OK");
    return g_fail ? 1 : 0;
}
