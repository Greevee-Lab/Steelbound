/* loc_hud_math.h - W394 LOC-HUD-VIEW / LOC-VIEW-PERFRAME: reine Rechnungen (ohne Spielspeicher; Selbsttest
 * render_selftest "LOCHUD").
 *
 * Belegt (W394, DIAG-Paare Block/Satz in den Laeufen C2/C3): Der 14-Byte-Eingabesatz traegt den Zielhebel als Stufen wie in
 * SB (0x7F und 0x80 = 0, darueber v - 0x80, darunter v - 0x7F), y mit umgekehrtem Vorzeichen; Sicht x unveraendert, Sicht y
 * bitweise invertiert (W754: Block-Ruhe -1 = IMAP_SIGHT_Y_REST ergibt Satz 0). */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "loc_aim_law.h"

static int lh_conv_aim(int v) { return v >= 0x80 ? v - 0x80 : v - 0x7F; }
static int8_t lh_s8(int v) { return (int8_t)(v > 127 ? 127 : (v < -128 ? -128 : v)); }

/* Satz-Bytes 10..13 aus den Block-Achsen (aiming_x/y uint8, sight_x/y int8). */
static void lh_axes_to_frame(int ax, int ay, int sx, int sy, uint8_t out4[4])
{
    out4[0] = (uint8_t)lh_s8(lh_conv_aim(ax));
    out4[1] = (uint8_t)lh_s8(-lh_conv_aim(ay));
    out4[2] = (uint8_t)lh_s8(sx);
    out4[3] = (uint8_t)lh_s8(~sy);
}

/* Vorschau-Satz: base = Satz des letzten Polls, fin = dessen Block-Achsen (ax, ay, sx, sy wie im Block), neue Achsen
 * ax..sy; nur Achsen mit have[k] werden ersetzt (Satz + Aenderung, damit unbekannte Zusatzwirkungen des Spiels erhalten
 * bleiben). */
static void lh_frame(const uint8_t base[14], const uint8_t fin[4], int ax, int ay, int sx, int sy, const int have[4],
                     uint8_t out[14])
{
    memcpy(out, base, 14);
    if (have[0]) out[10] = (uint8_t)lh_s8((int8_t)base[10] + lh_conv_aim(ax) - lh_conv_aim(fin[0]));
    if (have[1]) out[11] = (uint8_t)lh_s8((int8_t)base[11] - (lh_conv_aim(ay) - lh_conv_aim(fin[1])));
    if (have[2]) out[12] = (uint8_t)lh_s8((int8_t)base[12] + sx - (int8_t)fin[2]);
    if (have[3]) out[13] = (uint8_t)lh_s8((int8_t)base[13] - (sy - (int8_t)fin[3]));
}

/* Angezeigte Sicht/Arm: p + w * (s1 - p) je Winkel (mit Umbruch); v = {Sicht-Gier, -Nick, Arm x, y}. */
static void lh_blend(const la_state_t *p, const la_state_t *s1, double w, double v[4])
{
    v[0] = la_wrap(p->ys + w * la_wrap(s1->ys - p->ys));
    v[1] = la_wrap(p->ps + w * la_wrap(s1->ps - p->ps));
    v[2] = la_wrap(p->ax + w * la_wrap(s1->ax - p->ax));
    v[3] = la_wrap(p->ay + w * la_wrap(s1->ay - p->ay));
}

/* Marke: angezeigte Lage c (Clip, [q, 1] * VP), optional Sicht-Korrektur C (Zeilenvektor), simulierte Bildlage a.
 * Rueckgabe 0 = hinter der Kamera; sonst Verschiebung (NDC, je Achse auf +-0,5 begrenzt). */
static int lh_mark_shift(const double c[4], const float *C, double ax, double ay, double *dx, double *dy)
{
    double b[4];
    int k;
    for (k = 0; k < 4; k++) b[k] = C ? c[0] * C[k] + c[1] * C[4 + k] + c[2] * C[8 + k] + c[3] * C[12 + k] : c[k];
    if (b[3] < 1e-3) return 0;
    *dx = la_clamp(b[0] / b[3] - ax, -0.5, 0.5);
    *dy = la_clamp(b[1] / b[3] - ay, -0.5, 0.5);
    return 1;
}
/* W750 LOC-HUD-ONSET (#236): Folgt ein HUD-Zug der simulierten Bildlage a_j eines VT (W394 Zielmarke/Beschriftung)? d = eigener
 * Schritt gegen die Vorliste, e = Schritt von a_j (NDC). 0 = widerspricht (eine Achse >= LH_MK_TOL daneben), 1 = folgt (jede Achse
 * innerhalb LH_MK_TOL UND a_j hat sich so weit bewegt, dass ein ruhender Zug widerspraeche: groesste Achse >= 2 * LH_MK_TOL),
 * -1 = kein Mass (a_j bewegt sich kaum: ein im Bild fester Zug besteht die Toleranz ebenso). Bis W750 galt "innerhalb 0,012" allein
 * als "folgt": beim Anlaufen und Auslaufen einer Drehung (a_j-Schritt 0,004..0,012 je Tick) nahm die Regel feste Beschriftungen
 * nahe einem Gegner (SUB/MAIN der 1. Generation) als Marke und verschob sie um gezeigt - simuliert (Zucken). */
#define LH_MK_TOL 0.012
static int lh_mark_follow(double dx, double dy, double ex, double ey)
{
    if (fabs(dx - ex) >= LH_MK_TOL || fabs(dy - ey) >= LH_MK_TOL) { return 0; }
    return fmax(fabs(ex), fabs(ey)) >= 2.0 * LH_MK_TOL ? 1 : -1;
}
/* W750: eigene letzte Marken-Messung eines Zugs ueber die Partnerkette (ip_op_t.hmo): 0 = keine, 1 + j = folgte a_j,
 * LH_MK_FIX = widersprach (stand im Bild, waehrend a_j sich bewegte). Ohne Mass gilt die des Partners. */
#define LH_MK_FIX 0xFFu
static unsigned lh_mark_own(int m, int j, unsigned partner)
{
    return m == 1 ? 1u + (unsigned)j : m == 0 ? LH_MK_FIX : partner;
}
/* W750: Ist der Zug Marke des VT j? m = Messung dieses Ticks (lh_mark_follow), own = eigene letzte Messung (lh_mark_own des
 * Partners), dflt = Vorgabe ohne jede eigene Messung (W394: in Ruhe nur untexturierte Linien mit 4/8/24 Vertices - Lock-On-Rahmen).
 * Eigene Messung entscheidet; ohne Mass die eigene letzte Messung (nur "folgte genau diesem VT" zaehlt), erst ohne jede die Vorgabe -
 * dieselbe Regel wie fuer Sicht-Skalen (lh_view_class) und weltfeste Zuege (lh_w2d_class). */
static int lh_mark_class(int m, int j, unsigned own, int dflt)
{
    if (m >= 0) { return m; }
    if (own) { return own == 1u + (unsigned)j; }
    return dflt;
}
/* W439 LOC-RETICLE-JUMP: Verschiebung fuer Fadenkreuz-Draws, die im Zwischenbild exakt aus Tick N (B) gezeichnet
 * werden. r = Soll - lerp(a, b, t) (Verschiebung fuer gelerpte Draws), a/b = simulierte Mitte in A/B. Gezeichnet liegt
 * der exakte Draw bei b, also braucht er Soll - b = r + lerp(a, b, t) - b. Ohne Zwischenbild (lerp 0) gilt r. */
static void lh_ret_exact_shift(double rx, double ry, const float a[2], const float b[2], double t, int lerp, double out[2])
{
    out[0] = rx;
    out[1] = ry;
    if (lerp) {
        out[0] = rx + ((double)a[0] + ((double)b[0] - a[0]) * t) - b[0];
        out[1] = ry + ((double)a[1] + ((double)b[1] - a[1]) * t) - b[1];
    }
}

/* W505 ISSUE-106: Vorschau-Rahmen fuer den Zusatz-Schritt der Sicht je Bild. Mit Legacy-Belegung kennt loc_vpf den
 * Satz des naechsten Polls aus dem Maus-Akku (lh_frame). Mit Eingabeprofil (input_profile, seit 0.4.0 Standard
 * default_full) gibt es diese Vorschau nicht; bisher fiel die Anzeige dann auf die Basis (Vorhersage des letzten Ticks)
 * zurueck - die gezeigte Sicht stand 5 von 6 Bildern still und sprang je Tick (Drehen wirkt wie 20 FPS). Jetzt gilt der
 * letzte eigene Satz als naechster Satz (gehaltener Hebel dreht weiter); die naechste echte Vorhersage korrigiert. */
static void lh_frame_repeat(const uint8_t base[14], uint8_t out[14])
{
    memcpy(out, base, 14);
}

/* W505: Gewicht des Zusatz-Schritts bei Wiederholung (Eingabeprofil): Bildzeit seit der Vorhersage / Abstand zweier
 * Vorhersagen, linear in [-0,5, 1,5] (nicht auf 0..1 begrenzt): Mit dem naechsten Tick wird s1 zur neuen Basis und w
 * faellt um genau 1 - die gezeigte Sicht bleibt stetig, auch fuer Bilder kurz vor bzw. nach der Veroeffentlichung. */
static double lh_rep_weight(double ms_since_pub, double tick_ms)
{
    if (!(tick_ms > 1.0)) tick_ms = 50.0;
    return la_clamp(ms_since_pub / tick_ms, -0.5, 1.5);
}

/* W621 F10: gezeigte Sicht je Bild ohne Sprung. Die Vorschau zieht einen Tick voraus (Legacy: Hebel aus dem Maus-Akku,
 * Eingabeprofil: letzter Satz wiederholt). Aendert sich der Hebel mitten im Tick bzw. liefert der naechste Tick einen anderen
 * Satz (Beginn/Umkehr eines Maus-Stosses), springt diese Bahn um bis zu einen Tick Weg - die Simulation wendet den Hebel je
 * ganzen Tick an, eine sofortige UND stetige Anzeige gibt es dafuer nicht. Regel: Bildlage = Bahn + Versatz; jeder Sprung der
 * Bahn (Vergleich der neuen und der alten Bahn zur Zeit des letzten Bildes, keine Bewegung) geht in den Versatz, der ueber
 * einen Tick Bildzeit weich (smoothstep: ohne Knick am Anfang und Ende) auf 0 abklingt. Grosse Spruenge (Neustart, Sicht-
 * wechsel, >= LH_CONT_SNAP rad) und Luecken (> 250 ms) gelten sofort. Zeiten in ms (Bildzeit). */
#define LH_CONT_SNAP 0.3
typedef struct {
    int have;
    double t, t0;    /* Bildzeit des letzten Bildes, Beginn des Abklingens */
    double raw[4];   /* Bahn des letzten Bildes (ohne Versatz) */
    double e0[4];    /* Versatz zu Beginn des Abklingens */
    double v[4], dv[4]; /* W634: gezeigte Lage des letzten Bildes und ihr Bildschritt (Bewegungsrichtung) */
    int have_v;
} lh_cont_t;
static double lh_cont_fade(double t, double t0, double T)
{
    double u = T > 0.0 ? (t - t0) / T : 1.0;
    if (u <= 0.0) return 1.0;
    if (u >= 1.0) return 0.0;
    return 1.0 - u * u * (3.0 - 2.0 * u);
}
/* raw = neue Bahn zur Bildzeit t, rawp = dieselbe (neue) Bahn zur Bildzeit des letzten Bildes c->t (nur gelesen, wenn c->have),
 * T = Tick (ms). v = gezeigte Lage (darf raw sein). */
static void lh_cont_apply(lh_cont_t *c, double t, const double raw[4], const double rawp[4], double T, double v[4])
{
    double r[4], f;
    int k;
    for (k = 0; k < 4; k++) r[k] = raw[k];
    if (!(T > 1.0)) T = 50.0;
    if (c->have && t < c->t && t > c->t - 250.0) { /* aelteres Bild (zwei Wiedergabe-Threads): Versatz lesen, Zustand bleibt */
        f = lh_cont_fade(t, c->t0, T);
        for (k = 0; k < 4; k++) v[k] = la_wrap(r[k] + c->e0[k] * f);
        return;
    }
    if (c->have && t >= c->t && t - c->t < 250.0) {
        double e[4], fp = lh_cont_fade(c->t, c->t0, T), big = 0.0;
        int chg = 0;
        for (k = 0; k < 4; k++) {
            const double d = la_wrap(rawp[k] - c->raw[k]); /* Sprung der Bahn (ohne Bewegung) */
            if (d != 0.0) chg = 1;
            e[k] = c->e0[k] * fp - d;
            if (fabs(e[k]) > big) big = fabs(e[k]);
        }
        if (big >= LH_CONT_SNAP) {
            for (k = 0; k < 4; k++) c->e0[k] = 0.0;
        } else if (chg) {
            for (k = 0; k < 4; k++) c->e0[k] = e[k];
            c->t0 = c->t;
        }
    } else {
        for (k = 0; k < 4; k++) c->e0[k] = 0.0;
        c->t0 = t;
    }
    f = lh_cont_fade(t, c->t0, T);
    for (k = 0; k < 4; k++) {
        c->raw[k] = r[k];
        v[k] = la_wrap(r[k] + c->e0[k] * f);
    }
    c->t = t;
    c->have = 1;
}

/* W634 LS-DIRECT: ein Bild der gezeigten Sicht. same = 1: dieselbe Vorhersage wie im letzten Bild - die Bahn aendert sich
 * dann nur durch den Vorschau-Satz, also durch neue eigene Eingabe. Je Achse gilt: was die Bewegung beginnt oder in ihrer
 * Richtung verstaerkt, gilt sofort (kein Abklingen ueber einen Tick); was gegen die gezeigte Bewegung zuruecknimmt (Loslassen,
 * Umkehr: der schon gezeigte Teil des naechsten Satzes entfaellt), geht wie eine Korrektur in den Versatz und klingt ueber einen
 * Tick weich ab (W621 F10) - kein Zuruckspringen. Die neue Geschwindigkeit gilt in beiden Faellen sofort. same = 0:
 * Vorhersage-Wechsel (naechster Satz anders als vorgezeichnet, Korrektur) wie W621. rawp = neue Bahn zur Bildzeit c->t. */
#define LH_DIR_REST 1e-6 /* rad je Bild: darunter gilt die gezeigte Lage als ruhend (Beginn = Zugabe) */
static void lh_cont_frame(lh_cont_t *c, int same, double t, const double raw[4], const double rawp[4], double T, double v[4])
{
    double rp[4], out[4];
    int k;
    if (!c->have) c->have_v = 0; /* Neubeginn: keine Bewegungsrichtung */
    for (k = 0; k < 4; k++) rp[k] = rawp[k];
    if (same && c->have) {
        for (k = 0; k < 4; k++) {
            const double d = la_wrap(rawp[k] - c->raw[k]); /* Sprung der Bahn durch neue Eingabe */
            const int back = c->have_v && fabs(c->dv[k]) > LH_DIR_REST && d * c->dv[k] < 0.0;
            if (!back) rp[k] = c->raw[k]; /* Zugabe: kein Versatz, gilt im selben Bild */
        }
    }
    lh_cont_apply(c, t, raw, rp, T, out);
    if (c->t == t) { /* neues Bild (ein aelteres aus dem zweiten Wiedergabe-Thread aendert die Richtung nicht) */
        for (k = 0; k < 4; k++) {
            c->dv[k] = c->have_v ? la_wrap(out[k] - c->v[k]) : 0.0;
            c->v[k] = out[k];
        }
        c->have_v = 1;
    }
    for (k = 0; k < 4; k++) v[k] = out[k];
}

/* W505: Gleichmaessigkeit der gezeigten Sicht-Gier je Bild in Drehphasen (Zaehler fuer LOCVPF-GLATT und Selbsttest).
 * Ring der letzten 7 Bilder (~1 Tick bei 120 FPS): Drehrate ueber den Ring; bewertet wird der mittlere Schritt gegen
 * Rate * Bildabstand: stehend < 20 %, Sprung > 200 %. Bilder mit Abstand < 2 ms ersetzen das letzte (doppelte Wiedergabe). */
typedef struct {
    double y[7], ms[7];
    int n;
    unsigned turn, stall, jump;
    double rel_sum;
} lh_smooth_t;

static void lh_smooth_add(lh_smooth_t *s, double ms, double yaw)
{
    int k;
    if (s->n > 0 && ms - s->ms[s->n - 1] < 2.0) { /* gleiches Bild: letzte Probe ersetzen */
        s->ms[s->n - 1] = ms;
        s->y[s->n - 1] = s->n > 1 ? s->y[s->n - 2] + la_wrap(yaw - s->y[s->n - 2]) : yaw;
        return;
    }
    if (s->n > 0 && ms - s->ms[s->n - 1] > 100.0) s->n = 0; /* Luecke (Pause, Menue) */
    if (s->n == 7) {
        for (k = 0; k < 6; k++) { s->y[k] = s->y[k + 1]; s->ms[k] = s->ms[k + 1]; }
        s->n = 6;
    }
    s->ms[s->n] = ms;
    s->y[s->n] = s->n ? s->y[s->n - 1] + la_wrap(yaw - s->y[s->n - 1]) : yaw; /* stetig (ohne Umbruch) */
    s->n++;
    if (s->n == 7 && s->ms[6] > s->ms[0]) {
        double rate = (s->y[6] - s->y[0]) / (s->ms[6] - s->ms[0]); /* rad/ms */
        double exp = fabs(rate) * (s->ms[3] - s->ms[2]), d = fabs(s->y[3] - s->y[2]);
        if (fabs(rate) * 1000.0 > 0.2 && exp > 0.0) { /* Drehung > 0,2 rad/s */
            s->turn++;
            s->rel_sum += d / exp;
            if (d < 0.2 * exp) s->stall++;
            else if (d > 2.0 * exp) s->jump++;
        }
    }
}

/* W653 LOC-OWNVT-HUDNUM: Eichung einer HUD-Leiste, die einem Winkel folgt (Sicht-Leiste: Lage = k * Sicht-Gier im eigenen
 * Teilfenster). Ein Listen-Paar mit gleicher Vertexzahl liefert die x-Schritte d[4] der 4 Bezuege, den groessten y-Schritt dy
 * und den Winkel-Schritt da (rad). Messung nur, wenn alle Bezuege gleich weit waagerecht wandern (reine Verschiebung,
 * < 0,002), der Zug sich merklich bewegt (> 0,002) und der Winkel 0,003..0,3 rad schritt. same = Paar gehoert zur laufenden
 * Eichung (Teilfenster/Signatur). Rueckgabe 0 = keine Messung, 1 = bestaetigt (k nachgefuehrt), 2 = Neubeginn (Aufrufer
 * merkt sich das Teilfenster), 3 = Ausreisser bei bestaetigter Eichung (verworfen), 4 = (W722, #220) bestaetigte Eichung und
 * ein Zug, der nicht zur gemerkten Kennung gehoert, bewegt sich mit k: das ist die Leiste unter neuer Kennung (Aufrufer merkt
 * sich sie). Die Kennung (Signatur samt Zielobjekt, Teilfenster) wechselt mit jedem neuen Ziel (naechste Mission/Runde,
 * anderer VT); bis W722 blieb sie ab der ersten bestaetigten Eichung der Sitzung fest - danach wurde die Leiste nie mehr
 * erkannt, stand auf Tick N und hing der vorgegriffenen Sicht (W613, Vorlauf 5 Ticks) um bis zu 250 ms nach. Die Eichung
 * selbst (k, NDC je rad) bleibt: Eigenschaft des HUD. */
typedef struct { double k; int n; } lh_scale_t;
static int lh_scale_step(lh_scale_t *s, const double d[4], double dy, double da, int same, int nmin)
{
    double dmin = d[0], dmax = d[0], r;
    int q;
    for (q = 1; q < 4; q++) { if (d[q] < dmin) { dmin = d[q]; } if (d[q] > dmax) { dmax = d[q]; } }
    if (fabs(da) <= 0.003 || fabs(da) >= 0.3 || dmax - dmin >= 0.002 || dy >= 0.002 || fabs(dmin + dmax) <= 0.004) { return 0; }
    r = 0.5 * (dmin + dmax) / da;
    if (s->n > 0 && fabs(r - s->k) < 0.25 * fabs(s->k)) {
        if (same) {
            s->k += 0.2 * (r - s->k);
            if (s->n < 1000) { s->n++; }
            return 1;
        }
        if (s->n >= nmin) { /* W722 (#220): bestaetigte Eichung, der Zug bewegt sich mit k unter neuer Kennung */
            s->k += 0.2 * (r - s->k);
            return 4;
        }
    }
    if (s->n >= nmin) { return 3; } /* bestaetigte Eichung bleibt */
    s->k = r; s->n = 1;
    return 2;
}

/* W741 LOC-AIM-JITTER (#193): Folgt EIN Zug einem Sicht-Winkel? Gleiche Messung wie lh_scale_step, aber je Draw gegen die
 * bestaetigte Eichung k: d[4] = Schritte der 4 Bezuege in der Achse des Winkels, dc = groesster Schritt quer dazu, da =
 * Winkel-Schritt (rad). Rueckgabe 1 = folgt (reine Verschiebung um k * da, +-25 %), 0 = folgt nicht (alle Bezuege bleiben
 * unter einem Viertel des erwarteten Schritts - auch wenn der Zug sich quer bewegt), -1 = kein Mass (Winkel ruht bzw.
 * ausserhalb 0,003..0,3 rad, oder der Zug aendert sich anders: Ziffern wechseln, Umbruch). Bis W741 galt jeder Zug mit der
 * Kennung der Eichung (Signatur, Teilfenster) als Leiste; im Cockpit der dritten Generation teilt die Nick-Leiter beide mit
 * der Gier-Leiste und wanderte beim Schwenken um k * Vorgriff mit (Saegezahn je Tick). */
static int lh_follow(const double d[4], double dc, double da, double k)
{
    double dmin = d[0], dmax = d[0], e = k * da;
    int q;
    if (fabs(da) <= 0.003 || fabs(da) >= 0.3 || fabs(e) <= 0.004) { return -1; }
    for (q = 1; q < 4; q++) { if (d[q] < dmin) { dmin = d[q]; } if (d[q] > dmax) { dmax = d[q]; } }
    if (dmax - dmin < 0.002 && dc < 0.002 && fabs(0.5 * (dmin + dmax) - e) < 0.25 * fabs(e)) { return 1; }
    if (fabs(dmin) < 0.25 * fabs(e) && fabs(dmax) < 0.25 * fabs(e)) { return 0; }
    return -1;
}
/* W743 LOC-HUD-INSTANT: starre Drehung eines 2D-Zugs von Tick zu Tick. a/b = Bezuege (NDC des Teilfensters) der Vorliste bzw.
 * dieser Liste, sx/sy = halbe Teilfenster-Breite/-Hoehe in Pixeln (Drehung im Bild, nicht in NDC - Teilfenster sind nicht
 * immer quadratisch). Ergebnis th = Drehwinkel (rad, Bild), c = Drehpunkt (NDC), *rest = groesste Abweichung eines Bezugs von
 * der starren Bewegung (NDC-Einheiten der Breite). Rueckgabe 1 = starr mit Drehpunkt (|th| > 0,003), 2 = starr ohne
 * merkliche Drehung (Drehpunkt unbestimmt, c = Mitte der Bezuege), 0 = nicht starr bzw. Bezuege ohne Ausdehnung. Kabsch in 2D. */
static int lh_rigid_rot(const double ax[4], const double ay[4], const double bx[4], const double by[4], double sx, double sy,
                        double *th, double c[2], double *rest)
{
    double mx = 0.0, my = 0.0, nx = 0.0, ny = 0.0, sd = 0.0, sc = 0.0, spr = 0.0, cs, sn, ex = 0.0, ey = 0.0, det;
    int q;
    *th = 0.0; *rest = 0.0; c[0] = c[1] = 0.0;
    if (sx <= 0.0 || sy <= 0.0) { return 0; }
    for (q = 0; q < 4; q++) { mx += ax[q] * sx; my += ay[q] * sy; nx += bx[q] * sx; ny += by[q] * sy; }
    mx *= 0.25; my *= 0.25; nx *= 0.25; ny *= 0.25;
    for (q = 0; q < 4; q++) {
        const double px = ax[q] * sx - mx, py = ay[q] * sy - my, qx = bx[q] * sx - nx, qy = by[q] * sy - ny;
        sd += px * qx + py * qy; sc += px * qy - py * qx; spr += px * px + py * py;
    }
    if (spr < (0.02 * sx) * (0.02 * sx)) { return 0; } /* Bezuege ohne Ausdehnung: Drehung nicht messbar */
    *th = atan2(sc, sd);
    cs = cos(*th); sn = sin(*th);
    for (q = 0; q < 4; q++) {
        const double px = ax[q] * sx - mx, py = ay[q] * sy - my;
        const double ux = bx[q] * sx - (nx + cs * px - sn * py), uy = by[q] * sy - (ny + sn * px + cs * py);
        const double e = sqrt(ux * ux + uy * uy) / sx;
        if (e > *rest) { *rest = e; }
    }
    if (fabs(*th) <= 0.003) { c[0] = nx / sx; c[1] = ny / sy; return 2; }
    /* Drehpunkt: n = R (m - c) + c  ->  (I - R) c = n - R m */
    ex = nx - (cs * mx - sn * my); ey = ny - (sn * mx + cs * my);
    det = (1.0 - cs) * (1.0 - cs) + sn * sn;
    c[0] = ((1.0 - cs) * ex - sn * ey) / det / sx;
    c[1] = (sn * ex + (1.0 - cs) * ey) / det / sy;
    return 1;
}

/* W743: Matrix einer starren Drehung um th (rad, im Bild) um den Punkt c (NDC eines Teilfensters mit Hoehe/Breite r) fuer
 * Clip-Koordinaten im Zeilenvektor (x' = x Y0 + y Y4 + w Y12, y' = x Y1 + y Y5 + w Y13) - Gegenstueck zu lh_rigid_rot. */
static void lh_rot_mat(double th, double r, double cx, double cy, double Y[16])
{
    const double cs = cos(th), sn = sin(th);
    memset(Y, 0, 16 * sizeof Y[0]);
    Y[10] = Y[15] = 1.0;
    Y[0] = cs; Y[4] = -sn * r; Y[12] = cx * (1.0 - cs) + sn * r * cy;
    Y[1] = sn / r; Y[5] = cs; Y[13] = cy * (1.0 - cs) - sn / r * cx;
}

/* W743: Eichungen EINER Bewegungsart eines Sicht-Elements (Gier waagerecht, Nicken senkrecht, Drehung mit der Gier). Bis
 * LH_CAL_N Faktoren, je einer Kennung (Signatur ohne Vertexzahl + Teilfenster) zugeordnet - jede HUD-Skala hat ihren
 * Faktor (Gier-Leiste ~2,9 NDC/rad, Kartenkegel 1 rad/rad), und die Eichung der einen darf die der anderen nicht verdraengen
 * (bis W741 EIN Faktor je Achse, nur fuer untexturierte Zuege >= 100 Vertices im HUD-Teilfenster des Weltziels). Je Kennung
 * gilt lh_scale_step (W653/W722 unveraendert); eine Messung unter fremder Kennung, die zu einem bestaetigten Faktor passt,
 * ist diese Skala unter neuer Kennung (W722, #220: neues Ziel je Runde). */
#define LH_CAL_N 4
typedef struct { lh_scale_t s; unsigned sig0; unsigned short vp[4]; unsigned use; } lh_cal_t;
typedef struct { lh_cal_t c[LH_CAL_N]; unsigned clock; } lh_calset_t;
/* Rueckgabe wie lh_scale_step (0 keine Messung, 1 bestaetigt, 2 Neubeginn, 3 Ausreisser, 4 neue Kennung). */
static int lh_cal_step(lh_calset_t *cs, unsigned sig0, const unsigned short vp[4], const double d[4], double dc, double da,
                       int nmin)
{
    lh_scale_t probe;
    int i, slot = -1, rc;
    for (i = 0; i < LH_CAL_N; i++) { /* eigene Kennung */
        lh_cal_t *e = &cs->c[i];
        if (e->s.n > 0 && e->sig0 == sig0 && memcmp(e->vp, vp, sizeof e->vp) == 0) {
            rc = lh_scale_step(&e->s, d, dc, da, 1, nmin);
            if (rc) { e->use = ++cs->clock; }
            return rc;
        }
    }
    for (i = 0; i < LH_CAL_N; i++) { /* bestaetigter Faktor unter neuer Kennung (W722) */
        lh_cal_t *e = &cs->c[i];
        if (e->s.n >= nmin && lh_scale_step(&e->s, d, dc, da, 0, nmin) == 4) {
            e->sig0 = sig0; memcpy(e->vp, vp, sizeof e->vp); e->use = ++cs->clock;
            return 4;
        }
    }
    memset(&probe, 0, sizeof probe);
    if (lh_scale_step(&probe, d, dc, da, 0, nmin) != 2) { return 0; } /* keine gueltige Messung */
    for (i = 0; i < LH_CAL_N; i++) { /* freier Platz, sonst der am laengsten unbenutzte unbestaetigte, sonst der aelteste */
        const lh_cal_t *e = &cs->c[i];
        if (e->s.n == 0) { slot = i; break; }
        if (slot < 0 || (e->s.n < nmin && (cs->c[slot].s.n >= nmin || e->use < cs->c[slot].use)) ||
            (e->s.n >= nmin && cs->c[slot].s.n >= nmin && e->use < cs->c[slot].use)) { slot = i; }
    }
    cs->c[slot].s = probe; cs->c[slot].sig0 = sig0; memcpy(cs->c[slot].vp, vp, sizeof cs->c[slot].vp);
    cs->c[slot].use = ++cs->clock;
    return 2;
}
/* Folgt ein Zug einem bestaetigten Faktor dieser Bewegungsart (lh_follow)? Vorrang hat die Eichung seiner eigenen Kennung;
 * sonst der bestaetigte Faktor, der dem gemessenen Verhaeltnis am naechsten liegt (nicht der erste passende - zwei Skalen
 * innerhalb von 25 % blieben sonst von der Reihenfolge der Plaetze abhaengig). Rueckgabe 1 (und *k), 0 = folgt keinem (bewegt
 * sich hoechstens ein Viertel so weit wie erwartet), -1 = kein Mass bzw. noch keine bestaetigte Eichung. */
static int lh_cal_follow(const lh_calset_t *cs, unsigned sig0, const unsigned short vp[4], const double d[4], double dc,
                         double da, int nmin, double *k)
{
    const double rr = fabs(da) > 1e-9 ? 0.25 * (d[0] + d[1] + d[2] + d[3]) / da : 0.0;
    int i, r = -1, best = -1;
    for (i = 0; i < LH_CAL_N; i++) { /* eigene Kennung */
        const lh_cal_t *e = &cs->c[i];
        if (e->s.n >= nmin && e->sig0 == sig0 && memcmp(e->vp, vp, sizeof e->vp) == 0 && lh_follow(d, dc, da, e->s.k) == 1) {
            *k = e->s.k;
            return 1;
        }
    }
    for (i = 0; i < LH_CAL_N; i++) {
        const lh_cal_t *e = &cs->c[i];
        int f;
        if (e->s.n < nmin) { continue; }
        f = lh_follow(d, dc, da, e->s.k);
        if (f == 1 && (best < 0 || fabs(rr - e->s.k) < fabs(rr - cs->c[best].s.k))) { best = i; }
        if (f == 0) { r = 0; }
    }
    if (best >= 0) { *k = cs->c[best].s.k; return 1; }
    return r;
}
/* Bestaetigter Faktor mit der juengsten Nutzung (Zeile LOCHUD sicht); 0 = keiner. */
static double lh_cal_k(const lh_calset_t *cs, int nmin, int *n)
{
    int i, b = -1;
    for (i = 0; i < LH_CAL_N; i++) {
        if (cs->c[i].s.n >= nmin && (b < 0 || cs->c[i].use > cs->c[b].use)) { b = i; }
    }
    if (b < 0) { *n = 0; for (i = 0; i < LH_CAL_N; i++) { if (cs->c[i].s.n > *n) { *n = cs->c[i].s.n; } } return 0.0; }
    *n = cs->c[b].s.n;
    return cs->c[b].s.k;
}
/* W741/W743: Einstufung eines Sicht-Elements je Achse aus der eigenen Bewegung (fx Gier waagerecht, fy Nicken senkrecht, fr
 * Drehung mit der Gier; je 1 folgt, 0 folgt nicht, -1 kein Mass) und der Einstufung seines Partners der Vorliste (px/py/pr: der
 * Partner folgte dieser Achse). Eigene Bewegung entscheidet; ohne Mass bleibt die des Partners, ausser die eigene Achse
 * widerspricht (folgt nicht). Waagerecht und senkrecht sind unabhaengig (Gier-Leiste nur x, Nick-Leiter nur y, eine Skala darf
 * beiden folgen), die Drehung gilt nur ohne Verschiebung. W741 hiess das lh_sig_class (eine Achse je Zug). */
typedef struct { int x, y, r; } lh_vcls_t;
static lh_vcls_t lh_view_class(int fx, int fy, int fr, int px, int py, int pr)
{
    lh_vcls_t c;
    c.x = fx == 1 || (px && fx != 0);
    c.y = fy == 1 || (py && fy != 0);
    c.r = !c.x && !c.y && (fr == 1 || (pr && fr != 0));
    return c;
}

/* W743 weltfeste 2D-Elemente der Hauptsicht (Querbalken am Fadenkreuz der 2. Generation, Blendensterne, ...): Lage = Projektion
 * einer Richtung in der Welt. Bei einer reinen Kameradrehung ist die Abbildung des Bildpunkts eine Homographie, unabhaengig von der
 * Tiefe - fuer sie gilt dieselbe Sicht-Korrektur C wie fuer die Welt (VP^-1 G VP, Zeilenvektor, Clip -> Clip).
 * lh_clip_map: NDC-Punkt (x, y) bei der Tiefe zn (NDC z) durch M (Clip -> Clip) abbilden; 0 = hinter dem Auge. */
static int lh_clip_map(const double M[16], double x, double y, double zn, double out[2])
{
    double b[4];
    int k;
    for (k = 0; k < 4; k++) { b[k] = x * M[k] + y * M[4 + k] + zn * M[8 + k] + M[12 + k]; }
    if (b[3] < 1e-9) { return 0; }
    out[0] = b[0] / b[3]; out[1] = b[1] / b[3];
    return 1;
}
/* Folgt ein 2D-Zug der Weltkamera? a/b = Bezuege (NDC) der Vorliste/dieser Liste, E = Abbildung der Vorlisten-Kamera auf diese
 * (VP_A^-1 VP_B, Clip -> Clip; ferner Punkt, die Verschiebung des Auges faellt heraus). Erwarteter Schritt je Bezug = E(a) - a.
 * Gleiche Strenge wie lh_follow: 1 = jeder Bezug innerhalb 25 % seines erwarteten Schritts (und < 0,002 quer zur Starrheit),
 * 0 = alle Bezuege bleiben unter einem Viertel des erwarteten Schritts, -1 = kein Mass (Kamera ruht, Schritt < 0,004, Inhalt
 * aendert sich anders). */
static int lh_world_follow(const double ax[4], const double ay[4], const double bx[4], const double by[4], const double E[16])
{
    double emax = 0.0;
    int q, ok = 1, still = 1;
    for (q = 0; q < 4; q++) {
        double p[2], ex, ey, dx = bx[q] - ax[q], dy = by[q] - ay[q], e, d;
        if (!lh_clip_map(E, ax[q], ay[q], 0.999, p)) { return -1; }
        ex = p[0] - ax[q]; ey = p[1] - ay[q];
        e = sqrt(ex * ex + ey * ey); d = sqrt(dx * dx + dy * dy);
        if (e > emax) { emax = e; }
        if (sqrt((dx - ex) * (dx - ex) + (dy - ey) * (dy - ey)) >= fmax(0.25 * e, 0.002)) { ok = 0; }
        if (d >= 0.25 * e) { still = 0; }
    }
    if (emax <= 0.004) { return -1; }
    if (ok) { return 1; }
    return still ? 0 : -1;
}
/* W743: Bestaetigung je Kennung (Signatur MIT Vertexzahl - weltfeste Elemente haben eine feste Form, ein ruhender HUD-Zug mit
 * gleichem Shader eine andere - und Teilfenster), dass ihre Zuege weltfest sind - wie eine Eichung: nach nmin Messungen "folgt"
 * bestaetigt, vorher setzt "folgt nicht" zurueck, danach werden einzelne Abweichungen verworfen. Ein Zug einer
 * bestaetigten Kennung ist weltfest, solange er selbst nicht widerspricht (kein Wechsel je Tick, wenn Zielarm und Sicht sich
 * gegeneinander bewegen); ein ruhender Zug derselben Kennung widerspricht, sobald die Kamera sich dreht. Rueckgabe 1 = bestaetigt. */
/* W750 LOC-HUD-ONSET (#236): Rueckgabe 2 = bestaetigt, aber GEMISCHT - ein Zug dieser Kennung hat nach der Bestaetigung
 * widersprochen (stand im Bild, waehrend die Kamera sich drehte): die Kennung allein sagt dann nicht mehr, ob ein Zug weltfest ist
 * (lh_w2d_class). Gemischt bleibt die Kennung, solange sie ihren Platz behaelt. */
#define LH_W2D_N 8
typedef struct { unsigned sig0; unsigned short vp[4]; int n; unsigned use; int mix; } lh_w2d_id_t;
typedef struct { lh_w2d_id_t c[LH_W2D_N]; unsigned clock; } lh_w2d_set_t;
static int lh_w2d_note(lh_w2d_set_t *ws, unsigned sig0, const unsigned short vp[4], int f, int nmin)
{
    int i, slot = -1;
    for (i = 0; i < LH_W2D_N; i++) {
        if (ws->c[i].use && ws->c[i].sig0 == sig0 && memcmp(ws->c[i].vp, vp, sizeof ws->c[i].vp) == 0) { slot = i; break; }
    }
    if (slot < 0) {
        if (f != 1) { return 0; }
        for (i = 0; i < LH_W2D_N; i++) { if (slot < 0 || ws->c[i].use < ws->c[slot].use) { slot = i; } } /* aeltester Platz */
        memset(&ws->c[slot], 0, sizeof ws->c[slot]);
        ws->c[slot].sig0 = sig0; memcpy(ws->c[slot].vp, vp, sizeof ws->c[slot].vp);
    }
    if (f == 1 && ws->c[slot].n < 1000) { ws->c[slot].n++; }
    else if (f == 0 && ws->c[slot].n < nmin) { ws->c[slot].n = 0; }
    else if (f == 0) { ws->c[slot].mix = 1; } /* W750: nach der Bestaetigung widersprochen */
    ws->c[slot].use = ++ws->clock;
    return ws->c[slot].n < nmin ? 0 : ws->c[slot].mix ? 2 : 1;
}
/* W750 LOC-HUD-ONSET (#236): eigene letzte Messung eines Zugs ueber die Partnerkette (wie lh_view_class fuer die Sicht-Skalen):
 * 1 = folgte der Weltkamera, 2 = widersprach (stand im Bild, waehrend sie sich drehte), 0 = noch keine Messung. Ohne Mass in diesem
 * Tick (Kamera der Listen ruht, Inhalt aendert sich anders) gilt die des Partners. */
static int lh_w2d_own(int f, int partner_own)
{
    return f == 1 ? 1 : f == 0 ? 2 : partner_own;
}
/* W750: Ist ein Zug weltfest? f = eigene Messung dieses Ticks (lh_world_follow), own = eigene letzte Messung (lh_w2d_own), conf =
 * lh_w2d_note seiner Kennung (0 / 1 bestaetigt / 2 bestaetigt, gemischt). Folgt er, ist er weltfest; widerspricht er, nicht. Ohne
 * Mass entscheidet seine eigene letzte Messung, und nur wenn er noch keine hat, die Kennung - sofern sie nicht gemischt ist; immer
 * nur bei bestaetigter Kennung (6 Messungen). Bis W750 galt ohne Mass die Kennung allein ("ruht die Kamera, ist D * C die
 * Einheit"): mit Instant look ruht aber nur die Kamera der Listen (simuliert), die gezeigte Sicht laeuft ihr beim Drehbeginn um den
 * Vorgriff voraus - ein im Bild fester Zug derselben Kennung (Beschriftungen SUB/MAIN, #236) wanderte dann mit der Welt mit und
 * sprang zurueck, sobald die simulierte Sicht folgte (Zucken). */
static int lh_w2d_class(int f, int own, int conf)
{
    if (f == 1) { return 1; }
    if (f == 0 || !conf) { return 0; }
    return own == 1 || (own == 0 && conf == 1);
}
