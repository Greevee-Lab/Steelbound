/* launcher_gui_test_w658.c - W658 LNET-LAYOUT: GUI-Selbsttest (Fall 74y). Laeuft im offenen Test-Fenster (ausserhalb des
 * Bildschirms, ohne Fokus), nur Fixtures im TEMP-Ordner (g_ucfg_test, nie die echte user.cfg).
 * Prueft die Unterseite Multiplayer > Network (Nutzer 1.12.: "Struktur statt langer Liste"):
 *  1 Gliederung EN/DE, Layout a/normal, b/normal, a/gross: vier Karten (Netzmodus oben, Lockstep links | Rollback rechts,
 *    Online & Lobby unten) ueberlappen nicht und enden an der Unterkante der Seite; jedes Element sichtbar und ganz in
 *    seiner Karte (Netzmodus-Auswahl im Kopf der Karte Netzmodus, Lockstep-Schalter links, Rollback-Teile rechts,
 *    Netzstatistik/Host-Wechsel/Hauptmenue-Uebersicht und "Standard wiederherstellen" in Online & Lobby); Regelfelder
 *    nebeneinander in der Karte Netzmodus.
 *  2 Rollback-Teile bei eigener Wahl Auto bedienbar (gelten, sobald ein Mitspieler Rollback waehlt), nur bei Lockstep grau.
 *  3 Keine Verhaltensaenderung: Datei mit allen Schluesseln der Seite auf Nicht-Standard -> Oberflaeche zeigt sie; jedes
 *    Element einmal umgelegt schreibt genau seinen bisherigen Schluessel (alle anderen Zeilen gleich), zurueck = Datei
 *    byte-gleich (Schluessel, Werte, Reihenfolge, fremde Zeile). */
#include "launcher_gui_int.h"

int lnet_id_grey(int id); /* launcher_gui_loc.c (W473) */

static int w658_in(const uictl_t *u, const RECT *c)
{
    return u && u->x >= c->left && u->y >= c->top && u->x + u->w <= c->right && u->y + u->h_ <= c->bottom;
}

static int w658_overlap(const RECT *a, const RECT *b)
{
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

/* 1 + 2: Gliederung der Unterseite */
static void w658_layout(char *why, size_t cap, const char *tag)
{
    static const struct {
        int id, card;
    } kEl[] = {
        { ID_LNET_RB, 0 },     { ID_LNET_LSCU, 1 },   { ID_LNET_LSCALM, 1 },  { ID_LNET_LSHOLD, 1 },
        { ID_LNET_LSIL, 1 },   { ID_LNET_OWN, 2 },    { ID_LOC_SMOOTH, 2 },   { ID_LNET_LOWD, 2 },
        { ID_LNET_NETREP, 3 }, { ID_LNET_HOSTMIG, 3 }, { ID_LNET_MENUOV, 3 }, { ID_LNET_RESET, 3 },
    };
    RECT c[4], r0, r1;
    int k, i;
    mp_nav_sub(MPS_NET);
    pump();
    if (g_page != P_LNET || mp_sub_cur() != MPS_NET) {
        _snprintf_s(why, cap, _TRUNCATE, "W658 1 %s: Unterseite Network nicht offen (%d/%d)", tag, g_page, mp_sub_cur());
        return;
    }
    for (k = 0; k < 4; k++) {
        lnet_net_card(k, &c[k]);
    }
    if (c[0].bottom > c[1].top || c[1].top != c[2].top || c[1].bottom != c[2].bottom || c[1].right > c[2].left ||
        c[1].bottom > c[3].top || c[3].bottom > CY0 + 496 || c[0].left != c[3].left || c[2].right != c[3].right ||
        c[1].left != c[0].left) {
        _snprintf_s(why, cap, _TRUNCATE, "W658 1 %s: Karten Modus %ld-%ld, LS %ld-%ld, RB %ld-%ld, Online %ld-%ld", tag,
                    c[0].top, c[0].bottom, c[1].top, c[1].bottom, c[2].top, c[2].bottom, c[3].top, c[3].bottom);
        return;
    }
    for (i = 0; i < (int)(sizeof kEl / sizeof kEl[0]); i++) {
        const uictl_t *u = ui_find(kEl[i].id);
        if (!u || !IsWindowVisible(u->h) || !w658_in(u, &c[kEl[i].card])) {
            _snprintf_s(why, cap, _TRUNCATE, "W658 1 %s: Element %d nicht sichtbar in Karte %d (%d,%d %dx%d)", tag,
                        kEl[i].id, kEl[i].card, u ? u->x : -1, u ? u->y : -1, u ? u->w : -1, u ? u->h_ : -1);
            return;
        }
    }
    for (k = 0; k < 3; k++) { /* Regelfelder nebeneinander unter der Auswahl, in der Karte Netzmodus */
        const uictl_t *rb = ui_find(ID_LNET_RB);
        lnet_rule_rect(k, &r0);
        if (r0.left < c[0].left || r0.right > c[0].right || r0.bottom > c[0].bottom || r0.top < rb->y + rb->h_ - 2) {
            _snprintf_s(why, cap, _TRUNCATE, "W658 1 %s: Regelfeld %d ausserhalb der Karte Netzmodus", tag, k);
            return;
        }
        if (k > 0) {
            lnet_rule_rect(k - 1, &r1);
            if (w658_overlap(&r0, &r1) || r1.top != r0.top) {
                _snprintf_s(why, cap, _TRUNCATE, "W658 1 %s: Regelfelder %d/%d", tag, k - 1, k);
                return;
            }
        }
    }
}

/* 2: Rollback-Teile bei Auto bedienbar, bei Lockstep grau, bei Rollback bedienbar */
static void w658_grey(char *why, size_t cap)
{
    static const int kRb[] = { ID_LNET_OWN, ID_LOC_SMOOTH, ID_LNET_LOWD };
    static const int kLs[] = { ID_LNET_LSCU, ID_LNET_LSCALM, ID_LNET_LSHOLD, ID_LNET_LSIL };
    int m, i;
    for (m = 0; m < 3 && !why[0]; m++) { /* 0 Auto, 1 Rollback, 2 Lockstep (Auswahl wie im Launcher) */
        ComboBox_SetCurSel(ctl(ID_LNET_RB), m);
        on_command(ID_LNET_RB, CBN_SELCHANGE);
        pump();
        for (i = 0; i < 3 && !why[0]; i++) {
            if ((IsWindowEnabled(ctl(kRb[i])) != FALSE) != (m != 2) || (lnet_id_grey(kRb[i]) != 0) != (m == 2))
                _snprintf_s(why, cap, _TRUNCATE, "W658 2: Netzmodus %d, Rollback-Teil %d bedienbar=%d", m, kRb[i],
                            IsWindowEnabled(ctl(kRb[i])));
        }
        for (i = 0; i < 4 && !why[0]; i++) {
            if (!IsWindowEnabled(ctl(kLs[i])))
                _snprintf_s(why, cap, _TRUNCATE, "W658 2: Netzmodus %d, Lockstep-Teil %d grau", m, kLs[i]);
        }
    }
}

static void w658_raw(const char *path, char *buf, size_t cap)
{
    FILE *f = NULL;
    size_t n = 0;
    if (u8_fopen_s(&f, path, "rb") == 0 && f) {
        n = fread(buf, 1, cap - 1, f);
        fclose(f);
    }
    buf[n] = '\0';
}

/* Datei ohne die Zeile "key=..." (fuer den Vergleich "nur dieser Schluessel geaendert") */
static void w658_drop(const char *in, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key), o = 0;
    const char *p = in;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t ll = e ? (size_t)(e - p) + 1 : strlen(p);
        if (!(strncmp(p, key, kl) == 0 && p[kl] == '=') && o + ll < cap) {
            memcpy(out + o, p, ll);
            o += ll;
        }
        p += ll;
    }
    out[o] = '\0';
}

/* 3: Schluessel und Werte unveraendert */
static void w658_cfg(const char *cfg, char *why, size_t cap)
{
    static const char kUser[] =
        "[display]\nwidth=1280\n# fremde Zeile W658\nlauncher_loc_rollback=1\nlauncher_loc_net_auto=0\n"
        "launcher_loc_own_predict=0\nlauncher_loc_low_delay=0\nlauncher_loc_smooth_opp=2\nlauncher_loc_menu_overview=0\n"
        "launcher_loc_host_migration=0\nlauncher_loc_ls_catchup=0\nlauncher_loc_ls_calm=0\nlauncher_loc_stall_hold=0\n"
        "launcher_loc_ls_instant_look=0\n";
    /* Schalter -> Schluessel in user.cfg (wie vor W658) */
    static const struct {
        int id;
        const char *key;
    } kTg[] = {
        { ID_LNET_OWN, "launcher_loc_own_predict" },        { ID_LNET_LOWD, "launcher_loc_low_delay" },
        { ID_LNET_MENUOV, "launcher_loc_menu_overview" },   { ID_LNET_HOSTMIG, "launcher_loc_host_migration" },
        { ID_LNET_LSCU, "launcher_loc_ls_catchup" },        { ID_LNET_LSCALM, "launcher_loc_ls_calm" },
        { ID_LNET_LSHOLD, "launcher_loc_stall_hold" },      { ID_LNET_LSIL, "launcher_loc_ls_instant_look" },
    };
    static char a0[4096], a[4096], d0[4096], d1[4096], line[128];
    FILE *f = NULL;
    int i;
    if (u8_fopen_s(&f, cfg, "w") == 0 && f) { /* Textmodus = CRLF wie die echten Dateien */
        fputs(kUser, f);
        fclose(f);
    }
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, cfg);
    onl_load();
    onl_sync_ui();
    pump();
    w658_raw(cfg, a0, sizeof a0);
    if (ComboBox_GetCurSel(ctl(ID_LNET_RB)) != 1 || ComboBox_GetCurSel(ctl(ID_LOC_SMOOTH)) != 2 || !strchr(a0, '\r')) {
        _snprintf_s(why, cap, _TRUNCATE, "W658 3: Netzmodus %d / Gegner glaetten %d aus der Datei",
                    ComboBox_GetCurSel(ctl(ID_LNET_RB)), ComboBox_GetCurSel(ctl(ID_LOC_SMOOTH)));
        return;
    }
    for (i = 0; i < (int)(sizeof kTg / sizeof kTg[0]) && !why[0]; i++) {
        if (ui_checked(kTg[i].id)) {
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Schalter %d zeigt an, Datei %s=0", kTg[i].id, kTg[i].key);
            break;
        }
        on_command(kTg[i].id, BN_CLICKED);
        w658_raw(cfg, a, sizeof a);
        _snprintf_s(line, sizeof line, _TRUNCATE, "\n%s=1\r\n", kTg[i].key);
        w658_drop(a0, kTg[i].key, d0, sizeof d0);
        w658_drop(a, kTg[i].key, d1, sizeof d1);
        if (!ui_checked(kTg[i].id) || !strstr(a, line) || strcmp(d0, d1) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Schalter %d schreibt nicht nur %s=1: %.160s", kTg[i].id, kTg[i].key, a);
            break;
        }
        on_command(kTg[i].id, BN_CLICKED);
        w658_raw(cfg, a, sizeof a);
        if (strcmp(a, a0) != 0)
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Schalter %d zurueck, Datei nicht byte-gleich: %.160s", kTg[i].id, a);
    }
    if (!why[0]) { /* Netzmodus Auto -> rollback=1 + net_auto=1, zurueck Rollback fest; Gegner glaetten 2 -> 1 -> 2 */
        ComboBox_SetCurSel(ctl(ID_LNET_RB), 0);
        on_command(ID_LNET_RB, CBN_SELCHANGE);
        w658_raw(cfg, a, sizeof a);
        w658_drop(a0, "launcher_loc_net_auto", d0, sizeof d0);
        w658_drop(a, "launcher_loc_net_auto", d1, sizeof d1);
        if (!strstr(a, "\nlauncher_loc_net_auto=1\r\n") || strcmp(d0, d1) != 0)
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Netzmodus Auto: %.160s", a);
        ComboBox_SetCurSel(ctl(ID_LNET_RB), 1);
        on_command(ID_LNET_RB, CBN_SELCHANGE);
        ComboBox_SetCurSel(ctl(ID_LOC_SMOOTH), 1);
        on_command(ID_LOC_SMOOTH, CBN_SELCHANGE);
        w658_raw(cfg, a, sizeof a);
        if (!why[0] && !strstr(a, "\nlauncher_loc_smooth_opp=1\r\n"))
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Gegner glaetten: %.160s", a);
        ComboBox_SetCurSel(ctl(ID_LOC_SMOOTH), 2);
        on_command(ID_LOC_SMOOTH, CBN_SELCHANGE);
        w658_raw(cfg, a, sizeof a);
        if (!why[0] && strcmp(a, a0) != 0)
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Auswahl zurueck, Datei nicht byte-gleich: %.160s", a);
    }
    if (!why[0]) { /* Netzstatistik: Zustimmung um und zurueck, schreibt nur launcher_net_report (W496) */
        int n0 = g_nrq_cfg, n1;
        on_command(ID_LNET_NETREP, BN_CLICKED);
        n1 = g_nrq_cfg;
        if (n1 == n0 || ui_checked(ID_LNET_NETREP) != (n1 == 1))
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Netzstatistik %d -> %d", n0, n1);
        on_command(ID_LNET_NETREP, BN_CLICKED);
        w658_raw(cfg, a, sizeof a);
        w658_drop(a, "launcher_net_report", d1, sizeof d1);
        if (!why[0] && (strcmp(d1, a0) != 0 || g_nrq_cfg == n1))
            _snprintf_s(why, cap, _TRUNCATE, "W658 3: Netzstatistik zurueck %d, Datei: %.160s", g_nrq_cfg, a);
    }
}

__declspec(noinline) void w658_gui_selftest(int *pass, int *fail)
{
    static const int kLay[3][2] = { { LLAY_A, LLAY_SZ_NORMAL }, { LLAY_B, LLAY_SZ_NORMAL }, { LLAY_A, LLAY_SZ_LARGE } };
    char why[400] = "", tmp[1024], cfg[1300], keep_lang[8], tag[48];
    int keep_game = g_game, keep_page = g_page, id0 = g_lay.id, sz0 = g_lay.size, shot0 = g_o.shot, nrq0 = g_nrq_cfg;
    int rb0 = g_loc_rb_on, au0 = g_loc_net_auto, own0 = g_loc_own_pred, lowd0 = g_loc_lowd, sm0 = g_loc_smooth_opp;
    int mo0 = g_loc_menuov, hm0 = g_loc_hostmig, cu0 = g_loc_ls_cu, ca0 = g_loc_ls_calm, ho0 = g_loc_ls_hold;
    int il0 = g_loc_ls_il, k, li;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%sw658_user_%lu.cfg", tmp, GetCurrentProcessId());
    g_o.shot = 2; /* Shots-Modus: Layoutwechsel speichert nichts */
    loctab_set_game(LGAME_LOC);
    show_page(P_LNET);
    for (k = 0; k < 3 && !why[0]; k++) {
        lay_switch(kLay[k][0], kLay[k][1]);
        pump();
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s %d/%d", li ? "de" : "en", kLay[k][0], kLay[k][1]);
            w658_layout(why, sizeof why, tag);
        }
    }
    lay_switch(id0, sz0);
    g_o.shot = shot0;
    sb_lang_set("en");
    ui_apply_language();
    pump();
    if (!why[0]) {
        w658_cfg(cfg, why, sizeof why); /* setzt g_ucfg_test */
    }
    if (!why[0]) {
        w658_grey(why, sizeof why);
    }
    /* aufraeumen: Testdatei weg, Werte wie vorher (echte Werte liest onl_load beim naechsten Start) */
    u8_DeleteFile(cfg);
    g_ucfg_test[0] = '\0';
    g_nrq_cfg = nrq0;
    g_loc_rb_on = rb0;
    g_loc_net_auto = au0;
    g_loc_own_pred = own0;
    g_loc_lowd = lowd0;
    g_loc_smooth_opp = sm0;
    g_loc_menuov = mo0;
    g_loc_hostmig = hm0;
    g_loc_ls_cu = cu0;
    g_loc_ls_calm = ca0;
    g_loc_ls_hold = ho0;
    g_loc_ls_il = il0;
    onl_sync_ui();
    mp_nav_sub(MPS_MATCH);
    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("74y W658 LNET-LAYOUT (Network in Karten: Netzmodus mit Regelfeldern, Lockstep | Rollback, Online & Lobby mit "
              "Standard; alle Elemente in ihrer Karte EN/DE a/b/gross; Rollback-Teile bei Auto bedienbar, nur bei Lockstep "
              "grau; jeder Schalter schreibt nur seinen bisherigen Schluessel, zurueck byte-gleich)");
    } else {
        GT_FAIL("74y W658 LNET-LAYOUT", "%s", why);
    }
}
