/* launcher_gui_test_w641.c - W641 LAUNCHER-SPEED: Messung der Oberflaeche (--ui-shot play --state perf) und
 * GUI-Selbsttest (Fall 74t). Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus), nur Fixtures
 * (keine Spieldaten, keine Eingaben). Klicks gehen als WM_COMMAND an das eigene Fenster (gleicher Weg wie ein
 * Mausklick auf den Knopf, kein SendInput); gemessen wird vom Klick bis alle Fenster gezeichnet sind (Nachrichten
 * des eigenen Threads leer, GdiFlush). */
#include "launcher_gui_int.h"

lperf_t g_lperf;

static double w641_ms(LONGLONG d)
{
    static LARGE_INTEGER f;
    if (!f.QuadPart) {
        QueryPerformanceFrequency(&f);
    }
    return (double)d * 1000.0 / (double)f.QuadPart;
}

static LONGLONG w641_now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

typedef struct {
    double total, handler, compose, draw;
    long ncompose, ndraw, nshow;
} w641_one_t;

/* Ein Klick (WM_COMMAND/BN_CLICKED wie die Knoepfe) bis alles gezeichnet ist. */
static void w641_click(int id, w641_one_t *r)
{
    LONGLONG a, b, c;
    lperf_t p0;
    w641_one_t dummy;
    if (!r) {
        r = &dummy;
    }
    pump();
    GdiFlush();
    p0 = g_lperf;
    a = w641_now();
    SendMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)ctl(id));
    b = w641_now();
    pump();
    GdiFlush();
    c = w641_now();
    r->total = w641_ms(c - a);
    r->handler = w641_ms(b - a);
    r->compose = w641_ms(g_lperf.compose_t - p0.compose_t);
    r->draw = w641_ms(g_lperf.draw_t - p0.draw_t);
    r->ncompose = g_lperf.compose_n - p0.compose_n;
    r->ndraw = g_lperf.draw_n - p0.draw_n;
    r->nshow = g_lperf.show_n - p0.show_n;
}

/* Ganzes Fenster neu zeichnen (z. B. nach Verdecken/Wiederherstellen) */
static void w641_redraw(w641_one_t *r)
{
    LONGLONG a, c;
    lperf_t p0;
    pump();
    GdiFlush();
    p0 = g_lperf;
    a = w641_now();
    RedrawWindow(g_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    pump();
    GdiFlush();
    c = w641_now();
    memset(r, 0, sizeof *r);
    r->total = r->handler = w641_ms(c - a);
    r->draw = w641_ms(g_lperf.draw_t - p0.draw_t);
    r->ndraw = g_lperf.draw_n - p0.draw_n;
}

static int w641_cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

#define W641_N 7
typedef struct {
    char name[48];
    double med, max, hmed, cmed, dmed;
    long ncompose, ndraw, nshow;
} w641_row_t;

static void w641_stat(const char *name, w641_one_t *v, int n, w641_row_t *row)
{
    double t[W641_N], h[W641_N], c[W641_N], d[W641_N];
    int i;
    for (i = 0; i < n; i++) {
        t[i] = v[i].total;
        h[i] = v[i].handler;
        c[i] = v[i].compose;
        d[i] = v[i].draw;
    }
    qsort(t, (size_t)n, sizeof t[0], w641_cmp);
    qsort(h, (size_t)n, sizeof h[0], w641_cmp);
    qsort(c, (size_t)n, sizeof c[0], w641_cmp);
    qsort(d, (size_t)n, sizeof d[0], w641_cmp);
    strcpy_s(row->name, sizeof row->name, name);
    row->med = t[n / 2];
    row->max = t[n - 1];
    row->hmed = h[n / 2];
    row->cmed = c[n / 2];
    row->dmed = d[n / 2];
    row->ncompose = v[n - 1].ncompose;
    row->ndraw = v[n - 1].ndraw;
    row->nshow = v[n - 1].nshow;
    printf("perf: %-34s median %7.2f ms  max %7.2f ms  | handler %7.2f  compose %6.2f (%ldx)  zeichnen %6.2f (%ld)  "
           "ShowWindow %ld\n",
           row->name, row->med, row->max, row->hmed, row->cmed, row->ncompose, row->dmed, row->ndraw, row->nshow);
}

/* Bildfolge ueber echte Klicks (Spiel-Reiter, Leiste, Unterpunkte): fuer den Pixelvergleich vorher/nachher. Jeder
 * Schritt wie ein Nutzerklick, danach alle Nachrichten verarbeitet, dann das Fenster (PrintWindow) gesichert. */
static int g_w641_shot_i;
static int w641_shot_step(const char *dir, int id, const char *tag)
{
    char path[1200];
    w641_one_t r;
    if (id) {
        w641_click(id, &r);
    }
    pump();
    _snprintf_s(path, sizeof path, _TRUNCATE, "%s/sw_%03d_%s.png", dir, g_w641_shot_i++, tag);
    return shot_window(g_hwnd, path, 1);
}

static int w641_switch_shots(const char *dir)
{
    int rc = 0, round, k;
    char tag[64];
    static const int kGame[3] = { ID_GAME_LOC, ID_GAME_SB, ID_GAME_LOC };
    rc |= w641_shot_step(dir, 0, "start");
    for (round = 0; round < 3; round++) {
        const int *o;
        int n, gl = kGame[round] == ID_GAME_LOC;
        const char *gn = gl ? "loc" : "sb";
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "r%d_%s_switch", round, gn);
        rc |= w641_shot_step(dir, kGame[round], tag);
        o = nav_order();
        n = nav_order_n();
        for (k = 0; k < n; k++) {
            _snprintf_s(tag, sizeof tag, _TRUNCATE, "r%d_%s_%s", round, gn, gui_page_key(o[k]));
            rc |= w641_shot_step(dir, ID_NAV0 + o[k], tag);
        }
        for (k = 0; k < GFX_NTAB; k++) {
            _snprintf_s(tag, sizeof tag, _TRUNCATE, "r%d_%s_gfx%d", round, gn, k);
            rc |= w641_shot_step(dir, ID_NAVSUB_GFX0 + k, tag);
        }
        for (k = 0; k < DISP_NTAB; k++) {
            _snprintf_s(tag, sizeof tag, _TRUNCATE, "r%d_%s_disp%d", round, gn, k);
            rc |= w641_shot_step(dir, ID_NAVSUB_DISP0 + k, tag);
        }
        if (gl) {
            static const int kSub[4] = { ID_NAVSUB_MATCH, ID_NAVSUB_NET, ID_NAVSUB_LOBBY, ID_NAVSUB_ACC };
            for (k = 0; k < 4; k++) {
                _snprintf_s(tag, sizeof tag, _TRUNCATE, "r%d_%s_mp%d", round, gn, k);
                rc |= w641_shot_step(dir, kSub[k], tag);
            }
        }
        { /* Spielwechsel von Anzeige, Grafik und Packs aus (und zurueck) */
            static const int kPg[3] = { P_DISPLAY, P_GFX, P_PACKS };
            for (k = 0; k < 3; k++) {
                w641_click(ID_NAV0 + kPg[k], NULL);
                _snprintf_s(tag, sizeof tag, _TRUNCATE, "r%d_%s_%s_x", round, gn, gui_page_key(kPg[k]));
                rc |= w641_shot_step(dir, gl ? ID_GAME_SB : ID_GAME_LOC, tag);
                _snprintf_s(tag, sizeof tag, _TRUNCATE, "r%d_%s_%s_xx", round, gn, gui_page_key(kPg[k]));
                rc |= w641_shot_step(dir, gl ? ID_GAME_LOC : ID_GAME_SB, tag);
            }
        }
        w641_click(ID_NAV0 + P_PLAY, NULL);
    }
    printf("perf: %d Bilder -> %s (rc %d)\n", g_w641_shot_i, dir, rc);
    return rc;
}

/* Messung aller Wechselarten; Ergebnis als Tabelle (stdout). Rueckgabe 0. */
int w641_perf_bench(double t_build_ms)
{
    w641_one_t v[W641_N];
    w641_row_t row;
    int g, i, k;
    {
        char sd[1024];
        if (GetEnvironmentVariableA("W641_SHOTS", sd, sizeof sd) > 0) { /* Bildfolge statt Zeiten */
            return w641_switch_shots(sd);
        }
    }
    printf("perf: Erstaufbau (Fenster anlegen, fuellen, Seite Spielen, erstes Bild) %.2f ms\n", t_build_ms);
    for (g = 0; g < 2; g++) {
        int game = g ? LGAME_LOC : LGAME_SB;
        const int *o;
        int n;
        char nm[64];
        /* Spielwechsel auf Spielen (hin + zurueck = zwei Messungen je Runde) */
        SendMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(ID_NAV0 + P_PLAY, BN_CLICKED), (LPARAM)ctl(ID_NAV0 + P_PLAY));
        loctab_set_game(game);
        pump();
        for (i = 0; i < W641_N; i++) {
            w641_one_t back;
            w641_click(game == LGAME_SB ? ID_GAME_LOC : ID_GAME_SB, &v[i]);
            w641_click(game == LGAME_SB ? ID_GAME_SB : ID_GAME_LOC, &back);
        }
        w641_stat(game == LGAME_SB ? "Spielwechsel SB->LoC (Play)" : "Spielwechsel LoC->SB (Play)", v, W641_N, &row);
        /* Seitenwechsel in der Leiste dieses Spiels (von Spielen aus und zurueck) */
        loctab_set_game(game);
        o = nav_order();
        n = nav_order_n();
        for (k = 1; k < n; k++) {
            for (i = 0; i < W641_N; i++) {
                w641_one_t back;
                w641_click(ID_NAV0 + P_PLAY, &back);
                w641_click(ID_NAV0 + o[k], &v[i]);
            }
            _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s Seite %s", g ? "LoC" : "SB", gui_page_key(o[k]));
            w641_stat(nm, v, W641_N, &row);
        }
        for (i = 0; i < W641_N; i++) {
            w641_one_t back;
            w641_click(ID_NAV0 + P_DISPLAY, &back);
            w641_click(ID_NAV0 + P_PLAY, &v[i]);
        }
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s Seite play (von display)", g ? "LoC" : "SB");
        w641_stat(nm, v, W641_N, &row);
        /* Untermenues: Grafik (Preset/Erweitert/Monitorbild), Anzeige (Anzeige/Erweitert), LoC Multiplayer */
        w641_click(ID_NAV0 + P_GFX, &v[0]);
        for (k = 0; k < GFX_NTAB; k++) {
            for (i = 0; i < W641_N; i++) {
                w641_one_t back;
                w641_click(ID_NAVSUB_GFX0 + (k + 1) % GFX_NTAB, &back);
                w641_click(ID_NAVSUB_GFX0 + k, &v[i]);
            }
            _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s Grafik Reiter %d", g ? "LoC" : "SB", k);
            w641_stat(nm, v, W641_N, &row);
        }
        w641_click(ID_NAV0 + P_DISPLAY, &v[0]);
        for (k = 0; k < DISP_NTAB; k++) {
            for (i = 0; i < W641_N; i++) {
                w641_one_t back;
                w641_click(ID_NAVSUB_DISP0 + (k + 1) % DISP_NTAB, &back);
                w641_click(ID_NAVSUB_DISP0 + k, &v[i]);
            }
            _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s Anzeige Reiter %d", g ? "LoC" : "SB", k);
            w641_stat(nm, v, W641_N, &row);
        }
        if (game == LGAME_LOC) {
            static const int kSub[4] = { ID_NAVSUB_MATCH, ID_NAVSUB_NET, ID_NAVSUB_LOBBY, ID_NAVSUB_ACC };
            w641_click(ID_NAV0 + P_LNET, &v[0]);
            for (k = 0; k < 4; k++) {
                for (i = 0; i < W641_N; i++) {
                    w641_one_t back;
                    w641_click(kSub[(k + 1) % 4], &back);
                    w641_click(kSub[k], &v[i]);
                }
                _snprintf_s(nm, sizeof nm, _TRUNCATE, "LoC Multiplayer Unterpunkt %d", k);
                w641_stat(nm, v, W641_N, &row);
            }
        }
        /* Spielwechsel von anderen Seiten aus */
        {
            static const int kPg[3] = { P_GFX, P_DISPLAY, P_PACKS };
            for (k = 0; k < 3; k++) {
                loctab_set_game(game);
                w641_click(ID_NAV0 + kPg[k], &v[0]);
                for (i = 0; i < W641_N; i++) {
                    w641_one_t back;
                    w641_click(game == LGAME_SB ? ID_GAME_LOC : ID_GAME_SB, &v[i]);
                    w641_click(game == LGAME_SB ? ID_GAME_SB : ID_GAME_LOC, &back);
                }
                _snprintf_s(nm, sizeof nm, _TRUNCATE, "Spielwechsel %s (%s)", g ? "LoC->SB" : "SB->LoC",
                            gui_page_key(kPg[k]));
                w641_stat(nm, v, W641_N, &row);
            }
        }
        /* Neuzeichnen des ganzen Fensters */
        loctab_set_game(game);
        w641_click(ID_NAV0 + P_PLAY, &v[0]);
        for (i = 0; i < W641_N; i++) {
            w641_redraw(&v[i]);
        }
        w641_stat(g ? "LoC Neuzeichnen Fenster (Play)" : "SB Neuzeichnen Fenster (Play)", v, W641_N, &row);
    }
    loctab_set_game(LGAME_SB);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Fall 74t: Selbsttest W641 (zaehlt Arbeitsschritte, keine Zeiten -   */
/* unabhaengig von der Last der Maschine)                              */
/*  1 Spiel-/Seitenwechsel per Klick: Bild hoechstens dreimal          */
/*    zusammengesetzt (vorher bis zu sechsmal), Endbild = frisches Bild */
/*  2 Sichtbarkeit nach jedem Wechsel = Regelwerk (ui_visible_on)      */
/*  3 ui_place unveraendert wiederholt: Rechtecke/Feldhoehen gleich    */
/*  4 Bildratenliste: Teilersatz SB <-> LoC = frisch gefuellte Liste   */
/*  5 combo_sel wie CB_SETCURSEL (auch ungueltiger Index)              */
/*  6 Abbildpruefung gemerkt: gleiche Datei gleich, geloescht/Sprache  */
/*    neu geprueft                                                     */
/*  7 Sammeln: redraw_all/redraw_rect erst am Ende, Zeichnen dazwischen */
/*    setzt vorher zusammen                                            */
/* ------------------------------------------------------------------ */
static const char *w641_vis_check(void)
{
    static char why[200];
    int i;
    for (i = 0; i < g_ui_n; i++) {
        uictl_t *u = &g_ui[i];
        int want, has;
        if (u->parent != g_hwnd) {
            continue;
        }
        want = ui_visible_on(u, g_page) != 0;
        has = (GetWindowLongW(u->h, GWL_STYLE) & WS_VISIBLE) != 0;
        if (want != has) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Element %d auf Seite %d sichtbar=%d, Regel=%d", u->id, g_page, has,
                        want);
            return why;
        }
    }
    return NULL;
}

static void w641_combo_items(HWND c, char *out, size_t cap)
{
    int i, n = ComboBox_GetCount(c);
    size_t k;
    out[0] = '\0';
    for (i = 0; i < n; i++) {
        wchar_t w[200];
        char u[400];
        if (SendMessageW(c, CB_GETLBTEXTLEN, (WPARAM)i, 0) >= 200) {
            continue;
        }
        SendMessageW(c, CB_GETLBTEXT, (WPARAM)i, (LPARAM)w);
        w_to_u8(w, u, (int)sizeof u);
        k = strlen(out);
        _snprintf_s(out + k, cap - k, _TRUNCATE, "%s|", u);
    }
    k = strlen(out);
    _snprintf_s(out + k, cap - k, _TRUNCATE, "sel=%d", ComboBox_GetCurSel(c));
}

__declspec(noinline) void w641_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page;
    static uint32_t *px0;
    /* 1 + 2: Wechsel per Klick (wie die Knoepfe) */
    {
        static const int kSeq[] = { ID_GAME_LOC, ID_NAV0 + P_DISPLAY, ID_GAME_SB, ID_NAV0 + P_PACKS, ID_GAME_LOC,
                                    ID_NAV0 + P_GFX, ID_NAVSUB_GFX0 + 1, ID_GAME_SB, ID_NAV0 + P_CTRL,
                                    ID_NAV0 + P_PLAY };
        int k;
        loctab_set_game(LGAME_SB);
        show_page(P_PLAY);
        pump();
        for (k = 0; k < (int)(sizeof kSeq / sizeof kSeq[0]) && !why[0]; k++) {
            long c0 = g_lperf.compose_n;
            const char *vw;
            SendMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(kSeq[k], BN_CLICKED), (LPARAM)ctl(kSeq[k]));
            pump();
            if (g_lperf.compose_n - c0 > 3) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W641 1: Klick %d (id %d) setzte das Bild %ldx zusammen", k,
                            kSeq[k], g_lperf.compose_n - c0);
            } else if ((vw = w641_vis_check()) != NULL) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W641 2: nach Klick %d: %s", k, vw);
            }
        }
        if (!why[0] && g_bb.px) { /* Endbild = frisch zusammengesetztes Bild */
            size_t n = (size_t)g_bb.w * g_bb.h;
            free(px0);
            px0 = (uint32_t *)malloc(n * 4);
            if (px0) {
                memcpy(px0, g_bb.px, n * 4);
                redraw_all();
                if (memcmp(px0, g_bb.px, n * 4) != 0) {
                    strcpy_s(why, sizeof why, "W641 1: Bild nach den Wechseln weicht vom frischen Bild ab");
                }
            }
        }
    }
    /* 3: ui_place wiederholt ohne Wirkung */
    if (!why[0]) {
        int i;
        for (i = 0; i < g_ui_n && !why[0]; i++) {
            uictl_t *u = &g_ui[i];
            RECT r0, r1;
            int fh0, fh1;
            if (u->parent != g_hwnd) {
                continue;
            }
            GetWindowRect(u->h, &r0);
            fh0 = (u->kind == K_COMBO || u->kind == K_COMBOEDIT) ? combo_field_h(u->h) : 0;
            ui_place(u);
            ui_place(u);
            GetWindowRect(u->h, &r1);
            fh1 = (u->kind == K_COMBO || u->kind == K_COMBOEDIT) ? combo_field_h(u->h) : 0;
            if (!EqualRect(&r0, &r1) || fh0 != fh1) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W641 3: Element %d nach ui_place veraendert (%ld,%ld %ldx%ld -> "
                            "%ld,%ld %ldx%ld, Feld %d -> %d)", u->id, r0.left, r0.top, r0.right - r0.left,
                            r0.bottom - r0.top, r1.left, r1.top, r1.right - r1.left, r1.bottom - r1.top, fh0, fh1);
            }
        }
    }
    /* 4: Bildratenliste nach Spielwechsel = frisch gefuellt */
    if (!why[0] && ctl(ID_IPFPS)) {
        static char a[2400], b[2400];
        int g, keep, ipk0 = g_ip_keep;
        for (g = 0; g < 2 && !why[0]; g++) {
            loctab_set_game(g ? LGAME_SB : LGAME_LOC);
            w641_combo_items(ctl(ID_IPFPS), a, sizeof a);
            keep = ip_val(ComboBox_GetCurSel(ctl(ID_IPFPS)), g_ip_keep);
            ComboBox_ResetContent(ctl(ID_IPFPS)); /* Anzahl passt nicht mehr -> ip_fill fuellt ganz neu */
            g_ip_keep = keep;
            ip_fill(ctl(ID_IPFPS));
            w641_combo_items(ctl(ID_IPFPS), b, sizeof b);
            if (strcmp(a, b) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W641 4: %s: '%.100s' statt '%.100s'", g ? "SB" : "LoC", a, b);
            }
        }
        g_ip_keep = ipk0;
    }
    /* 5: combo_sel */
    if (!why[0]) {
        HWND c = ctl(ID_VSYNC);
        int s0 = c ? ComboBox_GetCurSel(c) : 0;
        if (c) {
            combo_sel(c, 1);
            if (ComboBox_GetCurSel(c) != 1) {
                strcpy_s(why, sizeof why, "W641 5: combo_sel 1");
            }
            if (!why[0]) { /* ungueltiger Index: gleiche Wirkung wie CB_SETCURSEL direkt */
                int r1, r2;
                ComboBox_SetCurSel(c, 1);
                ComboBox_SetCurSel(c, 99);
                r1 = ComboBox_GetCurSel(c);
                ComboBox_SetCurSel(c, 1);
                combo_sel(c, 99);
                r2 = ComboBox_GetCurSel(c);
                if (r1 != r2) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W641 5: ungueltiger Index %d statt %d", r2, r1);
                }
            }
            combo_sel(c, s0);
            if (!why[0] && ComboBox_GetCurSel(c) != s0) {
                strcpy_s(why, sizeof why, "W641 5: Auswahl nicht zurueck");
            }
        }
    }
    /* 6: Abbildpruefung gemerkt (Temp-Datei, keine Spieldaten) */
    if (!why[0]) {
        char tmp[1024], f[1100], m1[600], m2[600], m3[600], lang0[8];
        int r1, r2, r3;
        u8_GetTempPath(tmp, sizeof tmp);
        _snprintf_s(f, sizeof f, _TRUNCATE, "%sw641_img_%lu.iso", tmp, GetCurrentProcessId());
        write_file(f, "kein Abbild");
        r1 = img_check_cached(f, m1, sizeof m1);
        r2 = img_check_cached(f, m2, sizeof m2);
        u8_DeleteFile(f);
        r3 = img_check_cached(f, m3, sizeof m3);
        if (r1 != r2 || strcmp(m1, m2) != 0) {
            strcpy_s(why, sizeof why, "W641 6: gleiche Datei, anderes Ergebnis");
        } else if (r3 == r1 || strcmp(m3, m1) == 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W641 6: geloeschte Datei liefert das alte Ergebnis (%d)", r3);
        }
        if (!why[0]) { /* Sprache gewechselt -> Meldung neu (in der neuen Sprache) */
            write_file(f, "kein Abbild");
            strcpy_s(lang0, sizeof lang0, sb_lang_code());
            (void)img_check_cached(f, m1, sizeof m1);
            sb_lang_set(strcmp(lang0, "de") == 0 ? "en" : "de");
            r2 = img_check_cached(f, m2, sizeof m2);
            r3 = lcfg_image_check(f, m3, sizeof m3);
            sb_lang_set(lang0);
            u8_DeleteFile(f);
            if (r2 != r3 || strcmp(m2, m3) != 0) {
                strcpy_s(why, sizeof why, "W641 6: nach Sprachwechsel alte Meldung");
            }
        }
    }
    /* 7: Sammeln */
    if (!why[0]) {
        long c0;
        ui_batch_begin();
        c0 = g_lperf.compose_n;
        redraw_all();
        redraw_rect(CX0, CY0, 100, 100);
        if (g_lperf.compose_n != c0) {
            strcpy_s(why, sizeof why, "W641 7: zusammengesetzt waehrend des Sammelns");
        }
        RedrawWindow(g_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW); /* Zeichnen mittendrin */
        if (!why[0] && g_lperf.compose_n != c0 + 1) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W641 7: Zeichnen mittendrin setzte %ldx zusammen (erwartet 1)",
                        g_lperf.compose_n - c0);
        }
        ui_batch_end();
        if (!why[0] && g_lperf.compose_n != c0 + 2) { /* Ende: redraw_all (ganzes Fenster) */
            _snprintf_s(why, sizeof why, _TRUNCATE, "W641 7: Ende setzte %ldx zusammen (erwartet 1)",
                        g_lperf.compose_n - c0 - 1);
        }
        c0 = g_lperf.compose_n;
        ui_batch_begin();
        ui_batch_end();
        if (!why[0] && g_lperf.compose_n != c0) {
            strcpy_s(why, sizeof why, "W641 7: leeres Sammeln zeichnete");
        }
        c0 = g_lperf.compose_n;
        redraw_rect(CX0, CY0, 10, 10);
        if (!why[0] && g_lperf.compose_n != c0 + 1) {
            strcpy_s(why, sizeof why, "W641 7: redraw_rect ausserhalb des Sammelns setzt nicht sofort zusammen");
        }
    }
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("74t W641 LAUNCHER-SPEED (Wechsel setzen das Bild hoechstens dreimal zusammen (vorher bis 6), Endbild frisch, Sichtbarkeit "
              "nach Regelwerk, ui_place ohne Wirkung wiederholbar, Bildratenliste wie frisch, Abbildpruefung gemerkt nur "
              "bei gleicher Datei/Sprache, Sammeln/Zeichnen dazwischen)");
    } else {
        GT_FAIL("74t W641 LAUNCHER-SPEED", "%s", why);
    }
}
