/* launcher_insig_ed.c - W928 HANGAR-INSIGNIA: Zeichen-Komponente des Abzeichen-Editors ohne Fenster (Logik unveraendert
 * aus dem W554/W560/W575-Dialog uebernommen: Werkzeuge, Rueckgaengig 64 Schritte, Spiegeln/Drehen/Verschieben, Farbwahl in
 * den Grenzen des Spiels, Import-Vorschau). Anzeige und Eingabe: Hangar-Seite "Insignia". ASCII-Quelltext. */
#include "launcher_insig_ed.h"
#include <stdlib.h>
#include <string.h>

int ied_init(insig_ed_t *e)
{
    if (!e->undo) { /* erstes Anlegen: Grundeinstellungen wie der W554-Dialog */
        e->undo = (insig_t *)calloc(IED_UNDO_N, sizeof(insig_t));
        e->tool = IED_T_PEN;
        e->col = 1;
        e->grid = 1;
        e->imp_own = 1;
    }
    if (!e->redo) e->redo = (insig_t *)calloc(IED_UNDO_N, sizeof(insig_t));
    return e->undo && e->redo ? 0 : -1;
}

void ied_free(insig_ed_t *e)
{
    free(e->undo);
    free(e->redo);
    free(e->imp_px);
    e->undo = e->redo = NULL;
    e->imp_px = NULL;
    e->imp_on = 0;
    e->nu = e->nr = 0;
}

void ied_reset(insig_ed_t *e, const insig_t *in)
{
    if (in) e->cur = *in;
    else insig_default(&e->cur);
    e->nu = e->nr = 0;
    e->dirty = 0;
    e->down = 0;
    if (e->imp_on) {
        free(e->imp_px);
        e->imp_px = NULL;
        e->imp_on = 0;
    }
}

const insig_t *ied_shown(const insig_ed_t *e)
{
    return e->imp_on ? &e->imp : &e->cur;
}

/* ---- Rueckgaengig ------------------------------------------------------------------------------------ */

void ied_push_undo(insig_ed_t *e)
{
    if (!e->undo) return;
    if (e->nu == IED_UNDO_N) {
        memmove(e->undo, e->undo + 1, sizeof(insig_t) * (IED_UNDO_N - 1));
        e->nu--;
    }
    e->undo[e->nu++] = e->cur;
    e->nr = 0;
    e->dirty = 1;
}

void ied_undo(insig_ed_t *e, int redo)
{
    insig_t *from = redo ? e->redo : e->undo, *to = redo ? e->undo : e->redo;
    int *nf = redo ? &e->nr : &e->nu, *nt = redo ? &e->nu : &e->nr;
    if (!from || *nf == 0 || e->imp_on) return;
    if (*nt == IED_UNDO_N) {
        memmove(to, to + 1, sizeof(insig_t) * (IED_UNDO_N - 1));
        (*nt)--;
    }
    to[(*nt)++] = e->cur;
    e->cur = from[--(*nf)];
    e->dirty = 1;
}

/* ---- Zeichnen auf dem Index-Raster ------------------------------------------------------------------- */

void ied_plot(insig_t *in, int x, int y, int c)
{
    if (x >= 0 && x < INSIG_W && y >= 0 && y < INSIG_H) in->idx[y * INSIG_W + x] = (uint8_t)c;
}

void ied_line(insig_t *in, int x0, int y0, int x1, int y1, int c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, er = dx + dy;
    for (;;) {
        int e2;
        ied_plot(in, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * er;
        if (e2 >= dy) {
            er += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            er += dx;
            y0 += sy;
        }
    }
}

void ied_rect(insig_t *in, int x0, int y0, int x1, int y1, int c)
{
    ied_line(in, x0, y0, x1, y0, c);
    ied_line(in, x1, y0, x1, y1, c);
    ied_line(in, x1, y1, x0, y1, c);
    ied_line(in, x0, y1, x0, y0, c);
}

/* Ellipse im Rechteck (x0,y0)-(x1,y1), Umriss (Bresenham fuer Ellipsen, auch gerade Breiten) */
void ied_ellipse(insig_t *in, int x0, int y0, int x1, int y1, int c)
{
    long a = abs(x1 - x0), b = abs(y1 - y0), b1 = b & 1;
    double dx = 4.0 * (1 - a) * b * b, dy = 4.0 * (b1 + 1) * a * a, err = dx + dy + b1 * a * a, e2;
    if (x0 > x1) {
        x0 = x1;
        x1 += (int)a;
    }
    if (y0 > y1) y0 = y1;
    y0 += (int)((b + 1) / 2);
    y1 = y0 - (int)b1;
    a *= 8 * a;
    b1 = 8 * b * b;
    do {
        ied_plot(in, x1, y0, c);
        ied_plot(in, x0, y0, c);
        ied_plot(in, x0, y1, c);
        ied_plot(in, x1, y1, c);
        e2 = 2 * err;
        if (e2 <= dy) {
            y0++;
            y1--;
            err += dy += a;
        }
        if (e2 >= dx || 2 * err > dy) {
            x0++;
            x1--;
            err += dx += b1;
        }
    } while (x0 <= x1);
    while (y0 - y1 <= b) {
        ied_plot(in, x0 - 1, y0, c);
        ied_plot(in, x1 + 1, y0++, c);
        ied_plot(in, x0 - 1, y1, c);
        ied_plot(in, x1 + 1, y1--, c);
    }
}

void ied_fill(insig_t *in, int x, int y, int c)
{
    static uint16_t st[INSIG_PX];
    static const int kd[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    int n = 0, from;
    if (x < 0 || x >= INSIG_W || y < 0 || y >= INSIG_H) return;
    from = in->idx[y * INSIG_W + x];
    if (from == c) return;
    st[n++] = (uint16_t)(y * INSIG_W + x);
    in->idx[y * INSIG_W + x] = (uint8_t)c;
    while (n > 0) {
        int p = st[--n], px = p % INSIG_W, py = p / INSIG_W, k;
        for (k = 0; k < 4; k++) {
            int qx = px + kd[k][0], qy = py + kd[k][1];
            if (qx >= 0 && qx < INSIG_W && qy >= 0 && qy < INSIG_H && in->idx[qy * INSIG_W + qx] == from && n < INSIG_PX) {
                in->idx[qy * INSIG_W + qx] = (uint8_t)c;
                st[n++] = (uint16_t)(qy * INSIG_W + qx);
            }
        }
    }
}

/* Spiegeln/Drehen/Verschieben (Umlauf) */
void ied_transform(insig_ed_t *e, int op)
{
    static uint8_t t[INSIG_PX];
    int x, y;
    if (e->imp_on) return;
    ied_push_undo(e);
    memcpy(t, e->cur.idx, INSIG_PX);
    for (y = 0; y < INSIG_H; y++) {
        for (x = 0; x < INSIG_W; x++) {
            int sx = x, sy = y;
            switch (op) {
            case IED_FLIPH: sx = INSIG_W - 1 - x; break;
            case IED_FLIPV: sy = INSIG_H - 1 - y; break;
            case IED_ROT: sx = y; sy = INSIG_W - 1 - x; break; /* 90 Grad im Uhrzeigersinn */
            case IED_SHL: sx = (x + 1) % INSIG_W; break;
            case IED_SHR: sx = (x + INSIG_W - 1) % INSIG_W; break;
            case IED_SHU: sy = (y + 1) % INSIG_H; break;
            case IED_SHD: sy = (y + INSIG_H - 1) % INSIG_H; break;
            default: break;
            }
            e->cur.idx[y * INSIG_W + x] = t[sy * INSIG_W + sx];
        }
    }
}

void ied_clear(insig_ed_t *e)
{
    if (e->imp_on) return;
    ied_push_undo(e);
    memset(e->cur.idx, 0, sizeof e->cur.idx);
}

void ied_set_color(insig_ed_t *e, uint32_t argb)
{
    const uint32_t c = insig_color_snap(argb);
    if (e->imp_on || e->col < 0 || e->col >= INSIG_NCOL || c == e->cur.pal[e->col]) return;
    ied_push_undo(e);
    e->cur.pal[e->col] = c;
}

void ied_set_raw(insig_ed_t *e, const insig_t *in)
{
    int k;
    ied_push_undo(e);
    e->cur = *in;
    for (k = 0; k < INSIG_NCOL; k++) e->cur.pal[k] = insig_color_snap(e->cur.pal[k]); /* fremde Werte rasten */
}

/* ---- Maus ------------------------------------------------------------------------------------------- */

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void ied_shape(insig_ed_t *e, int x, int y)
{
    const int c = e->btn == 2 ? 0 : e->col;
    e->cur = e->drag;
    if (e->tool == IED_T_LINE) ied_line(&e->cur, e->x0, e->y0, x, y, c);
    else if (e->tool == IED_T_RECT) ied_rect(&e->cur, e->x0, e->y0, x, y, c);
    else if (e->tool == IED_T_ELLI) ied_ellipse(&e->cur, e->x0, e->y0, x, y, c);
}

void ied_down(insig_ed_t *e, int x, int y, int right)
{
    int c;
    if (e->imp_on) return;
    x = clampi(x, 0, INSIG_W - 1);
    y = clampi(y, 0, INSIG_H - 1);
    e->btn = right ? 2 : 1;
    c = e->btn == 2 ? 0 : e->col;
    if (e->tool == IED_T_PICK) { /* Pipette: Farbe aufnehmen, danach Stift */
        e->col = e->cur.idx[y * INSIG_W + x];
        e->tool = IED_T_PEN;
        return;
    }
    ied_push_undo(e);
    e->down = 1;
    e->x0 = e->lx = x;
    e->y0 = e->ly = y;
    if (e->tool == IED_T_FILL) {
        ied_fill(&e->cur, x, y, c);
        e->down = 0;
    } else if (e->tool == IED_T_PEN || e->tool == IED_T_ERASE) {
        ied_plot(&e->cur, x, y, e->tool == IED_T_ERASE ? 0 : c);
    } else {
        e->drag = e->cur;
        ied_shape(e, x, y);
    }
}

void ied_move(insig_ed_t *e, int x, int y)
{
    int c;
    if (!e->down || e->imp_on) return;
    x = clampi(x, 0, INSIG_W - 1); /* ausserhalb: an den Rand klemmen */
    y = clampi(y, 0, INSIG_H - 1);
    c = e->btn == 2 ? 0 : e->col;
    if (e->tool == IED_T_PEN || e->tool == IED_T_ERASE) ied_line(&e->cur, e->lx, e->ly, x, y, e->tool == IED_T_ERASE ? 0 : c);
    else ied_shape(e, x, y);
    e->lx = x;
    e->ly = y;
}

void ied_up(insig_ed_t *e)
{
    e->down = 0;
}

/* ---- Import-Vorschau -------------------------------------------------------------------------------- */

void ied_import_start(insig_ed_t *e, uint32_t *px, int w, int h, const wchar_t *path)
{
    free(e->imp_px);
    e->imp_px = px;
    e->imp_w = w;
    e->imp_h = h;
    wcscpy_s(e->imp_path, 1024, path ? path : L"");
    e->imp_base = e->cur;
    e->imp_on = 1;
    e->imp_mode = INSIG_MODE_AUTO; /* W560: je Bild neu: Auto, Regler 0 */
    e->imp_con = e->imp_bri = 0;
    e->down = 0;
    ied_import_recalc(e);
}

void ied_import_recalc(insig_ed_t *e)
{
    e->imp = e->imp_base;
    if (e->imp_on && e->imp_px) {
        insig_imp_opt_t o;
        memset(&o, 0, sizeof o);
        o.own_pal = e->imp_own;
        o.mode = e->imp_mode;
        o.sharp = e->imp_sharp;
        o.crop = o.bg = 1;
        o.contrast = e->imp_con;
        o.bright = e->imp_bri;
        insig_import_ex(e->imp_px, e->imp_w, e->imp_h, &o, &e->imp, &e->imp_info);
    }
}

void ied_import_end(insig_ed_t *e, int apply)
{
    if (apply && e->imp_on) {
        ied_push_undo(e);
        e->cur = e->imp;
    }
    e->imp_on = 0;
    free(e->imp_px);
    e->imp_px = NULL;
}

/* ---- Beispielmotiv / Farbkanaele -------------------------------------------------------------------- */

void ied_demo(insig_t *in)
{
    int k;
    insig_default(in);
    ied_line(in, 8, 6, 55, 6, 13);
    ied_rect(in, 10, 8, 53, 40, 11);
    ied_fill(in, 30, 20, 7);
    ied_line(in, 10, 40, 31, 58, 11);
    ied_line(in, 53, 40, 32, 58, 11);
    ied_fill(in, 31, 46, 7);
    ied_ellipse(in, 20, 14, 43, 37, 5);
    ied_fill(in, 31, 25, 3);
    ied_line(in, 31, 18, 31, 33, 1);
    ied_line(in, 24, 25, 38, 25, 1);
    for (k = 0; k < 6; k++) ied_plot(in, 26 + k * 2, 50, 4);
}

int ied_chan_index(unsigned v)
{
    v = insig_chan_snap(v);
    return (int)(v / 8u) * 2 + ((v & 7u) == 7u ? 1 : 0);
}

unsigned ied_chan_value(int sel)
{
    const int k = sel / 2; /* Reihenfolge der Liste: 0, 7, 8, 15, 16, ..., 248, 255 */
    return (sel & 1) ? (unsigned)(k * 8 + 7) : (unsigned)(k * 8);
}
