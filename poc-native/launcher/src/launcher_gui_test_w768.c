/* launcher_gui_test_w768.c - W768 PERF-REPORT: GUI-Selbsttest (Fall 77k). Nur Temp-Ordner, Attrappe statt Netz (kein
 * Dienst, keine echten Ordner, kein Client). Prueft:
 *  1 Standard aus: ohne Antwort startet das Spiel mit perf_report=0 (ohne Startdauer); Frage-Regel (nur einmal mehr nach
 *    Schliessen, nur Stufe steelnet, nicht ueber der Netzstatistik-Frage)
 *  2 Stufen: Zustimmung ohne gesehene Vorschau = 1 (sammeln, niemand sendet), danach 2 (+ perf_lboot)
 *  3 Abschalten loescht Warteschlange und Versand-Ablage der Leistungsberichte - und nur diese (Netzbericht-Dateien
 *    bleiben); umgekehrt loescht "Netzstatistik aus" keine Leistungsberichte
 *  4 Vorschau = gesendeter Inhalt: genau die Zeilen, die der Versand abgibt, je vollstaendig lesbar (Rueckrichtung
 *    bitgleich), fremde/kaputte Zeilen weder gezeigt noch gesendet; laufender Client: Warteschlange unangetastet
 *  5 keine verbotenen Felder: gesendete Zeilen haben nur die eigenen Schluessel (strenge Rueckrichtung), keine Pfade,
 *    Adressen, Namen; Vorschau nennt, was nie enthalten ist
 *  6 Ausloeser: Leistungsberichte nur mit Zustimmung + gesehener Vorschau + Stufe steelnet (Probelauf, nie Netz)
 *  7 Vorschaufenster oeffnet und schliesst (ausserhalb des Bildschirms, ohne Aktivierung); Texte EN/DE vorhanden */
#include "launcher_gui_int.h"
#include "sb_crashtel.h"
#include "sb_perfrep_core.h"

typedef struct {
    int calls;
    char got[SBPR_Q + 2][SBPR_QLINE];
} w768_fake;

static int w768_send(void *ctx, const char *line, char *err, size_t ecap)
{
    w768_fake *f = (w768_fake *)ctx;
    (void)err;
    (void)ecap;
    if (f->calls < SBPR_Q + 2) strcpy_s(f->got[f->calls], SBPR_QLINE, line);
    f->calls++;
    return 0;
}

static int w768_has(const char *dir, const char *name)
{
    wchar_t p[700];
    return sbct_path(p, 700, dir, 1, name) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static void w768_put(const char *dir, const char *name, const char *text)
{
    wchar_t p[700];
    FILE *f = NULL;
    if (!sbct_path(p, 700, dir, 1, name) || _wfopen_s(&f, p, L"wb") != 0 || !f) return;
    fputs(text, f);
    fclose(f);
}

static void w768_clean(const char *dir)
{
    static const char *const k[] = {SBPR_QFILE, SBPR_SFILE, SBCT_QFILE, SBCT_SFILE};
    wchar_t p[700];
    int i;
    for (i = 0; i < 4; i++)
        if (sbct_path(p, 700, dir, 1, k[i])) DeleteFileW(p);
}

static void w768_line(char *out, int cap, const char *id, int bots)
{
    sbpr_report r;
    sbpr_acc a;
    int i;
    memset(&r, 0, sizeof r);
    strcpy_s(r.id, sizeof r.id, id);
    strcpy_s(r.ver, sizeof r.ver, "0.9.1");
    r.ed = 1;
    r.game = SBPR_G_LOC;
    r.dur = 600;
    strcpy_s(r.cpu, sizeof r.cpu, "Test CPU 8-Core");
    strcpy_s(r.gpu, sizeof r.gpu, "Test GPU 1000");
    r.cores = 8;
    r.thr = 16;
    r.ram = 16;
    r.hz = 60;
    memset(&a, 0, sizeof a);
    for (i = 0; i < 600; i++) sbpr_acc_frame(&a, 30.0, 1.0, 0, 16.67);
    sbpr_acc_tick(&a, 33.3, 31.0, 25.0, 3.0, 2.0, 0.5);
    sbpr_acc_ctx(&a, (unsigned)bots, (unsigned)bots + 1u, 1, 12000.0, 0);
    a.secs = 20.0;
    sbpr_stats_of(&a, 1, &r.ph[SBPR_PH_COMBAT]);
    sbpr_line(out, cap, &r);
}

__declspec(noinline) void w768_gui_selftest(int *pass, int *fail)
{
    char why[300] = "", tmp[1024], dir[1200], set[400], l1[SBPR_QLINE], l2[SBPR_QLINE], blk[3 * SBPR_QLINE + 400];
    static char pvtxt[40000], pv1[16384];
    w768_fake *f = (w768_fake *)calloc(1, sizeof *f);
    lnrq_res_t o;
    int keep_cfg = g_prq_cfg, keep_seen = g_prq_seen, keep_boot = (int)g_prq_boot_ms, keep_nrq = g_nrq_cfg;
    int keep_on = g_loc_online, keep_fix = g_onl_fix_srv, keep_dry = g_nrq_fl_dry, keep_td = g_prq_test_dir;
    int n, i, k;
    if (!f) {
        GT_FAIL("77k W768 PERF-REPORT", "%s", "kein Speicher");
        return;
    }
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw768_prq_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    w768_clean(dir);
    g_prq_test_dir = 1;
    strcpy_s(g_prq_test_logs, sizeof g_prq_test_logs, dir);
    /* 1. Standard aus */
    g_prq_cfg = -1;
    g_prq_seen = 0;
    g_prq_boot_ms = 812;
    set[0] = 0;
    prq_set_append(set, sizeof set);
    if (strcmp(set, "perf_report=0") != 0) _snprintf_s(why, sizeof why, _TRUNCATE, "1: ohne Antwort %s", set);
    if (!why[0] && (!prq_should_ask(-1, 0, 1, 0, 0) || prq_should_ask(0, 0, 1, 0, 0) || prq_should_ask(1, 0, 1, 0, 0) ||
                    prq_should_ask(-1, 2, 1, 0, 0) || prq_should_ask(-1, 0, 0, 0, 0) || prq_should_ask(-1, 0, 1, 1, 0) ||
                    prq_should_ask(-1, 0, 1, 0, 1)))
        strcpy_s(why, sizeof why, "1: Frage-Regel");
    /* 2. Stufen */
    if (!why[0]) {
        g_prq_cfg = 1;
        set[0] = 0;
        prq_set_append(set, sizeof set);
        if (strcmp(set, "perf_report=1;perf_lboot=812") != 0) _snprintf_s(why, sizeof why, _TRUNCATE, "2: ohne Vorschau %s", set);
        g_prq_seen = 1;
        set[0] = 0;
        strcpy_s(set, sizeof set, "net_report=1");
        prq_set_append(set, sizeof set);
        if (!why[0] && strcmp(set, "net_report=1;perf_report=2;perf_lboot=812") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "2: mit Vorschau %s", set);
    }
    /* 3. Abschalten loescht genau die Leistungsberichte */
    w768_line(l1, sizeof l1, "0a1b2c3d", 9);
    w768_line(l2, sizeof l2, "11223344", 3);
    if (!why[0]) {
        _snprintf_s(blk, sizeof blk, _TRUNCATE, "%s\n", l1);
        w768_put(dir, SBPR_QFILE, blk);
        w768_put(dir, SBPR_SFILE, blk);
        w768_put(dir, SBCT_QFILE, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"lobby\"}}\n");
        prq_set(0);
        if (w768_has(dir, SBPR_QFILE) || w768_has(dir, SBPR_SFILE) || !w768_has(dir, SBCT_QFILE))
            strcpy_s(why, sizeof why, "3: Abschalten - Leistungsberichte nicht geloescht bzw. Netzbericht mitgeloescht");
        w768_put(dir, SBPR_QFILE, blk);
        g_lnrq_test_running = 0;
        lnrq_forget(dir);
        if (!why[0] && (!w768_has(dir, SBPR_QFILE) || w768_has(dir, SBCT_QFILE)))
            strcpy_s(why, sizeof why, "3: Netzstatistik aus loescht Leistungsberichte (bzw. eigene nicht)");
        g_prq_cfg = 1;
        w768_clean(dir);
    }
    /* 4. Vorschau = gesendeter Inhalt */
    if (!why[0]) {
        g_lnrq_test_running = 1; /* Client laeuft: Warteschlange gehoert ihm */
        _snprintf_s(blk, sizeof blk, _TRUNCATE, "%s\n", l1);
        w768_put(dir, SBPR_QFILE, blk);
        n = lprq_flush(dir, w768_send, f, &o);
        if (!o.busy || f->calls || !w768_has(dir, SBPR_QFILE)) strcpy_s(why, sizeof why, "4: Client laeuft - Warteschlange angefasst");
        g_lnrq_test_running = 0;
        /* Warteschlange: zwei eigene Zeilen, eine fremde (unbekannter Schluessel), eine kaputte */
        _snprintf_s(blk, sizeof blk, _TRUNCATE, "%s\n{\"t\":\"perf_report\",\"r\":{\"v\":1,\"id\":\"deadbeef\",\"game\":\"sb\","
                                                "\"name\":\"Seeker\"}}\nhello C:\\Users\\x\n%s\n", l1, l2);
        w768_put(dir, SBPR_QFILE, blk);
        prq_preview_text(pvtxt, sizeof pvtxt, &n);
        memset(f, 0, sizeof *f);
        k = lprq_flush(dir, w768_send, f, &o);
        if (!why[0] && (k != 0 || o.sent != 2 || f->calls != 2))
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: Versand k=%d sent=%d calls=%d (Vorschau %d)", k, o.sent, f->calls, n);
        /* die fremde Zeile (unbekannter Schluessel "name") hat die Grundform, besteht aber die strenge Rueckrichtung
         * nicht: weder gezeigt noch gesendet */
        for (i = 0; !why[0] && i < f->calls; i++) {
            int lp = sbpr_preview(f->got[i], pv1, sizeof pv1);
            if (lp > 0 ? !strstr(pvtxt, pv1) : !strstr(pvtxt, f->got[i]))
                _snprintf_s(why, sizeof why, _TRUNCATE, "4: gesendete Zeile %d fehlt in der Vorschau", i + 1);
        }
        if (!why[0] && (n != 2 || strstr(pvtxt, "Seeker") || strstr(pvtxt, "deadbeef") || !strstr(pvtxt, "0a1b2c3d") || !strstr(pvtxt, "11223344") || strstr(pvtxt, "hello") ||
                        !strstr(pvtxt, "bots 9") || !strstr(pvtxt, "Never included")))
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: Vorschau unvollstaendig (n=%d)", n);
        if (!why[0] && (w768_has(dir, SBPR_QFILE) || w768_has(dir, SBPR_SFILE))) strcpy_s(why, sizeof why, "4: nach Versand liegt noch etwas");
    }
    /* 5. keine verbotenen Felder: eigene Zeilen streng in eigener Form */
    if (!why[0]) {
        sbpr_report q;
        for (i = 0; i < 2 && !why[0]; i++) {
            const char *s = i ? l2 : l1;
            if (sbpr_parse(s, &q) != 1 || strchr(s, '\\') || strstr(s, "Users") || strstr(s, "name") || strstr(s, "pilot") ||
                strstr(s, "gamertag") || strstr(s, "ip\""))
                _snprintf_s(why, sizeof why, _TRUNCATE, "5: Zeile %d nicht in eigener Form", i + 1);
        }
    }
    /* 6. Ausloeser */
    if (!why[0]) {
        g_nrq_fl_dry = 1;
        g_nrq_fl_dry_n = 0;
        g_loc_online = 1;
        g_onl_fix_srv = 1;
        g_nrq_cfg = 0;
        g_prq_cfg = 1;
        g_prq_seen = 0;
        if (nrq_flush_kick() != 0) strcpy_s(why, sizeof why, "6: vor der Vorschau angestossen");
        g_prq_seen = 1;
        if (!why[0] && (nrq_flush_kick() != 1 || g_nrq_fl_dry_n != 1)) strcpy_s(why, sizeof why, "6: mit Vorschau nicht angestossen");
        g_prq_cfg = 0;
        if (!why[0] && nrq_flush_kick() != 0) strcpy_s(why, sizeof why, "6: ohne Zustimmung angestossen");
        g_prq_cfg = 1;
        g_loc_online = 0;
        if (!why[0] && nrq_flush_kick() != 0) strcpy_s(why, sizeof why, "6: Stufe ohne steelnet angestossen");
    }
    g_lnrq_test_running = -1;
    /* 7. Fenster + Texte */
    if (!why[0]) {
        char lang0[8];
        int l;
        static const char *const keys[] = {"gui.prq_title", "gui.prq_text", "gui.prq_yes", "gui.prq_no", "gui.lset_perf",
                                           "gui.lset_perf_pv", "gui.prv_title", "gui.prv_head", "gui.prv_none",
                                           "gui.prv_send", "gui.prv_off", "gui.prv_review"};
        _snprintf_s(blk, sizeof blk, _TRUNCATE, "%s\n", l1);
        w768_put(dir, SBPR_SFILE, blk);
        g_prq_seen = 0;
        prq_preview_modal(2, 1);
        if (g_prq_seen) strcpy_s(why, sizeof why, "7: Selbsttest-Fenster setzt 'gesehen'");
        strcpy_s(lang0, sizeof lang0, sb_lang_code());
        for (l = 0; l < 2 && !why[0]; l++) {
            sb_lang_set(l ? "de" : "en");
            for (i = 0; i < (int)(sizeof keys / sizeof keys[0]) && !why[0]; i++)
                if (!LT(keys[i])[0] || strcmp(LT(keys[i]), keys[i]) == 0)
                    _snprintf_s(why, sizeof why, _TRUNCATE, "7: Text %s fehlt (%s)", keys[i], l ? "DE" : "EN");
            if (!why[0] && (!strstr(LT("gui.prq_text"), "30") || strstr(LT("gui.prq_text"), " we ")))
                _snprintf_s(why, sizeof why, _TRUNCATE, "7: Fragetext (%s)", l ? "DE" : "EN");
        }
        sb_lang_set(lang0);
    }
    w768_clean(dir);
    RemoveDirectoryA(dir);
    free(f);
    g_prq_cfg = keep_cfg;
    g_prq_seen = keep_seen;
    g_prq_boot_ms = (unsigned)keep_boot;
    g_nrq_cfg = keep_nrq;
    g_loc_online = keep_on;
    g_onl_fix_srv = keep_fix;
    g_nrq_fl_dry = keep_dry;
    g_prq_test_dir = keep_td;
    if (!why[0]) {
        GT_OK("77k W768 PERF-REPORT (Standard aus, Stufen 0/1/2, Abschalten loescht nur Leistungsberichte, Vorschau = "
              "gesendeter Inhalt, eigene Form ohne verbotene Felder, Ausloeser erst nach Vorschau + steelnet, Fenster, "
              "Texte EN/DE)");
    } else {
        GT_FAIL("77k W768 PERF-REPORT", "%s", why);
    }
}
