/* launcher_gui_test_w896.c - W896 QUESTIONS: Selbsttest des Abfragesystems (Faelle 74ap-74au). Nur eigene TEMP-Ordner,
 * nie die echte user.cfg (g_ucfg_test), kein Netz, kein Fenster im Vordergrund (Dialoge im Testbetrieb: g_lq_test_pick).
 *  74ap Speicher: Zeilen lesen/bauen (Laengen/Zeichen), Ersetzen/Anhaengen, unbekannte IDs/Zeilen byte-gleich,
 *       atomar (Temp-Datei, harter Link als Temp wird nicht verfolgt), zu grosse Datei bleibt unberuehrt
 *  74aq Warteschlange: Reihenfolge = Register, beantwortet/noch nicht dran/Bedingung, "Ask me later"-Zaehler
 *  74ar Register: jede Frage nennt ihren Einstellort (Hinweistext), Antworten/Standard gueltig; Dialog (Knoepfe, Esc)
 *  74as Migration Update-Pruefung: vorhandene Antwort uebernommen (nicht gefragt), offene Frage, 3x spaeter = Standard,
 *       Entwickler-Build fragt nie, Antwort setzt die Stufe
 *  74at (in W897-Umgebung, w896_loc_selftest) Reihenfolge beider Fragen "Question 1/2 of 2"
 *  74au (dto.) LoC-Frage: No / Yes mit Piloten (Dialog, Abbrechen = nur neue Piloten, Anwenden, Undo) / Yes ohne
 *       Piloten / schon in Benutzung
 *  R1 (Sicherheitspruefung 15.12.): 74av keine Buchstaben-Kuerzel + Sperrzeit, 74aw Knopftexte nur fuer einen Dialog,
 *       74ax Hangar offen / Spiel / Download (W897-Umgebung), 74ay "Included" ausgeblendet, 74az Builds ohne Version */
#include "launcher_gui_int.h"
#include "launcher_questions.h"
#include "launcher_hangar.h"
#include "launcher_wpjson.h"
#include "loc_wpreset_file.h"
#include <ctype.h>

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

int wpx_comm_in_use(void);
int wpl_set_on(int on);
int wpx_activate(const lwj_doc_t *d, int own);
extern int g_loc_wpreset;

static char s_dir[1100];

static int t_put(const char *p, const char *s, size_t n)
{
    FILE *f = NULL;
    if (u8_fopen_s(&f, p, "wb") != 0 || !f) return 0;
    if (n) fwrite(s, 1, n, f);
    fclose(f);
    return 1;
}

static size_t t_get(const char *p, char *buf, size_t cap)
{
    FILE *f = NULL;
    size_t n = 0;
    buf[0] = 0;
    if (u8_fopen_s(&f, p, "rb") != 0 || !f) return 0;
    n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = 0;
    return n;
}

static void t_path(char *out, size_t cap, const char *name)
{
    _snprintf_s(out, cap, _TRUNCATE, "%s\\%s", s_dir, name);
}

/* gespeicherter Wert einer Frage in der Test-user.cfg ("" = keiner) */
static const char *t_val(const char *id)
{
    static lq_ans_t a[LQ_MAX_ANS];
    static char v[LQ_VAL_MAX + 1];
    const lq_ans_t *x;
    int n = lq_load(g_ucfg_test, a, LQ_MAX_ANS);
    x = n > 0 ? lq_find(a, n, id) : NULL;
    strcpy_s(v, sizeof v, x ? x->val : "");
    return v;
}

static void t_picks(int a, int b)
{
    g_lq_test_pick[0] = a;
    g_lq_test_pick[1] = b;
    g_lq_test_npick = 2;
    g_lq_test_log[0] = 0;
}

/* ------------------------------------------------------------------ 74ap Speicher */
static void w896_store(int *pass, int *fail)
{
    char why[400] = "", p[1200], buf[8192];
    static char big[LQ_FILE_MAX + 64];
    lq_ans_t a, b[8];
    char *out = NULL;
    size_t on = 0;
    int n;
    /* a gueltige Zeile (auch mit CRLF), Felder */
    static const char kOk[] = "launcher_q.loadouts.community.v2=yes;1765800000;0.10.0\r\n";
    if (!lq_parse_line(kOk, sizeof kOk - 1, &a) || strcmp(a.id, "loadouts.community.v2") || strcmp(a.val, "yes") ||
        a.ts != 1765800000LL || strcmp(a.ver, "0.10.0"))
        WHY("valid line not read");
    /* b ungueltige Zeilen zaehlen nicht */
    {
        static const char *const kBad[] = {
            "launcher_q.Loc.x=yes;1;0.1",            /* Grossbuchstabe in der ID */
            "launcher_q.1abc=yes;1;0.1",             /* ID beginnt nicht mit a-z */
            "launcher_q.aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa=yes;1;0.1", /* ID 49 Zeichen */
            "launcher_q.x=y es;1;0.1",               /* Leerzeichen im Wert */
            "launcher_q.x=aaaaaaaaaaaaaaaaaaaaaaaaa;1;0.1", /* Wert 25 Zeichen */
            "launcher_q.x=yes;1a;0.1",               /* Zeit keine Zahl */
            "launcher_q.x=yes;1234567890123;0.1",    /* Zeit 13 Ziffern */
            "launcher_q.x=yes;1",                    /* Feld fehlt */
            "launcher_q.x=yes;1;0.1;extra",          /* Feld zu viel */
            "launcher_q.x=yes;1;0.1 beta",           /* Leerzeichen in der Version */
            "launcher_q.x=;1;0.1",                   /* leerer Wert */
            "launcher_q.=yes;1;0.1",                 /* leere ID */
            "launcher_qx.x=yes;1;0.1",               /* anderer Schluessel */
            " launcher_q.x=yes;1;0.1",               /* fuehrendes Leerzeichen */
        };
        size_t i;
        for (i = 0; i < sizeof kBad / sizeof kBad[0]; i++)
            if (lq_parse_line(kBad[i], strlen(kBad[i]), &a)) WHY("invalid line %u read as answer", (unsigned)i);
        if (lq_parse_line("launcher_q.x=yes\0;1;0.1", 23, &a)) WHY("NUL byte inside the line read as answer");
    }
    /* c Ersetzen: erste Fundstelle, Dubletten entfallen, alles andere byte-gleich, CRLF bleibt, kein zweiter Kopf */
    if (!why[0]) {
        static const char kIn[] = "a=1\r\nlauncher_q.x=old;1;\r\n# keep me\r\nlauncher_q.zz.future=maybe;5;9.9\r\n"
                                  "launcher_q.x=dup;2;\r\nlauncher_q.x=BROKEN\r\nz=2";
        static const char kWant[] = "a=1\r\nlauncher_q.x=yes;7;0.10.0\r\n# keep me\r\nlauncher_q.zz.future=maybe;5;9.9\r\n"
                                    "z=2";
        memset(&a, 0, sizeof a);
        strcpy_s(a.id, sizeof a.id, "x");
        strcpy_s(a.val, sizeof a.val, "yes");
        a.ts = 7;
        strcpy_s(a.ver, sizeof a.ver, "0.10.0");
        if (lq_rewrite(kIn, sizeof kIn - 1, &a, &out, &on) != 0 || on != sizeof kWant - 1 || memcmp(out, kWant, on))
            WHY("replace: %.*s", (int)(on > 200 ? 200 : on), out ? out : "");
        free(out);
        out = NULL;
    }
    /* d Anhaengen ohne Zeilenende am Dateiende: Kopf einmal, LF */
    if (!why[0]) {
        static const char kWant[] = "a=1\n" LQ_SECTION_HEAD "\nlauncher_q.x=yes;7;0.10.0\n";
        if (lq_rewrite("a=1", 3, &a, &out, &on) != 0 || on != sizeof kWant - 1 || memcmp(out, kWant, on))
            WHY("append: %.*s", (int)(on > 200 ? 200 : on), out ? out : "");
        free(out);
        out = NULL;
    }
    /* e Datei: Rundweg, zweite ID ohne zweiten Kopf, fremde Zeilen bleiben, Temp-Datei weg */
    if (!why[0]) {
        static const char kStart[] = "# user.cfg\nupdate_check=1\nlauncher_q.zz.future=maybe;5;9.9\n";
        t_path(p, sizeof p, "store.cfg");
        t_put(p, kStart, sizeof kStart - 1);
        strcpy_s(a.id, sizeof a.id, "launcher.online_updates");
        strcpy_s(a.val, sizeof a.val, "version");
        if (lq_store(p, &a) != 0) WHY("store 1");
        strcpy_s(a.id, sizeof a.id, "loadouts.community.v2");
        strcpy_s(a.val, sizeof a.val, "later-1");
        if (!why[0] && lq_store(p, &a) != 0) WHY("store 2");
        strcpy_s(a.val, sizeof a.val, "no");
        if (!why[0] && lq_store(p, &a) != 0) WHY("store 3");
        t_get(p, buf, sizeof buf);
        n = lq_load(p, b, 8);
        if (!why[0] && (strncmp(buf, kStart, sizeof kStart - 1) != 0 || !strstr(buf, LQ_SECTION_HEAD) ||
                        strstr(strstr(buf, LQ_SECTION_HEAD) + 1, LQ_SECTION_HEAD)))
            WHY("file layout: %.200s", buf);
        if (!why[0] && (n != 3 || strcmp(lq_find(b, n, "loadouts.community.v2")->val, "no") ||
                        strcmp(lq_find(b, n, "zz.future")->val, "maybe") || !lq_answered(b, n, "launcher.online_updates")))
            WHY("load after store: %d", n);
        {
            char tp[1300];
            _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s.w896tmp", p);
            if (!why[0] && u8_GetFileAttributes(tp) != INVALID_FILE_ATTRIBUTES) WHY("temp file left behind");
        }
    }
    /* f ungueltige Antwort wird nicht geschrieben (Datei unveraendert) */
    if (!why[0]) {
        char before[8192];
        t_get(p, before, sizeof before);
        strcpy_s(a.val, sizeof a.val, "Yes!");
        if (lq_store(p, &a) != -1) WHY("invalid value stored");
        t_get(p, buf, sizeof buf);
        if (!why[0] && strcmp(before, buf)) WHY("invalid value changed the file");
    }
    /* g zu grosse Datei: nichts lesen, nichts schreiben */
    if (!why[0]) {
        char bp[1200];
        size_t sz;
        t_path(bp, sizeof bp, "big.cfg");
        memset(big, '#', sizeof big);
        t_put(bp, big, LQ_FILE_MAX + 1);
        strcpy_s(a.val, sizeof a.val, "yes");
        if (lq_store(bp, &a) != -1 || lq_load(bp, b, 8) != -1) WHY("oversized file accepted");
        {
            FILE *f = NULL;
            sz = 0;
            if (u8_fopen_s(&f, bp, "rb") == 0 && f) {
                fseek(f, 0, SEEK_END);
                sz = (size_t)ftell(f);
                fclose(f);
            }
            if (!why[0] && sz != LQ_FILE_MAX + 1) WHY("oversized file changed (%u)", (unsigned)sz);
        }
        u8_DeleteFile(bp);
    }
    /* h vorhandene Temp-Datei als harter Link auf eine fremde Datei: wird entfernt, das Ziel bleibt unveraendert */
    if (!why[0]) {
        char vp[1200], tp[1300];
        wchar_t wv[1200], wt[1300];
        t_path(vp, sizeof vp, "victim.txt");
        t_put(vp, "victim", 6);
        _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s.w896tmp", p);
        u8_to_w(vp, wv, 1200);
        u8_to_w(tp, wt, 1300);
        if (!CreateHardLinkW(wt, wv, NULL)) WHY("hard link setup");
        strcpy_s(a.val, sizeof a.val, "yes");
        if (!why[0] && lq_store(p, &a) != 0) WHY("store with planted temp link");
        t_get(vp, buf, sizeof buf);
        if (!why[0] && strcmp(buf, "victim") != 0) WHY("temp link followed: victim now '%.40s'", buf);
        if (!why[0] && strcmp(lq_load(p, b, 8) > 0 ? lq_find(b, 3, "loadouts.community.v2")->val : "", "yes"))
            WHY("store after link removal");
        u8_DeleteFile(vp);
    }
    /* i fehlende Datei wird angelegt (Kopf + Zeile) */
    if (!why[0]) {
        char np[1200];
        t_path(np, sizeof np, "new.cfg");
        u8_DeleteFile(np);
        if (lq_store(np, &a) != 0 || lq_load(np, b, 8) != 1) WHY("create missing file");
        u8_DeleteFile(np);
    }
    u8_DeleteFile(p);
    if (!why[0]) {
        GT_OK("74ap W896 store: answer lines read/written with length and charset checks (id/value/time/version, NUL, "
              "extra fields refused), replace keeps everything else byte-identical (unknown ids, comments, CRLF), "
              "duplicates dropped, section head once, atomic write (planted hard-link temp not followed), oversized "
              "file left untouched, invalid answers never written");
    } else {
        GT_FAIL("74ap W896 store", "%s", why);
    }
}

/* ------------------------------------------------------------------ 74aq Warteschlange */
static void w896_queue(int *pass, int *fail)
{
    char why[300] = "", v[LQ_VAL_MAX + 1];
    lq_ans_t a[3];
    lq_qstate_t q[7] = {
        { "q.a", "", LQC_ASK },        { "q.b", "0.10.0", LQC_ASK }, { "q.c", "", LQC_NOT_NOW }, { "q.d", "", LQC_SETTLED },
        { "q.e", "", LQC_ASK },        { "q.f", "", LQC_ASK },       { "q.g", "", LQC_ASK },
    };
    int out[8], n, fin = -1;
    memset(a, 0, sizeof a);
    strcpy_s(a[0].id, sizeof a[0].id, "q.e");
    strcpy_s(a[0].val, sizeof a[0].val, "yes");
    strcpy_s(a[1].id, sizeof a[1].id, "q.f");
    strcpy_s(a[1].val, sizeof a[1].val, "later-2");
    strcpy_s(a[2].id, sizeof a[2].id, "q.g");
    strcpy_s(a[2].val, sizeof a[2].val, "later-3");
    n = lq_queue(q, 7, a, 3, "0.9.1", out, 8);
    if (n != 2 || out[0] != 0 || out[1] != 5) WHY("0.9.1: %d (%d,%d)", n, n > 0 ? out[0] : -1, n > 1 ? out[1] : -1);
    n = lq_queue(q, 7, a, 3, "0.10.0", out, 8);
    if (!why[0] && (n != 3 || out[0] != 0 || out[1] != 1 || out[2] != 5)) WHY("0.10.0: %d", n);
    n = lq_queue(q, 7, a, 3, "0.10.0", out, 1);
    if (!why[0] && (n != 1 || out[0] != 0)) WHY("cap");
    if (!why[0] && (lq_answered(a, 3, "q.f") || !lq_answered(a, 3, "q.e") || lq_answered(a, 3, "q.zz")))
        WHY("answered");
    /* Ask me later: later-1, later-2, dann Standardwert (fertig) */
    if (!why[0] && (lq_later_next("", "no", v, sizeof v, &fin) != 0 || strcmp(v, "later-1") || fin)) WHY("later 1");
    if (!why[0] && (lq_later_next(v, "no", v, sizeof v, &fin) != 0 || strcmp(v, "later-2") || fin)) WHY("later 2");
    if (!why[0] && (lq_later_next(v, "no", v, sizeof v, &fin) != 0 || strcmp(v, "no") || !fin)) WHY("later 3 -> default");
    if (!why[0] && (lq_later_count("later-0") || lq_later_count("later-12") || lq_later_count("later-") ||
                    lq_later_count("later-2") != 2))
        WHY("later count parse");
    if (!why[0] && (lq_ver_cmp("0.10.0", "0.9.1") <= 0 || lq_ver_cmp("0.9.1", "0.10.0") >= 0 || lq_ver_cmp("1.0", "1.0.0")))
        WHY("version compare");
    if (!why[0]) {
        GT_OK("74aq W896 queue: order = registry, answered/not-yet-due (since)/condition not met skipped, 'Ask me "
              "later' stays queued up to 3 times (later-1, later-2, then the question's default)");
    } else {
        GT_FAIL("74aq W896 queue", "%s", why);
    }
}

/* ------------------------------------------------------------------ 74ar Register, Hinweistext, Dialog */
static void w896_registry(int *pass, int *fail)
{
    char why[400] = "", head[300], text[2000];
    const char *lbl[SBDLG_MAXB_Q];
    int map[SBDLG_MAXB_Q], i, j, nb, dfl;
    sbdlg_t d;
    if (lq_reg_count() < 2) WHY("registry: %d questions", lq_reg_count());
    for (i = 0; i < lq_reg_count() && !why[0]; i++) {
        const lq_def_t *q = lq_reg_get(i);
        const char *h = LT(q->hint_key);
        if (!lq_id_ok(q->id) || !q->since || !q->cond || !q->apply) WHY("%s: id/since/cond/apply", q->id);
        for (j = 0; j < i && !why[0]; j++)
            if (strcmp(lq_reg_get(j)->id, q->id) == 0) WHY("%s: id twice", q->id);
        if (!why[0] && (!q->hint_key || strcmp(h, q->hint_key) == 0 || strlen(h) < 20))
            WHY("%s: no hint where to change it later", q->id);
        if (!why[0] && (strcmp(LT(q->title_key), q->title_key) == 0 || strcmp(LT(q->text_key), q->text_key) == 0))
            WHY("%s: title/text missing", q->id);
        if (!why[0] && (q->nchoice < 2 || q->nchoice > LQ_MAX_CHOICES)) WHY("%s: %d choices", q->id, q->nchoice);
        for (j = 0, dfl = 0; j < q->nchoice && !why[0]; j++) {
            if (!lq_val_ok(q->choice[j].val) || strncmp(q->choice[j].val, "later", 5) == 0 ||
                strcmp(LT(q->choice[j].label_key), q->choice[j].label_key) == 0)
                WHY("%s: choice %d", q->id, j);
            dfl |= strcmp(q->choice[j].val, q->dflt) == 0;
        }
        if (!why[0] && !dfl) WHY("%s: default is not one of the answers", q->id);
        /* Dialog: Kopf "Question k of n", Text endet mit dem Hinweis, letzter Knopf = Ask me later (Esc) */
        nb = lq_dialog_parts(q, i, 2, head, sizeof head, text, sizeof text, lbl, map);
        {
            char want[40];
            _snprintf_s(want, sizeof want, _TRUNCATE, "Question %d of 2", i + 1);
            if (!why[0] && (strncmp(head, want, strlen(want)) != 0 || !strstr(head, LT(q->title_key))))
                WHY("%s: head '%s'", q->id, head);
        }
        if (!why[0] && (strlen(text) < strlen(h) || strcmp(text + strlen(text) - strlen(h), h) != 0))
            WHY("%s: hint not in the dialog text", q->id);
        if (!why[0] && (nb < 2 || nb > SBDLG_MAXB || map[nb - 1] != -1 || strcmp(lbl[nb - 1], LT("gui.q_later"))))
            WHY("%s: buttons %d", q->id, nb);
        if (!why[0]) { /* Standardknopf (Enter) = Antwort, die nichts aendert - Opt-in nie vorausgewaehlt */
            const int db = lq_dialog_default(q, map, nb);
            if (db < 0 || db >= nb || map[db] < 0 || strcmp(q->choice[map[db]].val, q->dflt) != 0)
                WHY("%s: default button %d", q->id, db);
            sbdlg_set_choices(lbl, nb, db);
            if (!why[0] && (sbdlg_layout(&d, text, head, MB_ICONQUESTION, 0) != 0 || d.n != nb ||
                            d.id[0] != SBDLG_CHOICE0 || d.esc != SBDLG_CHOICE0 + nb - 1 ||
                            sbdlg_key(&d, VK_ESCAPE, 0) != d.esc || sbdlg_key(&d, VK_RETURN, 0) != SBDLG_CHOICE0 + db ||
                            d.bx[nb - 1] + d.bw[nb - 1] > d.w))
                WHY("%s: dialog layout", q->id);
            sbdlg_set_choices(NULL, 0, 0);
            if (!why[0] && (sbdlg_layout(&d, "x", "t", MB_YESNO, 0) != 0 || d.n != 2 || d.id[0] != IDYES))
                WHY("choices leaked into the next dialog");
        }
    }
    /* Einstellorte: Online -> Launcher-Einstellungen, LoC-Frage -> Hangar (Menuepfad wie docs/community/HANGAR.md) */
    if (!why[0] && (!strstr(LT(lq_reg_get(0)->hint_key), LT("gui.lset_title")) ||
                    !strstr(LT(lq_reg_get(1)->hint_key), LT("gui.hg_open")) ||
                    !strstr(LT(lq_reg_get(1)->hint_key), LT("gui.hg_newp"))))
        WHY("hint does not name the place in the launcher");
    if (!why[0]) {
        GT_OK("74ar W896 registry: every question names where to change it later (hint at the end of the dialog "
              "text: Online & updates -> Launcher settings, community loadouts -> Hangar > New pilots), valid ids/"
              "answers/default; dialog 'Question k of n' with the answers + 'Ask me later' (Esc), no leak into the "
              "next dialog");
    } else {
        GT_FAIL("74ar W896 registry", "%s", why);
    }
}

/* ------------------------------------------------------------------ 74as Migration Update-Pruefung */
static void w896_migrate(int *pass, int *fail)
{
    char why[400] = "", up[1200], keep[1200], buf[8192];
    const char *v0 = g_upd_ver;
    const int c0 = g_upd_cfg, a0 = g_upd_ask, on0 = g_loc_online, fs0 = g_onl_fix_srv;
    static const char kFut[] = "launcher_q.zz.future=maybe;5;9.9\n";
    int r, k;
    strcpy_s(keep, sizeof keep, g_ucfg_test);
    t_path(up, sizeof up, "user.cfg");
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, up);
    g_lq_test_ver = "0.9.1";   /* LoC-Frage (ab 0.10.0) nicht dran */
    g_lq_test_loc_ready = 0;
    g_upd_ver = "0.9.1";
    g_onl_fix_srv = 0;
    g_loc_online = 0;
    /* a vorhandene Antwort "ja" -> uebernommen, nicht gefragt */
    t_put(up, "update_check=1\n", 15);
    g_upd_cfg = 1;
    g_upd_ask = 0;
    t_picks(0, 0);
    r = lq_run();
    if (r != 0 || g_lq_test_log[0] || strcmp(t_val("launcher.online_updates"), "version"))
        WHY("existing yes: asked %d, stored '%s'", r, t_val("launcher.online_updates"));
    /* b vorhandene Antwort "nein" -> offline */
    t_put(up, "update_check=0\n", 15);
    g_upd_cfg = 0;
    if (!why[0] && (lq_run() != 0 || g_lq_test_log[0] || strcmp(t_val("launcher.online_updates"), "offline")))
        WHY("existing no: stored '%s'", t_val("launcher.online_updates"));
    /* c Entwickler-Build: nie gefragt, nichts gespeichert */
    t_put(up, "", 0);
    g_upd_ver = "";
    g_upd_cfg = -1;
    if (!why[0] && (lq_run() != 0 || g_lq_test_log[0] || t_val("launcher.online_updates")[0])) WHY("dev build asked");
    g_upd_ver = "0.9.1";
    /* d offen: dreimal "Ask me later" (Zaehler), danach Standard offline (setzt die Stufe), dann nie wieder */
    t_put(up, kFut, sizeof kFut - 1);
    g_upd_ask = 1;
    for (k = 1; k <= 3 && !why[0]; k++) {
        t_picks(LQ_PICK_LATER, 0);
        r = lq_run();
        if (r != 1 || !strstr(g_lq_test_log, "Question 1 of 1: ") || !strstr(g_lq_test_log, "|launcher.online_updates|"))
            WHY("later %d: asked %d (%.80s)", k, r, g_lq_test_log);
        else if (k < 3 && (strcmp(t_val("launcher.online_updates"), k == 1 ? "later-1" : "later-2") || g_upd_cfg != -1 ||
                           !g_upd_ask))
            WHY("later %d: stored '%s', cfg %d", k, t_val("launcher.online_updates"), g_upd_cfg);
        else if (k == 3 && (strcmp(t_val("launcher.online_updates"), "offline") || g_upd_cfg != 0 || g_upd_ask))
            WHY("3rd later: stored '%s', cfg %d", t_val("launcher.online_updates"), g_upd_cfg);
    }
    t_picks(0, 0);
    if (!why[0] && (lq_run() != 0 || g_lq_test_log[0])) WHY("asked again after the default");
    t_get(up, buf, sizeof buf);
    /* Zeile der unbekannten ID unveraendert (ohne Zeilenende: launcher_loc_online schreibt onl_save im Textmodus, CRLF) */
    if (!why[0] && (strncmp(buf, kFut, sizeof kFut - 2) != 0 || (buf[sizeof kFut - 2] != '\n' && buf[sizeof kFut - 2] != '\r')))
        WHY("unknown id line: %.160s", buf);
    /* e offen, Antwort "Version only" -> Stufe gesetzt, gespeichert */
    t_put(up, "", 0);
    g_upd_cfg = -1;
    g_upd_ask = 1;
    t_picks(1, 0);
    r = lq_run();
    if (!why[0] && (r != 1 || strcmp(t_val("launcher.online_updates"), "version") || g_upd_cfg != 1 || g_upd_ask ||
                    netm_get() != NETM_VER))
        WHY("answer version: asked %d stored '%s' cfg %d", r, t_val("launcher.online_updates"), g_upd_cfg);
    /* f ohne steelnet-Dienst ist steelnet keine waehlbare Antwort (Knopf fehlt, Auswahl = spaeter) */
    t_put(up, "", 0);
    g_upd_cfg = -1;
    g_upd_ask = 1;
    t_picks(0, 0);
    if (!why[0] && !onl_srv_on()) {
        char hd[300], tx[2000];
        const char *lb[SBDLG_MAXB_Q];
        int mp[SBDLG_MAXB_Q];
        const int nb = lq_dialog_parts(lq_reg_get(0), 0, 1, hd, sizeof hd, tx, sizeof tx, lb, mp);
        if (nb != 3 || mp[0] != NETM_VER || mp[1] != NETM_OFF || mp[2] != -1 || lq_run() != 1 ||
            strcmp(t_val("launcher.online_updates"), "later-1"))
            WHY("steelnet offered without service (%d buttons)", nb);
    }
    g_upd_ver = v0;
    g_upd_cfg = c0;
    g_upd_ask = a0;
    g_loc_online = on0;
    g_onl_fix_srv = fs0;
    g_lq_test_ver = NULL;
    g_lq_test_loc_ready = -1;
    g_lq_test_npick = 0;
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, keep);
    u8_DeleteFile(up);
    if (!why[0]) {
        GT_OK("74as W896 migration update check: existing answer (update_check 1/0) taken over without asking, dev "
              "build never asks, open question 'Ask me later' x3 -> default offline (stage set), never again, answer "
              "sets the stage (netm_set), unknown answer lines kept");
    } else {
        GT_FAIL("74as W896 migration", "%s", why);
    }
}

/* ------------------------------------------------------------------ 74av R1 Buchstaben-Kuerzel + Sperrzeit */
static void w896_r1_keys(int *pass, int *fail)
{
    char why[400] = "", head[300], text[2000];
    const char *lbl[SBDLG_MAXB_Q];
    int map[SBDLG_MAXB_Q], nb, k, vk;
    sbdlg_t d;
    for (k = 0; k < lq_reg_count() && !why[0]; k++) {
        const lq_def_t *q = lq_reg_get(k);
        int db;
        nb = lq_dialog_parts(q, 0, 1, head, sizeof head, text, sizeof text, lbl, map);
        db = lq_dialog_default(q, map, nb);
        sbdlg_set_choices(lbl, nb, db);
        if (sbdlg_layout(&d, text, head, MB_ICONQUESTION, 0) != 0) {
            WHY("%s: layout", q->id);
            break;
        }
        if (!d.noaccel || d.guard_ms != SBDLG_GUARD_MS) WHY("%s: noaccel %d guard %d", q->id, d.noaccel, d.guard_ms);
        /* kein Buchstabe waehlt eine Antwort (DE "N" -> "Nur Version", "S" -> "steelnet"; EN S/V/U), Fokus bleibt */
        for (vk = 'A'; vk <= 'Z' && !why[0]; vk++)
            if (sbdlg_key(&d, vk, 0) != 0 || d.focus != db) WHY("%s: letter %c answered/moved focus", q->id, vk);
        /* Sperrzeit: Tasten/Klicks in den ersten SBDLG_GUARD_MS ms und gehaltene Tasten zaehlen nicht */
        if (!why[0] && (!sbdlg_guarded(&d, 1000, 1000, 0) || !sbdlg_guarded(&d, 1000, 1000 + SBDLG_GUARD_MS - 1, 0) ||
                        sbdlg_guarded(&d, 1000, 1000 + SBDLG_GUARD_MS, 0) || !sbdlg_guarded(&d, 1000, 9000, 1) ||
                        !sbdlg_guarded(&d, 0xFFFFFF00u, 0x10u, 0) || sbdlg_guarded(&d, 0xFFFFFF00u, 0x300u, 0)))
            WHY("%s: guard timing", q->id);
        /* danach sicher: Enter = Standardknopf (aendert nichts), Esc = Ask me later */
        if (!why[0] && (sbdlg_key(&d, VK_RETURN, 0) != SBDLG_CHOICE0 + db || map[db] < 0 ||
                        strcmp(q->choice[map[db]].val, q->dflt) || sbdlg_key(&d, VK_ESCAPE, 0) != SBDLG_CHOICE0 + nb - 1 ||
                        map[nb - 1] != -1))
            WHY("%s: Enter/Esc not safe", q->id);
    }
    sbdlg_set_choices(NULL, 0, 0);
    /* andere Dialoge unveraendert: Kuerzel Ja/Nein (Y/N bzw. J/N), keine Sperrzeit */
    if (!why[0] && (sbdlg_layout(&d, "x", "t", MB_YESNO, 0) != 0 || d.noaccel || d.guard_ms ||
                    sbdlg_guarded(&d, 1000, 1000, 1) || !d.lbl[0][0] ||
                    sbdlg_key(&d, toupper((unsigned char)d.lbl[0][0]), 0) != IDYES))
        WHY("normal dialog lost its letters or got a guard");
    if (!why[0]) {
        GT_OK("74av W896 R1 question dialogs: no letter shortcuts (A-Z never answer or move the focus, every "
              "question), input ignored for SBDLG_GUARD_MS after the dialog appears and for held keys (auto-repeat, "
              "tick wrap-around), then Enter = answer that changes nothing, Esc = Ask me later; other dialogs keep "
              "their Y/N letters and no guard");
    } else {
        GT_FAIL("74av W896 R1 keys", "%s", why);
    }
}

/* ------------------------------------------------------------------ 74aw R1 Knopftexte nur fuer einen Dialog */
static void w896_r1_labels(int *pass, int *fail)
{
    char why[300] = "";
    const char *ch[3] = { "First", "Second", "Later" };
    sbdlg_t d;
    /* eigene Antworten: der erste Aufbau nimmt sie, jeder weitere (auch ein verschachtelter Dialog waehrend der
     * Modal-Schleife) hat die Standardknoepfe - ohne dass der Aufrufer aufraeumen muss */
    sbdlg_set_choices(ch, 3, 2);
    if (sbdlg_layout(&d, "x", "t", MB_ICONQUESTION, 0) != 0 || d.n != 3 || strcmp(d.lbl[1], "Second"))
        WHY("choices not taken");
    if (!why[0] && (sbdlg_layout(&d, "x", "t", MB_YESNO, 0) != 0 || d.n != 2 || d.id[0] != IDYES || d.noaccel ||
                    strcmp(d.lbl[0], LT("gui.dlg_yes"))))
        WHY("choices inherited by the next dialog (%d buttons, '%s')", d.n, d.lbl[0]);
    /* W894-Knopftexte (ui_choice3) ebenso */
    sbdlg_set_labels("Keep it", "Drop it");
    if (!why[0] && (sbdlg_layout(&d, "x", "t", MB_YESNOCANCEL, 0) != 0 || strcmp(d.lbl[0], "Keep it") ||
                    strcmp(d.lbl[1], "Drop it")))
        WHY("labels not taken");
    if (!why[0] && (sbdlg_layout(&d, "x", "t", MB_YESNO, 0) != 0 || strcmp(d.lbl[0], LT("gui.dlg_yes")) ||
                    strcmp(d.lbl[1], LT("gui.dlg_no"))))
        WHY("labels inherited by the next dialog ('%s')", d.lbl[0]);
    /* kein Dialog moeglich (Testbetrieb: nie ein Fenster): Vorgemerktes verfaellt trotzdem */
    if (!why[0] && g_o.shot != 0) {
        sbdlg_set_choices(ch, 3, 0);
        sbdlg_set_labels("Keep it", "Drop it");
        if (sbdlg_modal(g_hwnd, "x", "t", MB_ICONQUESTION) != -1) WHY("modal in test mode");
        else if (sbdlg_layout(&d, "x", "t", MB_YESNO, 0) != 0 || d.n != 2 || strcmp(d.lbl[0], LT("gui.dlg_yes")))
            WHY("pending labels survived a dialog that never opened");
    }
    sbdlg_set_choices(NULL, 0, 0);
    sbdlg_set_labels(NULL, NULL);
    if (!why[0]) {
        GT_OK("74aw W896 R1 button labels: custom answers/labels belong to exactly one dialog (taken and cleared by the "
              "layout, also dropped when no dialog opens) - the next or a nested dialog shows the standard buttons");
    } else {
        GT_FAIL("74aw W896 R1 labels", "%s", why);
    }
}

__declspec(noinline) void w896_gui_selftest(int *pass, int *fail)
{
    char tmp8[1024];
    size_t i;
    u8_GetTempPath(tmp8, sizeof tmp8);
    i = strlen(tmp8);
    if (i && (tmp8[i - 1] == '\\' || tmp8[i - 1] == '/')) tmp8[i - 1] = 0;
    _snprintf_s(s_dir, sizeof s_dir, _TRUNCATE, "%s\\sb_w896_%lu", tmp8, GetCurrentProcessId());
    lcfg_mkdir_p(s_dir);
    w896_store(pass, fail);
    w896_queue(pass, fail);
    w896_registry(pass, fail);
    w896_migrate(pass, fail);
    w896_r1_keys(pass, fail);
    w896_r1_labels(pass, fail);
    RemoveDirectoryA(s_dir);
}

/* ------------------------------------------------------------------ 74at/74au LoC-Frage (W897-Umgebung) */
static int t_pilots_read(uint8_t buf[3][LWPF_SIZE])
{
    int m, ok = 1;
    for (m = 0; m < 3; m++) {
        wchar_t p[1000];
        FILE *f = NULL;
        w897_t_pilot_path(p, 1000, m);
        memset(buf[m], 0, LWPF_SIZE);
        if (_wfopen_s(&f, p, L"rb") != 0 || !f) {
            ok = 0;
            continue;
        }
        if (fread(buf[m], 1, LWPF_SIZE, f) != LWPF_SIZE) ok = 0;
        fclose(f);
    }
    return ok;
}

/* frische Einstellungen: Online beantwortet (wird uebernommen), neue Piloten Werks-Ausruestung */
static void t_fresh(const char *extra)
{
    char b[400];
    _snprintf_s(b, sizeof b, _TRUNCATE, "# w896\r\nupdate_check=0\r\n%s", extra ? extra : "");
    t_put(g_ucfg_test, b, strlen(b));
    g_upd_cfg = 0;
    g_upd_ask = 0;
    wpl_set_on(0);
    hangar_close();
}

/* ------------------------------------------------------------------ 74ax-74az R1 (W897-Umgebung, nach 74au) */
static void w896_r1_loc(int *pass, int *fail, uint8_t p0[3][LWPF_SIZE], uint8_t p1[3][LWPF_SIZE])
{
    char why[400] = "";
    const char *id = "loadouts.community.v2";
    int r, g, dlg0;
    /* 74ax a Hangar offen (eigenes Fenster, Hauptfenster bedienbar): Fragen starten nicht; kommt die Antwort trotzdem
     *   (Hangar waehrend der Frage geoeffnet), aendert Yes nichts - keine Speicherung, Hangar-Auswahl unberuehrt */
    t_fresh(NULL);
    t_pilots_read(p0);
    hangar_open(HANGAR_TAB_COLL, NULL);
    dlg0 = hangar_test_q(0, NULL, NULL, NULL);
    g = lq_gate();
    if (!hangar_is_open() || g != LQG_HANGAR) WHY("gate with Hangar open: %d (open %d)", g, hangar_is_open());
    t_picks(0, 0);
    r = lq_run();
    t_pilots_read(p1);
    if (!why[0] && (r != 1 || t_val(id)[0] || g_loc_wpreset || wpx_comm_in_use() || memcmp(p0, p1, sizeof(uint8_t) * 3 * LWPF_SIZE) ||
                    !hangar_is_open() || hangar_test_q(0, NULL, NULL, NULL) != dlg0))
        WHY("Yes with Hangar open: asked %d stored '%s' wpreset %d inuse %d dialog %d", r, t_val(id), g_loc_wpreset,
            wpx_comm_in_use(), hangar_test_q(0, NULL, NULL, NULL));
    hangar_close();
    if (!why[0] && lq_gate() == LQG_HANGAR) WHY("gate still waits after the Hangar closed");
    /* b Spiel laeuft / Mod wird installiert: Yes aendert nichts, oeffnet keinen Hangar, nichts gespeichert */
    g_lq_test_busy = 1;
    t_picks(0, 0);
    r = lq_run();
    t_pilots_read(p1);
    if (!why[0] && (!lq_busy() || r != 1 || t_val(id)[0] || g_loc_wpreset || wpx_comm_in_use() ||
                    memcmp(p0, p1, sizeof(uint8_t) * 3 * LWPF_SIZE) || hangar_is_open()))
        WHY("Yes while busy: asked %d stored '%s' wpreset %d hangar %d", r, t_val(id), g_loc_wpreset, hangar_is_open());
    /* c wieder frei: beim naechsten Start erneut gefragt (kein "later" verbraucht), Yes wirkt */
    g_lq_test_busy = 0;
    t_picks(0, 0);
    r = lq_run();
    if (!why[0] && (lq_busy() || r != 1 || strcmp(t_val(id), "yes") || !wpx_comm_in_use() ||
                    !hangar_test_q(0, NULL, NULL, NULL)))
        WHY("Yes when free again: asked %d stored '%s' inuse %d", r, t_val(id), wpx_comm_in_use());
    hangar_test_q(2, NULL, NULL, NULL); /* Abbrechen, dann Undo der neuen Piloten */
    hangar_test_q(3, NULL, NULL, NULL);
    if (!why[0] && (g_loc_wpreset || wpx_comm_in_use())) WHY("cleanup undo");
    g_lq_test_busy = -1;
    if (!why[0]) {
        GT_OK("74ax W896 R1 Hangar open: questions wait while the Hangar window is open (lq_gate); an answer that "
              "arrives with the Hangar open or while a game/mod install runs changes nothing (no apply, no answer "
              "stored, Hangar selection untouched) and is asked again next start; when free, Yes works");
    } else {
        GT_FAIL("74ax W896 R1 Hangar open", "%s", why);
    }
    why[0] = 0;
    /* 74ay W930 (#272): "Included" ist nicht entfernbar/ausblendbar (frueher W896 R1: ausgeblendet -> Frage wartet) -
     *   Entfernen wird abgelehnt, der Eintrag bleibt, die Frage kommt */
    t_fresh(NULL);
    t_pilots_read(p0);
    if ((r = hangar_test_incl_remove()) != -1) WHY("remove Included: %d (refused -1 expected)", r);
    if (!why[0] && (r = hangar_test_incl_remove()) != -1) WHY("Included gone after remove (%d)", r);
    t_picks(1, 0);
    r = lq_run();
    t_pilots_read(p1);
    if (!why[0] && (r != 1 || strcmp(t_val(id), "no") || memcmp(p0, p1, sizeof(uint8_t) * 3 * LWPF_SIZE) || hangar_is_open()))
        WHY("Included kept: asked %d stored '%s'", r, t_val(id));
    if (!why[0]) {
        GT_OK("74ay W930 Included not removable: removing 'Included with Steelbound' is refused (core), the entry stays, "
              "the community question is asked");
    } else {
        GT_FAIL("74ay W930 Included not removable", "%s", why);
    }
    why[0] = 0;
    /* 74az Builds ohne gueltige Version: versionierte Fragen nie (bewusst streng), Fragen ohne since unveraendert */
    {
        lq_qstate_t q[2] = { { "q.a", "", LQC_ASK }, { "q.b", "0.10.0", LQC_ASK } };
        int out[4], n;
        if (!lq_since_due("", "") || !lq_since_due(NULL, NULL) || lq_since_due("0.10.0", "") ||
            lq_since_due("0.10.0", NULL) || lq_since_due("0.10.0", "0.9.1") || !lq_since_due("0.10.0", "0.10.0") ||
            !lq_since_due("0.10.0", "0.10.1") || !lq_since_due("0.10.0", "1.0.0") || lq_since_due("0.10.0", "dev") ||
            lq_since_due("0.10.0", "0.10 0") || lq_since_due("0.10.0", "v0.10.0"))
            WHY("since rules");
        n = lq_queue(q, 2, NULL, 0, "", out, 4);
        if (!why[0] && (n != 1 || out[0] != 0)) WHY("queue without version: %d", n);
    }
    t_fresh(NULL);
    g_lq_test_ver = "";
    t_picks(0, 0);
    r = lq_run();
    if (!why[0] && (r != 0 || strstr(g_lq_test_log, id) || t_val(id)[0] || wpx_comm_in_use() ||
                    strcmp(t_val("launcher.online_updates"), "offline")))
        WHY("build without version: asked %d stored '%s'", r, t_val(id));
    g_lq_test_ver = "0.10.0";
    if (!why[0]) {
        GT_OK("74az W896 R1 builds without a valid version: questions with 'since' are never asked or settled "
              "(empty/'dev'/'v0.10.0'), questions without 'since' unchanged, version compare as before");
    } else {
        GT_FAIL("74az W896 R1 since without version", "%s", why);
    }
}

void w896_loc_selftest(int *pass, int *fail)
{
    static uint8_t p0[3][LWPF_SIZE], p1[3][LWPF_SIZE];
    char why[400] = "";
    const char *v0 = g_upd_ver;
    const int c0 = g_upd_cfg, a0 = g_upd_ask, on0 = g_loc_online, wp0 = g_loc_wpreset;
    const char *id = "loadouts.community.v2";
    int r, np = 0, newp = -1, ws = -1;
    g_lq_test_ver = "0.10.0";
    g_lq_test_loc_ready = 1;
    g_upd_ver = "0.10.0";
    g_loc_online = 0;
    /* 74at beide Fragen offen: Reihenfolge Register, Kopf "Question k of 2", beide "spaeter" */
    t_fresh(NULL);
    g_upd_cfg = -1;
    g_upd_ask = 1;
    t_picks(LQ_PICK_LATER, LQ_PICK_LATER);
    r = lq_run();
    {
        const char *a = strstr(g_lq_test_log, "Question 1 of 2: "), *b = strstr(g_lq_test_log, "Question 2 of 2: ");
        if (r != 2 || !a || !b || a > b || !strstr(a, "|launcher.online_updates|") || !strstr(b, "|loadouts.community.v2|"))
            WHY("order: asked %d (%.120s)", r, g_lq_test_log);
        else if (strcmp(t_val(id), "later-1") || strcmp(t_val("launcher.online_updates"), "later-1"))
            WHY("both later-1");
    }
    if (!why[0]) {
        GT_OK("74at W896 order: both open questions in registry order, one per dialog, 'Question 1 of 2' / "
              "'Question 2 of 2', 'Ask me later' stored per question");
    } else {
        GT_FAIL("74at W896 order", "%s", why);
    }
    why[0] = 0;
    /* a No: nichts aendert sich (Piloten, neue Piloten, kein Hangar) */
    t_fresh(NULL);
    t_pilots_read(p0);
    t_picks(1, 0);
    r = lq_run();
    t_pilots_read(p1);
    if (r != 1 || strcmp(t_val(id), "no") || g_loc_wpreset || wpx_comm_in_use() || memcmp(p0, p1, sizeof p0) ||
        hangar_is_open() || strcmp(t_val("launcher.online_updates"), "offline"))
        WHY("No: asked %d stored '%s' wpreset %d hangar %d", r, t_val(id), g_loc_wpreset, hangar_is_open());
    /* b Yes mit Piloten: neue Piloten sofort (eigener Undo-Schritt), Apply-Dialog fuer alle Piloten + alle Saetze;
     *   Abbrechen = nur neue Piloten; Undo nimmt die neuen Piloten zurueck */
    if (!why[0]) {
        t_fresh(NULL);
        t_picks(0, 0);
        r = lq_run();
        t_pilots_read(p1);
        if (r != 1 || strcmp(t_val(id), "yes") || !g_loc_wpreset || !wpx_comm_in_use())
            WHY("Yes: asked %d stored '%s' wpreset %d inuse %d", r, t_val(id), g_loc_wpreset, wpx_comm_in_use());
        else if (!hangar_test_q(0, &np, &newp, &ws) || np != 3 || newp != 0 || ws != 1)
            WHY("Yes: apply dialog (open %d, pilots %d, newp %d, scope %d)", hangar_test_q(0, NULL, NULL, NULL), np,
                newp, ws);
        else if (memcmp(p0, p1, sizeof p0)) WHY("Yes: pilots written before the preview");
        else if (hangar_test_q(2, NULL, NULL, NULL) || (t_pilots_read(p1), memcmp(p0, p1, sizeof p0)) || !wpx_comm_in_use())
            WHY("Cancel: only new pilots expected");
        else if ((hangar_test_q(3, NULL, NULL, NULL), g_loc_wpreset) || wpx_comm_in_use())
            WHY("Undo: new pilots not restored");
    }
    /* c Yes + Anwenden im Dialog: Piloten geschrieben; Undo stellt sie wieder her (neue Piloten bleiben), zweites Undo
     *   nimmt die neuen Piloten zurueck */
    if (!why[0]) {
        t_fresh(NULL);
        t_pilots_read(p0);
        t_picks(0, 0);
        lq_run();
        hangar_test_q(1, NULL, NULL, NULL); /* Vorschau */
        r = hangar_test_q(1, NULL, NULL, NULL); /* Apply */
        t_pilots_read(p1);
        if (r || !memcmp(p0, p1, sizeof p0)) WHY("Apply: pilots unchanged (dialog %d)", r);
        else if ((hangar_test_q(3, NULL, NULL, NULL), t_pilots_read(p1), memcmp(p0, p1, sizeof p0)) || !wpx_comm_in_use())
            WHY("Undo after apply: pilots not restored");
        else if ((hangar_test_q(3, NULL, NULL, NULL), g_loc_wpreset)) WHY("2nd undo: new pilots not restored");
    }
    /* d Yes ohne Piloten: nur neue Piloten, kein Dialog */
    if (!why[0]) {
        t_fresh(NULL);
        w897_t_pilots(0);
        t_picks(0, 0);
        r = lq_run();
        if (r != 1 || strcmp(t_val(id), "yes") || !wpx_comm_in_use() || hangar_test_q(0, NULL, NULL, NULL))
            WHY("no pilots: asked %d inuse %d dialog %d", r, wpx_comm_in_use(), hangar_test_q(0, NULL, NULL, NULL));
        hangar_test_q(3, NULL, NULL, NULL);
        w897_t_pilots(1);
    }
    /* e schon in Benutzung: nicht gefragt, "in_use" gespeichert, nichts geaendert */
    if (!why[0]) {
        t_fresh(NULL);
        wpx_activate(NULL, 0); /* mitgelieferte Tabelle aktiv */
        wpl_set_on(1);
        t_pilots_read(p0);
        t_picks(1, 0);
        r = lq_run();
        t_pilots_read(p1);
        if (r != 0 || strstr(g_lq_test_log, id) || strcmp(t_val(id), "in_use") || !g_loc_wpreset ||
            memcmp(p0, p1, sizeof p0) || hangar_is_open())
            WHY("in use: asked %d stored '%s'", r, t_val(id));
        wpl_set_on(0);
    }
    if (!why[0]) {
        GT_OK("74au W896 LoC question: No changes nothing; Yes sets new pilots at once (backup + undo step) and opens "
              "the Hangar apply dialog for all pilots with all sets (preview; Cancel = new pilots only; Apply writes, "
              "Undo restores step by step); Yes without pilots = new pilots only; already in use = not asked, "
              "'in_use' stored");
    } else {
        GT_FAIL("74au W896 LoC question", "%s", why);
    }
    w896_r1_loc(pass, fail, p0, p1);
    hangar_close();
    g_upd_ver = v0;
    g_upd_cfg = c0;
    g_upd_ask = a0;
    g_loc_online = on0;
    g_loc_wpreset = wp0;
    g_lq_test_ver = NULL;
    g_lq_test_loc_ready = -1;
    g_lq_test_npick = 0;
}
