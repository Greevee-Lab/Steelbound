/* render_interp_zft.h - FIX(W569 LOC-ZFIGHT, #150) loc_zft_fix: Gruppen gleicher Tick-N-Matrix im Zwischenbild (reine Logik,
 * ohne D3D). Draws mit bitgleicher Tick-N-Matrix im selben Ziel (Farbe + Tiefe) gehoeren zu demselben Gegenstand bzw. - in
 * Weltkoordinaten - zu derselben Kamera und liegen im Tick-Bild exakt zueinander. Ist ein Teil im Zwischenbild exakt (Tick-N-
 * Lage) und ein anderer gelerpt (Zwischenkamera), verschieben sie sich gegeneinander; wo sie sich ueberlagern, wechselt der
 * Tiefentest je Zwischenbild (Flackern beim Schwenken). izf_follow bestimmt fuer jeden exakten Teil den gelerpten Leiter
 * seiner Gruppe; nur wenn alle gelerpten Teile der Gruppe dieselbe Matrix N-1 (und Kamera-Korrektur) haben. Genutzt von
 * render_interp_match.c (w569_follow_fix) und render_selftest.c ("ZFT569"). */
#ifndef RENDER_INTERP_ZFT_H
#define RENDER_INTERP_ZFT_H
#include <string.h>

#define IZF_NONE 0   /* nicht beteiligt (2D, ohne Tiefe, eigener VT, Effekt, ...) */
#define IZF_LERP 1   /* gelerpt mit Matrix N-1 (Leiter-Kandidat) */
#define IZF_EXACT 2  /* exakt ohne brauchbaren Partner (nomatch/rawchg/reject) - Folger-Kandidat */
#define IZF_PASS 3   /* von interp_pass exakt gemacht - folgt nur, wenn seine Gruppe einen neuen Folger hat */

typedef struct {
    const void *rtv, *dsv; /* Ziel */
    const float *mvp;      /* Tick-N-Matrix (16 float) */
    const float *m0;       /* IZF_LERP: Matrix N-1 (16 float) */
    unsigned law;          /* Klasse der Kamera-Korrektur (W376), muss in der Gruppe gleich sein */
    int kind;              /* IZF_* */
} izf_op_t;

typedef struct { int lead; unsigned key; unsigned char amb, used; } izf_slot_t;

static unsigned izf_key(const float *m)
{
    const unsigned char *b = (const unsigned char *)m;
    unsigned h = 2166136261u, k;
    for (k = 0; k < 64u; k++) { h = (h ^ b[k]) * 16777619u; }
    return h;
}

static int izf_same(const izf_op_t *a, const izf_op_t *b)
{
    return a->rtv == b->rtv && a->dsv == b->dsv && memcmp(a->mvp, b->mvp, 16u * sizeof(float)) == 0;
}

/* Slot der Gruppe von op[i] (oder freier Slot), -1 = Tabelle voll. hb = Zweierpotenz. */
static int izf_find(const izf_op_t *op, unsigned i, const izf_slot_t *t, unsigned hb, unsigned key)
{
    unsigned s = key & (hb - 1u), n;
    for (n = 0; n < hb; n++, s = (s + 1u) & (hb - 1u)) {
        if (t[s].lead < 0) { return (int)s; }
        if (t[s].key == key && izf_same(&op[t[s].lead], &op[i])) { return (int)s; }
    }
    return -1;
}

/* lead[i] = Index des Leiters fuer Folger i, sonst -1. t = hb Slots (Arbeitsspeicher). Rueckgabe: Folger (IZF_EXACT),
 * *npass = mitgezogene IZF_PASS, *namb = Folger-Kandidaten in Gruppen mit uneinheitlicher Matrix N-1 (bleiben exakt). */
static unsigned izf_follow(const izf_op_t *op, unsigned n, int *lead, izf_slot_t *t, unsigned hb, unsigned *npass, unsigned *namb)
{
    unsigned i, nf = 0, nused = 0;
    int pass;
    *npass = 0; *namb = 0;
    for (i = 0; i < hb; i++) { t[i].lead = -1; t[i].key = 0; t[i].amb = 0; t[i].used = 0; }
    for (i = 0; i < n; i++) {
        unsigned key;
        int s;
        lead[i] = -1;
        if (op[i].kind != IZF_LERP || !op[i].m0) { continue; }
        key = izf_key(op[i].mvp);
        s = izf_find(op, i, t, hb, key);
        if (s < 0) { continue; }
        if (t[s].lead < 0) {
            if (nused >= hb / 2u) { continue; } /* Tabelle halb voll: Gruppe nicht erfassen (bleibt wie bisher) */
            t[s].lead = (int)i; t[s].key = key; nused++;
            continue;
        }
        if (memcmp(op[t[s].lead].m0, op[i].m0, 16u * sizeof(float)) != 0 || op[t[s].lead].law != op[i].law) { t[s].amb = 1; }
    }
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < n; i++) {
            int s;
            if (op[i].kind != (pass == 0 ? IZF_EXACT : IZF_PASS)) { continue; }
            s = izf_find(op, i, t, hb, izf_key(op[i].mvp));
            if (s < 0 || t[s].lead < 0) { continue; }
            if (t[s].amb) { if (pass == 0) { (*namb)++; } continue; }
            if (op[t[s].lead].law != op[i].law) { continue; }
            if (pass == 1 && !t[s].used) { continue; } /* Gruppe ohne neuen Folger: interp_pass-Entscheidung bleibt */
            lead[i] = t[s].lead;
            if (pass == 0) { t[s].used = 1; nf++; } else { (*npass)++; }
        }
    }
    return nf;
}
#endif
