/* launcher_gui_test_w666.c - W666 SB-EXTRAS: GUI-Selbsttest (Fall 74x). Laeuft im offenen Test-Fenster (ausserhalb des
 * Bildschirms, ohne Fokus), nur Fixtures im TEMP-Ordner (keine Spieldaten, keine Eingaben, nie die echte user.cfg).
 * Prueft die Seite Extras:
 *  1 Navigation: Extras nur bei Steel Battalion sichtbar (vor Advanced, Strg+Tab Music -> Extras -> Advanced, ohne Luecke),
 *    bei LoC weder Leistenpunkt noch Elemente, show_page(P_EXTRAS) landet dort nicht auf Extras; Seitenname "extras".
 *  2 Speichern/Lesen: alle 4 Looks x Wireframe x Flimmern ueber Oberflaeche -> Datei -> Oberflaeche; in der Datei nie
 *    fx_vaporwave=1 zusammen mit fx_retro>0; Flimmern nur beim Look PS2 frei. W681: Look nur ueber Kachel bzw. Optionsfeld
 *    (beide Wege), immer genau ein Optionsfeld gewaehlt.
 *  3 ESC <-> Launcher: Werte, wie sie ESC > Extras schreibt (Zeilen ersetzen bzw. unter [render] anhaengen), uebernimmt
 *    der Launcher wie nach dem Spielende (lcfg_merge_external) und zeigt sie; widerspruechliche Datei (beide gesetzt) liest
 *    er wie der Client (fx_retro hat Vorrang). Experimental: Gruppe Effekte, Warnsymbol auf Extras statt Grafik, "Back to
 *    original" setzt alle vier Schluessel zurueck.
 *  4 Layout EN/DE (W681: auch grosse Schrift): keine Auswahlliste auf der Seite, Texte der Optionsfelder (Titel + Hilfe),
 *    Schalter, Hinweis und Kartentitel passen, Kacheln/Leiste in der Karte, Karte endet vor der Fusszeile (Ueberlappung
 *    aller Seiten prueft 74o).
 *  5 Vorschau (W681: eigene Testszene mit HUD-Linien, keine Spielbilder): Game Boy 15-Bit-Farben mit Gruenstich auf
 *    grauen Flaechen, PS2 nur RGB565-Werte und grobes Raster, Vaporwave auf dem Verlauf, alle Looks sichtbar verschieden. */
#include "launcher_gui_int.h"
#include "launcher_orig.h"

static int w666_vis(int id, int page)
{
    const uictl_t *u = ui_find(id);
    return u && ui_visible_on(u, page) && IsWindowVisible(u->h);
}

static void w666_read(const char *f, char *buf, size_t cap)
{
    FILE *fp;
    size_t got = 0;
    buf[0] = 0;
    if (u8_fopen_s(&fp, f, "rb") == 0 && fp) {
        got = fread(buf, 1, cap - 1, fp);
        buf[got] = 0;
        fclose(fp);
    }
}

/* Wert einer Zeile "key=value" (am Zeilenanfang); -1 = fehlt */
static int w666_val(const char *buf, const char *key)
{
    size_t kl = strlen(key);
    const char *p = buf;
    while (p && *p) {
        const char *l = p + strspn(p, " \t");
        if (strncmp(l, key, kl) == 0) {
            const char *q = l + kl + strspn(l + kl, " \t");
            if (*q == '=') {
                return atoi(q + 1);
            }
        }
        p = strchr(p, '\n');
        if (p) {
            p++;
        }
    }
    return -1;
}

/* wie das ESC-Menue (sb_ovl_cfg_write): bekannte Zeilen ersetzen, fehlende Schluessel unter [render] anhaengen */
static int w666_esc_write(const char *f, const char *const kv[][2], int n, const char *drop)
{
    static char in[65536], out[65536];
    char line[2048];
    size_t ol = 0;
    int done[8] = { 0 }, k;
    const char *p;
    w666_read(f, in, sizeof in);
    if (!in[0] || n > 8) {
        return 0;
    }
    out[0] = 0;
    for (p = in; *p;) {
        const char *e = strchr(p, '\n');
        size_t ll = e ? (size_t)(e - p) : strlen(p);
        char *l;
        int rep = 0;
        if (ll >= sizeof line) {
            ll = sizeof line - 1;
        }
        memcpy(line, p, ll);
        line[ll] = 0;
        if (ll && line[ll - 1] == '\r') {
            line[ll - 1] = 0;
        }
        p = e ? e + 1 : p + strlen(p);
        l = line + strspn(line, " \t");
        if (drop && strncmp(l, drop, strlen(drop)) == 0) {
            continue; /* Datei eines aelteren Launchers ohne diese Schluessel */
        }
        for (k = 0; k < n && !rep; k++) {
            size_t kl = strlen(kv[k][0]);
            if (!done[k] && strncmp(l, kv[k][0], kl) == 0 && l[kl + strspn(l + kl, " \t")] == '=') {
                ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "%s=%s\n", kv[k][0], kv[k][1]);
                done[k] = rep = 1;
            }
        }
        if (!rep) {
            ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "%s\n", line);
        }
    }
    for (k = 0; k < n; k++) {
        if (!done[k]) {
            if (ol == 0 || !strstr(out, "[render]\n")) {
                ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "[render]\n");
            }
            ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "%s=%s\n", kv[k][0], kv[k][1]);
        }
    }
    write_file(f, out);
    return 1;
}

/* 1: Navigation je Spiel */
static void w666_nav(char *why, size_t cap)
{
    int k, i;
    if (gui_page_from_name("extras") != P_EXTRAS || strcmp(gui_page_key(P_EXTRAS), "extras") != 0) {
        strcpy_s(why, cap, "W666 1: Seitenname extras");
        return;
    }
    loctab_set_game(LGAME_SB);
    show_page(P_EXTRAS);
    pump();
    if (g_page != P_EXTRAS || !IsWindowVisible(ctl(ID_NAV0 + P_EXTRAS)) || nav_order_n() != 12 || /* W894: + Mods; W929: + Photos */
        nav_next(P_PHOTOS, 1) != P_EXTRAS || nav_next(P_EXTRAS, 1) != P_ADV || nav_next(P_ADV, -1) != P_EXTRAS ||
        nav_next(P_EXTRAS, -1) != P_PHOTOS) {
        _snprintf_s(why, cap, _TRUNCATE, "W666 1 SB: Seite %d, Leiste %d, Punkte %d, Strg+Tab %d/%d", g_page,
                    IsWindowVisible(ctl(ID_NAV0 + P_EXTRAS)), nav_order_n(), nav_next(P_PHOTOS, 1), nav_next(P_EXTRAS, 1));
        return;
    }
    { /* Leiste ohne Luecke: Extras direkt ueber Advanced, Advanced endet im Fenster (W929: Photos vor Extras) */
        const uictl_t *e = ui_find(ID_NAV0 + P_EXTRAS), *m = ui_find(ID_NAV0 + P_PHOTOS), *a = ui_find(ID_NAV0 + P_ADV);
        if (!e || !m || !a || e->y - m->y != NAV_PITCH || a->y - e->y != NAV_PITCH || a->y + a->h_ > WIN_H - 6) {
            strcpy_s(why, cap, "W666 1 SB: Leiste Photos/Extras/Advanced nicht lueckenlos");
            return;
        }
    }
    for (k = ID_EXT_FIRST; k <= ID_EXT_LAST; k++) {
        if (!w666_vis(k, P_EXTRAS)) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 1 SB: Element %d unsichtbar", k);
            return;
        }
    }
    loctab_set_game(LGAME_LOC);
    show_page(P_EXTRAS);
    pump();
    if (g_page == P_EXTRAS || IsWindowVisible(ctl(ID_NAV0 + P_EXTRAS))) {
        _snprintf_s(why, cap, _TRUNCATE, "W666 1 LoC: Seite %d, Leiste %d", g_page, IsWindowVisible(ctl(ID_NAV0 + P_EXTRAS)));
    }
    for (i = 0; i < nav_order_n() && !why[0]; i++) {
        if (nav_order()[i] == P_EXTRAS) {
            strcpy_s(why, cap, "W666 1 LoC: Extras in der Strg+Tab-Reihenfolge");
        }
    }
    for (k = ID_EXT_FIRST; k <= ID_EXT_LAST && !why[0]; k++) {
        if (IsWindowVisible(ctl(k)) || ui_visible_on(ui_find(k), P_EXTRAS)) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 1 LoC: Element %d sichtbar", k);
        }
    }
    loctab_set_game(LGAME_SB);
}

/* W681: Anzahl gewaehlter Optionsfelder (genau eins) */
static int w666_radios(void)
{
    int i, n = 0;
    for (i = 0; i < EXT_PV_N; i++) {
        n += ui_checked(ID_EXT_R0 + i) ? 1 : 0;
    }
    return n;
}

/* 2: alle Kombinationen Oberflaeche -> Datei -> Oberflaeche */
static void w666_roundtrip(const char *f, char *why, size_t cap)
{
    static char buf[65536];
    static const int kV[LCFG_LOOK_N] = { 0, 1, 0, 0 }, kR[LCFG_LOOK_N] = { 0, 0, 1, 2 };
    int look, wire, fl;
    show_page(P_EXTRAS);
    for (look = 0; look < LCFG_LOOK_N && !why[0]; look++) {
        for (wire = 0; wire < 2 && !why[0]; wire++) {
            for (fl = 0; fl < 2 && !why[0]; fl++) {
                launcher_settings_t s, r;
                int via = wire ? ID_EXT_R0 + look : ID_EXT_PV0 + look; /* W681: Optionsfeld bzw. Kachel */
                SendMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(via, wire ? BN_CLICKED : STN_CLICKED), (LPARAM)ctl(via));
                if (ext_look_sel() != look || w666_radios() != 1) {
                    _snprintf_s(why, cap, _TRUNCATE, "W666 2: Klick %s %d -> Look %d, %d Optionsfelder gewaehlt",
                                wire ? "Optionsfeld" : "Kachel", look, ext_look_sel(), w666_radios());
                    break;
                }
                ui_set_checked(ID_EXT_WIRE, wire);
                ui_set_checked(ID_EXT_FLICK, fl);
                if ((IsWindowEnabled(ctl(ID_EXT_FLICK)) != FALSE) != (look == LCFG_LOOK_PS2)) {
                    _snprintf_s(why, cap, _TRUNCATE, "W666 2: Flimmern frei=%d bei Look %d", IsWindowEnabled(ctl(ID_EXT_FLICK)),
                                look);
                    break;
                }
                lcfg_defaults(&s);
                s.fx_vaporwave = 1; /* Startwerte, die die Oberflaeche ueberschreiben muss */
                s.fx_retro = 2;
                ui_to_settings(&s);
                if (lcfg_save_user(f, &s) != 0) {
                    strcpy_s(why, cap, "W666 2: lcfg_save_user");
                    break;
                }
                w666_read(f, buf, sizeof buf);
                if (w666_val(buf, "fx_vaporwave") != kV[look] || w666_val(buf, "fx_retro") != kR[look] ||
                    w666_val(buf, "fx_wireframe") != wire || w666_val(buf, "fx_retro_flicker") != fl ||
                    (w666_val(buf, "fx_vaporwave") == 1 && w666_val(buf, "fx_retro") > 0) || !strstr(buf, "[render]")) {
                    _snprintf_s(why, cap, _TRUNCATE, "W666 2: Look %d W%d F%d -> Datei vapor %d retro %d wire %d flick %d", look,
                                wire, fl, w666_val(buf, "fx_vaporwave"), w666_val(buf, "fx_retro"), w666_val(buf, "fx_wireframe"),
                                w666_val(buf, "fx_retro_flicker"));
                    break;
                }
                lcfg_defaults(&r);
                ui_from_settings(&r); /* Oberflaeche zuruecksetzen, dann aus der Datei */
                if (lcfg_load_file(f, &r) != 0) {
                    strcpy_s(why, cap, "W666 2: lcfg_load_file");
                    break;
                }
                ui_from_settings(&r);
                if (lcfg_look(&r) != look || ext_look_sel() != look || w666_radios() != 1 || ui_checked(ID_EXT_WIRE) != wire ||
                    ui_checked(ID_EXT_FLICK) != fl || (IsWindowEnabled(ctl(ID_EXT_FLICK)) != FALSE) != (look == LCFG_LOOK_PS2)) {
                    _snprintf_s(why, cap, _TRUNCATE, "W666 2: Look %d W%d F%d -> gelesen Look %d, Auswahl %d, W%d F%d", look, wire,
                                fl, lcfg_look(&r), ext_look_sel(), ui_checked(ID_EXT_WIRE),
                                ui_checked(ID_EXT_FLICK));
                }
            }
        }
    }
    u8_DeleteFile(f);
}

/* 3: ESC-Menue schreibt, Launcher uebernimmt (wie nach dem Spielende) */
static void w666_esc(const char *f, char *why, size_t cap)
{
    static const char *const kGb[][2] = { { "fx_vaporwave", "0" }, { "fx_retro", "2" }, { "fx_wireframe", "1" },
                                          { "fx_retro_flicker", "1" } };
    static const char *const kPs2[][2] = { { "fx_retro", "1" }, { "fx_retro_flicker", "1" } };
    static const char *const kBoth[][2] = { { "fx_vaporwave", "1" }, { "fx_retro", "1" } };
    static const char *const kVap[][2] = { { "fx_vaporwave", "1" }, { "fx_retro", "0" }, { "fx_wireframe", "0" } };
    struct {
        const char *const (*kv)[2];
        int n;
        const char *drop;
        int look, wire, flick;
    } cs[4] = { { kGb, 4, NULL, LCFG_LOOK_GB, 1, 1 },
                { kPs2, 2, "fx_retro", LCFG_LOOK_PS2, 0, 1 }, /* aelterer Launcher: fx_retro* fehlen -> unter [render] */
                { kBoth, 2, NULL, LCFG_LOOK_PS2, 0, 0 },      /* widerspruechlich: Vorrang fx_retro wie im Client */
                { kVap, 3, NULL, LCFG_LOOK_VAPOR, 0, 0 } };
    int c;
    for (c = 0; c < 4 && !why[0]; c++) {
        launcher_settings_t base, ui, disk;
        int n;
        lcfg_defaults(&base);
        if (lcfg_save_user(f, &base) != 0 || !w666_esc_write(f, cs[c].kv, cs[c].n, cs[c].drop)) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 3 Fall %d: Datei", c);
            break;
        }
        ui = base;
        disk = base;
        ui_from_settings(&base);
        if (lcfg_load_file(f, &disk) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 3 Fall %d: lcfg_load_file", c);
            break;
        }
        n = lcfg_merge_external(&ui, &base, &disk);
        ui_from_settings(&ui);
        if (n < 1 || ext_look_sel() != cs[c].look || w666_radios() != 1 || ui_checked(ID_EXT_WIRE) != cs[c].wire ||
            ui_checked(ID_EXT_FLICK) != cs[c].flick) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 3 Fall %d: uebernommen %d, Auswahl %d (erwartet %d), W%d F%d", c, n,
                        ext_look_sel(), cs[c].look, ui_checked(ID_EXT_WIRE), ui_checked(ID_EXT_FLICK));
        }
    }
    /* Experimental: Gruppe Effekte, Warnsymbol auf Extras (nicht Grafik), Tooltip/Fenstertext der Leiste */
    if (!why[0]) {
        launcher_settings_t d, x;
        unsigned fx = 1u << SB_OFG_FX;
        char nt[700];
        lcfg_defaults(&d);
        x = d;
        x.fx_retro_flicker = 1;
        if (lorig_mask(&x, 0) & fx) {
            strcpy_s(why, cap, "W666 3: Flimmern allein gilt als experimentell");
        }
        x.fx_retro = 2;
        if (!why[0] && !(lorig_mask(&x, 0) & fx)) {
            strcpy_s(why, cap, "W666 3: Game Boy nicht experimentell (Gruppe Effekte)");
        }
        lorig_reset(&x);
        x.fx_wireframe = 1;
        x.fx_vaporwave = 1;
        lorig_reset(&x);
        if (!why[0] && (x.fx_wireframe || x.fx_vaporwave || x.fx_retro || x.fx_retro_flicker)) {
            strcpy_s(why, cap, "W666 3: Back to original laesst Extras stehen");
        }
        if (!why[0] && !(lorig_mask(&d, 0) & fx)) { /* Ausgangslage ohne andere Effekte: Warnsymbol nur auf Extras */
            x = d;
            x.fx_retro = 1;
            ui_from_settings(&x);
            ui_apply_rules();
            ui_gettext(ctl(ID_NAV0 + P_EXTRAS), nt, sizeof nt);
            if (!(xwarn_page_mask(P_EXTRAS) & fx) || (xwarn_page_mask(P_GFX) & fx) || !strchr(nt, '\n')) {
                _snprintf_s(why, cap, _TRUNCATE, "W666 3: Warnsymbol Extras %u, Grafik %u, Leistentext '%.80s'",
                            xwarn_page_mask(P_EXTRAS), xwarn_page_mask(P_GFX), nt);
            }
            ui_from_settings(&d);
            ui_apply_rules();
            ui_gettext(ctl(ID_NAV0 + P_EXTRAS), nt, sizeof nt);
            if (!why[0] && (xwarn_page_mask(P_EXTRAS) || strchr(nt, '\n'))) {
                strcpy_s(why, cap, "W666 3: Warnsymbol Extras bleibt nach Aus");
            }
        }
        if (!why[0]) {
            xtip_text(ID_XEXP_EXTRAS, nt, sizeof nt);
            if (!strstr(nt, LT("gui.exp_tip_extras")) || !strstr(nt, LT("gui.exp_tip"))) {
                strcpy_s(why, cap, "W666 3: Tooltip des Experimentell-Symbols");
            }
        }
    }
    u8_DeleteFile(f);
}

/* 4: Layout EN/DE, normale und grosse Schrift (W681) */
static void w666_layout_one(const char *tag, char *why, size_t cap)
{
    const int tw = EXT_PV_W - 32; /* Text rechts vom Kreis des Optionsfelds (K_RADIO: 18 + 14) */
    int k, i;
    for (k = 0; k < LCFG_LOOK_N && !why[0]; k++) {
        if (!ui_text_fits(F_SEMI, LT(ext_look_key(k)), 0, 0, tw, 24, 1)) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 4 %s: Titel Optionsfeld %d zu lang", tag, k);
        } else if (!ui_text_fits(F_TINY, LT(k == 0 ? "gui.ext_d_off" : k == 1 ? "gui.ext_d_vapor" : k == 2 ? "gui.ext_d_ps2" :
                                                                                                    "gui.ext_d_gb"),
                                 0, 0, tw, EXT_R_H - 21, 0)) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 4 %s: Hilfe Optionsfeld %d zu lang", tag, k);
        }
    }
    if (!why[0] && (!ui_text_fits(F_BODY, LT("gui.ext_wire"), 0, 0, EXT_GRID_W / 2 - 24 - 60, 28, 1) ||
                    !ui_text_fits(F_BODY, LT("gui.ext_flicker"), 0, 0, EXT_GRID_W / 2 - 24 - 60, 28, 1) ||
                    !ui_text_fits(F_TINY, LT("gui.ext_hint"), CX0 + 18, EXT_HINT_Y, CW - 36, 18, 1) ||
                    !ui_text_fits(F_TINY, LT("gui.ext_pv_demo"), CX0 + 18, CY0 + 38, CW - 36, 18, 1) ||
                    !ui_text_fits(F_CARD, LT("gui.ext_card"), 0, 0, CW - 36 - XI_W - 8, 24, 1))) {
        _snprintf_s(why, cap, _TRUNCATE, "W666 4 %s: Schalter-/Hinweis-/Kartentext zu lang", tag);
    }
    for (i = 0; i < g_ui_n && !why[0]; i++) { /* W681: Look nur ueber die Kacheln - keine Auswahlliste auf der Seite */
        const uictl_t *u = &g_ui[i];
        if ((u->kind == K_COMBO || u->kind == K_COMBOEDIT) && u->parent == g_hwnd && ui_visible_on(u, P_EXTRAS)) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 4 %s: Auswahlliste %d auf der Seite Extras", tag, u->id);
        }
    }
}

static void w666_layout(char *why, size_t cap)
{
    int li, id0 = g_lay.id, sz0 = g_lay.size, big;
    loctab_set_game(LGAME_SB);
    for (big = 0; big < 2 && !why[0]; big++) {
        if (big) {
            lay_switch(LLAY_A, LLAY_SZ_LARGE);
        }
        for (li = 0; li < 2 && !why[0]; li++) {
            char tag[24];
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            show_page(P_EXTRAS);
            pump();
            _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s%s", li ? "de" : "en", big ? "/gross" : "");
            w666_layout_one(tag, why, cap);
        }
    }
    lay_switch(id0, sz0);
    pump();
    sb_lang_set("en");
    ui_apply_language();
    if (!why[0] && (CY0 + EXT_CARD_H > CY0 + 496 || EXT_PV_X(EXT_PV_N - 1) + EXT_PV_W > CX0 + CW - 18 ||
                    EXT_R_Y + EXT_R_H > EXT_BAR_Y || EXT_BAR_Y + EXT_BAR_H > EXT_HINT_Y ||
                    EXT_HINT_Y + 18 > CY0 + EXT_CARD_H || EXT_PV_Y < CY0 + 38 + 18)) {
        strcpy_s(why, cap, "W666 4: Kacheln/Leiste/Hinweis ausserhalb der Karte");
    }
}

/* 5: Vorschau aus der Testszene (W681) */
static void w666_preview(char *why, size_t cap)
{
    const int w = EXT_PV_W, h = EXT_PV_H;
    const uint32_t *px[EXT_PV_N];
    const uint32_t *src;
    uint32_t gbcol[16];
    int i, j, k, n = w * h, ngb = 0, ngray = 0, ngreen = 0;
    for (i = 0; i < EXT_PV_N; i++) {
        px[i] = ext_preview_px(i, w, h);
        if (!px[i]) {
            strcpy_s(why, cap, "W666 5: Vorschau fehlt");
            return;
        }
    }
    src = pv_motif_px(w * 2, h * 2); /* Testszene (Quelle der Kacheln, doppelte Aufloesung) */
    if (!src) {
        strcpy_s(why, cap, "W666 5: Testszene fehlt");
        return;
    }
    for (k = 0; k < n && !why[0]; k++) {
        uint32_t g = px[LCFG_LOOK_GB][k], p = px[LCFG_LOOK_PS2][k], v = px[LCFG_LOOK_VAPOR][k];
        int r = (int)(p >> 16) & 255, gg = (int)(p >> 8) & 255, b = (int)p & 255, vr = (int)(v >> 16) & 255,
            vg = (int)(v >> 8) & 255;
        { /* W673 Game Boy: 15-Bit-Farbe (sb_retro_gb.h); W681: auf grauen Flaechen der Testszene Gruenstich */
            int c, gr = (int)(g >> 16) & 255, gg2 = (int)(g >> 8) & 255, gb = (int)g & 255, v3[3];
            v3[0] = gr;
            v3[1] = gg2;
            v3[2] = gb;
            for (c = 0; c < 3; c++) {
                int q = (v3[c] * 31 + 127) / 255;
                if (v3[c] != (q * 255 + 15) / 31) {
                    break;
                }
            }
            if (c < 3) {
                _snprintf_s(why, cap, _TRUNCATE, "W666 5: Game Boy Farbe %06X keine 15-Bit-Farbe", g);
                break;
            }
            {
                uint32_t q = src[(k / w) * 2 * (w * 2) + (k % w) * 2];
                int qr = (int)(q >> 16) & 255, qg = (int)(q >> 8) & 255, qb = (int)q & 255;
                int mx = qr > qg ? (qr > qb ? qr : qb) : (qg > qb ? qg : qb), mn = qr < qg ? (qr < qb ? qr : qb) : (qg < qb ? qg : qb);
                if (mx - mn < 20) { /* Quelle fast grau */
                    ngray++;
                    ngreen += gg2 >= gr && gg2 >= gb;
                }
            }
            for (i = 0; i < ngb && gbcol[i] != g; i++) {
            }
            if (i == ngb && ngb < 16) {
                gbcol[ngb++] = g;
            }
        }
        if (r != (((r >> 3) << 3) | (r >> 5)) || gg != (((gg >> 2) << 2) | (gg >> 6)) || b != (((b >> 3) << 3) | (b >> 5))) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 5: PS2 Farbe %06X kein RGB565-Wert", p);
            break;
        }
        if (vg > vr + 40 && vg > ((int)v & 255)) { /* Verlauf Lila/Pink/Cyan: Gruen nie vorherrschend */
            _snprintf_s(why, cap, _TRUNCATE, "W666 5: Vaporwave Farbe %06X nicht auf dem Verlauf", v);
            break;
        }
    }
    if (!why[0] && (ngray < n / 10 || ngreen * 10 < ngray * 9)) { /* W681: >= 90 % der grauen Flaechen gruenstichig */
        _snprintf_s(why, cap, _TRUNCATE, "W666 5: Game Boy Gruenstich auf grauen Flaechen %d von %d", ngreen, ngray);
    }
    if (!why[0] && ngb < 8) { /* W673: mehrere Farbtoene statt 4 Gruenstufen */
        _snprintf_s(why, cap, _TRUNCATE, "W666 5: Game Boy nur %d Farben", ngb);
    }
    if (!why[0]) { /* PS2: grobes Raster - W681: innerhalb einer Zelle alle Pixel gleich (Nearest je Zelle), Wechsel nur an
                    * Zellgrenzen; das Original wechselt auch innerhalb der Zellen */
        const int cols = EXT_PS2_COLS, rows = (cols * h + w / 2) / w;
        int in[2] = { 0, 0 };
        for (j = 0; j < h; j++) {
            for (k = 0; k < w; k++) {
                int i2;
                for (i2 = 0; i2 < 2; i2++) {
                    const uint32_t *q = px[i2 ? LCFG_LOOK_PS2 : LCFG_LOOK_OFF];
                    if (k > 0 && k * cols / w == (k - 1) * cols / w && q[j * w + k] != q[j * w + k - 1]) {
                        in[i2]++;
                    }
                    if (j > 0 && j * rows / h == (j - 1) * rows / h && q[j * w + k] != q[(j - 1) * w + k]) {
                        in[i2]++;
                    }
                }
            }
        }
        if (in[1] != 0 || in[0] < 200) {
            _snprintf_s(why, cap, _TRUNCATE, "W666 5: PS2-Raster nicht grob (%d Wechsel in Zellen, Original %d)", in[1], in[0]);
        }
    }
    for (i = 0; i < EXT_PV_N && !why[0]; i++) {
        for (j = i + 1; j < EXT_PV_N && !why[0]; j++) {
            int d = pv_px_diff(px[i], w, px[j], w, w, h);
            if (d < 6) {
                _snprintf_s(why, cap, _TRUNCATE, "W666 5: Vorschau %d und %d kaum verschieden (%d)", i, j, d);
            }
        }
    }
}

__declspec(noinline) void w666_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", tmp[1024], f[1300], keep_lang[8];
    int keep_game = g_game, keep_page = g_page;
    launcher_settings_t keep;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(f, sizeof f, _TRUNCATE, "%sw666_user_%lu.cfg", tmp, GetCurrentProcessId());
    lcfg_defaults(&keep);
    ui_to_settings(&keep);
    w666_nav(why, sizeof why);
    if (!why[0]) {
        w666_roundtrip(f, why, sizeof why);
    }
    if (!why[0]) {
        w666_esc(f, why, sizeof why);
    }
    if (!why[0]) {
        w666_layout(why, sizeof why);
    }
    if (!why[0]) {
        w666_preview(why, sizeof why);
    }
    u8_DeleteFile(f);
    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    ui_from_settings(&keep);
    ui_apply_rules();
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("74x W666 SB-EXTRAS (Extras nur SB in Leiste/Strg+Tab, 4 Looks x Wireframe x Flimmern speichern/lesen, "
              "Datei exklusiv, ESC-Werte -> Launcher, Warnsymbol auf Extras, Kachelwahl per Kachel und Optionsfeld, Layout EN/DE normal/gross, Vorschau aus Testszene)");
    } else {
        GT_FAIL("74x W666 SB-EXTRAS", "%s", why);
    }
}
