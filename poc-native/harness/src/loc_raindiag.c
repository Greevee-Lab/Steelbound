/* DIAG(W642 RAIN-DROPS) loc_raindiag: Regentropfen auf der Cockpitsicht in Line of Contact beobachten (nur lesend).
 *
 * LoC (Disassembly/Dekompilat, BERICHT_M2 "W642"): Je Spieltakt legt FUN_0002C5F0 Tropfen in zwei Tabellen an
 * (FUN_000202B0 -> 64 Plaetze ab 0x2CC560, FUN_00020370 -> 64 Plaetze ab 0x2D4F70, je 0xB8 Byte, +0 Lebensdauer),
 * solange `rain_draw` [0x306BF8] = 1 ist, dazu nach der Waschanlage ([0x306A0C] Laufzeit, Rest [0x30697C]) und im
 * Wasser. Spritzer: 128 Plaetze ab 0x2CF370 (FUN_00028090). Gezeichnet werden sie als TRIANGLEFAN-Linsen
 * (FUN_000282E0, FUN_00027570, Untermonitor FUN_00027E40), die das Haupt-RT [0x2FF468] bzw. [0x3024E4] vergroessert
 * sampeln und in dasselbe RT schreiben.
 *
 * Die Tropfen erscheinen nur in der Cockpitsicht des eigenen VT bei geschlossener Luke ([0x30717C] = 1,
 * FUN_00021BF0; offene Luke = VT+Flag 0x10000). Fehlerbild #181 und Fix: render_rtt.c rtt_selfcopy_seq.
 *
 * Schluessel `loc_raindiag` (Standard 0 = aus): 1 = alle 100 Bilder bzw. bei Aenderung (waehrend der Waesche alle
 * 10) Zeilen `RAIND` (Schalter, Waschzeit, belegte Tropfen-/Spritzerplaetze, Linsen-Draws je Ziel, angelegte
 * Selbst-Sampling-Kopien), `RAIND2` (Bedingungen fuer [0x30717C]) und `RAIND3` (Groesse/Lebensdauer des ersten
 * Tropfens). Wert >= 1000 = zusaetzlich alle Selbst-Sampling-Kopien des Bildes mit dieser Nummer als
 * shots/rqtex_*w642_copyNN_slotS_rgb.bmp (render_rtt.c). Liest nur Gastspeicher.
 *
 * W669 Steel Battalion (Dekompilat EU, BERICHT_M2 "W669"): Regenschalter = Stage-Offset 0xCC -> [0x3521EC]
 * (Kopierroutine 0x16550); je Takt FUN_00022490: Tropfen Hauptmonitor FUN_00015930 (64 x 28 B ab 0x33F7D8),
 * Untermonitor FUN_000159A0 (ab 0x33E5E8), Regenlinien FUN_00015FD0 (100 x 28 B ab 0x33ECE8). Zeichnen: Linien
 * FUN_0001D590/D750 (LINESTRIP), Tropfen FUN_0001C510 = TRIANGLEFAN-Linsen ins Welt-RT, Textur [0x351644] = Welt-RT
 * (Selbst-Sampling), nur ohne [0x351548] Bit 0x400. Wasserflaeche FUN_00026C60 bei [0x3563A0] (Tabelle je mno),
 * Hoehen [0x347024] aus Kanal B der Karten-BMP, Textur Stufe 0 [0x3B7EF8].
 * SB-Zeile `SBRAIND` alle 100 Bilder (Schalter, belegte Tropfen/Linien, Linsen-Draws mit Ziel/Textur-RT,
 * LINESTRIP-Draws, Draws mit Wassertextur – zaehlt auch Folge-Draws mit noch gebundener Textur, z. B. Regenlinien),
 * alle 3000 Bilder `SBRAIND wasser` (Wasserzellen gesamt/im Umkreis +-64, naechste Zelle).
 * `loc_raindiag=2` (SB): zusaetzlich Bilder ueber den regulaeren Screenshot-Pfad zu festen Spielzeiten – Regen 8000
 * Takte nach den ersten Linsen (Countdown [0x3563F0]), Waesche bei Waschzeit [0x352074] = 40 und 15 und 30 Bilder
 * danach – sowie im Regenbild Linsen-Zeilen `SBRAIND draw`, Welt-RT nach Linse 1/29 (monslot_*_901/929) und alle
 * Selbst-Sampling-Kopien. */
#include <windows.h>
#include <stdio.h>
#include "hcfg.h"
#include "hlog.h"
#include "sb_profile.h"
#include "render_int.h" /* W669: g_rtt (SB-Ziel der Tropfen-Linsen) */

#define RD_MAXLOG 4000u

static unsigned s_nlog, s_last, s_key;
static unsigned s_dr[3], s_drrt[3]; /* Linsen-Draws: Haupt-RT selbst / anderes Ziel / Untermonitor-Textur */
static unsigned s_drn[3];
extern unsigned g_rtt_scopy_n; /* render_rtt.c */
static unsigned s_cp0;

static int rd_rd(unsigned a, unsigned *v)
{
    if (a < 0x10000u) { return 0; }
    __try { *v = *(const volatile unsigned *)(uintptr_t)a; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return 1;
}

static unsigned rd_count(unsigned base, unsigned n)
{
    unsigned k, c = 0, v;
    for (k = 0; k < n; k++) {
        if (rd_rd(base + k * 0xB8u, &v) && v) { c++; }
    }
    return c;
}

/* je IM-Draw (render_im.c): xptr = Stufe-0-Textur, self = Draw sampelt sein gebundenes RT */
/* W669 SB: Tropfen-Linsen FUN_0001C510 sampeln [0x351644] (Welt-RT), Regenlinien FUN_0001D590/D750 (LINESTRIP). */
static unsigned s_sbdr[2], s_sbln, s_sbtot, s_sbwd;
unsigned g_rd_dump_at; /* W669: loc_raindiag=2 -> Kopien-Dump (render_rtt.c) + Bild 1500 Takte nach Tropfenbeginn */
static int s_sbrt = -9, s_sbtx = -9; static unsigned s_sbrw, s_sbrh, s_sbtw, s_sbth, s_sbtd, s_sbrd;

void loc_raindiag_draw(unsigned xptr, unsigned prim, unsigned n, int self, int rt)
{
    unsigned m = 0, s = 0;
    if (g_cfg.loc_raindiag <= 0) { return; }
    if (!g_sba_loc) {
        if (prim == 4u) { s_sbln++; }
        if (xptr && rd_rd(SBA(0x3B7EF8u), &s) && xptr == s) { s_sbwd++; } /* Wasserflaeche FUN_00026C60 (Stufe 0) */
        if (prim == 7u && xptr && rd_rd(SBA(0x351644u), &m) && xptr == m) {
            s_sbdr[self ? 0 : 1]++; s_sbtot++;
            s_sbrt = rt; s_sbrw = (rt >= 0 && rt < g_rtt_n) ? g_rtt[rt].w : 0; s_sbrh = (rt >= 0 && rt < g_rtt_n) ? g_rtt[rt].h : 0;
            { /* erstes RTT mit gleicher Daten-Adresse wie die Textur (wie rtt_self_sample/sb_rtt_lookup) */
                unsigned d = 0; int i;
                s_sbtx = -1; s_sbtw = 0; s_sbth = 0;
                if (rd_rd(xptr + 4u, &d) && d) {
                    for (i = 0; i < g_rtt_n; i++) {
                        if (g_rtt[i].surf && g_rtt[i].data == d && !g_rtt[i].isdepth) { s_sbtx = i; s_sbtw = g_rtt[i].w; s_sbth = g_rtt[i].h; break; }
                    }
                    s_sbtd = d; s_sbrd = (rt >= 0 && rt < g_rtt_n) ? g_rtt[rt].data : 0;
                }
            }
        }
        (void)n;
        return;
    }
    if (!xptr || prim != 7u) { return; }
    rd_rd(0x2FF468u, &m);
    rd_rd(0x3024E4u, &s);
    if (xptr == m) {
        if (self) { s_dr[0]++; } else { s_dr[1]++; s_drrt[1] = (unsigned)rt; }
        s_drn[0] = n;
    } else if (xptr == s) {
        s_dr[2]++; s_drrt[2] = (unsigned)rt; s_drn[2] = n;
    }
}

void loc_raindiag_frame(unsigned frame)
{
    unsigned rain = 0, wash = 0, rest = 0, ckp = 0, mode = 0, wh = 0, ci = 0, cy = 0, key;
    unsigned a, b, c;
    float fwh, fcy;
    if (g_cfg.loc_raindiag <= 0 || s_nlog >= RD_MAXLOG) { return; }
    if (!g_sba_loc) { /* W669 SB: Regen [0x3521EC], Sperre [0x3546B8], Flags [0x351548]/[0x356D4C], Wasser [0x3563A0] */
        unsigned g = 0, f548 = 0, d4c = 0, wat = 0, mno = 0, lines = 0, k, v;
        a = 0; b = 0;
        if (!rd_rd(SBA(0x3521ECu), &rain)) { return; }
        if (g_cfg.loc_raindiag == 2) { /* Bilder nach Spielzeit: Countdown [0x3563F0], Waschzeit [0x352074] (W244);
                                       * Aufnahme ueber den regulaeren Screenshot-Pfad (g_shot_census -> shots/shot_<f>) */
            extern unsigned g_shot_census;
            static unsigned t0, shot_r, shot_w1, shot_w2, shot_wa, wa_n, tot0;
            unsigned t = 0, wz = 0;
            rd_rd(SBA(0x3563F0u), &t); rd_rd(SBA(0x352074u), &wz);
            if (!t0 && rain && t && s_sbtot > tot0 + 200u) { t0 = t; HLOG_I("SBRAIND t0=%u f=%u (Tropfen-Linsen gezeichnet, DIAG W669)", t0, frame); }
            if (!t0) { tot0 = tot0 ? tot0 : s_sbtot; }
            if (t0 && !shot_r && wz == 0u && t + 8000u <= t0) {
                shot_r = 1; g_rd_dump_at = frame; g_shot_census = 1;
                HLOG_I("SBRAIND bild regen f=%u countdown=%u (DIAG W669)", frame, t);
            }
            if (wz == 40u && !shot_w1) { shot_w1 = 1; g_shot_census = 1; HLOG_I("SBRAIND bild wash40 f=%u countdown=%u (DIAG W669)", frame, t); }
            if (wz == 15u && !shot_w2) { shot_w2 = 1; g_shot_census = 1; HLOG_I("SBRAIND bild wash15 f=%u countdown=%u (DIAG W669)", frame, t); }
            if (shot_w2 && !shot_wa && wz == 0u && ++wa_n == 30u) { shot_wa = 1; g_shot_census = 1; HLOG_I("SBRAIND bild nachwash f=%u countdown=%u (DIAG W669)", frame, t); }
        }
        if (frame - s_last < 100u) { return; }
        s_last = frame;
        rd_rd(SBA(0x3546B8u), &g); rd_rd(SBA(0x351548u), &f548); rd_rd(SBA(0x356D4Cu), &d4c); rd_rd(SBA(0x3563A0u), &wat);
        rd_rd(SBA(0x3B89A0u), &mno);
        for (k = 0; k < 64u; k++) { if (rd_rd(SBA(0x33F7D8u) + k * 28u, &v) && v) { a++; } }
        for (k = 0; k < 64u; k++) { if (rd_rd(SBA(0x33E5E8u) + k * 28u, &v) && v) { b++; } }
        for (k = 0; k < 100u; k++) { if (rd_rd(SBA(0x33ECE8u) + k * 28u, &v) && v) { lines++; } }
        { /* Wasser-Hoehenkarte (FUN_00026C60): [0x347024] Zeiger, Breite [0x351634], Hoehe [0x35213C], Mitte [0x35206C]/[0x356D50] */
            static unsigned wlast;
            unsigned wp = 0, ww = 0, wh = 0, cx = 0, cy = 0, x, y, nah = 0, ges = 0, x0 = ~0u, x1 = 0, y0 = ~0u, y1 = 0, bx = 0, by = 0, bd = ~0u;
            rd_rd(SBA(0x347024u), &wp); rd_rd(SBA(0x351634u), &ww); rd_rd(SBA(0x35213Cu), &wh);
            rd_rd(SBA(0x35206Cu), &cx); rd_rd(SBA(0x356D50u), &cy);
            if (wat && wp && ww && wh && ww <= 1024u && wh <= 1024u && frame - wlast >= 3000u) {
                wlast = frame;
                for (y = 0; y < wh; y++) {
                    for (x = 0; x < ww; x++) {
                        unsigned hv = 0;
                        if (!rd_rd(wp + (y * ww + x) * 4u, &hv) || !hv) { continue; }
                        ges++;
                        { unsigned dd = (unsigned)(((int)x - (int)cx) * ((int)x - (int)cx) + ((int)y - (int)cy) * ((int)y - (int)cy)); if (dd < bd) { bd = dd; bx = x; by = y; } }
                        if (x < x0) { x0 = x; } if (x > x1) { x1 = x; } if (y < y0) { y0 = y; } if (y > y1) { y1 = y; }
                        if ((int)x >= (int)cx - 64 && (int)x <= (int)cx + 64 && (int)y >= (int)cy - 64 && (int)y <= (int)cy + 64) { nah++; }
                    }
                }
                HLOG_I("SBRAIND wasser f=%u karte=%ux%u mitte=%u,%u zellen nah=%u gesamt=%u bereich x %u-%u y %u-%u naechste %u,%u (DIAG W669)",
                       frame, ww, wh, cx, cy, nah, ges, ges ? x0 : 0u, x1, ges ? y0 : 0u, y1, bx, by);
            }
        }
        HLOG_I("SBRAIND f=%u mno=%u rain=%u sperre=%u f548=%08X d4c=%u wasser=%u tropfen=%u/%u linien=%u "
               "draws: linsen self=%u fremd=%u (ziel rt%d %ux%u data=%08X, textur rt%d %ux%u data=%08X) linestrip=%u wasser-draws=%u kopien=%u (DIAG W669)", frame,
               mno & 0xFFFFu, rain, g, f548, d4c, wat, a, b, lines, s_sbdr[0], s_sbdr[1], s_sbrt, s_sbrw, s_sbrh, s_sbrd, s_sbtx, s_sbtw,
               s_sbth, s_sbtd, s_sbln, s_sbwd, g_rtt_scopy_n - s_cp0);
        s_cp0 = g_rtt_scopy_n;
        memset(s_sbdr, 0, sizeof s_sbdr); s_sbln = 0; s_sbwd = 0;
        s_nlog++;
        return;
    }
    if (!rd_rd(0x306BF8u, &rain)) { return; }
    rd_rd(0x306A0Cu, &wash); rd_rd(0x30697Cu, &rest); rd_rd(0x30717Cu, &ckp); rd_rd(0x306BA8u, &mode);
    rd_rd(0x306C0Cu, &wh); rd_rd(0x306A6Cu, &ci);
    if (ci < 64u) { rd_rd(0x30734Cu + ci * 12u, &cy); }
    a = rd_count(0x2CC560u, 64u); b = rd_count(0x2D4F70u, 64u); c = rd_count(0x2CF370u, 128u);
    key = rain | (wash ? 2u : 0u) | (ckp << 2) | (mode << 4);
    if (frame - s_last < 100u && key == s_key && !(wash && (frame % 10u) == 0u)) { return; }
    s_last = frame; s_key = key;
    memcpy(&fwh, &wh, 4); memcpy(&fcy, &cy, 4);
    HLOG_I("RAIND f=%u rain=%u wash=%u rest=%u ckp=%u mode=%u water_h=%.0f cam_y=%.0f tropfen=%u/%u spritzer=%u "
           "linsen: rt-selbst=%u fremd=%u(rt%d) unter=%u(rt%d) n=%u/%u kopien=%u (DIAG W642)", frame, rain, wash, rest, ckp, mode,
           (double)fwh, (double)fcy, a, b, c, s_dr[0], s_dr[1], (int)s_drrt[1], s_dr[2], (int)s_drrt[2], s_drn[0], s_drn[2],
           g_rtt_scopy_n - s_cp0);
    s_cp0 = g_rtt_scopy_n;
    { /* Bedingungen fuer ckp ([0x30717C], FUN_00021BF0) */
        unsigned b30 = 0, d0 = 0, a84 = 0, b0 = 0, dead = 0, f68 = 0, f64 = 0, ec8 = 0, e854 = 0;
        rd_rd(0x306B30u, &b30); rd_rd(0x3071D0u, &d0); rd_rd(0x306A84u, &a84); rd_rd(0x3071B0u, &b0);
        rd_rd(0x306EC8u, &ec8); rd_rd(0x306854u, &e854);
        if (a84 < 16u) { rd_rd(0x5C5A40u + a84 * 0xAE8u, &dead); rd_rd(0x5C5168u + a84 * 0xAE8u, &f68); rd_rd(0x5C5164u + a84 * 0xAE8u, &f64); }
        HLOG_I("RAIND2 f=%u b30=%u cam=%u blick=%u ich=%u tot=%u f68=%08X f64=%08X ec8=%u e854=%u", frame, b30, d0, a84, b0,
               dead, f68, f64, ec8, e854);
    }
    { /* Groessen: Tropfen r = [0x307284]*0.5 + Eintrag[2] (FUN_00027570) */
        unsigned q[4] = { 0, 0, 0, 0 }, e[10], k;
        float fq[4], fe[10];
        rd_rd(0x30687Cu, &q[0]); rd_rd(0x307284u, &q[1]); rd_rd(0x306FFCu, &q[2]); rd_rd(0x307274u, &q[3]);
        memcpy(fq, q, sizeof fq);
        for (k = 0; k < 64u; k++) { unsigned v = 0; if (rd_rd(0x2CC560u + k * 0xB8u, &v) && v) { break; } }
        memset(e, 0, sizeof e);
        if (k < 64u) { unsigned j; for (j = 0; j < 10u; j++) { rd_rd(0x2CC560u + k * 0xB8u + j * 4u, &e[j]); } }
        memcpy(fe, e, sizeof fe);
        HLOG_I("RAIND3 f=%u size=%.3f v=%.3f life=%u spd=%.3f | e%u life=%u col=%08X e2=%.3f e3=%.3f e4=%.1f e5=%.1f e7=%.1f e8=%.1f e9=%.3f",
               frame, (double)fq[0], (double)fq[1], q[2], (double)fq[3], k, e[0], e[1], (double)fe[2], (double)fe[3],
               (double)fe[4], (double)fe[5], (double)fe[7], (double)fe[8], (double)fe[9]);
    }
    s_nlog++;
    memset(s_dr, 0, sizeof s_dr);
}
