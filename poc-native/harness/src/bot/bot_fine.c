/* bot_fine.c - W663 BOT-ITER: Feinplaner fuer bebautes Gebiet.
 *  - Freiraumkarte (oclr) beim Missionsstart aus dem Hindernisraster (occ, 10 m): Abstand jeder Zelle zur naechsten
 *    Hinderniszelle in m (Chamfer 2 Durchlaeufe), gedeckelt.
 *  - Im Tick, wenn Hindernisse nah sind (Stadt, Startplatz zwischen Hallen): A* im 64 x 64-Fenster (640 m) auf dem
 *    Raster, nur Zellen mit genug Freiraum fuer den VT; Kosten bevorzugen breite Gassen und meiden gesperrte Nav-Felder
 *    (Wasser, Hang). Wegpunkte = weitester frei sichtbarer Punkt (Linie ueber Freiraum), hoechstens BOT_FINE_MAX.
 *  - W698 Ebenen (BOT_M_LAYERS, Tunnelkarten): Knoten = Zelle x Lage (unterer/oberer Boden); Nachbarn nur bei stetiger Bodenhoehe
 *    (<= BOT_LAY_STEP je Zelle, Rampen), Freiraum je Lage, Absaetze zaehlen als Wand.
 *  - Kein malloc: Puffer im Stapel des Ticks (~75 KB); deterministisch (nur Karte + Zustand). */
#include "bot_internal.h"

#define FW 64
#define FW_N (FW * FW)
/* W696: ganzes Fenster (vorher 3000 < 64 x 64): mit dem Zuschlag fuer enge Gassen erkundete A* zuerst das offene Gelaende neben einer
 * Gasse, brach ab und nahm als Teilweg die zielnaechste Zelle - jenseits der Wand (S33: Bot fuhr rueckwaerts aus einer 44-m-Gasse;
 * W697 Karte 20 Labyrinth) */
#define FINE_EXPAND_MAX (2 * FW_N)
#define CLR_CAP 250

/* Freiraum, den ein VT braucht (Abstand Zellmitte zu Hindernis-Zellmitte, m): halbe Breite ~4 m + halbe Zelle */
static double need_clear(const bot_map *m) { return 4.5 + 0.5 * m->o_cell; }

/* ------------------------------------------------------------------ W698 Ebenen */
int bot_fine_nlay(const bot_map *m, int k) { return (m->valid & BOT_M_LAYERS) && m->onl[k] >= 2 ? 2 : 1; }

const uint8_t *bot_fine_clr(const bot_map *m, int l) { return l ? m->oclr1 : m->oclr; }

/* Lage in Zelle n, in die man von Zelle k (Lage l) eben weiterfaehrt: Boden mit dem kleinsten Hoehensprung <= BOT_LAY_STEP, -1 = Absatz
 * oder kein Boden. Ohne Ebenen immer 0 (Wand/Hang pruefen die Aufrufer wie bisher). */
int bot_fine_step(const bot_map *m, int k, int l, int n)
{
    int q, b = -1;
    double h, bd = BOT_LAY_STEP;
    if (!(m->valid & BOT_M_LAYERS)) return 0;
    if (!m->onl[n] || !m->onl[k]) return -1;
    h = m->ofh[l][k];
    for (q = 0; q < m->onl[n] && q < 2; q++) {
        double d = fabs((double)m->ofh[q][n] - h);
        if (d <= bd) { bd = d; b = q; }
    }
    return b;
}

/* Lage am Punkt fuer die Hoehe y: der naechste Boden der Zelle (ohne Ebenen 0) */
int bot_fine_lay(const bot_map *m, double x, double z, double y)
{
    int i, j, k;
    if (!(m->valid & BOT_M_LAYERS) || m->o_cell <= 0.0) return 0;
    i = (int)floor((x - m->o_x0) / m->o_cell);
    j = (int)floor((z - m->o_z0) / m->o_cell);
    if (i < 0 || j < 0 || i >= m->ow || j >= m->oh) return 0;
    k = j * m->ow + i;
    if (m->onl[k] < 2) return 0;
    return fabs(m->ofh_y0 + m->ofh[1][k] - y) < fabs(m->ofh_y0 + m->ofh[0][k] - y) ? 1 : 0;
}

/* Bodenhoehe der Zelle k in Lage l (Ebenen), sonst NaN-frei bot_ground der Zellmitte */
double bot_fine_floor(const bot_map *m, int k, int l)
{
    if ((m->valid & BOT_M_LAYERS) && m->onl[k]) return m->ofh_y0 + m->ofh[l < m->onl[k] ? l : 0][k];
    return bot_ground(m, m->o_x0 + (k % m->ow + 0.5) * m->o_cell, m->o_z0 + (k / m->ow + 0.5) * m->o_cell);
}

static int lay_wall(const bot_map *m, int k, int l)
{
    if (!m->onl[k] || l >= bot_fine_nlay(m, k)) return 1;
    return (l ? m->occ1[k] : m->occ[k]) > BOT_OCC_DECK;
}

/* Freiraum mit Ebenen: Chamfer ueber den Graphen Zelle x Lage - Nachbar per bot_fine_step; ohne stetigen Nachbarn (Wand, Fels, Absatz)
 * gilt der Nachbar als Hindernis. Zwei Durchlaeufe in Rasterfolge wie ohne Ebenen. */
static void fine_build_layers(bot_map *m)
{
    static const int PDI[2][4] = { { -1, 0, -1, 1 }, { 1, 0, 1, -1 } }, PDJ[2][4] = { { 0, -1, -1, -1 }, { 0, 1, 1, 1 } };
    int w = m->ow, h = m->oh, pass, i, j, l, d;
    double co = m->o_cell, cd = m->o_cell * 1.41421356;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            for (l = 0; l < 2; l++) {
                int k = j * w + i;
                uint8_t v = lay_wall(m, k, l) ? 0 : CLR_CAP;
                if (l) m->oclr1[k] = v; else m->oclr[k] = v;
            }
    for (pass = 0; pass < 2; pass++)
        for (j = pass ? h - 1 : 0; pass ? j >= 0 : j < h; j += pass ? -1 : 1)
            for (i = pass ? w - 1 : 0; pass ? i >= 0 : i < w; i += pass ? -1 : 1)
                for (l = 0; l < 2; l++) {
                    int k = j * w + i;
                    uint8_t *cl = l ? m->oclr1 : m->oclr;
                    double v = cl[k];
                    if (v == 0) continue;
                    for (d = 0; d < 4; d++) {
                        int ni = i + PDI[pass][d], nj = j + PDJ[pass][d], n, nl;
                        double dd = d < 2 ? co : cd;
                        if (ni < 0 || nj < 0 || ni >= w || nj >= h) continue;
                        n = nj * w + ni;
                        nl = bot_fine_step(m, k, l, n);
                        if (nl < 0 || lay_wall(m, n, nl)) v = bmin(v, dd);
                        else v = bmin(v, (double)bot_fine_clr(m, nl)[n] + dd);
                    }
                    cl[k] = (uint8_t)bmin(v, CLR_CAP);
                }
}

void bot_fine_build(bot_map *m)
{
    int i, j, w, h;
    double co, cd;
    if (!(m->valid & BOT_M_OCC) || m->ow <= 0 || m->oh <= 0) return;
    if (m->valid & BOT_M_LAYERS) { fine_build_layers(m); return; }
    w = m->ow;
    h = m->oh;
    co = m->o_cell;
    cd = m->o_cell * 1.41421356;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) m->oclr[j * w + i] = m->occ[j * w + i] > BOT_OCC_DECK ? 0 : CLR_CAP;
    /* vorwaerts */
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            double v = m->oclr[j * w + i];
            if (v == 0) continue;
            if (i > 0) v = bmin(v, m->oclr[j * w + i - 1] + co);
            if (j > 0) {
                v = bmin(v, m->oclr[(j - 1) * w + i] + co);
                if (i > 0) v = bmin(v, m->oclr[(j - 1) * w + i - 1] + cd);
                if (i < w - 1) v = bmin(v, m->oclr[(j - 1) * w + i + 1] + cd);
            }
            m->oclr[j * w + i] = (uint8_t)bmin(v, CLR_CAP);
        }
    /* rueckwaerts */
    for (j = h - 1; j >= 0; j--)
        for (i = w - 1; i >= 0; i--) {
            double v = m->oclr[j * w + i];
            if (v == 0) continue;
            if (i < w - 1) v = bmin(v, m->oclr[j * w + i + 1] + co);
            if (j < h - 1) {
                v = bmin(v, m->oclr[(j + 1) * w + i] + co);
                if (i < w - 1) v = bmin(v, m->oclr[(j + 1) * w + i + 1] + cd);
                if (i > 0) v = bmin(v, m->oclr[(j + 1) * w + i - 1] + cd);
            }
            m->oclr[j * w + i] = (uint8_t)bmin(v, CLR_CAP);
        }
    memcpy(m->oclr1, m->oclr, (size_t)w * (size_t)h); /* W698: eine Lage - obere = untere */
}

/* W698: Abstand (m) vom Punkt (x, z) - Zelle k, Lage l - zur naechsten Hinderniszelle (Wand der Lage, kein stetiger Boden/Absatz,
 * ausserhalb), gesucht in den Zellen bis rmax um den Punkt; keine naeher als rmax -> rmax. Genau fuer das Raster: vorher (Freiraum je
 * Zelle) war im 20-m-Gang (2 Zellen) jeder Punkt der Zelle "frei", der VT fuhr bis an die Innenwand und streifte im Knick die Ecke (S36);
 * bilinear gemittelt lag das Ende eines Absatzes (Rampe neben der Halle) bis 2 m zu weit weg (S35). */
static double wall_dist(const bot_map *m, int k, int l, double x, double z, double rmax)
{
    int ci = k % m->ow, cj = k / m->ow, rr = (int)ceil(rmax / m->o_cell), di, dj;
    double best = rmax;
    if (rmax <= 0.0) return 0.0;
    if (l >= bot_fine_nlay(m, k) || bot_fine_clr(m, l)[k] == 0) return 0.0;
    for (dj = -rr; dj <= rr; dj++)
        for (di = -rr; di <= rr; di++) {
            int ni = ci + di, nj = cj + dj, n, nl, wall;
            double x0, z0, dx, dz, d;
            if (!di && !dj) continue;
            x0 = m->o_x0 + ni * m->o_cell;
            z0 = m->o_z0 + nj * m->o_cell;
            dx = bmax(bmax(x0 - x, x - x0 - m->o_cell), 0.0);
            dz = bmax(bmax(z0 - z, z - z0 - m->o_cell), 0.0);
            d = bot_hypot2(dx, dz);
            if (d >= best) continue;
            if (ni < 0 || nj < 0 || ni >= m->ow || nj >= m->oh) wall = 1;
            else {
                n = nj * m->ow + ni;
                nl = bot_fine_step(m, k, l, n);
                wall = nl < 0 || nl >= bot_fine_nlay(m, n) || bot_fine_clr(m, nl)[n] == 0;
            }
            if (wall) best = d;
        }
    return best;
}

/* W698: Linie von a (Lage l) nach b auf dem Raster ablaufen (Schritt 1/4 Zelle), die Lage folgt der Bodenhoehe (bot_fine_step); frei,
 * solange der Abstand zur naechsten Hinderniszelle (wall_dist) >= r (die ersten skip m nicht - dort steht der VT schon). Rueckgabe: freie
 * Strecke (m) bis zur ersten zu engen Stelle bzw. zum Absatz, hoechstens die Laenge. *lend = Lage am Ende (frei bis b). */
static double walk(const bot_map *m, int l, double ax, double az, double bx, double bz, double r, double skip, int *lend)
{
    double d = bot_hypot2(bx - ax, bz - az), step = m->o_cell * 0.25, t, tp = 0.0;
    int pk = -1, i, j, n = (int)(d / step) + 1, s;
    i = (int)floor((ax - m->o_x0) / m->o_cell);
    j = (int)floor((az - m->o_z0) / m->o_cell);
    if (i >= 0 && j >= 0 && i < m->ow && j < m->oh) pk = j * m->ow + i;
    if (pk >= 0 && l >= bot_fine_nlay(m, pk)) l = 0;
    for (s = 1; s <= n; s++) { /* n gleiche Schritte bis einschliesslich b */
        double u = (double)s / (double)n, px = ax + (bx - ax) * u, pz = az + (bz - az) * u;
        int k;
        t = d * u;
        i = (int)floor((px - m->o_x0) / m->o_cell);
        j = (int)floor((pz - m->o_z0) / m->o_cell);
        if (i < 0 || j < 0 || i >= m->ow || j >= m->oh) return tp;
        k = j * m->ow + i;
        if (k != pk && pk >= 0) {
            int nl = bot_fine_step(m, pk, l, k);
            if (nl < 0) return tp;
            l = nl;
        }
        pk = k;
        if (t >= skip && (bot_fine_clr(m, l)[k] == 0 || wall_dist(m, k, l, px, pz, r + 0.01) < r)) return tp;
        tp = t;
    }
    if (lend) *lend = l;
    return d;
}

double bot_fine_free(const bot_map *m, int l, double x, double z, double yaw, double maxd, double half_w)
{
    double thr;
    int i, j;
    if (!(m->valid & BOT_M_OCC) || m->o_cell <= 0.0) return maxd;
    thr = half_w;
    i = (int)floor((x - m->o_x0) / m->o_cell);
    j = (int)floor((z - m->o_z0) / m->o_cell);
    if (i >= 0 && j >= 0 && i < m->ow && j < m->oh) {
        int k = j * m->ow + i, ll = l < bot_fine_nlay(m, k) ? l : 0;
        double c0 = wall_dist(m, k, ll, x, z, thr + 0.01);
        if (c0 < thr) thr = c0 - 0.5;
    }
    return walk(m, l, x, z, x + bot_sin(yaw) * maxd, z + bot_cos(yaw) * maxd, thr, 0.0, NULL);
}

/* W698: gerade Linie a -> b (ab Lage l) fuer einen VT mit halber Breite half_w frei (Freiraum je Zelle >= half_w + halbe Zelle, ohne
 * Absatz; die ersten 6 m nicht - dort steht der VT schon)? Ohne Raster immer frei. */
int bot_fine_clear(const bot_map *m, int l, bot_vec3 a, bot_vec3 b, double half_w)
{
    double d = dist2d(a, b);
    int le = 0, i, j, k;
    if (!(m->valid & BOT_M_OCC) || m->o_cell <= 0.0) return 1;
    if (walk(m, l, a.x, a.z, b.x, b.z, half_w + 1.0, 6.0, &le) < d - 1e-6) return 0; /* 1 m Sicherheitsabstand */
    if (!(m->valid & BOT_M_LAYERS)) return 1;
    /* Ebenen: am Ziel auf dem Boden ankommen, der b.y am naechsten liegt (sonst "frei" unter einer Galerie hindurch zu einem Punkt auf ihr) */
    i = (int)floor((b.x - m->o_x0) / m->o_cell);
    j = (int)floor((b.z - m->o_z0) / m->o_cell);
    if (i < 0 || j < 0 || i >= m->ow || j >= m->oh || bot_fine_nlay(m, k = j * m->ow + i) < 2) return 1;
    return fabs(bot_fine_floor(m, k, le) - b.y) <= fabs(bot_fine_floor(m, k, 1 - le) - b.y);
}

/* W698: groesster Freiraum (m, Zellmitte bis Hinderniszelle) der Lage l im Umkreis r um (x, z) - grob die halbe Gang-/Raumbreite */
double bot_fine_room(const bot_map *m, int l, double x, double z, double r)
{
    int i0, i1, j0, j1, i, j, best = 0;
    if (!(m->valid & BOT_M_OCC) || m->o_cell <= 0.0) return 250.0;
    i0 = (int)floor((x - r - m->o_x0) / m->o_cell);
    i1 = (int)floor((x + r - m->o_x0) / m->o_cell);
    j0 = (int)floor((z - r - m->o_z0) / m->o_cell);
    j1 = (int)floor((z + r - m->o_z0) / m->o_cell);
    for (j = j0 < 0 ? 0 : j0; j <= j1 && j < m->oh; j++)
        for (i = i0 < 0 ? 0 : i0; i <= i1 && i < m->ow; i++) {
            int k = j * m->ow + i, v = bot_fine_clr(m, l < bot_fine_nlay(m, k) ? l : 0)[k];
            if (v > best) best = v;
        }
    return (double)best;
}

/* W696: Platz fuer einen VT im Quadrat (Mitte x/z, halbe Kante r)? 1 = ja, Punkt rx/rz: die Mitte selbst, wenn ihre Zelle genug
 * Freiraum hat (need_clear), sonst die Zelle mit dem meisten Freiraum (bis 2 x Bedarf: Tunnel-/Gassenmitte statt Wand), bei
 * Gleichstand die naechste zur Mitte (feste Abtastreihenfolge); 0 = kein Platz. W698: beide Lagen zaehlen. */
int bot_fine_rep(const bot_map *m, double x, double z, double r, double *rx, double *rz)
{
    int i0, i1, j0, j1, i, j, ci, cj;
    double need = need_clear(m), bd = 1e18, bc = -1.0;
    *rx = x;
    *rz = z;
    if (!(m->valid & BOT_M_OCC) || m->o_cell <= 0.0) return 1;
    ci = (int)floor((x - m->o_x0) / m->o_cell);
    cj = (int)floor((z - m->o_z0) / m->o_cell);
    if (ci < 0 || cj < 0 || ci >= m->ow || cj >= m->oh || m->oclr[cj * m->ow + ci] >= need || m->oclr1[cj * m->ow + ci] >= need) return 1;
    i0 = (int)floor((x - r - m->o_x0) / m->o_cell);
    i1 = (int)floor((x + r - m->o_x0) / m->o_cell);
    j0 = (int)floor((z - r - m->o_z0) / m->o_cell);
    j1 = (int)floor((z + r - m->o_z0) / m->o_cell);
    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 >= m->ow) i1 = m->ow - 1;
    if (j1 >= m->oh) j1 = m->oh - 1;
    for (j = j0; j <= j1; j++)
        for (i = i0; i <= i1; i++) {
            int k = j * m->ow + i, v = m->oclr[k] > m->oclr1[k] ? m->oclr[k] : m->oclr1[k];
            if (v >= need) {
                double px = m->o_x0 + (i + 0.5) * m->o_cell, pz = m->o_z0 + (j + 0.5) * m->o_cell;
                double d = (px - x) * (px - x) + (pz - z) * (pz - z), cl = bmin((double)v, 2.0 * need);
                if (cl > bc || (cl == bc && d < bd)) { bc = cl; bd = d; *rx = px; *rz = pz; }
            }
        }
    return bd < 1e17;
}

static int occ_cell(const bot_map *m, double x, double z, int *i, int *j)
{
    *i = (int)floor((x - m->o_x0) / m->o_cell);
    *j = (int)floor((z - m->o_z0) / m->o_cell);
    return *i >= 0 && *j >= 0 && *i < m->ow && *j < m->oh;
}

static bot_vec3 occ_center(const bot_map *m, int i, int j)
{
    bot_vec3 p;
    p.x = m->o_x0 + (i + 0.5) * m->o_cell;
    p.z = m->o_z0 + (j + 0.5) * m->o_cell;
    p.y = bot_ground(m, p.x, p.z);
    return p;
}

/* Zelle (Lage l) befahrbar: Freiraum und Nav-Feld nicht gesperrt (Wasser/Hang/Zone) */
static int fine_ok(const bot_ctx *c, int i, int j, int l, double need)
{
    const bot_map *m = c->m;
    bot_vec3 p;
    if (i < 0 || j < 0 || i >= m->ow || j >= m->oh) return 0;
    if (bot_fine_clr(m, l)[j * m->ow + i] < need) return 0;
    if (m->valid & BOT_M_LAYERS) return 1; /* W698: Tunnelkarten - kein Wasser, Steigung ueber die Bodenstetigkeit (bot_fine_step) */
    p = occ_center(m, i, j);
    /* nur Gelaende aus dem Grobraster (Gebaeude kennt das Feinraster genauer; ein 62-m-Feld mit zwei Hallen ist grob
     * gesperrt, die Gasse dazwischen aber frei - S19 Variante 2): Zone, Wassertiefe, Steigung */
    if ((m->valid & BOT_M_ZONE) && (p.x < m->zone_x0 || p.x > m->zone_x1 || p.z < m->zone_z0 || p.z > m->zone_z1)) return 0;
    if ((m->valid & BOT_M_WATER) && m->water_level - p.y >= m->cls_ford[c->me->mclass] && m->occ[j * m->ow + i] != BOT_OCC_DECK) return 0;
    if (m->valid & BOT_M_HEIGHT) {
        double r = m->o_cell, gx = (bot_ground(m, p.x + r, p.z) - bot_ground(m, p.x - r, p.z)) / (2.0 * r);
        double gz = (bot_ground(m, p.x, p.z + r) - bot_ground(m, p.x, p.z - r)) / (2.0 * r);
        if (sqrt(gx * gx + gz * gz) > m->cls_climb[c->me->mclass]) return 0;
    }
    return bot_ford_ok(c, p.x, p.z);
}

/* Linie a -> b (ab Lage l) frei (Freiraum entlang, Schritt halbe Zelle, Lage folgt dem Boden) */
static int fine_line(const bot_ctx *c, bot_vec3 a, int l, bot_vec3 b, double need)
{
    const bot_map *m = c->m;
    return walk(m, l, a.x, a.z, b.x, b.z, need - 0.5 * m->o_cell, 0.0, NULL) >= dist2d(a, b) - 1e-6; /* Freiraum -> Wandabstand */
}

/* Hindernisse in der Naehe (Feinplaner noetig)? */
int bot_fine_needed(const bot_ctx *c, bot_vec3 toward)
{
    const bot_map *m = c->m;
    double d, ux, uz;
    if (!(m->valid & BOT_M_OCC)) return 0;
    if (m->valid & BOT_M_LAYERS) return 1; /* W698: Tunnelkarten - immer (Waende und Absaetze ueberall) */
    if (bot_occ_max(m, c->own->pos.x, c->own->pos.z, 50.0) > 0) return 1;
    d = dist2d(c->own->pos, toward);
    if (d < 1.0) return 0;
    ux = (toward.x - c->own->pos.x) / d;
    uz = (toward.z - c->own->pos.z) / d;
    d = bmin(d, 150.0);
    return bot_occ_max(m, c->own->pos.x + ux * d * 0.5, c->own->pos.z + uz * d * 0.5, d * 0.5 + 20.0) > 0;
}

/* A* im Fenster von der eigenen Zelle (Lage s->lay) zum Zielpunkt (Lage tl; im Fenster festgeklemmt, auf freie Zelle geschoben);
 * Ergebnis als Wegpunkte in s->fine_wp. 1 = Weg gefunden (auch Teilweg zum naechsten erreichten Punkt). Knoten = Zelle x Lage. */
static int fine_plan(bot_ctx *c, bot_vec3 target, int tl)
{
    static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    const bot_map *m = c->m;
    bot_state *s = c->s;
    double need = need_clear(m);
    uint16_t g[2 * FW_N];
    int16_t par[2 * FW_N], heap[2 * FW_N], hpos[2 * FW_N];
    uint8_t st[2 * FW_N];
    int si, sj, sl, gi, gj, wi0, wj0, n = 0, k, best, besth, expanded = 0, r, start;
    s->fine_n = s->fine_i = 0;
    s->fine_tick = (int)c->tick;
    s->fine_tgt = target;
    s->fine_tl = tl;
    if (!occ_cell(m, c->own->pos.x, c->own->pos.z, &si, &sj)) return 0;
    sl = s->lay < bot_fine_nlay(m, sj * m->ow + si) ? s->lay : 0;
    occ_cell(m, target.x, target.z, &gi, &gj);
    wi0 = iclamp(si - FW / 2, 0, m->ow > FW ? m->ow - FW : 0);
    wj0 = iclamp(sj - FW / 2, 0, m->oh > FW ? m->oh - FW : 0);
    gi = iclamp(gi, wi0, wi0 + FW - 1);
    gj = iclamp(gj, wj0, wj0 + FW - 1);
    if (tl >= bot_fine_nlay(m, gj * m->ow + gi)) tl = 0;
    if (!fine_ok(c, gi, gj, tl, need)) { /* naechste freie Zelle um das Ziel (Ringe bis 6), gleiche Lage wenn moeglich */
        int found = 0, bi = gi, bj = gj, bl = tl, bd = 1 << 30;
        for (r = 1; r <= 6 && !found; r++) {
            int di, dj, q;
            for (dj = -r; dj <= r; dj++)
                for (di = -r; di <= r; di++) {
                    int ni = gi + di, nj = gj + dj, dd;
                    if ((di > -r && di < r && dj > -r && dj < r) || ni < wi0 || nj < wj0 || ni >= wi0 + FW || nj >= wj0 + FW) continue;
                    for (q = 0; q < bot_fine_nlay(m, nj * m->ow + ni); q++) {
                        if (!fine_ok(c, ni, nj, q, need)) continue;
                        dd = (ni - si) * (ni - si) + (nj - sj) * (nj - sj) + (q != tl ? 10000 : 0);
                        if (dd < bd) { bd = dd; bi = ni; bj = nj; bl = q; found = 1; }
                    }
                }
        }
        gi = bi;
        gj = bj;
        tl = bl;
    }
    memset(st, 0, sizeof(st));
    start = sl * FW_N + (sj - wj0) * FW + (si - wi0);
    g[start] = 0;
    par[start] = -1;
    st[start] = 1;
    heap[0] = (int16_t)start;
    hpos[start] = 0;
    n = 1;
    best = start;
    besth = 1 << 30;
#define FH(idx) (g[idx] + 10 * (abs((idx) % FW_N % FW + wi0 - gi) + abs((idx) % FW_N / FW + wj0 - gj)) + ((idx) / FW_N != tl ? 5 : 0))
    while (n > 0 && expanded < FINE_EXPAND_MAX) {
        int cur = heap[0], cl = cur / FW_N, ci = cur % FW_N % FW + wi0, cj = cur % FW_N / FW + wj0, h, ck = cj * m->ow + ci;
        heap[0] = heap[--n];
        if (n > 0) {
            int kk = 0;
            hpos[heap[0]] = 0;
            for (;;) {
                int l = 2 * kk + 1, rr = l + 1, b = kk;
                if (l < n && FH(heap[l]) < FH(heap[b])) b = l;
                if (rr < n && FH(heap[rr]) < FH(heap[b])) b = rr;
                if (b == kk) break;
                { int16_t t = heap[b]; heap[b] = heap[kk]; heap[kk] = t; }
                hpos[heap[b]] = (int16_t)b;
                hpos[heap[kk]] = (int16_t)kk;
                kk = b;
            }
        }
        st[cur] = 2;
        expanded++;
        h = abs(ci - gi) + abs(cj - gj) + (cl != tl ? 1 : 0);
        if (h < besth) { besth = h; best = cur; }
        if (ci == gi && cj == gj && cl == tl) { best = cur; break; }
        for (k = 0; k < 8; k++) {
            int ni = ci + DX[k], nj = cj + DZ[k], l, cost, clr, nl, nk;
            if (ni < wi0 || nj < wj0 || ni >= wi0 + FW || nj >= wj0 + FW) continue;
            nk = nj * m->ow + ni;
            nl = bot_fine_step(m, ck, cl, nk);
            if (nl < 0) continue;
            l = nl * FW_N + (nj - wj0) * FW + (ni - wi0);
            if (st[l] == 2) continue;
            /* Startzelle darf eng sein (VT steht schon da), sonst Freiraum noetig */
            if (!fine_ok(c, ni, nj, nl, cur == start ? need * 0.6 : need)) continue;
            if (k >= 4) { /* diagonal: beide Ecken frei und eben erreichbar */
                int a1 = bot_fine_step(m, ck, cl, cj * m->ow + ni), a2 = bot_fine_step(m, ck, cl, nj * m->ow + ci);
                if (a1 < 0 || a2 < 0 || !fine_ok(c, ni, cj, a1, need * 0.6) || !fine_ok(c, ci, nj, a2, need * 0.6)) continue;
            }
            clr = bot_fine_clr(m, nl)[nk];
            /* breite Gassen bevorzugen: Zuschlag bis +200 % bei knappem Freiraum (unter 30 m) */
            cost = g[cur] + (k < 4 ? 10 : 14) * (100 + (clr < 30 ? (30 - clr) * 200 / 30 : 0)) / 100;
            /* W696: erster Schritt - Drehen kostet Zeit wie Fahrt (Winkel / Drehrate x ~12 m/s; 1 Kosteneinheit ~ 1 m). Ohne das plante A*
             * in einer 18-m-Hallenluecke mit der Nase nach Sueden den Weg nach Norden - Wenden im Stand zwischen den Hallen, fest (S19/2) */
            if (cur == start) {
                double ang = fabs(bot_wrap(bot_atan2((double)DX[k], (double)DZ[k]) - c->own->hull_yaw));
                cost += (int)(ang / bmax(c->me->turn_rate, 0.1) * 12.0);
            }
            if (cost > 65000) cost = 65000;
            if (st[l] == 0 || cost < g[l]) {
                int kk;
                g[l] = (uint16_t)cost;
                par[l] = (int16_t)cur;
                if (st[l] == 0) { st[l] = 1; heap[n] = (int16_t)l; hpos[l] = (int16_t)n; n++; }
                kk = hpos[l];
                while (kk > 0) {
                    int p = (kk - 1) >> 1;
                    if (FH(heap[p]) <= FH(heap[kk])) break;
                    { int16_t t = heap[p]; heap[p] = heap[kk]; heap[kk] = t; }
                    hpos[heap[p]] = (int16_t)p;
                    hpos[heap[kk]] = (int16_t)kk;
                    kk = p;
                }
            }
        }
    }
#undef FH
    if (best == start) return 0;
    {   /* Zellfolge rueckwaerts (in heap wiederverwendet), Wegpunkte = weitester frei sichtbarer Punkt */
        int ncell = 0, idx, fl = sl;
        bot_vec3 from = c->own->pos;
        for (k = best; k >= 0 && ncell < 2 * FW_N; k = par[k]) {
            heap[ncell] = (int16_t)k;
            ncell++;
            if (par[k] < 0) break;
        }
        idx = ncell - 1; /* heap[ncell-1] = Start */
        while (idx > 0 && s->fine_n < BOT_FINE_MAX) {
            int far = idx - 1, t;
            for (t = 0; t < idx; t++) {
                bot_vec3 p = occ_center(m, heap[t] % FW_N % FW + wi0, heap[t] % FW_N / FW + wj0);
                if (dist2d(from, p) < 250.0 && fine_line(c, from, fl, p, need)) { far = t; break; }
            }
            {
                bot_vec3 p = occ_center(m, heap[far] % FW_N % FW + wi0, heap[far] % FW_N / FW + wj0);
                s->fine_wp[s->fine_n][0] = (int16_t)p.x;
                s->fine_wp[s->fine_n][1] = (int16_t)p.z;
                s->fine_wy[s->fine_n] = (int16_t)floor(bot_fine_floor(m, (heap[far] % FW_N / FW + wj0) * m->ow + heap[far] % FW_N % FW + wi0,
                                                                      heap[far] / FW_N) + 0.5);
                s->fine_n++;
                from = p;
                fl = heap[far] / FW_N;
            }
            idx = far;
        }
    }
    s->ctr.replans++;
    return s->fine_n > 0;
}

/* Feinplaner: liefert die Richtung zum naechsten Wegpunkt (1) oder 0 (nicht noetig/kein Weg -> Grobplaner). tl = Lage des Ziels. */
int bot_fine_steer(bot_ctx *c, bot_vec3 toward, int tl, double *heading)
{
    bot_state *s = c->s;
    double d = dist2d(c->own->pos, toward), reach = 300.0;
    bot_vec3 tgt = toward, wp;
    if (!bot_fine_needed(c, toward)) { s->fine_n = 0; return 0; }
    if (d > reach) { /* Ziel jenseits des Fensters: Punkt auf der Linie in 300 m */
        tgt.x = c->own->pos.x + (toward.x - c->own->pos.x) * reach / d;
        tgt.z = c->own->pos.z + (toward.z - c->own->pos.z) * reach / d;
    }
    if (s->fine_n == 0 || s->fine_i >= s->fine_n || dist2d(s->fine_tgt, tgt) > 80.0 || tl != s->fine_tl || c->tick >= s->fine_tick + 60 + s->platz)
        if (c->tick >= s->fine_tick + 10 || s->fine_n == 0) {
            /* W696 Wegtreue: fuehrt der neue Plan in die Gegenrichtung (> 90 Grad zum bisherigen Wegpunkt), bleibt der alte, solange sein
             * Wegpunkt frei erreichbar ist und das Ziel kaum wanderte - fast gleich teure Wege (durch die Hallen-Luecke vor oder zurueck,
             * links oder rechts um einen Block) wechselten sonst bei jeder Neuplanung, der VT wendete jedes Mal (W697 "Wenden", S19/2) */
            int16_t owp[BOT_FINE_MAX][2], owy[BOT_FINE_MAX];
            int on = s->fine_n, oi = s->fine_i, otl = s->fine_tl, k;
            bot_vec3 otgt = s->fine_tgt, ow;
            for (k = 0; k < on; k++) { owp[k][0] = s->fine_wp[k][0]; owp[k][1] = s->fine_wp[k][1]; owy[k] = s->fine_wy[k]; }
            fine_plan(c, tgt, tl);
            if (oi < on && s->fine_n > 0 && !s->unstuck_phase && dist2d(otgt, tgt) < 150.0 && otl == tl) {
                bot_vec3 nw;
                ow.x = owp[oi][0]; ow.z = owp[oi][1]; ow.y = 0.0;
                nw.x = s->fine_wp[0][0]; nw.z = s->fine_wp[0][1]; nw.y = 0.0;
                if (fabs(bot_wrap(bearing(c->own->pos, nw) - bearing(c->own->pos, ow))) > 1.57 &&
                    fine_line(c, c->own->pos, s->lay, ow, need_clear(c->m) * 0.6)) {
                    for (k = 0; k < on; k++) { s->fine_wp[k][0] = owp[k][0]; s->fine_wp[k][1] = owp[k][1]; s->fine_wy[k] = owy[k]; }
                    s->fine_n = on;
                    s->fine_i = oi;
                    s->ctr.fine_keep++;
                }
            }
        }
    while (s->fine_i < s->fine_n) {
        wp.x = s->fine_wp[s->fine_i][0];
        wp.z = s->fine_wp[s->fine_i][1];
        wp.y = 0.0;
        wp.y = s->fine_wy[s->fine_i];
        if (dist2d(c->own->pos, wp) < 8.0 && (!(c->m->valid & BOT_M_LAYERS) || fabs(c->own->pos.y - wp.y) < 2.0 * BOT_LAY_STEP)) {
            s->fine_i++; /* W663: 12 -> 8 m, sonst Ecken geschnitten; W698: nur auf derselben Ebene */
            continue;
        }
        *heading = bearing(c->own->pos, wp);
        return 1;
    }
    return 0;
}
