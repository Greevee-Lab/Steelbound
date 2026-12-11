#pragma once
/* render_interp_grain.h - W678 MONFX-GRAIN (GitHub #201): Monitor-Korn je angezeigtem Bild, eine Regel fuer SB und
 * LoC. Rein (keine D3D-Abhaengigkeit, kein Spielspeicher), genutzt von render_vshgen.c/render_shader.c (HLSL),
 * render_interp_replay.c/render_interp_shadow.c (Konstante je Draw) und geprueft von render_selftest (Fall GRAIN678).
 *
 * Befund (W659, KONZEPT_KAMERA_MODELL §20/§21): Beide Spiele legen ein feines Korn (Rauschtextur 128^2, POINT, WRAP)
 * ueber das Kamerabild und setzen das Texturfenster je Spielbild neu: waagrechter Ursprung zufaellig, senkrecht ein
 * Zeilenlauf um gut einen Texel je Bild:
 *   SB  Monitor-Wash (render_mfx.c, Stufe 0, Textur [0x3B7B24]):            u0 = rand() * 0,005 bzw. * 0,01, v += 0,01/0,02
 *   LoC Monitor-Komposition (FUN_00034B00 u. a., Stufe 3, Textur [0x308F5C]): u0 = rand() * 0,0001, v += [0x306AF4] (0,01)
 * Die Textur ist zeilenartig (waagrecht stark korreliert): ein neues Spielbild zeigt vor allem durch den Zeilenlauf neues
 * Korn. Im Original ist jedes Bild ein Spielbild -> jedes Bild hat eigenes Korn. Zwischenbilder (interp_fps) zeichnen
 * den Draw exakt aus Tick N nach: dasselbe Korn steht 4-6 Bilder und springt dann, waehrend die Welt gleitet.
 *
 * Regel (Option b, Nutzerentscheid 01.12.): In einem Zwischenbild (0 < t < 1) bekommt jede Korn-Stufe eines Korn-Draws
 * einen zusaetzlichen Versatz (du, dv) in [0, 1)^2 Texturbreiten, deterministisch aus (Tick-Nummer, Phase t, Op-Index).
 * Wegen WRAP zaehlt nur die Lage modulo einer Texturbreite; die des Spiels ist je Bild ueber eine Texturbreite verteilt
 * (u zufaellig, v laeuft durch), die mit gleichverteiltem (du, dv) ebenso - jedes Zwischenbild hat damit Korn derselben
 * Art, Staerke und Verteilung wie ein Spielbild und ist wie ein Spielbild gegen das Vorbild neu. Textur, Fenstergroesse,
 * Staerke, Mischung und Monitorstufen bleiben die des Spiels.
 * Tick-Bilder (t = 0/1, ohne Zwischenbilder) bekommen keinen Versatz -> Korn-Felder 0, der VS laesst die Koordinaten
 * unberuehrt (Zweig nicht genommen), Bild bitgleich. Gleiche (Tick, t) -> gleiches Korn (Foto-Kacheln, VR-Augen,
 * Pause-Neuzeichnung). Ein Lerp des Fensters waere falsch (das Korn wuerde gleiten statt neu zu sein).
 *
 * Uebergabe: b0 der Wiedergabe (80 Byte: mvp 64, has_tex @64, Korn-Stufen @68 (Bit k = Stufe k), du @72, dv @76).
 * Jeder Schreiber von b0 setzt @68..@79 (0 = kein Korn). Der Versatz wirkt in Texturbreiten, weil beide Korn-Stufen
 * normiert abgetastet werden (SB FIX(SHADE-FX,W121) mfx_norm, LoC W363 loc_swznorm; Texel-Skala 1).
 *
 * W683 GRAIN-CLOCK (Nutzer 02.12.): der Korn-Takt ist eine Einstellung statt einer Konstante - cfg [render]
 * monitor_grain_clock (Experimental, Launcher Graphics > Monitor image "Grain timing", ESC Display, live):
 *   0 IP_GRAIN_CLOCK_FRAME - Je Bild (Standard, Regel b oben, Stand W678).
 *   1 IP_GRAIN_CLOCK_TICK  - Spieltakt (Regel a, Stand vor W678): kein Versatz, das Korn wechselt nur mit dem Spielbild
 *                            (SB 30 Hz, LoC 20 Hz) und steht in den Zwischenbildern, waehrend die Welt gleitet.
 * Eine dritte Stufe "Original-Rate ohne Sprung" gibt es bewusst nicht: das Korn des Spiels IST an das Spielbild
 * gebunden (Fenster je Spielbild, s. oben) - ein Kornwechsel mit 20/30 Hz ausserhalb der Tick-Grenzen braeuchte einen
 * eigenen Takt neben dem Spiel (Kruecke), und einer auf den Tick-Grenzen ist Stufe 1.
 * In beiden Stufen sind Tick-Bilder bitgleich zum Spiel (Versatz 0). Gelesen je Draw (ip_grain_b0) -> wirkt sofort. */

#include <string.h>

enum { IP_GRAIN_CLOCK_FRAME = 0, IP_GRAIN_CLOCK_TICK = 1, IP_GRAIN_CLOCK_N = 2 }; /* W683: cfg monitor_grain_clock */

#define IP_GRAIN_B0_ST 68u /* b0: uint Bitmaske der Korn-Stufen (Bit k = Stufe k / tK) */
#define IP_GRAIN_B0_DU 72u /* b0: float2 Zusatzversatz (du, dv) in Texturbreiten */

/* b0-Deklaration der VS, die das Korn anwenden (Layout wie bisher: mvp, has_tex; danach die Korn-Felder). */
#define IP_GRAIN_CB_HLSL "cbuffer CB : register(b0) { row_major float4x4 mvp; uint has_tex; uint gr_st; float2 gr_d; };\n"
/* RQ-VS (render_vshgen.c): Versatz auf die Ausgabe-Koordinate der Stufe, mal w (der PS teilt durch w). */
#define IP_GRAIN_RQ_HLSL                                                    \
    "  if (gr_st != 0u) {\n"                                                \
    "    if ((gr_st & 1u) != 0u) { o.t0.xy += gr_d * o.t0.w; }\n"          \
    "    if ((gr_st & 2u) != 0u) { o.t1.xy += gr_d * o.t1.w; }\n"          \
    "    if ((gr_st & 4u) != 0u) { o.t2.xy += gr_d * o.t2.w; }\n"          \
    "    if ((gr_st & 8u) != 0u) { o.t3.xy += gr_d * o.t3.w; } }\n"
/* IM-VS (eine Textur, Stufe 0, affine UV). */
#define IP_GRAIN_IM_HLSL "  if ((gr_st & 1u) != 0u) { o.uv += gr_d; }\n"

static __inline unsigned ip_grain_mix(unsigned h)
{
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; /* lowbias32 */
    return h;
}

/* Versatz d[0..1] in [0, 1) fuer Op i im Bild (serial, t) mit Korn-Takt clock (IP_GRAIN_CLOCK_*, W683); Rueckgabe 0
 * (d = 0) = kein Korn-Draw, Tick-Bild oder Spieltakt, sonst 1. */
static __inline int ip_grain_d(unsigned grs, unsigned serial, float t, unsigned i, int clock, float d[2])
{
    union { float f; unsigned u; } tb;
    unsigned h;
    d[0] = d[1] = 0.0f;
    if (clock != IP_GRAIN_CLOCK_FRAME || !grs || !(t > 0.0f && t < 1.0f)) { return 0; }
    tb.f = t;
    h = ip_grain_mix(serial * 0x9E3779B1u ^ tb.u * 0x85EBCA77u ^ (i + 1u) * 0xC2B2AE3Du);
    d[0] = (float)(h >> 8) * (1.0f / 16777216.0f);
    d[1] = (float)(ip_grain_mix(h ^ 0x68E31DA4u) >> 8) * (1.0f / 16777216.0f);
    return 1;
}

/* W756 GRAIN-GIF (#228): Korn-Versatz fuer Bild k (1, 2, ...) des Korn-GIFs (sb_grain_gif.c): das Bild steht (Wiedergabe
 * des juengsten Ticks mit t = 1), nur das Korn ist je GIF-Bild neu - nach derselben Regel wie ein Zwischenbild (Regel b
 * oben: gleichverteilter Versatz in Texturbreiten, deterministisch aus Tick-Nummer, Bild k und Op-Index), unabhaengig vom
 * Korn-Takt. k = 0: kein Versatz (GIF-Bild 0 = das Tick-Bild selbst, bitgleich zur Pausen-Neuzeichnung). */
static __inline int ip_grain_d_gif(unsigned grs, unsigned serial, unsigned k, unsigned i, float d[2])
{
    unsigned h;
    d[0] = d[1] = 0.0f;
    if (!grs || !k) { return 0; }
    h = ip_grain_mix(serial * 0x9E3779B1u ^ (k * 0x27D4EB2Fu + 0x165667B1u) ^ (i + 1u) * 0xC2B2AE3Du);
    d[0] = (float)(h >> 8) * (1.0f / 16777216.0f);
    d[1] = (float)(ip_grain_mix(h ^ 0x68E31DA4u) >> 8) * (1.0f / 16777216.0f);
    return 1;
}

/* W683: Korn-Felder @68..@79 eines b0-Satzes p fuer Op i (Korn-Stufen grs) im Bild (serial, t) mit Korn-Takt clock;
 * alle 0 = kein Korn (Tick-Bild, Spieltakt, kein Korn-Draw). Eine Stelle fuer die Wiedergabe (ip_grain_b0) und den
 * Selbsttest (GRAIN678). */
static __inline void ip_grain_fields(unsigned char *p, unsigned grs, unsigned serial, float t, unsigned i, int clock)
{
    float d[2];
    memset(p + IP_GRAIN_B0_ST, 0, 12);
    if (ip_grain_d(grs, serial, t, i, clock, d)) {
        memcpy(p + IP_GRAIN_B0_ST, &grs, 4);
        memcpy(p + IP_GRAIN_B0_DU, d, 8);
    }
}

/* W756: Korn-Felder wie ip_grain_fields, aber mit dem GIF-Versatz fuer Bild k (ip_grain_d_gif). */
static __inline void ip_grain_fields_gif(unsigned char *p, unsigned grs, unsigned serial, unsigned k, unsigned i)
{
    float d[2];
    memset(p + IP_GRAIN_B0_ST, 0, 12);
    if (ip_grain_d_gif(grs, serial, k, i, d)) {
        memcpy(p + IP_GRAIN_B0_ST, &grs, 4);
        memcpy(p + IP_GRAIN_B0_DU, d, 8);
    }
}
