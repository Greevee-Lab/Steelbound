/* render_scopy_rule.h - W106/W642: Regel fuer die Selbst-Sampling-Kopie eines RT (rtt_selfcopy).
 *
 * Xbox: Ein Draw darf das RT sampeln, in das er zeichnet, und sieht dabei alles, was vorige Draws dort hinterlassen
 * haben. D3D11 kann RT und Textur nicht gleichzeitig binden; der Renderer zeichnet ins RT und liest eine Kopie
 * (render_rtt.c, Ring je RT).
 *   - W106: Die Kopie veraltet bei jedem fremden Schreibzugriff (Draw ohne Kopie-Lesen, Clear) -> volle Kopie.
 *   - W642 (rtt_selfcopy_seq): Auch Draws, die selbst die Kopie lesen, schreiben ins RT. Ihr Rechteck (Pixel des
 *     Draws) wird gesammelt; der naechste Leser, dessen Abtastbereich (UV-Huelle) das gesammelte Rechteck
 *     schneidet, bekommt vorher genau dieses Rechteck nachkopiert. So sieht jeder Leser alles Vorige wie auf der
 *     Xbox, ohne je Draw das ganze RT zu kopieren. Line of Contact zeichnet Regentropfen und die Wasserflecken der
 *     Waschanlage als Linsen in mehreren Lagen (je Lage eine weitere Vergroesserung der vorigen) und liest das
 *     Welt-RT danach fuer den Monitor-Pass; ohne die Regel sah jede Lage und der Monitor-Pass nur den Stand von vor
 *     allen Linsen (Tropfen unsichtbar, GitHub #181).
 * Rechtecke in Pixeln des RT, halboffen [x0,x1) x [y0,y1), leer wenn x1 <= x0. Nur Ganzzahl-Logik; render_rtt.c und
 * render_selftest (SELFCOPYSEQ) benutzen dieselben Funktionen. */
#ifndef RENDER_SCOPY_RULE_H
#define RENDER_SCOPY_RULE_H

typedef struct { int x0, y0, x1, y1; } scopy_box_t;

static __inline int scopy_box_empty(const scopy_box_t *b) { return b->x1 <= b->x0 || b->y1 <= b->y0; }
static __inline void scopy_box_clear(scopy_box_t *b) { b->x0 = b->y0 = b->x1 = b->y1 = 0; }

/* Rechteck auf [0,w) x [0,h) begrenzen */
static __inline void scopy_box_clip(scopy_box_t *b, int w, int h)
{
    if (b->x0 < 0) { b->x0 = 0; }
    if (b->y0 < 0) { b->y0 = 0; }
    if (b->x1 > w) { b->x1 = w; }
    if (b->y1 > h) { b->y1 = h; }
}

static __inline void scopy_box_union(scopy_box_t *d, const scopy_box_t *s)
{
    if (scopy_box_empty(s)) { return; }
    if (scopy_box_empty(d)) { *d = *s; return; }
    if (s->x0 < d->x0) { d->x0 = s->x0; }
    if (s->y0 < d->y0) { d->y0 = s->y0; }
    if (s->x1 > d->x1) { d->x1 = s->x1; }
    if (s->y1 > d->y1) { d->y1 = s->y1; }
}

static __inline int scopy_box_hit(const scopy_box_t *a, const scopy_box_t *b)
{
    return !scopy_box_empty(a) && !scopy_box_empty(b) && a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1;
}

/* Schreibzugriff ins RT (nach dem Draw/Clear). selfread = der Draw las die Kopie dieses RT; foot = sein Rechteck
 * (NULL = unbekannt -> ganzes RT); seq = Regel W642 an. Fremder Schreibzugriff: wgen++ (volle Kopie noetig). */
static __inline void scopy_on_write(unsigned *wgen, scopy_box_t *dirty, int selfread, const scopy_box_t *foot,
                                    int w, int h, int seq)
{
    if (!selfread) { (*wgen)++; scopy_box_clear(dirty); return; }
    if (!seq) { return; } /* alt (W106): Kopie-Leser veralten die Kopie nie */
    if (foot) {
        scopy_box_t f = *foot;
        scopy_box_clip(&f, w, h);
        scopy_box_union(dirty, &f);
    } else {
        scopy_box_t f;
        f.x0 = 0; f.y0 = 0; f.x1 = w; f.y1 = h;
        scopy_box_union(dirty, &f);
    }
}

#define SCOPY_REUSE 0   /* Kopie aktuell genug */
#define SCOPY_FULL 1    /* ganze Kopie neu (keine oder veraltet) */
#define SCOPY_PART 2    /* nur das gesammelte Rechteck nachkopieren */

/* Leser: was ist vor dem Lesen zu tun? have = Kopie vorhanden; reg = Abtastbereich (NULL = unbekannt -> alles). */
static __inline int scopy_read_action(unsigned wgen, unsigned cgen, int have, const scopy_box_t *dirty,
                                      const scopy_box_t *reg)
{
    if (!(have && cgen == wgen + 1u)) { return SCOPY_FULL; }
    if (scopy_box_empty(dirty)) { return SCOPY_REUSE; }
    if (reg && !scopy_box_hit(dirty, reg)) { return SCOPY_REUSE; }
    return SCOPY_PART;
}

/* nach einer vollen Kopie */
static __inline void scopy_did_copy(unsigned wgen, unsigned *cgen, scopy_box_t *dirty)
{
    *cgen = wgen + 1u;
    scopy_box_clear(dirty);
}

#endif
