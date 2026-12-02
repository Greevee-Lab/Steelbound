/* overlay_theme_tab.h - W573 LAUNCHER-TIDY: Farb- und Schriftwerte der Overlay-Skins (W564) und Farbschemata (W564b)
 * als reine Daten, gemeinsam fuer den Client (overlay_theme.c) und die Vorschau im Launcher (Seite Interface).
 * Werte nur hier aendern (vorher in overlay_theme.c). Braucht overlay_style.h (ovs_theme_t, OVS_SKIN_*, OVS_GF_NAME_*). */
#ifndef OVERLAY_THEME_TAB_H
#define OVERLAY_THEME_TAB_H

/* Schriftrollen (Reihenfolge ovs_face: MONO, COND, UI, SEGOE, ICON, MENU) */
#define F_CONSOLAS { L"Consolas", NULL, 0, FIXED_PITCH | FF_MODERN, 0, 0 }
#define F_COND     { L"Bahnschrift SemiCondensed", NULL, 0, VARIABLE_PITCH | FF_SWISS, 0, 0 }
#define F_BAHN     { L"Bahnschrift", NULL, 0, VARIABLE_PITCH | FF_SWISS, 0, 0 }
#define F_SEGOE    { L"Segoe UI", NULL, 0, VARIABLE_PITCH | FF_SWISS, 0, 0 }
#define F_ICON     { L"Segoe Fluent Icons", NULL, 0, DEFAULT_PITCH, 0, 0 }
/* Spielschriften (Ersatz, falls nicht von der Disc lesbar: ovs_face_resolve) */
#define F_SBG      { OVS_GF_NAME_SB, NULL, 0, VARIABLE_PITCH | FF_SWISS, FW_NORMAL, FW_NORMAL }
#define F_LOC      { OVS_GF_NAME_LOC_BODY, OVS_GF_NAME_LOC_HEAD, FW_SEMIBOLD, VARIABLE_PITCH | FF_SWISS, FW_NORMAL, FW_BOLD }
#define F_LOC_CHAT { L"Segoe UI", OVS_GF_NAME_LOC_HEAD, FW_BOLD, VARIABLE_PITCH | FF_SWISS, 0, FW_BOLD }
/* W612 SKIN-AUTHENTIC (Stil "Original game"): Menueschriften wie im Spiel - SB Beschreibungszeilen ARI16, LoC Menuezeilen
 * und Tastenhilfe aus dem Zeichensatz in TEXTURE.bin (Kopfzeilen bleiben "Reporter"). Rolle 7 = OVS_FACE_HELP. */
#define F_SB16     { OVS_GF_NAME_SB16, NULL, 0, VARIABLE_PITCH | FF_SWISS, FW_NORMAL, FW_NORMAL }
#define F_LOCM     { OVS_GF_NAME_LOC_MENU, OVS_GF_NAME_LOC_HEAD, FW_SEMIBOLD, VARIABLE_PITCH | FF_SWISS, FW_NORMAL, FW_BOLD }
#define F_LOCS     { OVS_GF_NAME_LOC_SMALL, NULL, 0, VARIABLE_PITCH | FF_SWISS, FW_NORMAL, FW_NORMAL }

/* Pfeile: ESC-Werte "<- Wert ->" und Klappzeile; die LoC-Textschrift (JIS) hat keine U+25C4/25BA, aber U+2190/2192/25BC */
#define AR_STD L"\x25C4", L"\x25BA", L"\x25BC"
#define AR_JIS L"\x2190", L"\x2192", L"\x25BC"

/* ------------------------------------------------------------------ Chromatic (gruen) */
static const ovs_theme_t kChroma = {
    "chroma",
    /* SB-UI: bg, txt, dim, line, head, head_txt, title, sel, mark, seltxt, bracket, graph, accent, warn, rec, rec_bg */
    RGB(4, 22, 11), RGB(140, 255, 150), RGB(58, 120, 68), RGB(80, 200, 100), RGB(70, 190, 88), RGB(4, 22, 11),
    RGB(70, 190, 88), RGB(24, 84, 40), RGB(140, 255, 150), RGB(140, 255, 150), RGB(140, 255, 150), RGB(2, 14, 7),
    RGB(255, 196, 92), RGB(255, 176, 64), RGB(255, 100, 100), RGB(24, 8, 8),
    0.88f, 0.86f, 1,
    /* LoC-Panel: ok, mid, bad, text, dim, panel, accent, tab, tab_act, tab_hot, tab_txt, tab_off, tab_sel, info,
     * sim_bg, arcade_bg, tag_txt, sys, comp, rule, headbar, headtxt */
    0x78DC8Cu, 0xFFD21Eu, 0xFFA028u, 0x8CFF96u, 0x5EB46Au, 0x04160Bu, 0x50C864u, 0x08200Fu, 0x18542Au, 0x2A7A3Cu,
    0x6EC27Au, 0x3A6A42u, 0xC8FFD0u, 0x8CC8FFu, 0x3C6E9Bu, 0xD2780Fu, 0xFFFFFFu, 0x9ADCA4u, 0xFFDEA0u, 0x3A7A46u,
    0x46BE58u, 0x04160Bu,
    0.92f, 0.88f, 0.66f, 0.9f, 1,
    { F_CONSOLAS, F_COND, F_BAHN, F_SEGOE, F_ICON, F_CONSOLAS },
    AR_STD,
};

/* ------------------------------------------------------------------ Steelbound (Standard) */
static const ovs_theme_t kSteelbound = {
    "steelbound",
    RGB(8, 12, 16), RGB(230, 230, 230), RGB(128, 136, 144), RGB(58, 66, 76), RGB(22, 28, 36), RGB(255, 196, 92),
    RGB(255, 196, 92), RGB(58, 42, 18), RGB(255, 196, 92), RGB(255, 242, 220), RGB(255, 196, 92), RGB(2, 4, 6),
    RGB(255, 196, 92), RGB(255, 176, 64), RGB(255, 100, 100), RGB(24, 8, 8),
    0.88f, 1.0f, 2,
    0x78DC8Cu, 0xFFD21Eu, 0xFFA028u, 0xE6E6E6u, 0xC8C8C8u, 0x080C10u, 0xFFC45Cu, 0x10161Cu, 0x3A2A12u, 0x6A4818u,
    0xA8AEB4u, 0x60666Cu, 0xFFF2DCu, 0x8CC8FFu, 0x3C6E9Bu, 0xD2780Fu, 0xFFFFFFu, 0xC4CED4u, 0xFFDEA0u, 0x6A7480u,
    0x161C24u, 0xFFC45Cu,
    0.92f, 0.88f, 0.66f, 0.9f, 0,
    { F_CONSOLAS, F_COND, F_BAHN, F_SEGOE, F_ICON, F_SEGOE }, /* ESC/Toast: Segoe UI (wie der Launcher; hat Pfeile/Symbole) */
    AR_STD,
};

/* ------------------------------------------------------------------ Original game: SB-Menues
 * W612 vermessen (Golden menue-piloten/-campaign, 4:3-Box): Hintergrund schwarz, Auswahl Lavendel (112,112,255), andere
 * Eintraege dunkelgrau, Titelkasten Rahmen (60,60,60) mit grauem Quadrat (117) und Text (170), Tastenhilfe (162),
 * Eintragsfeld diagonaler Verlauf schwarz -> (66,66,66) mit hellerer Kante rechts/unten. */
static const ovs_theme_t kSbSb = {
    "sb-sb",
    RGB(2, 2, 3), RGB(170, 170, 172), RGB(104, 104, 108), RGB(66, 66, 68), RGB(44, 44, 52), RGB(236, 236, 240),
    RGB(112, 112, 255), RGB(28, 28, 72), RGB(112, 112, 255), RGB(112, 112, 255), RGB(117, 117, 117), RGB(2, 2, 4),
    RGB(112, 112, 255), RGB(255, 176, 64), RGB(255, 100, 100), RGB(24, 8, 8),
    0.94f, 1.0f, 0, /* Spielmenues stehen auf Schwarz: fast deckend */
    0x78DC8Cu, 0xFFD21Eu, 0xFFA028u, 0xCECED4u, 0x86868Eu, 0x060608u, 0x9696FFu, 0x101014u, 0x1C1C48u, 0x2E2E78u,
    0x9A9AA2u, 0x55555Cu, 0xD8D8FFu, 0x9696FFu, 0x3C6E9Bu, 0xD2780Fu, 0xFFFFFFu, 0xB4B4BCu, 0xFFDEA0u, 0x48484Fu,
    0x2C2C34u, 0xECECF0u,
    0.92f, 0.86f, 0.66f, 0.9f, 1,
    { F_SBG, F_SBG, F_SBG, F_SBG, F_ICON, F_SBG, F_SB16 },
    AR_STD,
    1, /* W612: Zeichenweg SB-Menues */
};

/* ------------------------------------------------------------------ Original game: LoC-Menues
 * W612 vermessen (MatchMaking-Menue 640x480, W482): Rahmen hellgelb 1 px, Titelbalken (182,154,29) mit schwarzer
 * "Reporter"-Schrift, Zeilenfelder dunkelblau (18,20,40), Auswahl orange umrandet (blinkt), Text gelb (232,218,128) bzw.
 * gedimmt, Tastenhilfe hell (210,210,214) mit Pad-Symbolen, Fusszeile schwarz mit grauem Text (204), Hintergrund
 * Streifenrauschen (TEXTURE.bin) abgedunkelt. Menue- und Hilfeschrift aus dem Zeichensatz der Disc. */
static const ovs_theme_t kSbLoc = {
    "sb-loc",
    RGB(10, 11, 16), RGB(222, 206, 150), RGB(130, 120, 90), RGB(240, 222, 150), RGB(182, 154, 29), RGB(6, 5, 0),
    RGB(226, 190, 64), RGB(18, 20, 40), RGB(232, 138, 72), RGB(232, 218, 128), RGB(240, 222, 150), RGB(2, 2, 6),
    RGB(232, 146, 84), RGB(255, 150, 60), RGB(255, 100, 100), RGB(24, 8, 8),
    0.94f, 1.0f, 0,
    0x78DC8Cu, 0xFFD21Eu, 0xFFA028u, 0xE2DAB8u, 0xA09A84u, 0x0A0B10u, 0xF0DE96u, 0x12121Eu, 0x121428u, 0x4A3C10u,
    0xB4AA8Au, 0x5C5848u, 0xFFEEB4u, 0x8CC8FFu, 0x3C6E9Bu, 0xD2780Fu, 0xFFFFFFu, 0xC8C0A0u, 0xFFDEA0u, 0x6A5E2Au,
    0xB69A1Du, 0x060500u,
    0.92f, 0.86f, 0.66f, 0.9f, 1,
    { F_LOC, F_LOCM, F_LOC, F_LOC_CHAT, F_ICON, F_LOCM, F_LOCS },
    AR_STD, /* W612: Dreiecke aus dem Zeichensatz der Disc (vorher AR_JIS) */
    2, /* W612: Zeichenweg LoC-Menues */
};

/* ------------------------------------------------------------------ Farbschemata (W564b)
 * Fraktionsfarben aus der LoC-XBE (gemessen 28.11., `loc.xbe` World-Disc):
 *  - FUN_00121E80(s) setzt den Menue-Palettenzeiger [0x726768] = 0x27DD30 + s * 0x80 (einziger Schreiber); je Schema
 *    zwei Paletten zu 16 Farben (ARGB), Farbe [0] = Titelbalken/Rahmen, [4] = Auswahlrahmen.
 *  - FUN_001234F0(Pilot) waehlt s aus dem Fraktionsbyte Pilot+0x3B: 0 -> 1, 1 -> 2, 2 -> 3, 3 -> 4, 4 bzw. kein Pilot
 *    (Pilot+0x28 == 0) -> 0.
 *  - Fraktionsnamen-Tabelle 0x27519C (Ergebnisbild): 0 = "Hai Shi Dao Forces", 1 = "Pacific Rim Forces",
 *    2 = "Right Brothers". Laufbelege W491/W499: HSD-Pilot -> rot-orange, PRF-Pilot -> tuerkis.
 *  => Schema 1 HSD F07850 / A050FA, 2 PRF 42CBE8 / 78FA78, 3 RB 7CCE97 / EC8517, 4 JAR F9D01E / F36D1C (gelbe Menues
 *     in System Link/Free Mission), 0 neutral C0B0CC / A480FF (lavendel, ohne Pilot).
 * Wert overlay_scheme: 0 Default (Farben des Skins), 1 PRF, 2 HSD, 3 RB, 4 JAR, 5 Auto (LoC: Palette, die das Spiel
 * gerade nutzt; neutral bzw. SB -> Default). Das Schema tauscht nur Akzentfarben; Status-/Markenfarben bleiben. */
typedef struct {
    unsigned main, sel;
    const char *id;
} ovs_scheme_def;
static const ovs_scheme_def kScheme[5] = { /* Index = Spielschema s (FUN_00121E80) */
    { 0xC0B0CCu, 0xA480FFu, "neutral" }, { 0xF07850u, 0xA050FAu, "hsd" }, { 0x42CBE8u, 0x78FA78u, "prf" },
    { 0x7CCE97u, 0xEC8517u, "rb" },      { 0xF9D01Eu, 0xF36D1Cu, "jar" },
};

static unsigned c_mix(unsigned a, unsigned b, float t) /* 0xRRGGBB: a*(1-t) + b*t */
{
    unsigned r = 0, k;
    for (k = 0; k < 24; k += 8) {
        float x = (float)((a >> k) & 255u) * (1.0f - t) + (float)((b >> k) & 255u) * t;
        r |= (unsigned)(x + 0.5f) << k;
    }
    return r;
}
static unsigned c_mul(unsigned a, float t) { return c_mix(0, a, t); }
static unsigned c_norm(unsigned a) /* hellster Kanal auf 255 (Farbton fuer den Terminal-Look) */
{
    unsigned m = a & 255u, k;
    for (k = 8; k < 24; k += 8) if (((a >> k) & 255u) > m) m = (a >> k) & 255u;
    return m ? c_mul(a, 255.0f / (float)m) : a;
}
#define CR(rgb) OVS_CREF(rgb)

/* Abgeleiteter Skin: Akzente von b durch Schema sd ersetzen */
static void scheme_apply(ovs_theme_t *t, const ovs_theme_t *b, const ovs_scheme_def *sd, int sk)
{
    unsigned M = sd->main, S = sd->sel, P = b->rgb_panel;
    *t = *b;
    t->id = sd->id;
    if (sk == OVS_SKIN_CHROMA) { /* Terminal in der Fraktionsfarbe (Helligkeiten wie das Gruen) */
        unsigned N = c_norm(M), bg = c_mul(N, 0.086f), txt = c_mix(N, 0xFFFFFFu, 0.45f);
        t->c_bg = CR(bg); t->c_txt = CR(txt); t->c_dim = CR(c_mul(N, 0.47f)); t->c_line = CR(c_mul(N, 0.78f));
        t->c_head = CR(c_mul(N, 0.74f)); t->c_head_txt = t->c_bg; t->c_title = t->c_head; t->c_sel = CR(c_mul(N, 0.33f));
        t->c_mark = t->c_txt; t->c_seltxt = t->c_txt; t->c_bracket = t->c_txt; t->c_graph = CR(c_mul(N, 0.055f));
        t->rgb_text = txt; t->rgb_dim = c_mul(N, 0.66f); t->rgb_panel = bg; t->rgb_accent = c_mul(N, 0.78f);
        t->rgb_tab = c_mul(N, 0.13f); t->rgb_tab_act = c_mul(N, 0.33f); t->rgb_tab_hot = c_mul(N, 0.48f);
        t->rgb_tab_txt = c_mul(N, 0.76f); t->rgb_tab_off = c_mul(N, 0.42f); t->rgb_tab_sel = c_mix(N, 0xFFFFFFu, 0.78f);
        t->rgb_sys = c_mix(N, 0xFFFFFFu, 0.62f); t->rgb_rule = c_mul(N, 0.48f); t->rgb_headbar = c_mul(N, 0.74f);
        t->rgb_headtxt = bg;
    } else if (sk == OVS_SKIN_SB) { /* Spielmenues: Titelbalken = Farbe x 0,71 (so zeichnet das Spiel), Auswahlrahmen [4] */
        unsigned head = c_mul(M, 0.71f);
        t->c_head = CR(head); t->c_line = CR(c_mul(M, 0.78f)); t->c_bracket = t->c_line; t->c_title = CR(M);
        if (b->authentic == 2) { /* W612: Rahmen der LoC-Menues heller als der Balken (Messung MatchMaking-Menue) */
            t->c_line = CR(c_mix(M, 0xFFFFFFu, 0.45f)); t->c_bracket = t->c_line;
        }
        t->c_mark = CR(S); t->c_seltxt = CR(c_mix(M, 0xFFFFFFu, 0.35f)); t->c_accent = CR(M);
        t->rgb_accent = M; t->rgb_headbar = head; t->rgb_tab_act = c_mix(M, P, 0.75f); t->rgb_tab_hot = c_mix(M, P, 0.55f);
        t->rgb_tab_sel = c_mix(M, 0xFFFFFFu, 0.6f); t->rgb_rule = c_mul(M, 0.45f); t->rgb_info = c_mix(M, 0xFFFFFFu, 0.3f);
    } else { /* Steelbound: dunkel bleibt, Akzent = Fraktionsfarbe */
        t->c_head_txt = CR(M); t->c_title = CR(M); t->c_mark = CR(M); t->c_bracket = CR(M); t->c_accent = CR(M);
        t->c_sel = CR(c_mix(M, b->rgb_panel, 0.78f)); t->c_seltxt = CR(c_mix(M, 0xFFFFFFu, 0.7f));
        t->rgb_accent = M; t->rgb_tab_act = c_mix(M, P, 0.78f); t->rgb_tab_hot = c_mix(M, P, 0.6f);
        t->rgb_tab_sel = c_mix(M, 0xFFFFFFu, 0.75f); t->rgb_comp = c_mix(M, 0xFFFFFFu, 0.5f);
    }
}

/* Auswahl overlay_scheme 0..4 (Default, PRF, HSD, RB, JAR) -> Spielschema (Index in kScheme); 5 Auto loest der Client auf */
#define OVS_TAB_SCHEME_MAP { 0, 2, 1, 3, 4 }

#endif
