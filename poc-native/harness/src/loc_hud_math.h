/* loc_hud_math.h - W394 LOC-HUD-VIEW / LOC-VIEW-PERFRAME: reine Rechnungen (ohne Spielspeicher; Selbsttest
 * render_selftest "LOCHUD").
 *
 * Belegt (W394, DIAG-Paare Block/Satz in den Laeufen C2/C3): Der 14-Byte-Eingabesatz traegt den Zielhebel als Stufen wie in
 * SB (0x7F und 0x80 = 0, darueber v - 0x80, darunter v - 0x7F), y mit umgekehrtem Vorzeichen; Sicht x unveraendert, Sicht y
 * bitweise invertiert (Ruhewert -1). */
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
/* W741: Einstufung eines Zugs aus lh_follow je Achse (fy Gier, fp Nicken) und der Einstufung seines Partners der Vorliste
 * (prev: 0 keine, 1 Gier-Leiste, 2 Nick-Leiste). Eigene Bewegung entscheidet; ohne Mass bleibt die Einstufung des Partners,
 * ausser die eigene Achse widerspricht (folgt nicht). Rueckgabe wie prev. */
static int lh_sig_class(int fy, int fp, int prev)
{
    if (fy == 1) { return 1; }
    if (fp == 1) { return 2; }
    if (prev == 1 && fy != 0) { return 1; }
    if (prev == 2 && fp != 0) { return 2; }
    return 0;
}
