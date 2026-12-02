/* loc_ls_il.h - W613 LS-INSTANT-LOOK: Vorgriff von Sicht und Zielarm im Lockstep (rein, ohne Spielspeicher;
 * Selbsttest render_selftest "LSIL").
 *
 * Im Lockstep wirkt die eigene Eingabe erst nach dem Vorlauf L (Ticks im eigenen Ring, LOC_BOOT §69.1). Die schon
 * gesendeten, noch nicht verrechneten eigenen Saetze stehen im eigenen Ring des Spiels (B, LoC-VAs, Code gelesen):
 *  - Ring je Platz: 0x371888 + Platz * 0xE08; Wort +0 Leseindex, Wort +2 Schreibindex (0..127), Byte +4 = 1 leer bzw.
 *    2 voll (FUN_0004E920 @0x4E973 / FUN_0004E990 @0x4E9EE); Schlitz = +8 + Index * 0x1C, Dword +0 Bit 0 = belegt,
 *    +4 Rahmenkopf (8 B), +0xC Eingabesatz (14 B; FUN_0001D4C0 @0x1D527 kopiert ihn unabhaengig vom Kopf).
 *  - Eigener Platz = [0x3071B0] (FUN_0004EC80 @0x4ED2C schreibt den eigenen Rahmen nur dort ein).
 *  - Entnahme je Tick (FUN_0001D4C0): Satz nach 0x2C9A00 + ((cur ^ 1) * 10 + i) * 14, Maske [0x306804] Bit i; sind alle
 *    Plaetze entnommen, wechselt cur = [0x3067D0] (@0x1D764) und die Saetze werden im selben Aufruf aufgeweitet
 *    (FUN_0001B870 @0x1D7E2). Steht der Tick (Stau), ist der eigene Satz schon entnommen (Bit gesetzt), aber noch nicht
 *    verrechnet -> er gehoert vor die Ring-Saetze.
 * Vorhersage = simulierter Stand + diese Saetze mit dem W376-Gesetz (loc_aim_law.h). Nur Anzeige.
 *
 * Nachfuehren: Erwartet wird je Tick P_neu = P_alt + die neu gesendeten Saetze (dieselbe Folge von Schritten, also
 * exakt bis auf float/double). Weicht P_neu davon ab (Puffer-Absenkung verwirft einen Satz, Zustandswechsel des Spiels,
 * den das Gesetz nicht kennt), wird die Abweichung als Versatz E uebernommen (Bild bleibt stetig) und je Tick auf
 * settle % abgebaut. */
#pragma once
#include "loc_aim_law.h"

#define LSIL_MAX 32      /* hoechstens so viele ausstehende Saetze (Vorlauf <= 10 im Original, Arbiter-Kappe) */
#define LSIL_EPS 1e-4    /* rad: darunter gilt die Vorhersage als exakt (float/double-Rest < 1e-6) */
#define LSIL_EMAX 0.6    /* rad: groesster Versatz (wie la_clamp der Sicht-Korrektur) */

#define LSIL_FRZ_VIEW 1  /* Sicht (Gier/Nick) nicht vorgreifen */
#define LSIL_FRZ_ARM 2   /* Zielarm nicht vorgreifen */
#define LSIL_HOLD 20     /* Ticks ohne Vorgriff nach einer Abweichung des verrechneten Ticks */

typedef struct {
    double e[4];         /* Versatz Sicht Gier/Nick, Arm x/y (rad) */
    la_state_t prev;     /* letzte Vorhersage ohne Versatz */
    int have_prev;
    int freeze_prev;     /* Gruppen, die im letzten Tick schon eingefroren waren */
    double de[4];        /* Abbau des Versatzes in diesem Tick (alt - neu ohne neue Abweichung): die Anzeige blendet ihn
                          * ueber den Tick aus (Wiedergabe: + (1 - w) * de), sonst springt sie je Tick um den Abbau */
} lsil_t;

/* Pruefung des eben verrechneten Ticks (B, Lauf M250D: Zielarm stand im Spiel fest, die Saetze haetten ihn bewegt):
 * prev = simulierter Stand vor dem Tick, in = der in diesem Tick verrechnete eigene Satz, now = simulierter Stand danach.
 * Rueckgabe Bitmaske der Gruppen, deren Gesetz den Tick nicht erklaert (LSIL_FRZ_*). Sonderfall (Stick-Klick) = beide. */
static int lsil_validate(const la_state_t *prev, const uint8_t in[14], const la_state_t *now)
{
    la_state_t x = *prev;
    int m = 0;
    if (!la_step(&x, in)) return LSIL_FRZ_VIEW | LSIL_FRZ_ARM;
    if (fabs(la_wrap(x.ys - now->ys)) > LSIL_EPS || fabs(la_wrap(x.ps - now->ps)) > LSIL_EPS ||
        fabs(la_wrap(x.yt - now->yt)) > LSIL_EPS || fabs(la_wrap(x.pt - now->pt)) > LSIL_EPS)
        m |= LSIL_FRZ_VIEW;
    if (fabs(la_wrap(x.ax - now->ax)) > LSIL_EPS || fabs(la_wrap(x.ay - now->ay)) > LSIL_EPS) m |= LSIL_FRZ_ARM;
    return m;
}

/* Eingefrorene Gruppen auf den simulierten Stand s0 setzen (Vorhersage P bzw. Vorschau je Bild) */
static void lsil_freeze_apply(la_state_t *P, const la_state_t *s0, int freeze)
{
    if (freeze & LSIL_FRZ_VIEW) { P->ys = s0->ys; P->ps = s0->ps; P->yt = s0->yt; P->pt = s0->pt; P->zoom = s0->zoom; }
    if (freeze & LSIL_FRZ_ARM) { P->ax = s0->ax; P->ay = s0->ay; }
}

/* Fuellstand des Rings aus Lese-/Schreibindex und Merker (+4): 0..128, -1 = unplausibel */
static int lsil_ring_count(int r, int w, int flag)
{
    int n;
    if (r < 0 || r > 127 || w < 0 || w > 127) return -1;
    n = (w - r) & 127;
    if (!n && flag == 2) n = 128;
    return n;
}

static double lsil_absmax4(const double v[4])
{
    double m = 0.0;
    int i;
    for (i = 0; i < 4; i++) if (fabs(v[i]) > m) m = fabs(v[i]);
    return m;
}

/* Ein Tick: P = Vorhersage nach allen n ausstehenden Saetzen pend, davon knew neu seit dem letzten Aufruf (am Ende der
 * Liste; -1 = unbekannt). settle = Rest je Tick in Prozent (0 = kein Nachfuehren, Versatz 0). Ergebnis: *out = P mit
 * Versatz (Sicht: Soll und sichtbar gemeinsam verschoben, das Gesetz bleibt so verschiebungstreu). *corr = Betrag der
 * neu uebernommenen Abweichung (0 = Vorhersage exakt fortgesetzt). Rueckgabe Bit 0 = mit Erwartung geprueft, Bit 1 =
 * mehrere neue Saetze geglaettet (keine Abweichung).
 * freeze = eingefrorene Gruppen (P traegt dort den simulierten Stand): war die Gruppe schon im letzten Tick eingefroren,
 * gilt fuer sie die Fortsetzung P selbst (keine Abweichung); beim Wechsel wird der Sprung als Versatz uebernommen. */
static int lsil_tick(lsil_t *z, const la_state_t *P, const uint8_t (*pend)[14], int n, int knew, int settle, int freeze,
                     la_state_t *out, double *corr)
{
    int i, checked = 0, fz = freeze & z->freeze_prev;
    double f = settle <= 0 ? 0.0 : (settle >= 90 ? 0.9 : settle / 100.0);
    *corr = 0.0;
    for (i = 0; i < 4; i++) {
        z->de[i] = z->e[i] * (1.0 - f);
        z->e[i] *= f;
    }
    if (z->have_prev && knew >= 0 && knew <= n && settle > 0) {
        la_state_t x = z->prev;
        int ok = 1;
        for (i = n - knew; i < n && ok; i++) ok = la_step(&x, pend[i]);
        if (ok) {
            double d[4];
            lsil_freeze_apply(&x, P, fz);
            d[0] = la_wrap(x.ys - P->ys);
            d[1] = la_wrap(x.ps - P->ps);
            d[2] = la_wrap(x.ax - P->ax);
            d[3] = la_wrap(x.ay - P->ay);
            checked = 1;
            if (lsil_absmax4(d) > LSIL_EPS) {
                *corr = lsil_absmax4(d);
                for (i = 0; i < 4; i++) z->e[i] += d[i];
            } else if (knew >= 2) {
                /* Mehrere neue Saetze in einem Tick (Puffer rauf: Zusatzrahmen; Aufholen: zwei Ticks je Bild): exakt, aber
                 * die Vorschau je Bild hatte nur einen Schritt vorgezeichnet - der Rest wird als Versatz uebernommen und
                 * abgebaut, statt das Bild um einen Tick-Schritt springen zu lassen (Lauf SW_A250G: 4,5 Grad in einem Bild). */
                la_state_t x1 = z->prev;
                if (la_step(&x1, pend[n - knew])) {
                    lsil_freeze_apply(&x1, P, fz);
                    d[0] = la_wrap(x1.ys - P->ys);
                    d[1] = la_wrap(x1.ps - P->ps);
                    d[2] = la_wrap(x1.ax - P->ax);
                    d[3] = la_wrap(x1.ay - P->ay);
                    if (lsil_absmax4(d) > LSIL_EPS) {
                        for (i = 0; i < 4; i++) z->e[i] += d[i];
                        checked |= 2;
                    }
                }
            }
        }
    }
    for (i = 0; i < 4; i++) z->e[i] = la_clamp(z->e[i], -LSIL_EMAX, LSIL_EMAX);
    if (lsil_absmax4(z->e) < 1e-7) memset(z->e, 0, sizeof z->e);
    z->prev = *P;
    z->have_prev = 1;
    z->freeze_prev = freeze;
    *out = *P;
    out->ys = la_wrap(out->ys + z->e[0]);
    out->yt = la_wrap(out->yt + z->e[0]);
    out->ps = la_wrap(out->ps + z->e[1]);
    out->pt = la_wrap(out->pt + z->e[1]);
    out->ax = la_wrap(out->ax + z->e[2]);
    out->ay = la_wrap(out->ay + z->e[3]);
    return checked;
}

/* Vorhersage nicht moeglich (Sonderpfad, ausserhalb der Mission): neu beginnen */
static void lsil_reset(lsil_t *z)
{
    memset(z, 0, sizeof *z);
}
