/* render_visq_seg.h - FIX(GFX-TICKETS-B,W722, GitHub #211/#216): ein Sichtbarkeitstest zaehlt nur die Draws seines Threads.
 *
 * Eine D3D11-Occlusion-Query zaehlt JEDEN Draw am Immediate-Context zwischen Begin und End - nicht nur die des Spiels.
 * Ueber 20 FPS teilt sich der Spiel-Thread den Context mit dem Present-Takt (W138), der Zwischenbilder ausfuehrt. Kam der
 * Takt zwischen Begin und End an den Context, zaehlte die Query ein ganzes Zwischenbild mit (Feedback-Pakete #210-#220:
 * jeder "sichtbare" Sonnentest > 1 Pixel, bis 2,4e8 - ein Punkt zaehlt auf der NV2A 0 oder 1).
 * Regel: fremde Arbeit UNTERBRICHT den offenen Test. Nimmt ein anderer Thread als der des Tests den Context (aeusserste
 * Ebene), endet der laufende Abschnitt (End), gibt er ihn wieder ab, beginnt ein neuer (Begin). Das Ergebnis des Tests ist
 * die Summe seiner Abschnitte. Niemand wartet auf den Test (erste Fassung W722 hielt die Sperre von Begin bis End: der
 * Present-Takt wartete bis 7,2 ms, im Mittel 46 us je Test, 4 % der Tests > 0,5 ms - auch fuer Objekt-Tests, deren Ergebnis
 * gar nicht gelesen wird).
 * Nur Zustand und Entscheidungen, keine D3D-Aufrufe: render_visq.c fuehrt End/Begin aus, render_selftest VISQ722 prueft mit
 * echter Query und zwei Threads. Alle Aufrufe unter der Context-Sperre. */
#ifndef RENDER_VISQ_SEG_H
#define RENDER_VISQ_SEG_H

typedef struct {
    unsigned long owner; /* Thread des offenen Tests (0 = kein Test offen) */
    unsigned long cutter; /* fremder Thread, der den laufenden Abschnitt beendet hat (0 = Abschnitt laeuft) */
} vqs_t;

/* Begin: Test des Threads tid offen, erster Abschnitt laeuft. */
static __inline void vqs_open(vqs_t *s, unsigned long tid) { s->owner = tid; s->cutter = 0; }

/* End bzw. Verwerfen: Test zu. */
static __inline void vqs_close(vqs_t *s) { s->owner = 0; s->cutter = 0; }

/* Thread tid hat den Context auf aeusserster Ebene genommen. 1 = laufenden Abschnitt jetzt beenden (fremde Arbeit). */
static __inline int vqs_enter(vqs_t *s, unsigned long tid)
{
    if (!s->owner || s->owner == tid || s->cutter) { return 0; }
    s->cutter = tid;
    return 1;
}

/* Thread tid gibt den Context auf aeusserster Ebene ab. 1 = neuen Abschnitt beginnen (Test laeuft weiter). */
static __inline int vqs_leave(vqs_t *s, unsigned long tid)
{
    if (!s->cutter || s->cutter != tid) { return 0; }
    s->cutter = 0;
    return s->owner != 0;
}

#endif
