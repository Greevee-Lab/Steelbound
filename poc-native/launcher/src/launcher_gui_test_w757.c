/* launcher_gui_test_w757.c - W757 REPORT-FLUSH: GUI-Selbsttest (Fall 77j). Nur Temp-Ordner und eine Attrappe statt
 * Netz (kein Dienst, keine echten Ordner, kein Client). Prueft:
 *  1 laeuft ein Client (Attrappe), bleiben Warteschlange/Datensatz unangetastet
 *  2 Uebernahme: Datensatz + Laufmarke -> eine crash-Zeile, Warteschlange -> Versand-Ablage, fremde Zeilen verworfen,
 *    Quellen weg
 *  3 offline (Attrappe -1): alles bleibt, kein Fehlerdialog; teilweise angenommen/abgelehnt/abgebrochen
 *  4 angenommen: Ablage weg; hoechstens LNRQ_MAX Zeilen (aelteste fallen weg)
 *  5 nur Laufmarke -> crash ohne Datensatz mit eigener Version; Zustimmung aus -> alles geloescht
 *  6 Ausloeser: nur mit Zustimmung + Stufe steelnet (Probelauf g_nrq_fl_dry, nie Netz)
 *  7 Texte EN/DE: kein "naechster Online-Start von Line of Contact" mehr, "Report sent" vorhanden */
#include "launcher_gui_int.h"
#include "sb_crashtel.h"

typedef struct {
    int calls, accept_n, reject_at; /* angenommen bis accept_n, dann -1; reject_at (1-basiert) = 1 */
    char last[SBCT_QLINE];
} w757_fake;

static int w757_send(void *ctx, const char *line, char *err, size_t ecap)
{
    w757_fake *f = (w757_fake *)ctx;
    f->calls++;
    strcpy_s(f->last, sizeof f->last, line);
    if (f->reject_at == f->calls) return 1;
    if (f->calls <= f->accept_n) return 0;
    if (err && ecap) strcpy_s(err, ecap, "net");
    return -1;
}

static void w757_put(const char *dir, const char *name, const char *text)
{
    wchar_t p[700];
    FILE *f = NULL;
    if (!sbct_path(p, 700, dir, 1, name) || _wfopen_s(&f, p, L"wb") != 0 || !f) return;
    fputs(text, f);
    fclose(f);
}

static int w757_has(const char *dir, const char *name)
{
    wchar_t p[700];
    return sbct_path(p, 700, dir, 1, name) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static int w757_lines(const char *dir, const char *name, char *first, size_t cap)
{
    wchar_t p[700];
    FILE *f = NULL;
    char l[1100];
    int n = 0;
    if (first && cap) first[0] = 0;
    if (!sbct_path(p, 700, dir, 1, name) || _wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    while (fgets(l, sizeof l, f)) {
        if (n == 0 && first) strncpy_s(first, cap, l, _TRUNCATE);
        n++;
    }
    fclose(f);
    return n;
}

static void w757_clean(const char *dir)
{
    static const char *const k[] = {SBCT_QFILE, SBCT_SFILE, SBCT_FILE, SBCT_MARK};
    wchar_t p[700];
    int i;
    for (i = 0; i < 4; i++)
        if (sbct_path(p, 700, dir, 1, k[i])) DeleteFileW(p);
}

#define W757_Q1 "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"lobby\",\"ver\":\"0.9.1\",\"ed\":\"private\",\"gpu\":0}}\n"
#define W757_Q2 "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"disconnect\",\"ver\":\"0.9.1\",\"ed\":\"private\",\"gpu\":0}}\n"

__declspec(noinline) void w757_gui_selftest(int *pass, int *fail)
{
    char why[300] = "", tmp[1024], dir[1200], first[1100], blk[4096];
    wchar_t cp[700];
    sbct_rec r;
    lnrq_res_t o;
    w757_fake f;
    int keep_cfg = g_nrq_cfg, keep_on = g_loc_online, keep_fix = g_onl_fix_srv, keep_dry = g_nrq_fl_dry, i, n;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw757_nrq_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    w757_clean(dir);
    sbct_path(cp, 700, dir, 1, SBCT_FILE);
    memset(&r, 0, sizeof r);
    r.ts = sbct_now() - 60u;
    r.cls = SBCT_C_AV;
    r.exc = 0xC0000005u;
    r.mod = SBCT_M_SB_EMU;
    r.rva = 0x12ab34u;
    r.ph = SBCT_P_MATCH;
    r.game = SBCT_G_LOC;
    r.gpu = 0x10DE;
    r.ed = SBCT_E_PRIVATE;
    strcpy_s(r.ver, sizeof r.ver, "0.9.0");
    /* 1. Client laeuft: nichts angefasst */
    sbct_write(cp, &r);
    w757_put(dir, SBCT_QFILE, W757_Q1);
    w757_put(dir, SBCT_MARK, "1\n");
    g_lnrq_test_running = 1;
    memset(&f, 0, sizeof f);
    n = lnrq_flush(dir, "0.9.1", 0, w757_send, &f, &o);
    if (n != 0 || !o.busy || f.calls || !w757_has(dir, SBCT_FILE) || !w757_has(dir, SBCT_QFILE) || !w757_has(dir, SBCT_MARK) ||
        w757_has(dir, SBCT_SFILE))
        strcpy_s(why, sizeof why, "1: Client laeuft - Dateien angefasst bzw. gesendet");
    /* 2. Uebernahme: q (2 eigene + 1 fremde Zeile) + Datensatz + Marke -> 3 Zeilen in der Ablage, Quellen weg */
    g_lnrq_test_running = 0;
    w757_put(dir, SBCT_QFILE, W757_Q1 "{\"t\":\"lobby_create\",\"name\":\"Seeker\"}\n" W757_Q2);
    if (!why[0]) {
        n = lnrq_collect(dir, "0.9.1", 0, &o);
        i = w757_lines(dir, SBCT_SFILE, first, sizeof first);
        if (n != 3 || o.taken != 3 || i != 3 || strstr(first, "lobby_create") || w757_has(dir, SBCT_QFILE) ||
            w757_has(dir, SBCT_FILE) || w757_has(dir, SBCT_MARK))
            _snprintf_s(why, sizeof why, _TRUNCATE, "2: Uebernahme n=%d taken=%d Zeilen=%d", n, o.taken, i);
    }
    /* 3. offline: alles bleibt; dann 1 angenommen, 2. abgelehnt (400), 3. jetzt nicht */
    if (!why[0]) {
        memset(&f, 0, sizeof f);
        n = lnrq_flush(dir, "0.9.1", 0, w757_send, &f, &o);
        if (n != 3 || o.sent || f.calls != 1 || strcmp(o.error, "net") != 0 || w757_lines(dir, SBCT_SFILE, NULL, 0) != 3)
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: offline n=%d sent=%d calls=%d", n, o.sent, f.calls);
    }
    if (!why[0]) {
        memset(&f, 0, sizeof f);
        f.accept_n = 1;
        f.reject_at = 2;
        n = lnrq_flush(dir, "0.9.1", 0, w757_send, &f, &o);
        w757_lines(dir, SBCT_SFILE, first, sizeof first);
        if (n != 1 || o.sent != 1 || o.dropped != 1 || f.calls != 3 || !strstr(first, "\"kind\":\"crash\"") ||
            !strstr(first, "\"cls\":\"av\"") || !strstr(first, "\"ver\":\"0.9.0\""))
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: teilweise n=%d sent=%d dropped=%d calls=%d", n, o.sent, o.dropped, f.calls);
    }
    /* 4. angenommen -> Ablage weg; Obergrenze LNRQ_MAX */
    if (!why[0]) {
        memset(&f, 0, sizeof f);
        f.accept_n = 99;
        n = lnrq_flush(dir, "0.9.1", 0, w757_send, &f, &o);
        if (n != 0 || o.sent != 1 || w757_has(dir, SBCT_SFILE) || !strstr(f.last, "\"cls\":\"av\""))
            strcpy_s(why, sizeof why, "4: angenommen, Ablage bleibt");
    }
    if (!why[0]) {
        blk[0] = 0;
        for (i = 0; i < LNRQ_MAX + 2; i++) strcat_s(blk, sizeof blk, i % 2 ? W757_Q2 : W757_Q1);
        w757_put(dir, SBCT_QFILE, blk);
        n = lnrq_collect(dir, "0.9.1", 0, &o);
        if (n != LNRQ_MAX || o.dropped != 2 || w757_lines(dir, SBCT_SFILE, NULL, 0) != LNRQ_MAX)
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: Obergrenze n=%d dropped=%d", n, o.dropped);
        w757_clean(dir);
    }
    /* 5. nur Laufmarke -> crash ohne Datensatz (eigene Version, Fassung); Zustimmung aus -> alles weg */
    if (!why[0]) {
        w757_put(dir, SBCT_MARK, "1\n");
        n = lnrq_collect(dir, "0.9.1", 1, &o);
        w757_lines(dir, SBCT_SFILE, first, sizeof first);
        if (n != 1 || strcmp(first, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\",\"ver\":\"0.9.1\",\"ed\":\"community\","
                                    "\"gpu\":0,\"nd\":\"mark\"}}\n") != 0 || w757_has(dir, SBCT_MARK)) /* W858: Grund nd */
            _snprintf_s(why, sizeof why, _TRUNCATE, "5: nur Laufmarke (%.80s)", first);
    }
    /* W858: kaputter Datensatz ohne Laufmarke -> crash mit nd=bad (vorher still verworfen), Datei weg */
    if (!why[0]) {
        w757_clean(dir);
        w757_put(dir, SBCT_FILE, "");
        n = lnrq_collect(dir, "0.9.1", 0, &o);
        w757_lines(dir, SBCT_SFILE, first, sizeof first);
        if (n != 1 || !strstr(first, "\"nd\":\"bad\"") || strstr(first, "\"cls\"") || w757_has(dir, SBCT_FILE))
            _snprintf_s(why, sizeof why, _TRUNCATE, "W858: Datensatz unlesbar (%.80s)", first);
        w757_clean(dir);
    }
    if (!why[0]) {
        w757_put(dir, SBCT_QFILE, W757_Q1);
        w757_put(dir, SBCT_MARK, "1\n");
        sbct_write(cp, &r);
        lnrq_forget(dir);
        if (lnrq_pending(dir) || w757_has(dir, SBCT_SFILE) || w757_has(dir, SBCT_QFILE) || w757_has(dir, SBCT_FILE) ||
            w757_has(dir, SBCT_MARK))
            strcpy_s(why, sizeof why, "5: Zustimmung aus - nicht alles geloescht");
    }
    g_lnrq_test_running = -1;
    /* 6. Ausloeser nur mit Zustimmung + steelnet (nie Netz im Selbsttest) */
    if (!why[0]) {
        g_nrq_fl_dry = 1;
        g_nrq_fl_dry_n = 0;
        g_loc_online = 1;
        g_onl_fix_srv = 1;
        g_nrq_cfg = 0;
        if (nrq_flush_kick() != 0) strcpy_s(why, sizeof why, "6: ohne Zustimmung angestossen");
        g_nrq_cfg = 1;
        if (!why[0] && (nrq_flush_kick() != 1 || g_nrq_fl_dry_n != 1)) strcpy_s(why, sizeof why, "6: mit Zustimmung nicht angestossen");
        g_loc_online = 0;
        if (!why[0] && nrq_flush_kick() != 0) strcpy_s(why, sizeof why, "6: Stufe ohne steelnet angestossen");
    }
    /* 7. Texte */
    if (!why[0]) {
        char lang0[8];
        int l;
        strcpy_s(lang0, sizeof lang0, sb_lang_code());
        for (l = 0; l < 2 && !why[0]; l++) {
            sb_lang_set(l ? "de" : "en");
            if (strstr(LT("gui.dg_send_done"), "Line of Contact") || !LT("gui.dg_send_sent")[0] ||
                strcmp(LT("gui.dg_send_sent"), "gui.dg_send_sent") == 0 ||
                strcmp(LT("gui.dg_send_sent_done"), "gui.dg_send_sent_done") == 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "7: Text (%s)", l ? "DE" : "EN");
        }
        sb_lang_set(lang0);
    }
    w757_clean(dir);
    RemoveDirectoryA(dir);
    g_nrq_cfg = keep_cfg;
    g_loc_online = keep_on;
    g_onl_fix_srv = keep_fix;
    g_nrq_fl_dry = keep_dry;
    if (!why[0]) {
        GT_OK("77j W757 REPORT-FLUSH (Warteschlange nur ohne laufenden Client uebernehmen, Datensatz/Laufmarke -> crash, "
              "offline bleibt alles, angenommen weg, hoechstens 6, Zustimmung aus loescht, Ausloeser nur mit Zustimmung + "
              "steelnet, Texte EN/DE)");
    } else {
        GT_FAIL("77j W757 REPORT-FLUSH", "%s", why);
    }
}
