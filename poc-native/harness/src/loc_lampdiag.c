/* DIAG(W405 LOC-LAMPS) loc_lampdiag: Cockpit-Lampen in Line of Contact beobachten (nur lesend).
 *
 * LoC schaltet die Cockpit-Lampen per CPU im Linear-Atlas (512x256, A8R8G8B8): Die Spielfunktionen
 * FUN_0006FE20 (Alpha eines Rechtecks: 0x40 dunkel, 0xFF an, 0x18/0x20 Grundhelligkeit) und FUN_0006FB80
 * (Rechteck aus einem Lampenbild kopieren) schreiben ueber den bei Missionsbeginn gesperrten Zeiger
 * [0x3906F4] (Pitch [0x3906F0], FUN_0006D850). Die Rechtecke stehen je Cockpit in einer Tabelle
 * ([0x390CD8 + Spieler*0x374], 16 Byte je Platz: x0,y0,x1,y1); Spieler = [0x3071B0].
 *
 * Schluessel `loc_lampdiag` (Standard 0 = aus): 1 = je praesentiertem Bild das Texel in der Mitte jedes
 * Platzes lesen und Aenderungen als `LAMPD` loggen (einmal die Rechtecktabelle `LAMPD rect`);
 * 2 = zusaetzlich das Flagwort (+0) der ersten 128 Cockpit-Knoten ([0x2F70AC], Basis [0x2F75D0], 0x60 Byte je
 * Knoten) und die Spieler-VT-Woerter +0xBC/+0x4DC/+0x5E8. Liest nur Gastspeicher, schreibt nichts,
 * aendert weder Spielzustand noch Bild; Lauf wird nicht langsamer (ein paar hundert Lesezugriffe je Bild).
 * W563 LOC-LIGHTS: ab 2 auch Warnanzeigen des Hauptmonitors (`LAMPD hud`), VT-Flagwoerter +0x94..+0xA0
 * (`LAMPD vtf`) und LED-Hinweise des Spiels (`LAMPD led-puls`, Modus 3 = pulsieren); 3 = Warnanzeigen des
 * Hauptmonitors erzwingen (schreibt nur die Anzeige-Tabelle 0x24DCC0); 4 = Cockpit-Lampen Kollision vorne/rechts/
 * links, BLNC und Feueralarm erzwingen (Sprungbytes in FUN_0006F410/FUN_0006E6E0, nur Anzeige), 5 = nur BLNC und
 * Feueralarm; bei sbc_usb alle 600 Bilder die LED-Zaehler (`LAMPD sbc`, nur Anzahlen). 3-5 nur fuer
 * Belegbilder, nie im Spielbetrieb. */
#include <windows.h>
#include <stdio.h>
#include "hcfg.h"
#include "hlog.h"
#include "sb_profile.h"
#include "input_sbc_usb.h" /* W563: LED-Namen fuer LAMPD led-puls */
#include "sbc_wire.h" /* W563: LED-Zaehler (sbc_wire_summary) */

#define LD_SLOTS 0x94u
#define LD_NODES 128u
#define LD_MAXLOG 6000u

static unsigned s_px[LD_SLOTS];
static unsigned char s_have[LD_SLOTS];
static unsigned short s_node[LD_NODES];
static unsigned char s_nhave[LD_NODES];
static unsigned s_vt[3];
static int s_vthave;
static unsigned s_tbl, s_bits, s_nlog;

static int ld_rd(unsigned a, unsigned *v)
{
    if (a < 0x10000u) { return 0; }
    __try { *v = *(const volatile unsigned *)(uintptr_t)a; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return 1;
}
static int ld_rd16(unsigned a, unsigned short *v)
{
    if (a < 0x10000u) { return 0; }
    __try { *v = *(const volatile unsigned short *)(uintptr_t)a; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return 1;
}

static void ld_log_rects(unsigned tbl)
{
    unsigned k, j;
    char line[512];
    for (k = 0; k < LD_SLOTS; k += 8u) {
        int n = _snprintf_s(line, sizeof line, _TRUNCATE, "LAMPD rect %02X:", k);
        for (j = k; j < k + 8u && j < LD_SLOTS; j++) {
            unsigned r[4] = { 0, 0, 0, 0 }, q;
            for (q = 0; q < 4u; q++) { ld_rd(tbl + j * 16u + q * 4u, &r[q]); }
            if (n > 0 && n < (int)sizeof line) {
                n += _snprintf_s(line + n, sizeof line - (size_t)n, _TRUNCATE, " %u,%u-%u,%u", r[0], r[1], r[2], r[3]);
            }
        }
        HLOG_I("%s", line);
    }
}

/* W563: Warnanzeigen des Hauptmonitors (HUD-Tabelle 0x24DCC0 + Cockpitart*0x780, 30 Eintraege zu 0x40 Byte:
 * +4 Bild, +8/+0xC x/y, +0x28 Helligkeit 0..1, +0x2C Rate (<0 blinkt), +0x34 Farbzeiger, +0x38 Flagzeiger,
 * +0x3C Vergleichswert; gezeichnet von FUN_0003F980 -> FUN_00035FF0). Stufe 2: Helligkeitswechsel 0 <-> >0 und
 * VT-Flagwoerter loggen; Stufe 3: zusaetzlich alle Anzeigen erzwingen (Vergleichswert := aktueller Flagwert,
 * nur Anzeige-Tabelle, nie Spielzustand). */
static unsigned char s_hudon[30];
static unsigned s_vtf[4];
static unsigned s_ledm[40];
static int s_vtfhave;
static void loc_lampdiag_hud(unsigned frame)
{
    unsigned type = 0, i, vt = 0;
    if (g_cfg.loc_lampdiag < 2 || !ld_rd(0x306F40u, &type) || type > 5u) { return; }
    for (i = 0; i < 30u; i++) {
        unsigned e = 0x24DCC0u + type * 0x780u + i * 0x40u, fp = 0, fv = 0, a = 0, img = 0, cmp = 0;
        if (!ld_rd(e + 0x38u, &fp) || !ld_rd(e + 0x28u, &a) || !ld_rd(e + 4u, &img) || !ld_rd(e + 0x3Cu, &cmp)) {
            continue;
        }
        if (fp && ld_rd(fp, &fv) && g_cfg.loc_lampdiag == 3 && fv != cmp) {
            __try { *(volatile unsigned *)(uintptr_t)(e + 0x3Cu) = fv; } __except (EXCEPTION_EXECUTE_HANDLER) { }
        }
        {
            unsigned char on = (unsigned char)((a & 0x7FFFFFFFu) != 0u);
            if (on != s_hudon[i] && s_nlog++ < LD_MAXLOG) {
                HLOG_I("LAMPD hud %02u bild=%02X f=%u %s flag=0x%X wert=%u soll=%u", i, img, frame, on ? "an" : "aus",
                       fp, fv, cmp);
            }
            s_hudon[i] = on;
        }
    }
    {
        /* W563: LED-Hinweise des Spiels (Modustabelle 0x28EDC8, 16 Byte je LED: Modus 3 = pulsieren, z. B.
         * "Loescher druecken" bei Feuer, FUN_000B2200). Nur Spielzustand, keine Eingaben. */
        unsigned m[40], n = 0, q;
        char line[400];
        int len = 0;
        line[0] = 0;
        for (q = 0; q < 40u; q++) {
            unsigned mode = 0;
            m[q] = ld_rd(0x28EDC8u + q * 16u, &mode) && mode == 3u;
            if (m[q]) {
                uint8_t rep[SBC_USB_OUT_LEN];
                sbc_leds_t leds;
                int li, name = -1;
                memset(rep, 0, sizeof rep);
                rep[0] = 0x00; rep[1] = SBC_USB_OUT_LEN;
                if (q / 2u < 20u) { rep[2 + q / 2u] = (uint8_t)((q & 1u) ? 0xF0u : 0x0Fu); }
                if (sbc_usb_parse_led_report(rep, &leds) == SBC_OK) {
                    for (li = 0; li < SBC_LED_COUNT; li++) { if (leds.level[li]) { name = li; break; } }
                }
                if (len >= 0 && len < (int)sizeof line - 16) {
                    len += _snprintf_s(line + len, sizeof line - (size_t)len, _TRUNCATE, " %u:%d", q, name);
                }
                n++;
            }
        }
        if (memcmp(m, s_ledm, sizeof m) != 0) {
            if (s_nlog++ < LD_MAXLOG) { HLOG_I("LAMPD led-puls f=%u n=%u (nibble:sbc_led)%s", frame, n, line); }
            memcpy(s_ledm, m, sizeof m);
        }
        if (g_cfg.sbc_usb && (frame % 600u) == 0u && s_nlog++ < LD_MAXLOG) { /* nur Anzahlen (sbc_wire_summary) */
            char sb[400];
            sbc_wire_summary(sb, sizeof sb);
            HLOG_I("LAMPD sbc f=%u %s", frame, sb);
        }
    }
    if (ld_rd(0x5C47D0u, &vt) && vt) {
        unsigned w[4], q, ok = 1;
        for (q = 0; q < 4u; q++) { ok &= (unsigned)ld_rd(vt + 0x94u + q * 4u, &w[q]); }
        if (ok && (!s_vtfhave || memcmp(w, s_vtf, sizeof w) != 0)) {
            if (s_nlog++ < LD_MAXLOG) {
                HLOG_I("LAMPD vtf f=%u 94=%08X 98=%08X 9c=%08X a0=%08X", frame, w[0], w[1], w[2], w[3]);
            }
            memcpy(s_vtf, w, sizeof w);
            s_vtfhave = 1;
        }
    }
}

/* W563 DIAG Stufe 4: Cockpit-Lampen fuer das Belegbild erzwingen, nur Anzeige. Die Lampen sind Effekt-Sprites, die
 * das Spiel bei Flanken der VT-Flags startet/stoppt (FUN_0006F410: Hindernis vorne/rechts/links = VT+0x98 Bit 9/8/7,
 * BLNC = Bit 22; FUN_0006E6E0: Feuer = VT+0x94 Bit 0 -> Effekt 0x111+Cockpitart). Die bedingten Spruenge werden
 * genommen bzw. entfernt (Bytes vorher geprueft), VT-Flags und Spielzustand bleiben unberuehrt. */
static void loc_lampdiag_force(void)
{
    static int done;
    static const struct { unsigned va; unsigned char old[2], neu[2]; const char *what; } P[] = {
        { 0x6F43Au, { 0x74, 0x39 }, { 0x90, 0x90 }, "vorne" },
        { 0x6F4AEu, { 0x74, 0x39 }, { 0x90, 0x90 }, "rechts" },
        { 0x6F521u, { 0x79, 0x39 }, { 0x90, 0x90 }, "links" },
        { 0x6F611u, { 0x74, 0x39 }, { 0x90, 0x90 }, "BLNC" },
        { 0x6E792u, { 0x74, 0x38 }, { 0x90, 0x90 }, "Feuer an" },
        { 0x6E7EDu, { 0x75, 0x09 }, { 0xEB, 0x09 }, "Feuer bleibt" },
    };
    unsigned i;
    if (done || g_cfg.loc_lampdiag < 4) { return; }
    done = 1;
    for (i = 0; i < sizeof P / sizeof P[0]; i++) {
        unsigned char *p = (unsigned char *)(uintptr_t)P[i].va;
        DWORD old;
        if (g_cfg.loc_lampdiag == 5 && i < 3u) { continue; } /* 5 = nur BLNC + Feueralarm (Zuordnung im Bild) */
        if (p[0] != P[i].old[0] || p[1] != P[i].old[1]) {
            HLOG_W("LAMPD force %s @0x%X: Bytes %02X %02X unerwartet - uebergangen", P[i].what, P[i].va, p[0], p[1]);
            continue;
        }
        if (VirtualProtect(p, 2, PAGE_EXECUTE_READWRITE, &old)) {
            *(volatile unsigned short *)p = (unsigned short)(P[i].neu[0] | (P[i].neu[1] << 8));
            VirtualProtect(p, 2, old, &old);
            FlushInstructionCache(GetCurrentProcess(), p, 2);
            HLOG_I("LAMPD force %s @0x%X (DIAG W563, nur Anzeige)", P[i].what, P[i].va);
        }
    }
}

/* DIAG(W567 LOC-MONFX, #151) ab loc_lampdiag=2: Effekt-Sprites (VS mit p2x, IM-Draw, Ecken im Pixelbereich) je Ziel
 * zaehlen: Backbuffer bzw. Render-Target (Groesse; Hauptbild RT 512x512, Untermonitor RT 256x256). "exakt" = P2-Rechnung
 * (loc_fx_zadd), "ecke" = alter Pfad (als Bildschirmpixel gezeichnet = Ecke oben links dieses Ziels). Nur Zaehler. */
#define LD_P2X_T 8u
static unsigned s_p2x_w[LD_P2X_T], s_p2x_h[LD_P2X_T], s_p2x_n[LD_P2X_T][2], s_p2x_nt, s_p2x_f0;
void loc_lampdiag_p2x(int rt, unsigned w, unsigned h, int exact)
{
    unsigned k;
    if (rt < 0) { w = h = 0; } /* Backbuffer */
    for (k = 0; k < s_p2x_nt && (s_p2x_w[k] != w || s_p2x_h[k] != h); k++) {}
    if (k == s_p2x_nt) {
        if (s_p2x_nt >= LD_P2X_T) { return; }
        s_p2x_w[k] = w; s_p2x_h[k] = h; s_p2x_nt++;
    }
    s_p2x_n[k][exact ? 0 : 1]++;
}
static void ld_p2x_log(unsigned frame)
{
    char b[512];
    int o = 0;
    unsigned k;
    if (frame - s_p2x_f0 < 300u) { return; }
    s_p2x_f0 = frame;
    if (!s_p2x_nt) { return; }
    for (k = 0; k < s_p2x_nt && o < 440; k++) {
        if (s_p2x_w[k]) {
            o += _snprintf_s(b + o, sizeof b - (size_t)o, _TRUNCATE, " rt%ux%u=%u/%u", s_p2x_w[k], s_p2x_h[k], s_p2x_n[k][0], s_p2x_n[k][1]);
        } else {
            o += _snprintf_s(b + o, sizeof b - (size_t)o, _TRUNCATE, " bb=%u/%u", s_p2x_n[k][0], s_p2x_n[k][1]);
        }
    }
    if (s_nlog++ < LD_MAXLOG) { HLOG_I("LAMPD p2x f=%u (exakt/ecke je Ziel, 300 Bilder):%s", frame, b); }
    memset(s_p2x_n, 0, sizeof s_p2x_n);
}

void loc_lampdiag_frame(unsigned frame)
{
    unsigned p = 0, tbl = 0, bits = 0, pitch = 0, k;
    if (g_cfg.loc_lampdiag <= 0 || !g_sba_loc || s_nlog >= LD_MAXLOG) { return; }
    if (g_cfg.loc_lampdiag >= 2) { ld_p2x_log(frame); }
    if (!ld_rd(0x3071B0u, &p) || p > 7u || !ld_rd(0x390CD8u + p * 0x374u, &tbl) || !ld_rd(0x3906F4u, &bits) ||
        !ld_rd(0x3906F0u, &pitch) || !tbl || !bits || pitch < 2048u || pitch > 8192u) {
        return;
    }
    if (tbl != s_tbl || bits != s_bits) {
        HLOG_I("LAMPD: Tabelle 0x%X Atlas 0x%X Pitch %u Spieler %u f=%u (DIAG W405)", tbl, bits, pitch, p, frame);
        ld_log_rects(tbl);
        s_tbl = tbl; s_bits = bits;
        memset(s_have, 0, sizeof s_have);
    }
    for (k = 0; k < LD_SLOTS; k++) {
        unsigned r[4], q, ok = 1, v;
        for (q = 0; q < 4u; q++) { ok &= (unsigned)ld_rd(tbl + k * 16u + q * 4u, &r[q]); }
        if (!ok || r[2] <= r[0] || r[3] <= r[1] || r[2] > 512u || r[3] > 256u) { continue; }
        if (!ld_rd(bits + ((r[1] + r[3]) / 2u) * pitch + ((r[0] + r[2]) / 2u) * 4u, &v)) { continue; }
        if (!s_have[k]) { s_have[k] = 1; s_px[k] = v; continue; }
        if (v != s_px[k]) {
            if (s_nlog++ < LD_MAXLOG) {
                HLOG_I("LAMPD slot %02X f=%u a=%02X->%02X px=%08X->%08X rect=%u,%u-%u,%u", k, frame, s_px[k] >> 24,
                       v >> 24, s_px[k], v, r[0], r[1], r[2], r[3]);
            }
            s_px[k] = v;
        }
    }
    loc_lampdiag_hud(frame);
    loc_lampdiag_force();
    if (g_cfg.loc_lampdiag >= 2) {
        unsigned nb = 0, vt = 0, w[3];
        unsigned short base = 0, f;
        if (ld_rd(0x2F70ACu, &nb) && ld_rd16(0x2F75D0u, &base) && nb) {
            for (k = 0; k < LD_NODES; k++) {
                if (!ld_rd16(nb + ((unsigned)base + k) * 0x60u, &f)) { continue; }
                if (!s_nhave[k]) { s_nhave[k] = 1; s_node[k] = f; continue; }
                if (f != s_node[k]) {
                    if (s_nlog++ < LD_MAXLOG) { HLOG_I("LAMPD node %u f=%u %04X->%04X", k, frame, s_node[k], f); }
                    s_node[k] = f;
                }
            }
        }
        if (ld_rd(0x5C47D0u, &vt) && vt && ld_rd(vt + 0xBCu, &w[0]) && ld_rd(vt + 0x4DCu, &w[1]) && ld_rd(vt + 0x5E8u, &w[2])) {
            if (!s_vthave || w[0] != s_vt[0] || w[2] != s_vt[2]) {
                if (s_nlog++ < LD_MAXLOG) {
                    HLOG_I("LAMPD vt f=%u bc=%08X 4dc=%08X 5e8=%08X", frame, w[0], w[1], w[2]);
                }
                s_vt[0] = w[0]; s_vt[1] = w[1]; s_vt[2] = w[2]; s_vthave = 1;
            }
        }
    }
}
