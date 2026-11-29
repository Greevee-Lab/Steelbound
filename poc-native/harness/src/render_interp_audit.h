/* render_interp_audit.h - W594 INTERP-ALL: Zwischenbild-Audit und Konstanten-Phase t (reine Mathematik, ohne D3D).
 *
 * Ein Zwischenbild zur Phase t (0 < t < 1) zeichnet die Draw-Liste von Tick N noch einmal. Je Draw gibt es mehrere
 * Eingaben, die zwischen Tick N-1 und N wechseln koennen:
 *   GEO  Lage der Vertices (Clip-Raum, Lerp-VS: c0 + t (c1 - c0))
 *   VSC  VS-Konstanten des Spiel-Shaders (Shading-Pfad, Fenster b3: Matrizen fuer Licht/Nebel/Texturkoordinaten/Schatten)
 *   PSC  PS-Konstanten (Fenster b4: Combiner-Farben, Nebel, Bump-Matrix, Effekt-Parameter)
 *   ATTR Vertexfarbe/Texturkoordinaten des IM-Pfads (Strom 0; der Lerp-VS nimmt sie aus Tick N)
 *   FX   Parameter der Remaster-Effekte (b2, REM-FX)
 * Das Audit ordnet jedem Draw eines Zwischenbilds eine Kategorie und je Eingabe einen Status zu:
 *   '-' nicht vorhanden, '=' in N-1 und N gleich (nichts zu tun), 'L' wechselt und wird zur Phase t interpoliert,
 *   'H' wechselt und wird bewusst aus Tick N gehalten (Begruendung je Fall, siehe ia_allowed), 'N' neu (kein Partner),
 *   'T' wechselt und springt im Spieltakt (ungewollt; das Audit schlaegt an).
 * Genutzt von render_interp_audit.c (Laufzeit) und render_selftest.c ("INTERPAUDIT"). */
#ifndef RENDER_INTERP_AUDIT_H
#define RENDER_INTERP_AUDIT_H
#include <math.h>
#include <string.h>

enum {
    IA_K_HUD = 0,  /* 2D im Backbuffer: HUD, Texte, Marken (W376/W394 verschieben die Marken eigens) */
    IA_K_MON2D,    /* 2D in Render-Targets: Monitor-/Cockpit-Inhalte, Radar, Glow-/Nachbearbeitungs-Quads des Spiels */
    IA_K_MFX,      /* Monitor-Effekte (Korn-Wash, Stoerzeilen; Zufall je Tick, W105) */
    IA_K_GLOW,     /* Spiel-Bloom (W507/W583, Abklingen/additiv in 14^2/9^2) */
    IA_K_FX,       /* Effekte/Partikel: REM-FX-Draws, additive 3D-Draws (Feuer, Muendung, Funken, Lichter) */
    IA_K_SHADOW,   /* Tiefe ohne Farbziel (Schattenkarte/Tiefen-Vorlauf) */
    IA_K_SKY,      /* Himmel (Weltkoordinaten, eigene Tiefe; LoC W435) */
    IA_K_WSTAT,    /* Welt mit der Kamera-Matrix des Ziels: Gelaende, Gebaeude, Strassen, Wasserflaechen (statisch) */
    IA_K_OBJ,      /* Welt mit eigener Matrix: VTs, Fahrzeuge, Baeume, Truemmer, bewegte Objekte */
    IA_K_BB3D,     /* 3D direkt im Backbuffer: Cockpit-Innenraum, SB-Welt ohne Welt-RT */
    IA_K_N
};
static const char *const k_ia_kat[IA_K_N] = {
    "hud2d", "monitor2d", "monitor_fx", "bloom", "effekte", "schatten_tiefe", "himmel", "welt_statik", "objekte", "bild3d"
};

enum { IA_IN_GEO = 0, IA_IN_VSC, IA_IN_PSC, IA_IN_ATTR, IA_IN_FX, IA_IN_N };
static const char *const k_ia_in[IA_IN_N] = { "geo", "vsc", "psc", "attr", "fx" };

enum { IA_S_NA = 0, IA_S_SAME, IA_S_LERP, IA_S_HOLD, IA_S_NEW, IA_S_TAKT, IA_S_N };
static const char k_ia_s[IA_S_N] = { '-', '=', 'L', 'H', 'N', 'T' };

/* Positivliste: welche Kategorie/Eingabe darf 'T' (im Takt springen) zeigen? Heute keine: jede Stelle ist entweder
 * interpoliert ('L') oder mit Begruendung gehalten ('H'). Gehalten (definiert):
 *   GEO  HUD/2D im BB (Zahlen, Texte; Marken verschiebt W394), Monitor-Effekte (Zufall), RAWCHG/REJECT (Vertices ohne
 *        Entsprechung bzw. unplausibler Sprung: Teleport, Fehlpaarung, neu tesseliertes Gelaende) - Inhalt aus Tick N.
 *   VSC/PSC einzelne Register mit Ganzzahl-/Flag-Bits (asuint im Shader), NaN/Inf oder Sprung > halbe Groesse (Wrap
 *        einer Texturverschiebung, Vorzeichenwechsel, Schalter) - halten statt rueckwaerts laufen.
 *   ATTR Vertexfarbe/Texturkoordinate mit Sprung > 0,5 (Wrap) bzw. Draws mit neuen Eingangsdaten.
 *   FX   Remaster-Effekt-Parameter mit Zufall je Tick (Flackern) - halten.
 * ia_allowed liefert 1, wenn der Status fuer diese Kategorie/Eingabe erlaubt ist. */
static int ia_allowed(int kat, int in, int st)
{
    (void)kat; (void)in;
    return st != IA_S_TAKT;
}

/* Registerweise Entscheidung fuer die Konstanten-Phase t. Rueckgabe: 0 gleich, 1 interpolierbar, 2 halten (Ganzzahl-/
 * Flag-Bits, NaN/Inf), 3 halten (Sprung: max |b - a| > 0,5 * max(|a|, |b|) + 1e-6). */
#define IA_R_SAME 0
#define IA_R_LERP 1
#define IA_R_INT 2
#define IA_R_JUMP 3
static int ia_reg_kind(const float a[4], const float b[4])
{
    unsigned ua[4], ub[4];
    int k, same = 1;
    float d = 0.0f, s = 0.0f;
    memcpy(ua, a, sizeof ua);
    memcpy(ub, b, sizeof ub);
    for (k = 0; k < 4; k++) { if (ua[k] != ub[k]) { same = 0; } }
    if (same) { return IA_R_SAME; }
    for (k = 0; k < 4; k++) {
        unsigned ea = ua[k] & 0x7F800000u, eb = ub[k] & 0x7F800000u;
        if (ea == 0x7F800000u || eb == 0x7F800000u) { return IA_R_INT; } /* NaN/Inf */
        if ((ea == 0u && (ua[k] & 0x7FFFFFFFu) != 0u) || (eb == 0u && (ub[k] & 0x7FFFFFFFu) != 0u)) {
            return IA_R_INT; /* Denormal = kleine Ganzzahl als Bits (Flags, Masken) */
        }
    }
    for (k = 0; k < 4; k++) {
        float x = fabsf(b[k] - a[k]), m = fabsf(a[k]) > fabsf(b[k]) ? fabsf(a[k]) : fabsf(b[k]);
        if (x > d) { d = x; }
        if (m > s) { s = m; }
    }
    return d <= 0.5f * s + 1e-6f ? IA_R_LERP : IA_R_JUMP;
}

/* Mit Verlauf (p = dasselbe Register in Tick N-2, NULL = unbekannt): ein "Sprung" nach ia_reg_kind ist oft nur ein
 * Wert, der gleichmaessig durch 0 laeuft (Verschiebung, Matrixeintrag bei Drehung). Ist der Schritt N-1 -> N je
 * Komponente nah am Schritt N-2 -> N-1 (|dn - dp| <= 0,5 max(|dn|, |dp|) + 1e-6 s), ist der Verlauf gleichmaessig und
 * das Register interpolierbar (IA_R_HLERP). Wrap (0,9 -> 0,95 -> 0,05), Schalter aus der Ruhe (1 -> 1 -> -1) und
 * Ganzzahl-Bits bleiben gehalten. */
#define IA_R_HLERP 4
#define IA_R_OWN 5 /* W594 Konstanten-Partner per Referenz: Register nicht bitgleich mit der Referenz (draw-eigen) -> halten */
#define IA_LERPK(k) ((k) == IA_R_LERP || (k) == IA_R_HLERP)
static int ia_reg_kind3(const float *p, const float a[4], const float b[4])
{
    int k, r = ia_reg_kind(a, b);
    float s = 0.0f;
    if (r != IA_R_JUMP || !p) { return r; }
    for (k = 0; k < 4; k++) {
        unsigned u;
        memcpy(&u, &p[k], 4);
        if ((u & 0x7F800000u) == 0x7F800000u) { return r; }
        if (fabsf(a[k]) > s) { s = fabsf(a[k]); }
        if (fabsf(b[k]) > s) { s = fabsf(b[k]); }
    }
    for (k = 0; k < 4; k++) {
        const float dp = a[k] - p[k], dn = b[k] - a[k];
        const float m = fabsf(dp) > fabsf(dn) ? fabsf(dp) : fabsf(dn);
        if (fabsf(dn - dp) > 0.5f * m + 1e-6f * s) { return r; }
    }
    return IA_R_HLERP;
}

/* Ein Register zur Phase t: interpolierbar -> a + t (b - a), sonst b (Tick N). Rueckgabe wie ia_reg_kind. */
static int ia_reg_phase(float out[4], const float a[4], const float b[4], float t)
{
    int k, r = ia_reg_kind(a, b);
    if (r != IA_R_LERP) { memcpy(out, b, 16); return r; }
    for (k = 0; k < 4; k++) { out[k] = a[k] + t * (b[k] - a[k]); }
    return r;
}

/* Fenster aus n Registern zur Phase t (Ziel darf nicht ueberlappen). Rueckgabe: Bit 0 = mindestens ein Register
 * interpoliert, Bit 1 = mindestens eines gehalten (Ganzzahl/Sprung); *nl/*nh = Anzahl. skip = Register, die immer
 * aus Tick N kommen (-1 = keins, PS: 23 Flags als uint). */
static int ia_win_phase3(float *out, const float *p, const float *a, const float *b, unsigned n, float t, int skip,
                         unsigned *nl, unsigned *nh)
{
    unsigned r, l = 0, h = 0;
    for (r = 0; r < n; r++) {
        int k, c;
        if ((int)r == skip) { memcpy(out + r * 4u, b + r * 4u, 16); if (memcmp(a + r * 4u, b + r * 4u, 16)) { h++; } continue; }
        k = ia_reg_kind3(p ? p + r * 4u : NULL, a + r * 4u, b + r * 4u);
        if (IA_LERPK(k)) {
            for (c = 0; c < 4; c++) { out[r * 4u + c] = a[r * 4u + c] + t * (b[r * 4u + c] - a[r * 4u + c]); }
            l++;
        } else {
            memcpy(out + r * 4u, b + r * 4u, 16);
            if (k != IA_R_SAME) { h++; }
        }
    }
    if (nl) { *nl = l; }
    if (nh) { *nh = h; }
    return (l ? 1 : 0) | (h ? 2 : 0);
}
static int ia_win_phase(float *out, const float *a, const float *b, unsigned n, float t, int skip, unsigned *nl, unsigned *nh)
{
    return ia_win_phase3(out, NULL, a, b, n, t, skip, nl, nh);
}
/* Shader-Gruppe (Konstanten-Partner per Gruppe, render_interp_audit.c ia_gtab_build): Maske m[r] = 1, solange Register r
 * im Fenster w bitgleich mit dem Fenster w0 des ersten Draws der Gruppe ist. Global = in allen Draws gleich (Kamera,
 * Licht, Nebel); nur solche Register laufen ueber die Gruppe zur Phase t, draw-eigene bleiben Tick N. */
static void ia_glob_upd(unsigned char *m, const float *w, const float *w0, unsigned n)
{
    unsigned r;
    for (r = 0; r < n; r++) { if (memcmp(w + r * 4u, w0 + r * 4u, 16)) { m[r] = 0; } }
}
#endif
