/* perfrep_selftest.c - W768 PERF-REPORT: reiner Kern des Leistungsberichts (sb_perfrep_core.c).
 * Faelle: Histogramm/Perzentile/Lows, Engpass-Regeln, Problemfenster, Zeile <-> Rueckrichtung (bitgleich), Vorschau zeigt
 * jedes Feld der Zeile, verbotene Inhalte (Pfade, Namen, Adressen) kommen nie in die Zeile, Formpruefung, Warteschlange
 * (hoechstens SBPR_Q, aelteste weg, fremde Zeilen verworfen, Vergessen loescht). Kein Spiel, kein Fenster, kein Netz. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "sb_perfrep_core.h"
#include "sb_crashtel.h" /* W780: sbct_vram_class */
#include "sb_gpumem.h"   /* W780: Auswahlregel/Umrechnung */
#include "wd_fx.h"      /* W786: Auftragskern des Diagnose-Threads (Watchdog) */

static int g_ok, g_n;
#define CHECK(c, ...) do { g_n++; if (c) g_ok++; else { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void fill(sbpr_acc *a, int n, double ft, double tgt)
{
    int i;
    for (i = 0; i < n; i++) sbpr_acc_frame(a, ft, 1.0, 0, tgt);
}

static void t_stats(void)
{
    sbpr_acc a;
    sbpr_stats s;
    int i;
    memset(&a, 0, sizeof a);
    for (i = 0; i < 990; i++) sbpr_acc_frame(&a, 16.6, 2.0, 0, 16.67);
    for (i = 0; i < 9; i++) sbpr_acc_frame(&a, 60.0, 2.0, 1, 16.67);
    sbpr_acc_frame(&a, 300.0, 2.0, 0, 16.67);
    a.secs = 17.0;
    sbpr_stats_of(&a, 1, &s);
    CHECK(s.on && s.frames == 1000, "on/frames %d %u", s.on, s.frames);
    CHECK(s.p50 >= 163 && s.p50 <= 168, "p50 %u", s.p50);
    CHECK(s.p95 >= 163 && s.p95 <= 168, "p95 %u", s.p95);
    CHECK(s.p99 >= 163 && s.p99 <= 168, "p99 %u (990 von 1000 Bildern 16,6 ms)", s.p99);
    CHECK(s.low1 >= 800 && s.low1 <= 900, "low1 %u (Mittel aus 9x60 + 1x300 = 84 ms)", s.low1);
    CHECK(s.low01 >= 2900 && s.low01 <= 3300, "low01 %u (Fach 300-350 ms)", s.low01);
    CHECK(s.sp50 == 10 && s.sp100 == 1 && s.sp250 == 1, "spikes %u %u %u", s.sp50, s.sp100, s.sp250);
    CHECK(s.held == 9, "held %u", s.held);
    CHECK(s.tgt == 167, "tgt %u", s.tgt);
    CHECK(!s.gpu_known, "gpu unbekannt");
    /* zu wenig Daten */
    memset(&a, 0, sizeof a);
    fill(&a, 10, 16.6, 16.67);
    a.secs = 0.2;
    sbpr_stats_of(&a, 0, &s);
    CHECK(!s.on, "zu wenig Daten -> aus");
    CHECK(sbpr_bin(0.1) == 0 && sbpr_bin(49.9) == 99 && sbpr_bin(50.0) == 100 && sbpr_bin(5000.0) == SBPR_NB - 1, "Faecher");
}

static void t_bneck(void)
{
    /* Ziel erreicht */
    CHECK(sbpr_bneck(167, 170, 167, 90, 5, 10, 95, 1, 0, 1) == SBPR_B_OK, "ok trotz hoher Last");
    /* GPU */
    CHECK(sbpr_bneck(300, 400, 167, 30, 10, 60, 92, 1, 0, 0) == SBPR_B_GPU, "gpu");
    /* Emulation */
    CHECK(sbpr_bneck(300, 400, 167, 80, 10, 5, 40, 1, 5, 0) == SBPR_B_CPU_EMU, "cpu_emu");
    /* Bots */
    CHECK(sbpr_bneck(300, 400, 167, 80, 10, 5, 40, 1, 40, 0) == SBPR_B_CPU_BOTS, "cpu_bots");
    /* Render */
    CHECK(sbpr_bneck(300, 400, 167, 30, 60, 5, 40, 1, 0, 0) == SBPR_B_RENDER, "render");
    /* Pacing */
    CHECK(sbpr_bneck(300, 400, 167, 30, 10, 50, 30, 1, 0, 1) == SBPR_B_PACING, "pacing");
    /* ohne GPU-Zeit, ohne VSync, langer Present -> gpu */
    CHECK(sbpr_bneck(300, 400, 167, 30, 10, 50, 0, 0, 0, 0) == SBPR_B_GPU, "gpu ueber Present");
    CHECK(sbpr_bneck_name(SBPR_B_CPU_BOTS) && !strcmp(sbpr_bneck_name(SBPR_B_CPU_BOTS), "cpu_bots"), "Name");
    CHECK(!sbpr_bneck_name(0) && !sbpr_bneck_name(SBPR_B_N), "ungueltige Namen");
}

static void sec(sbpr_acc *s, double ft)
{
    memset(s, 0, sizeof *s);
    fill(s, (int)(1000.0 / ft), ft, 16.67);
    s->secs = 1.0;
}

static void t_pwin(void)
{
    sbpr_pwin p;
    sbpr_acc s;
    int i;
    memset(&p, 0, sizeof p);
    for (i = 0; i < 5; i++) { sec(&s, 16.6); sbpr_pwin_sec(&p, &s, SBPR_PH_MISSION, 1); }
    CHECK(p.n == 0, "gute Sekunden -> kein Fenster");
    for (i = 0; i < 2; i++) { sec(&s, 40.0); sbpr_pwin_sec(&p, &s, SBPR_PH_COMBAT, 1); }
    sec(&s, 16.6); sbpr_pwin_sec(&p, &s, SBPR_PH_COMBAT, 1);
    CHECK(p.n == 0, "2 schlechte Sekunden reichen nicht");
    for (i = 0; i < 6; i++) { sec(&s, 40.0); sbpr_pwin_sec(&p, &s, SBPR_PH_COMBAT, 1); }
    sec(&s, 16.6); sbpr_pwin_sec(&p, &s, SBPR_PH_COMBAT, 1);
    CHECK(p.n == 1 && p.w[0].phase == SBPR_PH_COMBAT && p.w[0].st.secs == 6, "Fenster 6 s Kampf (n=%d secs=%u)", p.n,
          p.n ? p.w[0].st.secs : 0);
    CHECK(p.n == 1 && p.w[0].st.mean >= 395 && p.w[0].st.mean <= 405, "Mittel im Fenster %u", p.n ? p.w[0].st.mean : 0);
    /* Phasenwechsel schliesst */
    for (i = 0; i < 3; i++) { sec(&s, 40.0); sbpr_pwin_sec(&p, &s, SBPR_PH_MISSION, 1); }
    for (i = 0; i < 3; i++) { sec(&s, 40.0); sbpr_pwin_sec(&p, &s, SBPR_PH_COMBAT, 1); }
    sbpr_pwin_flush(&p, 1);
    CHECK(p.n == 3, "Phasenwechsel trennt (n=%d)", p.n);
    /* voll: kuerzeste ersetzt, wenn laenger */
    for (i = 0; i < 4; i++) { sec(&s, 40.0); sbpr_pwin_sec(&p, &s, SBPR_PH_MENU, 1); }
    sbpr_pwin_flush(&p, 1);
    CHECK(p.n == SBPR_PW, "voll %d", p.n);
    for (i = 0; i < 20; i++) { sec(&s, 40.0); sbpr_pwin_sec(&p, &s, SBPR_PH_MENU, 1); }
    sbpr_pwin_flush(&p, 1);
    {
        int has20 = 0, has3 = 0;
        for (i = 0; i < p.n; i++) { if (p.w[i].st.secs == 20) has20 = 1; if (p.w[i].st.secs == 3) has3++; }
        CHECK(p.n == SBPR_PW && has20 && has3 == 1, "laengstes behalten, ein kurzes ersetzt (has3=%d)", has3);
    }
    /* Standbild (eine Sekunde ohne Bild ausser einem langen) */
    memset(&s, 0, sizeof s);
    sbpr_acc_frame(&s, 1800.0, 0.0, 0, 16.67);
    CHECK(sbpr_sec_bad(&s), "Standbild ist schlecht");
}

static void mk_report(sbpr_report *r)
{
    sbpr_acc a;
    int i;
    memset(r, 0, sizeof *r);
    strcpy_s(r->id, sizeof r->id, "0a1b2c3d");
    strcpy_s(r->ver, sizeof r->ver, "0.9.1");
    r->ed = 1;
    r->game = SBPR_G_LOC;
    r->dur = 1834;
    strcpy_s(r->cpu, sizeof r->cpu, "AMD Ryzen(TM) 7 5800X3D 8-Core Processor   ");
    strcpy_s(r->gpu, sizeof r->gpu, "NVIDIA GeForce RTX 3080");
    strcpy_s(r->drv, sizeof r->drv, "32.0.15.6094");
    strcpy_s(r->os, sizeof r->os, "10.0.26200");
    strcpy_s(r->cmp, sizeof r->cmp, "win");
    r->cores = 8; r->thr = 16; r->gven = 0x10DE; r->ram = 32; r->vram = 12; r->dw = 2560; r->dh = 1440; r->hz = 144;
    r->pre = -1; r->bw = 1920; r->bh = 1440; r->rs = 0; r->aa = 1; r->ipf = 120; r->vs = 1; r->wm = 1; r->rthr = 1;
    r->tick = 30; r->xb = 0x13;
    r->bt[0] = 812; r->bt[1] = 2300; r->bt[2] = 140; r->bt[3] = 4100; r->bt[4] = 9800;
    r->ld[0] = 2; r->ld[1] = 8200; r->ld[2] = 9100;
    r->lw[0] = 2; r->lw[1] = 1500; r->lw[2] = 2100;
    for (i = 0; i < SBPR_PH_N; i++) {
        memset(&a, 0, sizeof a);
        fill(&a, 3000, i == SBPR_PH_COMBAT ? 30.0 : 8.3, 8.33);
        sbpr_acc_tick(&a, 33.3, i == SBPR_PH_COMBAT ? 31.0 : 12.0, 25.0, 3.0, 2.0, 0.5);
        sbpr_acc_gpu(&a, 4.0);
        sbpr_acc_ctx(&a, i ? 9 : 0, i ? 10 : 1, 1, i == SBPR_PH_COMBAT ? 12000.0 : 0.0, 1);
        a.secs = 60.0;
        sbpr_stats_of(&a, 1, &r->ph[i]);
    }
    r->npw = 1;
    r->pw[0].phase = SBPR_PH_COMBAT;
    r->pw[0].st = r->ph[SBPR_PH_COMBAT];
}

static void t_line(void)
{
    sbpr_report r, q;
    char line[SBPR_QLINE], again[SBPR_QLINE];
    static char pv[16384];
    int n, k;
    mk_report(&r);
    n = sbpr_line(line, sizeof line, &r);
    CHECK(n > 0 && n < 2048, "Zeile %d Byte", n);
    CHECK(sbpr_qline_ok(line, (size_t)n), "eigene Form");
    CHECK(strstr(line, "\"cpu\":\"AMD Ryzen 7 5800X3D 8-Core Processor\"") != NULL, "CPU bereinigt: %s", line);
    CHECK(r.ph[SBPR_PH_COMBAT].bneck == SBPR_B_CPU_BOTS, "Kampf mit 9 Bots, Bot-Anteil 36 %% -> cpu_bots (%d)",
          r.ph[SBPR_PH_COMBAT].bneck);
    CHECK(r.ph[SBPR_PH_MENU].bneck == SBPR_B_OK, "Menue ok");
    CHECK(sbpr_parse(line, &q) == 1, "Rueckrichtung");
    k = sbpr_line(again, sizeof again, &q);
    CHECK(k == n && !strcmp(again, line), "bitgleich nach Rueckrichtung");
    n = sbpr_preview(line, pv, sizeof pv);
    CHECK(n > 0, "Vorschau");
    CHECK(strstr(pv, "0a1b2c3d") && strstr(pv, "NVIDIA GeForce RTX 3080") && strstr(pv, "32.0.15.6094") &&
          strstr(pv, "2560 x 1440 at 144 Hz") && strstr(pv, "cpu_bots") && strstr(pv, "combat") && strstr(pv, "bots 9"),
          "Vorschau zeigt die Felder");
    /* jeder Zahlwert der Zeile steht in der Vorschau (Stichprobe: alle Kopf-Zahlen) */
    CHECK(strstr(pv, "812") && strstr(pv, "2300") && strstr(pv, "9800") && strstr(pv, "8200") && strstr(pv, "1500"),
          "Start/Laden in der Vorschau");
    /* verbotene Inhalte: Pfade, Benutzer, Adressen gelangen nicht in die Zeile */
    strcpy_s(r.cpu, sizeof r.cpu, "C:\\Users\\Max\\cpu \"x\"");
    strcpy_s(r.gpu, sizeof r.gpu, "GPU <script> 192.168.1.2");
    strcpy_s(r.ver, sizeof r.ver, "0.9\\..\"");
    strcpy_s(r.drv, sizeof r.drv, "1.2.3");
    strcpy_s(r.cmp, sizeof r.cmp, "Wine 9 /home/x");
    n = sbpr_line(line, sizeof line, &r);
    CHECK(n > 0 && !strchr(line, '\\') && !strstr(line, "Users\\") && !strstr(line, "<") && sbpr_qline_ok(line, (size_t)n),
          "nur erlaubte Zeichen: %s", line);
    CHECK(!strstr(line, "\"ver\"") && !strstr(line, "\"drv\"") && !strstr(line, "\"cmp\""), "ungueltige Felder weggelassen");
    /* Formpruefung */
    CHECK(!sbpr_qline_ok("{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\"}}", 44), "fremde Art");
    CHECK(!sbpr_qline_ok("{\"t\":\"perf_report\",\"r\":{\"v\":1,\"id\":\"a\\b\"}}", 44), "Backslash");
    CHECK(sbpr_parse("{\"t\":\"perf_report\",\"r\":{\"v\":1,\"id\":\"0a1b2c3d\",\"game\":\"sb\",\"name\":\"x\"}}", &q) == 0,
          "unbekannter Schluessel -> verworfen");
    CHECK(sbpr_preview("{\"t\":\"perf_report\",\"r\":{\"v\":1,\"id\":\"0a1b2c3d\",\"game\":\"sb\" ,\"dur\":1}}", pv, sizeof pv) < 0,
          "nicht bitgleich -> keine Vorschau");
    { /* W858: Spieltakt je Abschnitt (Soll + gemessen) - LoC-Mission 20 Hz statt game_tick 30 */
        sbpr_acc a;
        int i;
        mk_report(&r);
        for (i = 0; i < SBPR_PH_N; i++) r.tk[i] = sbpr_tick_nominal(1, i, 30u, 20u);
        CHECK(r.tk[0] == 30 && r.tk[1] == 20 && r.tk[2] == 20 && sbpr_tick_nominal(0, SBPR_PH_MISSION, 30u, 20u) == 30 &&
                  sbpr_tick_nominal(0, SBPR_PH_MISSION, 25u, 0u) == 25,
              "W858: Soll-Takt LoC Menue 30 / Mission 20 / Kampf 20, SB 30 bzw. PAL 25");
        memset(&a, 0, sizeof a);
        for (i = 0; i < 1190; i++) sbpr_acc_tick(&a, 50.4, 10.0, 8.0, 1.0, 0.0, 0.2);
        a.secs = 60.0;
        r.tkm[1] = sbpr_tick_measured(&a);
        CHECK(r.tkm[1] == 198 && sbpr_tick_measured(NULL) == 0, "W858: gemessen 19.8 Ticks/s (x10 = %u)", r.tkm[1]);
        n = sbpr_line(line, sizeof line, &r);
        CHECK(n > 0 && strstr(line, "\"tick\":30,") && strstr(line, "\"tk\":[30,20,20],\"tkm\":[0,198,0]") &&
                  sbpr_parse(line, &q) == 1 && q.tk[1] == 20 && q.tkm[1] == 198,
              "W858: Zeile traegt tk/tkm, tick bleibt Grundtakt, Rueckrichtung");
        k = sbpr_line(again, sizeof again, &q);
        CHECK(k == n && !strcmp(again, line), "W858: bitgleich nach Rueckrichtung (mit tk)");
        CHECK(sbpr_preview(line, pv, sizeof pv) > 0 && strstr(pv, "game tick: 20 Hz expected, 19.8 ticks/s measured"),
              "W858: Vorschau zeigt den Takt je Abschnitt");
        mk_report(&r);
        n = sbpr_line(line, sizeof line, &r);
        CHECK(n > 0 && !strstr(line, "\"tk\""), "W858: ohne Takt-Angabe kein Feld (alte Zeilen bleiben bitgleich)");
    }
    {
        char id1[9], id2[9];
        sbpr_rand_id(id1);
        sbpr_rand_id(id2);
        CHECK(strlen(id1) == 8 && strcmp(id1, id2) != 0, "Zufallsnummer je Bericht neu");
    }
}

static void t_queue(void)
{
    char dir[MAX_PATH], line[SBPR_QLINE];
    static char rd[SBPR_Q + 2][SBPR_QLINE];
    sbpr_report r;
    wchar_t wq[MAX_PATH];
    FILE *f = NULL;
    int i, n;
    GetTempPathA(sizeof dir, dir);
    strcat_s(dir, sizeof dir, "sb_perfrep_selftest");
    CreateDirectoryA(dir, NULL);
    sbpr_q_forget(dir, 0);
    mk_report(&r);
    for (i = 0; i < 5; i++) {
        r.dur = 100u + (unsigned)i;
        sbpr_line(line, sizeof line, &r);
        CHECK(sbpr_q_push(dir, 0, SBPR_QFILE, line), "push %d", i);
    }
    n = sbpr_q_read(dir, 0, SBPR_QFILE, rd, SBPR_Q + 2);
    CHECK(n == SBPR_Q, "hoechstens %d Zeilen (%d)", SBPR_Q, n);
    CHECK(n == SBPR_Q && strstr(rd[0], "\"dur\":102") && strstr(rd[SBPR_Q - 1], "\"dur\":104"), "aelteste verworfen");
    /* fremde Zeile in der Datei wird nie gelesen */
    MultiByteToWideChar(CP_ACP, 0, dir, -1, wq, MAX_PATH);
    {
        char p[MAX_PATH];
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", dir, SBPR_QFILE);
        if (fopen_s(&f, p, "ab") == 0 && f) {
            fputs("{\"t\":\"perf_report\",\"r\":{\"v\":1,\"x\":\"C:\\\\Users\"}}\nhello\n", f);
            fclose(f);
        }
    }
    n = sbpr_q_read(dir, 0, SBPR_QFILE, rd, SBPR_Q + 2);
    CHECK(n == SBPR_Q, "fremde Zeilen verworfen (%d)", n);
    CHECK(sbpr_q_count(dir, 0, SBPR_QFILE) == SBPR_Q, "count");
    sbpr_q_write(dir, 0, SBPR_SFILE, rd, 1);
    CHECK(sbpr_q_count(dir, 0, SBPR_SFILE) == 1, "Ablage");
    sbpr_q_forget(dir, 0);
    CHECK(sbpr_q_count(dir, 0, SBPR_QFILE) == 0 && sbpr_q_count(dir, 0, SBPR_SFILE) == 0, "Vergessen loescht beides");
    RemoveDirectoryA(dir);
}

/* Beleg: perfrep_selftest --preview DATEI - jede gueltige Zeile der Warteschlange als Vorschau (wie der Launcher) */
static int preview_file(const char *path)
{
    static char line[SBPR_QLINE + 8], pv[16384];
    FILE *f = NULL;
    int n = 0;
    if (fopen_s(&f, path, "rb") != 0 || !f) return 2;
    while (fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (sbpr_preview(line, pv, sizeof pv) > 0) {
            printf("%s%s", n ? "\n----\n" : "", pv);
            n++;
        } else {
            printf("(Zeile ohne gueltige Vorschau verworfen)\n");
        }
    }
    fclose(f);
    return n > 0 ? 0 : 1;
}

/* W780 GPU-VRAM-32BIT: Auswahlregel des Grafikspeichers, Umrechnung, Klassen (Leistungs- und Absturzbericht),
 * Fotomodus-Grenzen, strenge Rueckrichtung des Feldes. Werte ueber 4 GB simuliert. */
static void t_vram(void)
{
    const unsigned long long MB = 1048576ull, G24 = 24564ull * MB, G8 = 8192ull * MB;
    unsigned long long trunc = G24 & 0xFFFFFFFFull; /* was ein 32-Bit-SIZE_T aus 24564 MB macht */
    sbpr_report r, q;
    char line[SBPR_QLINE], pv[16384];
    double rm, tm;
    int src, n;
    /* Auswahl: D3DKMT (64 Bit) gewinnt, auch ueber 4 GB */
    CHECK(sb_gpumem_pick(1, G24, trunc, 32u, &src) == G24 && src == SB_GM_SRC_KMT, "kmt 24 GB");
    CHECK(sb_gpumem_mb(G24) == 24564u, "24564 MB (%u)", sb_gpumem_mb(G24));
    CHECK(sb_gpumem_mb(4096ull * MB + 1ull) == 4096u && sb_gpumem_mb(5ull << 40) == 5u * 1048576u, "MB ueber 4 GB");
    CHECK(sb_gpumem_mb(~0ull) == 0xFFFFFFFFu && sb_gpumem_mb(0) == 0u, "MB gesaettigt / 0 bleibt unbekannt");
    /* Rueckfall: ohne D3DKMT ist ein 32-Bit-DXGI-Wert nie verwendbar (abgeschnitten) -> unbekannt */
    CHECK(sb_gpumem_pick(0, 0, trunc, 32u, &src) == 0 && src == SB_GM_SRC_NONE, "32-Bit-DXGI -> unbekannt");
    CHECK(sb_gpumem_pick(0, 0, 2048ull * MB, 32u, &src) == 0 && src == SB_GM_SRC_NONE, "auch kleine 32-Bit-Werte nicht");
    CHECK(sb_gpumem_pick(1, 0, trunc, 32u, &src) == 0 && src == SB_GM_SRC_NONE, "kmt meldet 0 -> unbekannt");
    CHECK(sb_gpumem_pick(0, 0, G24, 64u, &src) == G24 && src == SB_GM_SRC_DESC64, "64-Bit-Prozess: DXGI-Wert ok");
    CHECK(!strcmp(sb_gpumem_src_name(SB_GM_SRC_KMT), "kmt") && !strcmp(sb_gpumem_src_name(SB_GM_SRC_NONE), "unbekannt"),
          "Quellnamen");
    /* Leistungsbericht-Klassen */
    CHECK(sbpr_vram_class(0) == 0u, "unbekannt -> 0 (nicht gesendet)");
    CHECK(sbpr_vram_class(128) == 2u && sbpr_vram_class(2048) == 2u && sbpr_vram_class(3072) == 4u &&
          sbpr_vram_class(4096) == 4u && sbpr_vram_class(6144) == 6u && sbpr_vram_class(8176) == 8u &&
          sbpr_vram_class(8192) == 8u && sbpr_vram_class(10240) == 12u && sbpr_vram_class(12288) == 12u &&
          sbpr_vram_class(16384) == 16u && sbpr_vram_class(20480) == 24u && sbpr_vram_class(24564) == 24u &&
          sbpr_vram_class(32768) == 24u, "Klassen 2/4/6/8/12/16/24");
    CHECK(sbpr_vram_class(sb_gpumem_mb(trunc)) == 4u && sbpr_vram_class(sb_gpumem_mb(G24)) == 24u,
          "abgeschnittener Wert waere 4, echter 24");
    CHECK(sbpr_vram_class_ok(24) && sbpr_vram_class_ok(2) && !sbpr_vram_class_ok(0) && !sbpr_vram_class_ok(10) &&
          !sbpr_vram_class_ok(3), "Klassenwerte");
    /* Absturzbericht (W746): 24 GB jetzt gt8g statt 2_8g */
    CHECK(sbct_vram_class(sb_gpumem_mb(G24)) == 4 && sbct_vram_class(sb_gpumem_mb(trunc)) == 3, "Absturz-Klasse");
    /* Fotomodus: echter Wert -> volle Grenzen; abgeschnittene Werte gaben zu kleine */
    sb_gpumem_photo_limits(G24, &rm, &tm);
    CHECK(rm == 2048.0 * MB && tm == 3.0e9, "Foto 24 GB: 2048 MB / 3 GB (%.0f / %.0f)", rm / MB, tm / MB);
    sb_gpumem_photo_limits(0, &rm, &tm);
    CHECK(rm == 2048.0 * MB && tm == 3.0e9, "Foto unbekannt: wie ohne Abfrage");
    sb_gpumem_photo_limits((10240ull * MB) & 0xFFFFFFFFull, &rm, &tm); /* 10-GB-Karte, abgeschnitten = 2048 MB */
    CHECK(rm == 512.0 * MB && tm < 1300.0 * MB, "Foto alt 10 GB abgeschnitten: 512 MB (%.0f / %.0f)", rm / MB, tm / MB);
    sb_gpumem_photo_limits(G8 / 4ull, &rm, &tm); /* echte 2-GB-Karte: Grenzen wie bisher */
    CHECK(rm == 512.0 * MB && fabs(tm - 0.6 * 2048.0 * MB) < 1.0, "Foto 2 GB echt");
    /* Zeile: Klassenwert hin und zurueck, unbekannt fehlt, fremder Wert wird abgelehnt */
    mk_report(&r);
    r.vram = sbpr_vram_class(24564);
    n = sbpr_line(line, sizeof line, &r);
    CHECK(n > 0 && strstr(line, ",\"vram\":24,") && sbpr_parse(line, &q) == 1 && q.vram == 24u, "vram 24 in der Zeile");
    CHECK(sbpr_preview(line, pv, sizeof pv) > 0 && strstr(pv, "graphics memory more than 16 GB"), "Vorschau 24");
    r.vram = 8;
    CHECK(sbpr_line(line, sizeof line, &r) > 0 && sbpr_preview(line, pv, sizeof pv) > 0 &&
          strstr(pv, "graphics memory up to 8 GB"), "Vorschau 8");
    r.vram = 0;
    CHECK(sbpr_line(line, sizeof line, &r) > 0 && !strstr(line, "vram") && sbpr_parse(line, &q) == 1 && q.vram == 0u,
          "unbekannt: kein Feld");
    r.vram = 10; /* kein Klassenwert: wird nicht geschrieben */
    CHECK(sbpr_line(line, sizeof line, &r) > 0 && !strstr(line, "vram"), "Nicht-Klasse nicht geschrieben");
    r.vram = 12;
    n = sbpr_line(line, sizeof line, &r);
    {
        char *p = strstr(line, ",\"vram\":12,");
        if (p) { p[9] = '0'; } /* 12 -> 10 */
        CHECK(p && sbpr_parse(line, &q) == 0, "fremde Zeile mit vram 10 abgelehnt");
    }
}

/* W786 WATCHDOG-MUTE: Watchdog gibt Forensik als Auftrag ab und wartet nie; haengender Auftrag wird einmal gemeldet. */
static void t_wdfx_core(void)
{
    wdfx_state s;
    unsigned age = 0;
    LONG job = 0, step = 0;
    memset(&s, 0, sizeof s);
    CHECK(wdfx_post(&s, WDFX_EARLY) == 1, "Auftrag angenommen");
    CHECK(wdfx_post(&s, WDFX_STALL_FULL) == 0 && s.skipped == 1, "zweiter Auftrag vor der Uebernahme verworfen");
    CHECK(wdfx_take(&s, 1000) == WDFX_EARLY && s.run == WDFX_EARLY, "Diagnose-Thread uebernimmt");
    CHECK(wdfx_post(&s, WDFX_STALL_EIP) == 0 && s.skipped == 2, "waehrend der Forensik verworfen, nicht gewartet");
    wdfx_mark(&s, WDFX_S_SYM);
    CHECK(wdfx_check(&s, 5000, &age, &job, &step) == WDFX_EV_NONE, "4 s: noch kein Haengen");
    CHECK(wdfx_check(&s, 11000, &age, &job, &step) == WDFX_EV_HANG && age == 10000 && job == WDFX_EARLY &&
          step == WDFX_S_SYM, "10 s: Haengen gemeldet (Fruehforensik, Symbole laden), age %u", age);
    CHECK(strcmp(wdfx_step_name(step), "Symbole laden") == 0 && strcmp(wdfx_job_name(job), "Fruehforensik") == 0,
          "Namen fuer die Logzeile");
    CHECK(wdfx_check(&s, 60000, &age, &job, &step) == WDFX_EV_NONE, "nur einmal je Auftrag gemeldet");
    wdfx_done(&s, 70000);
    CHECK(wdfx_check(&s, 70500, &age, NULL, NULL) == WDFX_EV_FREE && age == 69000, "Ende gemeldet (69 s), age %u", age);
    CHECK(wdfx_check(&s, 71000, &age, NULL, NULL) == WDFX_EV_NONE, "Ende nur einmal");
    CHECK(wdfx_post(&s, WDFX_STALL_FULL) == 1 && wdfx_take(&s, 72000) == WDFX_STALL_FULL, "danach wieder Auftraege");
    wdfx_done(&s, 72100);
    CHECK(wdfx_check(&s, 90000, &age, NULL, NULL) == WDFX_EV_NONE, "kurzer Auftrag: keine Meldung");
}

typedef struct { wdfx_state *s; HANDLE block; volatile LONG jobs; } wdfx_tctx;

static DWORD WINAPI wdfx_tworker(LPVOID p) /* Diagnose-Thread: erster Auftrag haengt, bis block gesetzt wird */
{
    wdfx_tctx *c = (wdfx_tctx *)p;
    for (;;) {
        LONG job = wdfx_take(c->s, GetTickCount64());
        if (!job) { Sleep(5); continue; }
        if (job == 99) { wdfx_done(c->s, GetTickCount64()); return 0; }
        wdfx_mark(c->s, WDFX_S_SYM);
        if (InterlockedIncrement(&c->jobs) == 1) { WaitForSingleObject(c->block, INFINITE); }
        wdfx_done(c->s, GetTickCount64());
    }
}

/* Fall "Watchdog meldet nach Fruehforensik weiter": echter zweiter Thread, die Fruehforensik haengt (wie die
 * Symbolinitialisierung in F1). Der Watchdog-Takt (hier 20 ms) laeuft weiter, meldet das Haengen einmal, verwirft die
 * STALL-Auftraege ohne zu warten und nimmt nach dem Ende wieder Auftraege an. */
static void t_wdfx_thread(void)
{
    wdfx_state s;
    wdfx_tctx c;
    HANDLE t;
    int ticks = 0, hang = 0, freed = 0, posted_after = 0, k;
    ULONGLONG t0, tmax = 0;
    memset(&s, 0, sizeof s);
    s.hang_ms = 200;
    c.s = &s;
    c.jobs = 0;
    c.block = CreateEventA(NULL, TRUE, FALSE, NULL);
    t = CreateThread(NULL, 0, wdfx_tworker, &c, 0, NULL);
    CHECK(t != NULL && c.block != NULL, "Testthread");
    if (!t || !c.block) { return; }
    CHECK(wdfx_post(&s, WDFX_EARLY) == 1, "Fruehforensik abgegeben");
    for (k = 0; k < 40; k++) { /* 40 Takte a 20 ms, Forensik haengt die ganze Zeit */
        ULONGLONG a = GetTickCount64(), d;
        unsigned age = 0;
        LONG job = 0, step = 0;
        if (k % 5 == 4) { wdfx_post(&s, WDFX_STALL_FULL); } /* STALL-Takt: darf nicht warten */
        if (wdfx_check(&s, a, &age, &job, &step) == WDFX_EV_HANG) { hang++; }
        d = GetTickCount64() - a;
        if (d > tmax) { tmax = d; }
        ticks++;
        Sleep(20);
    }
    CHECK(ticks == 40 && hang == 1, "Watchdog lief weiter (%d Takte), Haengen einmal gemeldet (%d)", ticks, hang);
    CHECK(tmax < 50, "kein Takt wartet auf die Forensik (max %llu ms)", (unsigned long long)tmax);
    CHECK(s.skipped >= 7 && s.run == WDFX_EARLY, "STALL-Auftraege verworfen (%u), Fruehforensik laeuft noch", s.skipped);
    SetEvent(c.block); /* Forensik endet doch */
    t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 2000 && !freed) {
        unsigned age = 0;
        if (wdfx_check(&s, GetTickCount64(), &age, NULL, NULL) == WDFX_EV_FREE) { freed = 1; }
        else { Sleep(5); }
    }
    CHECK(freed, "Ende des haengenden Auftrags gemeldet");
    t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 2000 && !posted_after) {
        if (s.run == 0 && wdfx_post(&s, WDFX_STALL_EIP)) { posted_after = 1; } else { Sleep(5); }
    }
    t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 2000 && (s.job != 0 || s.run != 0)) { Sleep(5); }
    CHECK(posted_after && c.jobs == 2, "spaetere Forensik wieder ausgefuehrt (Auftraege %ld)", c.jobs);
    while (!wdfx_post(&s, 99)) { Sleep(5); }
    WaitForSingleObject(t, 2000);
    CloseHandle(t);
    CloseHandle(c.block);
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--preview") == 0) return preview_file(argv[2]);
    t_wdfx_core();
    t_wdfx_thread();
    t_vram();
    t_stats();
    t_bneck();
    t_pwin();
    t_line();
    t_queue();
    printf("perfrep_selftest: %d/%d OK\n", g_ok, g_n);
    return g_ok == g_n ? 0 : 1;
}
