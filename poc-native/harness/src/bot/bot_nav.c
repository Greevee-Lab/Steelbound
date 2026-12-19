/* bot_nav.c - W661 BOT-AI: Navigation.
 *  - Passierbarkeitsraster (50 m, waechst bei grossen Karten) je Mobilitaetsklasse: Hang (gegen climb), Wasser
 *    (Tiefe >= ford, Start 10,2 m), Spielzone, Gebaeude (Mitte belegt = gesperrt, beruehrt = teuer).
 *  - Distanzfelder zu statischen Zielen beim Missionsstart (Dijkstra, synchron).
 *  - Im Tick: Fensterweise A* (40 x 40 Felder, Stapel, hoechstens alle 2 s je Bot) zu beweglichen Zielen,
 *    Wegpunkte = weitester frei erreichbarer Rasterpunkt, lokales Ausweichen um Gebaeude/VTs (exakte Quader oder
 *    Hindernissonde), Haengenbleiben (< 2 m in 5 s) -> zuruecksetzen, ausweichen, Feld als gesperrt lernen. */
#include "bot_internal.h"

#define WIN 40
#define WIN_N (WIN * WIN)
#define ASTAR_MAX 1400

int bot_nav_cell(const bot_map *m, double x, double z, int *ci, int *cj)
{
    int i = (int)floor((x - m->n_x0) / m->n_cell), j = (int)floor((z - m->n_z0) / m->n_cell);
    *ci = i;
    *cj = j;
    return i >= 0 && j >= 0 && i < m->nw && j < m->nh;
}

bot_vec3 bot_nav_center(const bot_map *m, int ci, int cj) /* W696: Wegpunkt des Felds (nrep, bot_nav_build) */
{
    bot_vec3 p;
    p.x = m->nrep[cj * m->nw + ci][0];
    p.z = m->nrep[cj * m->nw + ci][1];
    p.y = bot_ground(m, p.x, p.z);
    return p;
}

int bot_nav_passable(const bot_map *m, int mclass, double x, double z)
{
    int i, j;
    if (!bot_nav_cell(m, x, z, &i, &j)) return 0;
    return m->pass[mclass][j * m->nw + i] != 255;
}

/* ------------------------------------------------------------------ Aufbau beim Missionsstart */
static void heap_up(bot_map *m, const uint16_t *d, int k)
{
    int32_t *h = m->nav_heap, *pos = m->nav_hpos;
    while (k > 0) {
        int p = (k - 1) >> 1;
        if (d[h[p]] < d[h[k]] || (d[h[p]] == d[h[k]] && h[p] < h[k])) break;
        { int32_t t = h[p]; h[p] = h[k]; h[k] = t; }
        pos[h[p]] = p;
        pos[h[k]] = k;
        k = p;
    }
}
static void heap_down(bot_map *m, const uint16_t *d, int k, int n)
{
    int32_t *h = m->nav_heap, *pos = m->nav_hpos;
    for (;;) {
        int l = 2 * k + 1, r = l + 1, b = k;
        if (l < n && (d[h[l]] < d[h[b]] || (d[h[l]] == d[h[b]] && h[l] < h[b]))) b = l;
        if (r < n && (d[h[r]] < d[h[b]] || (d[h[r]] == d[h[b]] && h[r] < h[b]))) b = r;
        if (b == k) break;
        { int32_t t = h[b]; h[b] = h[k]; h[k] = t; }
        pos[h[b]] = b;
        pos[h[k]] = k;
        k = b;
    }
}

static void dijkstra(bot_map *m, const uint8_t *pass, uint16_t *d, int start)
{
    static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    int n = 0, N = m->nw * m->nh, k;
    for (k = 0; k < N; k++) { d[k] = 0xFFFFu; m->nav_hpos[k] = -1; }
    if (start < 0 || start >= N) return;
    d[start] = 0;
    m->nav_heap[n] = start;
    m->nav_hpos[start] = n++;
    while (n > 0) {
        int cur = m->nav_heap[0], ci = cur % m->nw, cj = cur / m->nw;
        m->nav_hpos[cur] = -2;
        m->nav_heap[0] = m->nav_heap[--n];
        if (n > 0) { m->nav_hpos[m->nav_heap[0]] = 0; heap_down(m, d, 0, n); }
        for (k = 0; k < 8; k++) {
            int ni = ci + DX[k], nj = cj + DZ[k], nb;
            unsigned nd;
            if (ni < 0 || nj < 0 || ni >= m->nw || nj >= m->nh) continue;
            nb = nj * m->nw + ni;
            if (pass[nb] == 255 || m->nav_hpos[nb] == -2) continue;
            if (k >= 4 && (pass[cj * m->nw + ni] == 255 || pass[nj * m->nw + ci] == 255)) continue;
            nd = d[cur] + (unsigned)((k < 4 ? 10 : 14) * (pass[cur] + pass[nb]) / 2);
            if (nd > 65534u) nd = 65534u;
            if (nd < d[nb]) {
                d[nb] = (uint16_t)nd;
                if (m->nav_hpos[nb] < 0) { m->nav_heap[n] = nb; m->nav_hpos[nb] = n; n++; }
                heap_up(m, d, m->nav_hpos[nb]);
            }
        }
    }
}

static void rg_build(bot_map *m);

void bot_nav_build(bot_map *m)
{
    double x0, z0, x1, z1, ext;
    int c, i, j, k;
    if (m->valid & BOT_M_ZONE) { x0 = m->zone_x0; z0 = m->zone_z0; x1 = m->zone_x1; z1 = m->zone_z1; }
    else if (m->valid & BOT_M_HEIGHT) {
        x0 = m->h_x0; z0 = m->h_z0; x1 = m->h_x0 + (m->hw - 1) * m->h_cell; z1 = m->h_z0 + (m->hh - 1) * m->h_cell;
    } else { x0 = z0 = -2048.0; x1 = z1 = 2048.0; }
    ext = bmax(x1 - x0, z1 - z0);
    m->n_cell = bmax(BOT_NAV_CELL, ext / (double)BOT_NAV_MAX + 1e-6);
    m->nw = iclamp((int)-floor(-(x1 - x0) / m->n_cell), 1, BOT_NAV_MAX);
    m->nh = iclamp((int)-floor(-(z1 - z0) / m->n_cell), 1, BOT_NAV_MAX);
    m->n_x0 = x0;
    m->n_z0 = z0;
    for (k = 0; k < m->n_buildings && k < BOT_MAX_BUILDINGS; k++) {
        const bot_building *b = &m->building[k];
        m->bld_cs[k][0] = bot_cos(b->yaw);
        m->bld_cs[k][1] = bot_sin(b->yaw);
        m->bld_r[k] = bot_hypot2(b->hx, b->hz);
    }
    for (j = 0; j < m->nh; j++) {
        for (i = 0; i < m->nw; i++) {
            bot_vec3 p;
            double r = m->n_cell * 0.5, gx, gz, slope, depth = 0.0, rx, rz;
            int idx = j * m->nw + i, bcen = 0, btouch = 0, bpen = 6, room;
            p.x = m->n_x0 + (i + 0.5) * m->n_cell;
            p.z = m->n_z0 + (j + 0.5) * m->n_cell;
            p.y = bot_ground(m, p.x, p.z);
            room = bot_fine_rep(m, p.x, p.z, r, &rx, &rz);
            m->nrep[idx][0] = rx;
            m->nrep[idx][1] = rz;
            gx = (bot_ground(m, p.x + r, p.z) - bot_ground(m, p.x - r, p.z)) / (2.0 * r);
            gz = (bot_ground(m, p.x, p.z + r) - bot_ground(m, p.x, p.z - r)) / (2.0 * r);
            slope = sqrt(gx * gx + gz * gz);
            if (m->valid & BOT_M_LAYERS) slope = 0.0; /* W698: Ebenen - das 50-m-Hoehenraster springt zwischen Halle und Galerie; Steigung/Absatz
                                                       * kennen Feinraster und Bereichsgraph (bot_fine_step) */
            if (m->valid & BOT_M_WATER) depth = m->water_level - p.y;
            /* W663: Bruecke/Platte im Feld (befahrbare Flaeche ueber dem Wasser) -> Wasser zaehlt nicht */
            if (depth > 0.0 && (m->valid & BOT_M_OCC) && bot_occ_deck(m, p.x, p.z, r) >= 3) depth = 0.0;
            if (m->valid & BOT_M_OCC) { /* W663: Feld nur gesperrt, wenn weitgehend bebaut; Gassen fuehrt der Feinplaner */
                int fr = bot_occ_frac(m, p.x, p.z, r);
                /* W696: gesperrt nur, wenn kein VT hindurchpasst - ein 20-m-Tunnel im Fels (Karten ohne Gelaende) belegt ~67 % eines
                 * 62,5-m-Felds, das ganze Tunnelnetz war im Grobraster dicht (Mission 15: weg=0/0, 0 Kontakt in 600 s) */
                bcen = fr >= 60 && !room;
                btouch = fr > 0;
                /* W696: Zuschlag nach bebautem Anteil (1 + fr/12, vorher pauschal 6): ein Feld mit einer duennen Wand kostete 7 x ein freies,
                 * Wege fuehrten aussen um Gassen und Strassen herum (S33: 44-m-Gasse, Grobweg aussen um die Wand; W697 Karte 20) */
                bpen = 1 + fr / 12;
            } else if (m->valid & BOT_M_BUILDINGS) {
                bcen = bot_building_hit(m, p.x, p.z, 6.0) != 0;
                btouch = bot_building_hit(m, p.x, p.z, r) != 0;
            }
            m->bld[idx] = (uint8_t)(btouch > 255 ? 255 : btouch);
            for (c = 0; c < BOT_NAV_CLASSES; c++) {
                int v;
                if (slope > m->cls_climb[c] || depth >= m->cls_ford[c] || bcen) v = 255;
                else {
                    double q = slope / m->cls_climb[c];
                    /* W663: Wasser kostet nach Tiefe (nur 1.-3. Gang, langsamer; tiefer = riskanter) */
                    v = 1 + (int)(8.0 * q * q) + (btouch ? bpen : 0) + (depth > 0.0 ? 4 + (int)(depth * 0.5) : 0);
                }
                m->pass[c][idx] = (uint8_t)v;
                m->gpass[c][idx] = (uint8_t)(v == 255 ? 255 : v - (btouch ? bpen : 0)); /* W698 */
            }
        }
    }
    for (c = 0; c < BOT_NAV_CLASSES; c++) {
        for (k = 0; k < m->n_goals && k < BOT_MAX_GOALS; k++) {
            int ci, cj;
            if (bot_nav_cell(m, m->goal[k].x, m->goal[k].z, &ci, &cj)) dijkstra(m, m->pass[c], m->dist[c][k], cj * m->nw + ci);
            else dijkstra(m, m->pass[c], m->dist[c][k], -1);
        }
    }
    rg_build(m); /* W698 */
}

/* ------------------------------------------------------------------ W698 Bereichsgraph (Grobplanung auf dem Feinraster)
 * Ein Grobfeld (50-62 m) kann Raum und Gang hinter einer geschlossenen Tuer, zwei Gassen hinter einer Wand oder Halle (50 m) und Galerie
 * (100 m) zugleich enthalten. Das Grobraster verband benachbarte Felder, sobald beide irgendwo Platz hatten - der Grobweg fuehrte durch
 * geschlossene Tueren (W697/W698 Mission 11: alle Bots der Seite 1 standen 600 s an der Tuer (6330, 8110), Seite 0 in ihrem Startraum,
 * 0 Kontakt), der Feinplaner (640-m-Fenster) fand den langen Umweg nicht. Hier: Bereiche = zusammenhaengende befahrbare Feinzellen
 * (Freiraum fuer einen VT, gleiche Ebene, 4er-Nachbarschaft) je Grobfeld; Kanten nur, wo befahrbare Feinzellen benachbarter Felder
 * eben aneinanderstossen. A* ueber die Bereiche (Kosten Strecke x Wegkosten des Grobfelds), Wegpunkt je Bereich = Zelle mit dem meisten
 * Freiraum. */
static double rg_need(const bot_map *m) { return 4.5 + 0.5 * m->o_cell; } /* wie need_clear (bot_fine.c) */

static int rg_drive(const bot_map *m, int k, int l, double fordmax)
{
    double x, z;
    if (l >= bot_fine_nlay(m, k) || bot_fine_clr(m, l)[k] < rg_need(m)) return 0;
    if (m->valid & BOT_M_LAYERS) return 1;
    x = m->o_x0 + (k % m->ow + 0.5) * m->o_cell;
    z = m->o_z0 + (k / m->ow + 0.5) * m->o_cell;
    if ((m->valid & BOT_M_ZONE) && (x < m->zone_x0 || x > m->zone_x1 || z < m->zone_z0 || z > m->zone_z1)) return 0;
    if ((m->valid & BOT_M_WATER) && m->occ[k] != BOT_OCC_DECK && m->water_level - bot_ground(m, x, z) >= fordmax) return 0;
    return 1;
}

static int rg_ncell(const bot_map *m, int k) /* Grobfeld der Feinzelle (Mitte), -1 ausserhalb */
{
    int ci, cj;
    if (!bot_nav_cell(m, m->o_x0 + (k % m->ow + 0.5) * m->o_cell, m->o_z0 + (k / m->ow + 0.5) * m->o_cell, &ci, &cj)) return -1;
    return cj * m->nw + ci;
}

static void rg_build(bot_map *m)
{
    static const int DI[4] = { 1, -1, 0, 0 }, DJ[4] = { 0, 0, 1, -1 };
    int N = m->ow * m->oh, k, l, r, c, i, j, d, fail = 0;
    double fordmax = 0.0, need = rg_need(m);
    int32_t *q = m->nav_heap; /* Warteschlange je Bereich (nur bot_mission_init) */
    m->n_rg = m->n_rge = 0;
    m->rg_e0[0] = 0;
    for (c = 0; c < BOT_NAV_CLASSES; c++) fordmax = bmax(fordmax, m->cls_ford[c]);
    for (l = 0; l < 2; l++)
        for (k = 0; k < N; k++) m->rid[l][k] = BOT_NONE;
    if (!(m->valid & BOT_M_OCC) || N <= 0) return;
    /* 1) Bereiche: Flutfuellung je Grobfeld */
    for (k = 0; k < N && !fail; k++)
        for (l = 0; l < 2 && !fail; l++) {
            int qh = 0, qt = 0, cell, best = k, bl = l;
            double bc = -1.0, bd = 1e18, cx, cz;
            if (m->rid[l][k] != BOT_NONE || !rg_drive(m, k, l, fordmax) || (cell = rg_ncell(m, k)) < 0) continue;
            if (m->n_rg >= BOT_RG_MAX) { fail = 1; break; }
            r = m->n_rg++;
            cx = m->n_x0 + (cell % m->nw + 0.5) * m->n_cell;
            cz = m->n_z0 + (cell / m->nw + 0.5) * m->n_cell;
            m->rid[l][k] = (uint16_t)r;
            q[qt++] = k * 2 + l;
            while (qh < qt) {
                int e = q[qh++], ek = e >> 1, el = e & 1, ei = ek % m->ow, ej = ek / m->ow;
                double px = m->o_x0 + (ei + 0.5) * m->o_cell, pz = m->o_z0 + (ej + 0.5) * m->o_cell;
                double cl = bmin((double)bot_fine_clr(m, el)[ek], 2.0 * need), dd = (px - cx) * (px - cx) + (pz - cz) * (pz - cz);
                if (cl > bc || (cl == bc && dd < bd)) { bc = cl; bd = dd; best = ek; bl = el; }
                for (d = 0; d < 4; d++) {
                    int ni = ei + DI[d], nj = ej + DJ[d], n, nl;
                    if (ni < 0 || nj < 0 || ni >= m->ow || nj >= m->oh) continue;
                    n = nj * m->ow + ni;
                    nl = bot_fine_step(m, ek, el, n);
                    if (nl < 0 || m->rid[nl][n] != BOT_NONE || !rg_drive(m, n, nl, fordmax) || rg_ncell(m, n) != cell) continue;
                    if (qt >= BOT_NAV_MAX * BOT_NAV_MAX) continue;
                    m->rid[nl][n] = (uint16_t)r;
                    q[qt++] = n * 2 + nl;
                }
            }
            m->rg_p[r][0] = (int16_t)floor(m->o_x0 + (best % m->ow + 0.5) * m->o_cell + 0.5);
            m->rg_p[r][1] = (int16_t)floor(m->o_z0 + (best / m->ow + 0.5) * m->o_cell + 0.5);
            m->rg_l[r] = (uint8_t)bl;
            m->rg_cell[r] = (uint16_t)cell;
        }
    /* 2) Kanten je Bereich (in Bereichsfolge -> Kantenliste je Bereich zusammenhaengend): Zellen des Bereichs im Kasten seines Grobfelds */
    for (r = 0; r < m->n_rg && !fail; r++) {
        int cell = m->rg_cell[r], e0 = m->n_rge;
        double x0 = m->n_x0 + (cell % m->nw) * m->n_cell, z0 = m->n_z0 + (cell / m->nw) * m->n_cell;
        int i0 = (int)floor((x0 - m->o_x0) / m->o_cell) - 1, i1 = (int)floor((x0 + m->n_cell - m->o_x0) / m->o_cell) + 1;
        int j0 = (int)floor((z0 - m->o_z0) / m->o_cell) - 1, j1 = (int)floor((z0 + m->n_cell - m->o_z0) / m->o_cell) + 1;
        for (j = j0 < 0 ? 0 : j0; j <= j1 && j < m->oh; j++)
            for (i = i0 < 0 ? 0 : i0; i <= i1 && i < m->ow; i++)
                for (l = 0; l < 2; l++) {
                    k = j * m->ow + i;
                    if (m->rid[l][k] != r) continue;
                    for (d = 0; d < 4; d++) {
                        int ni = i + DI[d], nj = j + DJ[d], n, nl, rb, e;
                        if (ni < 0 || nj < 0 || ni >= m->ow || nj >= m->oh) continue;
                        n = nj * m->ow + ni;
                        nl = bot_fine_step(m, k, l, n);
                        if (nl < 0 || (rb = m->rid[nl][n]) == BOT_NONE || rb == r) continue;
                        for (e = e0; e < m->n_rge && m->rg_adj[e] != rb; e++) {}
                        if (e < m->n_rge) continue;
                        if (m->n_rge >= BOT_RG_EMAX) { fail = 1; break; }
                        m->rg_adj[m->n_rge++] = (uint16_t)rb;
                    }
                }
        m->rg_e0[r + 1] = m->n_rge;
    }
    if (fail) { /* zu viele Bereiche/Kanten: kein Bereichsgraph (Grobraster wie vor W698) */
        for (l = 0; l < 2; l++)
            for (k = 0; k < N; k++) m->rid[l][k] = BOT_NONE;
        m->n_rg = m->n_rge = 0;
    }
}

/* Bereich am Punkt (Lage l bevorzugt); sonst der naechste befahrbare in Ringen bis ring Zellen. BOT_NONE = keiner */
static int rg_at(const bot_map *m, double x, double z, int l, int ring)
{
    int ci = (int)floor((x - m->o_x0) / m->o_cell), cj = (int)floor((z - m->o_z0) / m->o_cell), r, di, dj, q, best = BOT_NONE, bd = 1 << 30;
    for (r = 0; r <= ring && best == BOT_NONE; r++)
        for (dj = -r; dj <= r; dj++)
            for (di = -r; di <= r; di++) {
                int ni = ci + di, nj = cj + dj, k;
                if ((di > -r && di < r && dj > -r && dj < r) || ni < 0 || nj < 0 || ni >= m->ow || nj >= m->oh) continue;
                k = nj * m->ow + ni;
                for (q = 0; q < 2; q++) {
                    int id = m->rid[q][k], dd = di * di + dj * dj + (q != l ? 1000 : 0);
                    if (id != BOT_NONE && dd < bd) { bd = dd; best = id; }
                }
            }
    return best;
}

static double rg_y(const bot_map *m, int r) /* Bodenhoehe am Wegpunkt des Bereichs */
{
    int i = (int)floor((m->rg_p[r][0] - m->o_x0) / m->o_cell), j = (int)floor((m->rg_p[r][1] - m->o_z0) / m->o_cell);
    if (i < 0 || j < 0 || i >= m->ow || j >= m->oh) return 0.0;
    return bot_fine_floor(m, j * m->ow + i, m->rg_l[r]);
}

static double rg_narrow(const bot_map *m, int r) /* Zuschlagfaktor fuer Enge: groesster Freiraum im Bereich (sein Wegpunkt) */
{
    int i = (int)floor((m->rg_p[r][0] - m->o_x0) / m->o_cell), j = (int)floor((m->rg_p[r][1] - m->o_z0) / m->o_cell);
    double cl = 30.0;
    if (i >= 0 && j >= 0 && i < m->ow && j < m->oh) cl = bmin(bot_fine_clr(m, m->rg_l[r])[j * m->ow + i], 30.0);
    return 1.0 + (30.0 - cl) * 2.0 / 30.0;
}

#define RG_NODES 3072
#define RG_HASH 8192
/* A* ueber den Bereichsgraphen zum Ziel (Lage gl); Wegpunkte (x, z) = vom Start aus der weiteste frei sichtbare Bereichs-Wegpunkt.
 * Knoten in einer kleinen Hash-Tabelle im Stapel (hoechstens RG_NODES; danach Teilweg zum zielnaechsten Bereich). 1 = Weg. */
static int rg_plan(bot_ctx *c, bot_vec3 goal, int gl)
{
    const bot_map *m = c->m;
    bot_state *s = c->s;
    const uint8_t *pass = m->gpass[c->me->mclass];
    uint16_t nrg[RG_NODES];
    float ng[RG_NODES];
    int16_t npar[RG_NODES], heap[RG_NODES], hidx[RG_HASH];
    float hf[RG_NODES];
    uint8_t nst[RG_NODES];
    int nn = 0, hn = 0, sr, gr, k, best = -1, cur, seq[64], ns = 0, fl, capped = 0;
    double besth = 1e18, gx, gz;
    bot_vec3 from;
    s->path_n = s->path_i = 0;
    s->path_rg = 1;
    s->path_part = 0;
    sr =rg_at(m, c->own->pos.x, c->own->pos.z, s->lay, 3);
    gr = rg_at(m, goal.x, goal.z, gl, 8);
    if (sr == BOT_NONE || gr == BOT_NONE) return 0;
    gx = m->rg_p[gr][0];
    gz = m->rg_p[gr][1];
    for (k = 0; k < RG_HASH; k++) hidx[k] = -1;
#define RG_H(r) (bot_hypot2(m->rg_p[r][0] - gx, m->rg_p[r][1] - gz))
    nrg[0] = (uint16_t)sr; ng[0] = 0.0f; npar[0] = -1; nst[0] = 1; nn = 1;
    hidx[(sr * 2654435761u) % RG_HASH] = 0;
    hf[0] = (float)RG_H(sr);
    heap[hn++] = 0;
    while (hn > 0) {
        int e, ra;
        double h;
        cur = heap[0];
        heap[0] = heap[--hn];
        hf[0] = hf[hn];
        { /* sift down (Schluessel f beim Einfuegen gespeichert) */
            int kk = 0;
            for (;;) {
                int a = 2 * kk + 1, b = a + 1, mn = kk;
                if (a < hn && hf[a] < hf[mn]) mn = a;
                if (b < hn && hf[b] < hf[mn]) mn = b;
                if (mn == kk) break;
                { int16_t t = heap[mn]; float tf = hf[mn]; heap[mn] = heap[kk]; hf[mn] = hf[kk]; heap[kk] = t; hf[kk] = tf; }
                kk = mn;
            }
        }
        if (nst[cur] == 2) continue;
        nst[cur] = 2;
        ra = nrg[cur];
        h = RG_H(ra);
        if (h < besth) { besth = h; best = cur; }
        if (ra == gr) { best = cur; break; }
        for (e = m->rg_e0[ra]; e < m->rg_e0[ra + 1]; e++) {
            int rb = m->rg_adj[e], hs, ni;
            double cost;
            if (pass[m->rg_cell[rb]] == 255) continue;
            /* Strecke x Gelaendekosten x Enge (Freiraum des Bereichs unter 30 m: bis + 200 %, wie der Feinplaner) */
            cost = bot_hypot2(m->rg_p[rb][0] - m->rg_p[ra][0], m->rg_p[rb][1] - m->rg_p[ra][1]) *
                   0.5 * (pass[m->rg_cell[ra]] + pass[m->rg_cell[rb]]) * rg_narrow(m, rb);
            cost += ng[cur];
            for (hs = (int)((rb * 2654435761u) % RG_HASH); hidx[hs] >= 0 && nrg[hidx[hs]] != rb; hs = (hs + 1) % RG_HASH) {}
            ni = hidx[hs];
            if (ni >= 0 && (nst[ni] == 2 || cost >= ng[ni])) continue;
            if (ni < 0) {
                if (nn >= RG_NODES) { capped = 1; continue; }
                ni = nn++;
                hidx[hs] = (int16_t)ni;
                nrg[ni] = (uint16_t)rb;
            }
            ng[ni] = (float)cost;
            npar[ni] = (int16_t)cur;
            nst[ni] = 1;
            if (hn >= RG_NODES) capped = 1;
            else { /* sift up (doppelte Eintraege erlaubt, veraltete werden beim Entnehmen uebersprungen) */
                int kk = hn++;
                heap[kk] = (int16_t)ni;
                hf[kk] = (float)(cost + RG_H(rb));
                while (kk > 0 && hf[(kk - 1) >> 1] > hf[kk]) {
                    int p = (kk - 1) >> 1;
                    int16_t t = heap[p]; float tf = hf[p];
                    heap[p] = heap[kk]; hf[p] = hf[kk]; heap[kk] = t; hf[kk] = tf;
                    kk = p;
                }
            }
        }
    }
#undef RG_H
    s->ctr.replans++;
    if (best < 0) return 0;
    /* Bereichsfolge vom Ziel rueckwaerts (Start zuletzt), hoechstens 64 vom Start aus */
    for (k = best; k >= 0; k = npar[k]) {
        if (ns < 64) seq[ns++] = k;
        else { memmove(seq, seq + 1, 63 * sizeof(int)); seq[63] = k; } /* zu lang: die startnahen behalten */
    }
    from = c->own->pos;
    fl = s->lay;
    k = ns - 1; /* seq[ns-1] = Start */
    while (k > 0 && s->path_n < BOT_PATH_MAX) {
        int far = k - 1, t;
        for (t = 0; t < k; t++) {
            bot_vec3 p;
            int r = nrg[seq[t]];
            p.x = m->rg_p[r][0]; p.z = m->rg_p[r][1]; p.y = rg_y(m, r);
            if (dist2d(from, p) < 400.0 && bot_fine_clear(m, fl, from, p, c->me->half_w)) { far = t; break; }
        }
        {
            int r = nrg[seq[far]];
            s->path[s->path_n][0] = m->rg_p[r][0];
            s->path[s->path_n][1] = m->rg_p[r][1];
            s->path_lay[s->path_n] = (int8_t)m->rg_l[r];
            s->path_n++;
            from.x = m->rg_p[r][0];
            from.z = m->rg_p[r][1];
            fl = m->rg_l[r];
        }
        k = far;
    }
    /* W698: Ziel unerreichbar (Graph ganz abgesucht, nicht an der Knotengrenze abgebrochen - Mission 11: Tueren bleiben zu, beide Seiten
     * in ihren Abschnitten): der Weg endet am zielnaechsten Bereich, dort warten statt gegen Tuer/Wand zu druecken (bot_nav_steer).
     * Steht der Bot schon in diesem Bereich, ist dessen Wegpunkt der Weg. */
    if (nrg[best] != gr && !capped) {
        s->path_part = 1;
        if (s->path_n == 0) {
            int r = nrg[best];
            s->path[0][0] = m->rg_p[r][0];
            s->path[0][1] = m->rg_p[r][1];
            s->path_lay[0] = (int8_t)m->rg_l[r];
            s->path_n = 1;
        }
    }
    return s->path_n > 0;
}

/* Wegpunkt k des Grobwegs (Bereichsgraph: gespeicherte Koordinate, sonst Grobfeld) */
static bot_vec3 path_pt(const bot_ctx *c, int k)
{
    bot_vec3 p;
    const bot_map *m = c->m;
    int i, j;
    if (!c->s->path_rg) return bot_nav_center(m, c->s->path[k][0], c->s->path[k][1]);
    p.x = c->s->path[k][0];
    p.z = c->s->path[k][1];
    i = (int)floor((p.x - m->o_x0) / m->o_cell);
    j = (int)floor((p.z - m->o_z0) / m->o_cell);
    p.y = i >= 0 && j >= 0 && i < m->ow && j < m->oh ? bot_fine_floor(m, j * m->ow + i, c->s->path_lay[k]) : bot_ground(m, p.x, p.z); /* W698 Ebene */
    return p;
}

/* W732 Route direkter (Grobraster, ohne Ebenen): der Grobweg verbindet Feldmitten (50-62 m) mit 45-Grad-Stufen; jeder Knick bremste ueber
 * corner_cap und der Bot fuhr Zickzack. Wie ein Fahrer: den entferntesten der naechsten Wegpunkte (bis 400 m) direkt ansteuern, wenn die
 * gerade Linie frei und nicht teurer ist (line_cheap). Alle 10 Ticks je Bot gestaffelt. Gilt fuer Grobfeld- und Bereichs-Wegpunkte (path_rg;
 * line_clear prueft dort das Feinraster). Ebenenkarten (Tunnel) nicht - dort kennen nur die Bereichs-Wegpunkte Tueren und Absaetze. */
static int line_cheap(const bot_ctx *c, bot_vec3 a, bot_vec3 b, int cmax);
static void path_cut(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_map *m = c->m;
    int k, best = -1, cmax = 1, ci, cj;
    /* Verhaltensbit BOT_F_PATHCUT (Rekrut nicht). Gleich nach einer Neuplanung (path_i wieder 0) sofort, sonst alle 10 Ticks */
    if (!(s->prof.feat & BOT_F_PATHCUT) || (m->valid & BOT_M_LAYERS) || s->path_i >= s->path_n || (((c->tick + s->platz) % 10) != 0 && s->path_tick != (int)c->tick)) return;
    /* nur auf der Anfahrt (kein Ziel oder weiter als 1,3 x Reichweite, wie der 5. Gang): Stellungs- und Gefechtsbewegung folgen dem Weg wie
     * bisher (W719/W723 darauf abgestimmt; Ersatzwelt S45/S47 kippten, als auch im Gefecht geschnitten wurde) */
    if (c->has_target && c->tdist <= 1.3 * bot_direct_rmax(c)) return;
    /* erst nach dem Ausruecken (200 m vom Startpunkt) und ohne Verbuendeten in 30 m: am Startplatz verkeilten sich Nachbarn, die beide zum selben
     * fernen Wegpunkt schnitten (Mission 0 Seite 0: B6/B7 56 s fest, w732e) - Ausparken und Feinplaner sind auf die Wegfolge abgestimmt */
    if (bot_hypot2(c->own->pos.x - s->run_x, c->own->pos.z - s->run_z) < 200.0) return;
    if (!(m->valid & (BOT_M_OCC | BOT_M_BUILDINGS))) return; /* "frei" nur mit bekanntem Hindernisbild (LoC: Raster immer; Ersatzwelt S2 blind) */
    {
        int j;
        for (j = 0; j < BOT_MAX_VT; j++)
            if (j != s->platz && bot_ally(c, j) && dist2d(c->own->pos, c->w->vt[j].pos) < 30.0) return;
    }
    /* Kandidaten: die naechsten Wegpunkte und zuletzt das Ziel selbst (k = path_n; nicht bei Teilweg zu einem unerreichbaren Ziel), bis 1000 m -
     * der Bereichsgraph fasst gerade Stuecke zusammen, seine Wegpunkte liegen oft 300-500 m auseinander */
    for (k = s->path_i; k <= s->path_n && k <= s->path_i + 8; k++) {
        bot_vec3 p = k < s->path_n ? path_pt(c, k) : s->path_goal;
        if (k == s->path_n && s->path_part) break;
        if (dist2d(c->own->pos, p) > 1000.0) break;
        if (bot_nav_cell(m, p.x, p.z, &ci, &cj) && m->gpass[c->me->mclass][cj * m->nw + ci] != 255)
            cmax = cmax > m->gpass[c->me->mclass][cj * m->nw + ci] ? cmax : m->gpass[c->me->mclass][cj * m->nw + ci];
        if (k > s->path_i && line_cheap(c, c->own->pos, p, cmax)) best = k;
    }
    if (best > s->path_i) { s->ctr.path_cut += (uint32_t)(best - s->path_i); s->path_i = best; }
}

/* ------------------------------------------------------------------ Laufzeit */
/* gelernter Hindernispunkt naeher als r am Punkt (x, z)? */
static int learned_near(const bot_state *s, double x, double z, double r)
{
    int k;
    for (k = 0; k < s->learn_n && k < BOT_LEARN_MAX; k++) {
        double dx = s->learn[k][0] - x, dz = s->learn[k][1] - z;
        if (dx * dx + dz * dz < r * r) return 1;
    }
    return 0;
}

/* Hindernispunkt merken (Ring ueber BOT_LEARN_MAX), nahe Punkte nicht doppelt. 1 = neu */
static int learn_point(bot_state *s, double x, double z)
{
    if (learned_near(s, x, z, 7.0)) return 0;
    s->learn[s->learn_w][0] = (int16_t)floor(x + 0.5);
    s->learn[s->learn_w][1] = (int16_t)floor(z + 0.5);
    s->learn_w = (s->learn_w + 1) % BOT_LEARN_MAX;
    if (s->learn_n < BOT_LEARN_MAX) s->learn_n++;
    return 1;
}

/* W690: nur statische Hindernisse lernen - steht dort ein VT (Sonde und Stillstand sehen auch VTs; Lauf X1av: am Startplatz
 * lernten die Bots ihre Nachbarn als Waende, danach fand der Planer keinen Weg mehr hinaus), ist der Punkt kein Hindernis */
static int learn_static(const bot_ctx *c, double x, double z)
{
    int i;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &c->w->vt[i];
        double dx, dz, rr;
        if (i == c->s->platz || !v->present || !v->alive) continue;
        dx = v->pos.x - x;
        dz = v->pos.z - z;
        rr = c->m->vcaps[v->type].radius + BOT_LEARN_R + 2.0;
        if (dx * dx + dz * dz < rr * rr) return 0;
    }
    return learn_point(c->s, x, z);
}

/* W663: gelernte Watttiefe dieses Bots (festgefahren im Wasser) - tiefere Stellen meiden */
int bot_ford_ok(const bot_ctx *c, double x, double z)
{
    const bot_map *m = c->m;
    if (c->s->ford_learn <= 0.0 || !(m->valid & BOT_M_WATER) || c->tick > c->s->ford_until) return 1;
    return m->water_level - bot_ground(m, x, z) < c->s->ford_learn;
}

static int cell_ok(const bot_ctx *c, int ci, int cj)
{
    bot_vec3 p;
    if (ci < 0 || cj < 0 || ci >= c->m->nw || cj >= c->m->nh) return 0;
    if (c->m->pass[c->me->mclass][cj * c->m->nw + ci] == 255) return 0;
    p = bot_nav_center(c->m, ci, cj);
    if (!bot_ford_ok(c, p.x, p.z)) return 0;
    if (c->s->learn_n == 0) return 1;
    return !learned_near(c->s, p.x, p.z, 10.0); /* nur Felder, deren Mitte selbst im Hindernis liegt */
}

/* Hindernis am Punkt: bekanntes Gebaeude oder gelernter Punkt */
static int obstacle(const bot_ctx *c, double x, double z, double r)
{
    if (bot_building_hit(c->m, x, z, r)) return 1;
    return learned_near(c->s, x, z, r + BOT_LEARN_R);
}

/* Gerade Strecke frei (Raster, gelernte Felder, Gebaeude mit Radius)? */
static int line_clear(const bot_ctx *c, bot_vec3 a, bot_vec3 b)
{
    if (c->m->n_rg > 0 && !bot_fine_clear(c->m, c->s->lay, a, b, c->me->half_w)) return 0; /* W698: Feinraster mit Ebenen (Tuer, Absatz) */
    double d = dist2d(a, b), step = c->m->n_cell * 0.4, t;
    int n = (int)(d / step) + 1, k, ci, cj;
    for (k = 1; k <= n; k++) {
        double x, z;
        t = (double)k / (double)n;
        x = a.x + (b.x - a.x) * t;
        z = a.z + (b.z - a.z) * t;
        if (!bot_nav_cell(c->m, x, z, &ci, &cj) || c->m->pass[c->me->mclass][cj * c->m->nw + ci] == 255) return 0;
        if (obstacle(c, x, z, c->me->radius + 2.0)) return 0;
    }
    return 1;
}

/* W732 Grobweg schneiden: gerade Linie a -> b frei (line_clear) und nirgends teurer als das, was A* fuer die geschnittenen Felder in Kauf
 * nahm (Wegkosten ohne Bebauungszuschlag gpass: Hang, Wasser) - sonst fuehrte die Abkuerzung durch Wasser oder steiles Gelaende, das der
 * Grobweg gerade mied (Wasser nur im 1.-3. Gang, LOC_BOT_AI §11.3) */
static int line_cheap(const bot_ctx *c, bot_vec3 a, bot_vec3 b, int cmax)
{
    const bot_map *m = c->m;
    double d = dist2d(a, b), step = m->n_cell * 0.4;
    int n = (int)(d / step) + 1, k, ci, cj;
    if (!line_clear(c, a, b)) return 0;
    for (k = 1; k <= n; k++) {
        double t = (double)k / (double)n;
        if (!bot_nav_cell(m, a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t, &ci, &cj)) return 0;
        if (m->gpass[c->me->mclass][cj * m->nw + ci] > cmax) return 0;
    }
    if ((m->valid & BOT_M_OCC) && m->o_cell > 0.0) { /* freier Korridor im Hindernisraster (halbe Breite + 6 m): in Basen, Gassen und an
                                                    * Felsen fuehrt weiter der Feinplaner - geschnitten nahe der Bebauung rueckte der Bot in
                                                    * Mission 0 langsamer aus (35 -> 46 s bis 200 m, fest 9 -> 11 s/Bot, w732d) */
        int no = (int)(d / m->o_cell) + 1;
        for (k = 0; k <= no; k++) {
            double t = (double)k / (double)no;
            if (bot_occ_max(m, a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t, c->me->half_w + 6.0) > 0) return 0;
        }
    }
    return 1;
}

static int octile(int di, int dj)
{
    di = di < 0 ? -di : di;
    dj = dj < 0 ? -dj : dj;
    return di > dj ? 14 * dj + 10 * (di - dj) : 14 * di + 10 * (dj - di);
}

/* A* im Fenster; Ergebnis als Wegpunkte im bot_state */
static void plan(bot_ctx *c, bot_vec3 goal)
{
    static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    const bot_map *m = c->m;
    bot_state *s = c->s;
    uint16_t g[WIN_N];
    int16_t par[WIN_N], heap[WIN_N], hpos[WIN_N];
    uint8_t st[WIN_N];
    int16_t cells[WIN_N][2];
    int si, sj, gi, gj, wi0, wj0, n = 0, k, best, besth, expanded = 0, ncell = 0;
    const uint8_t *pass = m->pass[c->me->mclass];
    s->path_n = s->path_i = 0;
    s->path_part = 0;
    s->path_goal = goal;
    s->path_tick = (int)c->tick;
    if (m->n_rg > 0) { rg_plan(c, goal, bot_fine_lay(m, goal.x, goal.z, goal.y)); return; } /* W698: Bereichsgraph */
    s->path_rg = 0;
    s->ctr.replans++;
    if (!bot_nav_cell(m, c->own->pos.x, c->own->pos.z, &si, &sj)) return;
    bot_nav_cell(m, goal.x, goal.z, &gi, &gj);
    gi = iclamp(gi, 0, m->nw - 1);
    gj = iclamp(gj, 0, m->nh - 1);
    wi0 = iclamp((si + gi) / 2 - WIN / 2, 0, m->nw > WIN ? m->nw - WIN : 0);
    wj0 = iclamp((sj + gj) / 2 - WIN / 2, 0, m->nh > WIN ? m->nh - WIN : 0);
    wi0 = iclamp(wi0, si - WIN + 2, si - 1 < 0 ? 0 : si - 1); /* Start sicher im Fenster */
    wj0 = iclamp(wj0, sj - WIN + 2, sj - 1 < 0 ? 0 : sj - 1);
    if (wi0 < 0) wi0 = 0;
    if (wj0 < 0) wj0 = 0;
    gi = iclamp(gi, wi0, wi0 + WIN - 1);
    gj = iclamp(gj, wj0, wj0 + WIN - 1);
    memset(st, 0, sizeof(st));
    {
        int l = (sj - wj0) * WIN + (si - wi0);
        g[l] = 0;
        par[l] = -1;
        st[l] = 1;
        heap[0] = (int16_t)l;
        hpos[l] = 0;
        n = 1;
    }
    best = (sj - wj0) * WIN + (si - wi0);
    besth = octile(gi - si, gj - sj);
    while (n > 0 && expanded < ASTAR_MAX) {
        int cur = heap[0], ci = cur % WIN + wi0, cj = cur / WIN + wj0, h;
        /* pop */
        heap[0] = heap[--n];
        if (n > 0) {
            int kk = 0;
            hpos[heap[0]] = 0;
            for (;;) {
                int l = 2 * kk + 1, r = l + 1, b = kk;
                int fb, fl, fr;
                fb = g[heap[b]] + octile(gi - (heap[b] % WIN + wi0), gj - (heap[b] / WIN + wj0));
                if (l < n) { fl = g[heap[l]] + octile(gi - (heap[l] % WIN + wi0), gj - (heap[l] / WIN + wj0)); if (fl < fb) { b = l; fb = fl; } }
                if (r < n) { fr = g[heap[r]] + octile(gi - (heap[r] % WIN + wi0), gj - (heap[r] / WIN + wj0)); if (fr < fb) b = r; }
                if (b == kk) break;
                { int16_t t = heap[b]; heap[b] = heap[kk]; heap[kk] = t; }
                hpos[heap[b]] = (int16_t)b;
                hpos[heap[kk]] = (int16_t)kk;
                kk = b;
            }
        }
        st[cur] = 2;
        expanded++;
        h = octile(gi - ci, gj - cj);
        if (h < besth) { besth = h; best = cur; }
        if (ci == gi && cj == gj) { best = cur; break; }
        for (k = 0; k < 8; k++) {
            int ni = ci + DX[k], nj = cj + DZ[k], l, cost;
            if (ni < wi0 || nj < wj0 || ni >= wi0 + WIN || nj >= wj0 + WIN) continue;
            if (!cell_ok(c, ni, nj)) continue;
            if (k >= 4 && (!cell_ok(c, ni, cj) || !cell_ok(c, ci, nj))) continue;
            l = (nj - wj0) * WIN + (ni - wi0);
            if (st[l] == 2) continue;
            cost = g[cur] + (k < 4 ? 10 : 14) * (pass[cj * m->nw + ci] + pass[nj * m->nw + ni]) / 2;
            if (cost > 65000) cost = 65000;
            if (st[l] == 0 || cost < g[l]) {
                int kk, f;
                g[l] = (uint16_t)cost;
                par[l] = (int16_t)cur;
                if (st[l] == 0) { st[l] = 1; heap[n] = (int16_t)l; hpos[l] = (int16_t)n; n++; }
                kk = hpos[l];
                f = cost + octile(gi - ni, gj - nj);
                while (kk > 0) {
                    int p = (kk - 1) >> 1;
                    int fp = g[heap[p]] + octile(gi - (heap[p] % WIN + wi0), gj - (heap[p] / WIN + wj0));
                    if (fp <= f) break;
                    { int16_t t = heap[p]; heap[p] = heap[kk]; heap[kk] = t; }
                    hpos[heap[p]] = (int16_t)p;
                    hpos[heap[kk]] = (int16_t)kk;
                    kk = p;
                }
            }
        }
    }
    /* Zellfolge rueckwaerts */
    for (k = best; k >= 0 && ncell < WIN_N; k = par[k]) {
        cells[ncell][0] = (int16_t)(k % WIN + wi0);
        cells[ncell][1] = (int16_t)(k / WIN + wj0);
        ncell++;
        if (par[k] < 0) break;
    }
    /* Wegpunkte: vom Start aus der weiteste frei erreichbare Rasterpunkt */
    {
        bot_vec3 from = c->own->pos;
        int idx = ncell - 1; /* cells[ncell-1] = Start */
        while (idx > 0 && s->path_n < BOT_PATH_MAX) {
            int far = idx - 1, t;
            for (t = 0; t < idx; t++) {
                bot_vec3 p = bot_nav_center(m, cells[t][0], cells[t][1]);
                if (line_clear(c, from, p)) { far = t; break; }
            }
            s->path[s->path_n][0] = cells[far][0];
            s->path[s->path_n][1] = cells[far][1];
            s->path_n++;
            from = bot_nav_center(m, cells[far][0], cells[far][1]);
            idx = far;
        }
    }
}

/* Lokales Ausweichen: Fuehler entlang der Wunschrichtung gegen Gebaeude, Raster, Verbuendete, Sonde */
static double avoid(bot_ctx *c, double heading)
{
    static const double OFF[7] = { 0.0, 0.35, 0.7, 1.05, 1.5, 2.1, 2.8 };
    /* W696: Reihenfolge der Versuche (Versatzstufe, Seite: +1 = bevorzugte Seite). Ohne gewaehlte Seite abwechselnd; mit gewaehlter
     * Seite erst diese bis 1,5 rad, dann die andere - vorher gewann die Gegenseite schon bei 0,35 rad, die Seite wechselte, und der VT
     * (Drehrate 0,15-0,3 rad/s) drehte 5-7 s im Stand zur anderen Seite, fuhr an, prallte, setzte zurueck (W697 "Wenden", Lauf M5a) */
    static const signed char ALT[13][2] = { {0, 1}, {1, 1}, {1, -1}, {2, 1}, {2, -1}, {3, 1}, {3, -1}, {4, 1}, {4, -1}, {5, 1}, {5, -1}, {6, 1}, {6, -1} };
    static const signed char STICK[13][2] = { {0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {1, -1}, {2, -1}, {3, -1}, {4, -1}, {5, 1}, {5, -1}, {6, 1}, {6, -1} };
    const bot_map *m = c->m;
    bot_state *s = c->s;
    const signed char (*seq)[2] = s->avoid_side ? STICK : ALT;
    int k, f, i, side = s->avoid_side ? s->avoid_side : 1, direct_vt = 0, why = 0;
    double r = c->fine ? 3.0 : c->me->radius + 3.0, best_free = -1.0, best_h = heading;
    for (k = 0; k < 13; k++) {
        double sgn = (double)(seq[k][1] * side);
        double off = OFF[seq[k][0]];
        double h = heading + off * sgn;
        double hx = bot_sin(h), hz = bot_cos(h), step = c->fine ? 8.0 : 14.0, free_d = 3.0 * step;
        int ok = 1;
        /* W696: im Feinplaner (Gassen) Sonden 8/16/24 m statt 14/28/42 m - in einer 40-m-Gasse traf schon 0,35 rad neben dem Kurs bei 42 m
         * die Wand, frei blieb nur ein weiter Bogen: Wenden im Stand (W697 "Wenden", S33). Den Weg selbst kennt der Feinplaner. */
        for (f = 1; f <= 3 && ok; f++) {
            double d = step * f, x = c->own->pos.x + hx * d, z = c->own->pos.z + hz * d;
            /* W698: Ebenenkarten im Feinplaner - Waende/Absaetze kennt nur das Feinraster je Lage (occ ist lagenblind, Absaetze fehlen); hier
             * nur gelernte Punkte und VTs (S36: Sonde sah den Fels neben dem Knick, Ausweichen drehte den VT zurueck) */
            int st = c->fine && (m->valid & BOT_M_LAYERS) ? learned_near(s, x, z, r + BOT_LEARN_R) : obstacle(c, x, z, r);
            int np = !c->fine && !bot_nav_passable(m, c->me->mclass, x, z), nf = !bot_ford_ok(c, x, z);
            if (st || np || nf) { ok = 0; free_d = d - step; if (k == 0) why |= (st ? 1 : 0) | (np ? 2 : 0) | (nf ? 4 : 0); }
        }
        /* Hindernissonde (links -0,6 / vorn / rechts +0,6 rad), wenn die Gebaeude nicht bekannt sind */
        if (ok && (c->w->valid & BOT_W_OWN_PROBE) && !(m->valid & (BOT_M_BUILDINGS | BOT_M_OCC))) { /* W663: mit Raster nicht */
            double rel = bot_wrap(h - c->own->hull_yaw);
            int pi = rel < -0.3 ? 0 : (rel > 0.3 ? 2 : 1);
            if (fabs(rel) < 0.9 && c->own->probe[pi] < 25.0) { ok = 0; free_d = c->own->probe[pi] - 14.0; if (k == 0) why |= 8; }
        }
        for (i = 0; i < BOT_MAX_VT && ok; i++) {
            const bot_vt *v = &c->w->vt[i];
            double dx, dz, along, cross;
            if (i == s->platz || i == c->convoy || !v->present || !v->alive) continue; /* W663: Kolonne - Abstand ueber das Tempo */
            dx = v->pos.x - c->own->pos.x;
            dz = v->pos.z - c->own->pos.z;
            /* W690: wer schon mit mir ineinander steht (Startplatz), ist mit Lenken nicht zu umfahren - sonst ist jede Richtung
             * "belegt" und die Wahl beliebig; die Reihenfolge regelt das Ausparken */
            if (dx * dx + dz * dz < 0.81 * (c->me->radius + c->m->vcaps[v->type].radius) * (c->me->radius + c->m->vcaps[v->type].radius))
                continue;
            along = dx * hx + dz * hz;
            cross = fabs(dx * hz - dz * hx);
            if (along > 0.0 && along < 30.0 && cross < 2.0 * c->me->radius + 2.0) { ok = 0; free_d = along; if (k == 0) direct_vt = 1, why |= 16; }
        }
        if (ok) {
            /* W696: nur ein Verbuendeter/VT versperrt den direkten Kurs und frei waere erst ein weiter Bogen (> 0,7 rad): kurz warten (der
             * andere faehrt meist weiter), statt im Stand weit herumzudrehen - hoechstens 3 s, bis der direkte Kurs wieder frei war */
            if (direct_vt && off > 0.75 && s->avoid_hold < 60 && !s->unstuck_phase) {
                s->avoid_hold++;
                c->avoid_hold = 1;
                return heading;
            }
            if (k == 0) s->avoid_hold = 0;
            s->dbg_av = why * 100 + k; /* W891 DIAG */
            if (k > 0) { s->avoid_side = sgn > 0.0 ? 1 : -1; s->avoid_until = (int)c->tick + 60; } /* W663: 20 -> 40 Ticks, W696: 60 */
            return h;
        }
        if (free_d > best_free) { best_free = free_d; best_h = h; }
    }
    /* keine Richtung frei: die mit dem meisten Platz */
    s->dbg_av = why * 100 + 99; /* W891 DIAG */
    return best_h;
}

/* W734: Tempo der Nachbarn aus ihrer Ortsaenderung ueber 0,5-1 s (Schnappschuss aller VTs alle 10 Ticks) statt aus vel je Tick. Die
 * ineinander geschobenen Nachbarn am Startplatz zittern (W732 26.2: vel springt je Tick); die Regeln "Vordermann faehrt heraus: folgen"
 * und "kleinerer Platz faehrt: warten" werteten das als Bewegung bzw. kippten je Tick zwischen frei und versperrt (Spur TA2: der Wartezaehler
 * "vorn und hinten versperrt" begann bei jedem kurzen Freiwerden neu, Kolonne Mission 2 bis 33 s Stand je VT). */
static void park_snap(bot_ctx *c)
{
    bot_state *s = c->s;
    int i;
    if (s->pk_t1 >= 0 && c->tick >= s->pk_t1 && c->tick - s->pk_t1 < 10) return;
    for (i = 0; i < BOT_MAX_VT; i++) {
        s->pk_p0[i][0] = s->pk_p1[i][0];
        s->pk_p0[i][1] = s->pk_p1[i][1];
        s->pk_p1[i][0] = c->w->vt[i].pos.x;
        s->pk_p1[i][1] = c->w->vt[i].pos.z;
    }
    s->pk_t0 = c->tick >= s->pk_t1 ? s->pk_t1 : -1;
    s->pk_t1 = (int)c->tick;
}

/* Tempo des VT i laengs (hx, hz) bzw. Betrag (hx = hz = 0); ohne frischen Schnappschuss (< 10 oder > 40 Ticks alt) wie bisher aus vel */
static double ally_v(const bot_ctx *c, int i, double hx, double hz)
{
    const bot_state *s = c->s;
    const bot_vt *v = &c->w->vt[i];
    double dt, dx, dz;
    if (s->pk_t0 < 0 || c->tick - s->pk_t0 < 10 || c->tick - s->pk_t0 > 40) {
        dx = v->vel.x;
        dz = v->vel.z;
    } else {
        dt = (double)(c->tick - s->pk_t0) * BOT_TICK_S;
        dx = (v->pos.x - s->pk_p0[i][0]) / dt;
        dz = (v->pos.z - s->pk_p0[i][1]) / dt;
    }
    return (hx == 0.0 && hz == 0.0) ? bot_hypot2(dx, dz) : dx * hx + dz * hz;
}

/* W663 Kolonne: Verbuendeter vor mir in meiner Fahrspur (< 40 m voraus, quer < Spurbreite) - beim Ausruecken (60 s) und
 * im Feinplaner (Gassen). Am engen Startplatz (Karte 2: Kolonne in einer Gasse, Reihe vor einer Halle) blockierten sich
 * die VTs beim gleichzeitigen Wenden und seitlichen Vorbeidruecken. Faehrt er in meiner Richtung weg: folgen mit ~18 m
 * Abstand (nicht ueberholen); steht er: warten - bei gegenseitiger Sperre (ich stehe vor seinem Bug) faehrt der kleinere
 * Platz; hoechstens 6 s je Halt, danach normal ausweichen. Rueckgabe 0 frei, 1 folgen (*cap = Hoechsttempo), 2 warten. */
static int convoy(bot_ctx *c, double h, double *cap, double *near_d)
{
    bot_state *s = c->s;
    const bot_vt *v;
    double hx = bot_sin(h), hz = bot_cos(h), lane = 2.0 * bmin(c->me->radius, 4.5) + 3.0, best = 40.0, va, dx, dz;
    int i, who = -1;
    *near_d = 1e9;
    for (i = 0; i < BOT_MAX_VT; i++) {
        double along, cross, d;
        if (!bot_ally(c, i)) continue;
        v = &c->w->vt[i];
        dx = v->pos.x - c->own->pos.x;
        dz = v->pos.z - c->own->pos.z;
        d = bot_hypot2(dx, dz);
        if (d < *near_d) *near_d = d;
        along = dx * hx + dz * hz;
        cross = fabs(dx * hz - dz * hx);
        if (along > 0.0 && along < best && cross < lane) { best = along; who = i; }
    }
    if (who < 0 || (!c->fine && c->tick - s->run_since > 1200)) {
        s->yield_since = -1;
        if (*near_d > 60.0) s->yield_sum = 0; /* W696: Pulk aufgeloest - Wartebudget wieder voll */
        return 0;
    }
    v = &c->w->vt[who];
    va = v->vel.x * hx + v->vel.z * hz;
    if (va > 1.5) { /* faehrt in meiner Richtung weg */
        c->convoy = who;
        s->yield_since = -1;
        s->yield_sum = 0; /* die Kolonne rollt */
        *cap = bmax(0.0, va + 0.25 * (best - 18.0));
        return 1;
    }
    /* W696 Vorfahrt nach Platz auch fuer Stehende: der kleinere Platz wartet nie auf einen stehenden groesseren, sondern faehrt um ihn
     * herum (avoid); nur der groessere wartet. Vorher wartete der kleinere, wenn er nicht vor dem Bug des anderen stand - beide warteten
     * aufeinander (Spur T2: Seite 1 vom gemeinsamen Startpunkt, Platz 1 stand 4 s mit "Vorfahrt", danach Ausweichseite pendelnd) */
    if (s->platz < who) { s->yield_since = -1; return 0; }
    /* W696: warten erst kurz vor ihm (sonst heranfahren, avoid umfaehrt) und hoechstens 6 s insgesamt, bis die Kolonne rollt oder der
     * Pulk sich aufloest - vorher 6 s je Halt: hinter einem selbst wendenden/wartenden Vordermann reihten sich die Halte (Spur T5d: Platz 4
     * stand 4 x 3-8 s mit "Vorfahrt", Ausruecken 67 s) */
    if (best > c->me->radius + c->m->vcaps[v->type].radius + 14.0 || s->yield_sum >= 120) { s->yield_since = -1; return 0; }
    if (s->yield_since < 0) s->yield_since = (int)c->tick;
    s->yield_sum++;
    return 2;
}

/* W690 Ausparken. Seite 1 startet mit allen fuenf VTs auf einem Punkt (x ~4557, z 9148, ineinander), Seite 0 in einer Reihe mit
 * 15 m Abstand - bei ~6-7 m Rumpf-Halbbreite beruehren sich die Nachbarn (Strahl-DIAG F1: VT in 0-1 m). Wer sofort zum Ziel
 * drehte, verkeilte sich (Laeufe X1av/L2: Ausruecken 120-150 s, ein Bot nie; Spur F2: Weg durch den Pulk, Warten, Ausweichseite
 * pendelt). Wie ein Mensch: in den ersten 30 s nach dem (Neu-)Start, solange ein Verbuendeter beruehrt, erst geradeaus heraus
 * (Startrichtung zeigt aus der Basis), bis ~2 x Radius + 16 m vom Startpunkt; wer mit einem kleineren Platz ineinander steht,
 * wartet auf ihn (hoechstens 15 s); einem fahrenden Vordermann folgt man in der Spur. Vorwaerts versperrt (Gebaeude, stehender
 * Verbuendeter): zurueck; beides versperrt: normal fahren. 1 = Fahrbefehl gesetzt. */
static int park_lane(bot_ctx *c, int dir, double *cap, int *col)
{
    double r = c->me->radius, hx = bot_sin(c->own->hull_yaw) * dir, hz = bot_cos(c->own->hull_yaw) * dir;
    int i;
    *cap = 1e9;
    *col = 0;
    if (bot_building_hit(c->m, c->own->pos.x + hx * (2.0 * r + 8.0), c->own->pos.z + hz * (2.0 * r + 8.0), r)) return 0;
    if (!bot_nav_passable(c->m, c->me->mclass, c->own->pos.x + hx * (2.0 * r + 8.0), c->own->pos.z + hz * (2.0 * r + 8.0))) return 0;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v;
        double dx, dz, along, ro, va;
        if (!bot_ally(c, i)) continue;
        v = &c->w->vt[i];
        ro = c->m->vcaps[v->type].radius;
        dx = v->pos.x - c->own->pos.x;
        dz = v->pos.z - c->own->pos.z;
        if (dx * dx + dz * dz < 0.81 * (r + ro) * (r + ro)) continue; /* ineinander: nicht zu umfahren, Reihenfolge per Warten */
        along = dx * hx + dz * hz;
        if (along <= 0.0 || along > 2.0 * r + 12.0 || fabs(dx * hz - dz * hx) > r + ro + 1.0) continue;
        va = ally_v(c, i, hx, hz); /* W734: Ortsaenderung statt vel je Tick */
        if (va < 1.5) { /* steht in meiner Spur. W734: Vordermann einer Kolonne (fast in einer Linie: quer < halbe Summe der Radien, gleiche
                         * Blickrichtung +-60 Grad, ich will vorwaerts) - er faehrt zuerst heraus; nicht rueckwaerts in die Kolonne ausweichen (Spur
                         * TA2: die hinteren VTs setzten zurueck, standen dann vorn und hinten versperrt, Kolonne Mission 2 bis 74 s bis 200 m). Ein
                         * schraeg versetzter Nachbar (Reihe, Hof S32: 15 m quer) ist keine Kolonne - dort ist Zuruecksetzen richtig */
            *col = dir > 0 && fabs(dx * hz - dz * hx) < 0.5 * (r + ro) && fabs(bot_wrap(v->hull_yaw - c->own->hull_yaw)) < 1.05;
            return 0;
        }
        *cap = bmin(*cap, bmax(0.0, va + 0.25 * (along - (r + ro + 6.0)))); /* faehrt vor mir heraus: folgen */
    }
    return 1;
}

static int park_out(bot_ctx *c, double h_goal)
{
    bot_state *s = c->s;
    double r = c->me->radius, rel, cap;
    int i, lower = 0, lower_mv = 0, k, side_touch = 0, crowd = 0, col = 0, cl;
    s->dbg_park = 0; /* W734 DIAG */
    /* W696: Gedraenge = Verbuendeter naeher als r + ro + 8 m (die Rumpfboxen sind laenger als der Bot-Radius - Strahl-DIAG T2b: 1-3 m
     * Luecke bei 16 m Mittenabstand); gilt in den ersten 40 s und bis 60 m vom Startpunkt */
    if (c->tick - s->run_since > 800 || bot_hypot2(c->own->pos.x - s->run_x, c->own->pos.z - s->run_z) > 60.0) {
        s->park_since = -1;
        s->park_dir = 0;
        s->park_wsum = 0;
        return 0;
    }
    park_snap(c); /* W734 */
    for (i = 0; i < BOT_MAX_VT; i++) {
        double d, ro;
        if (!bot_ally(c, i)) continue;
        d = dist2d(c->own->pos, c->w->vt[i].pos);
        ro = c->m->vcaps[c->w->vt[i].type].radius;
        if (d < 0.9 * (r + ro) && i < s->platz) {
            lower = 1;
            if (ally_v(c, i, 0.0, 0.0) > 1.0) lower_mv = 1; /* W734: Ortsaenderung statt vel je Tick */
        }
        if (d >= 0.9 * (r + ro) && d < r + ro + 5.0) side_touch = 1; /* W696: Nachbar neben dem Rumpf (Reihe 15 m: 2-4 m Luecke) */
        if (d < r + ro + (s->park_since >= 0 ? 12.0 : 8.0)) crowd = 1; /* Hysterese: einmal im Gedraenge, erst bei +12 m frei */
    }
    if (!crowd) { s->park_since = -1; s->park_block = -1; s->park_dir = 0; s->park_wsum = 0; return 0; } /* frei: normal fahren */
    if (s->park_since < 0) { s->park_since = (int)c->tick; s->park_block = -1; }
    /* W734: Wartebudget je Gedraenge (Summe aller Warte-Ticks, 10 s) - danach normal fahren (Ausweichen um den Stehenden). Vorher begann der
     * 10-s-Zaehler "vorn und hinten versperrt" bei jedem Tick mit freier Spur neu */
    if (s->park_wsum >= BOT_PARK_WAIT_MAX) { s->dbg_park = 5; return 0; }
    /* warten, bis der kleinere Platz heraus ist - W696: nur solange er faehrt (hoechstens 15 s), sonst nur 3 s. Die VTs starten gestaffelt
     * (Spur TA: Seite 1 bei Tick 700/760/820); Platz 1 wartete 15 s regungslos auf einen noch stehenden Nachbarn */
    if (lower && c->tick - s->park_since < (lower_mv ? 300 : 60)) {
        c->want_speed = 0.0;
        c->want_heading = c->own->hull_yaw;
        c->want_face = 99.0;
        c->nav_active = 0;
        s->ctr.park_wait++;
        if (!lower_mv) s->park_wsum++; /* W734: Warten auf einen fahrenden kleineren Platz zaehlt nicht ins Budget (er macht Platz) */
        s->dbg_park = 1;
        return 1;
    }
    rel = bot_wrap(h_goal - c->own->hull_yaw);
    for (k = 0; k < 2; k++) {
        /* W698: gewaehlte Richtung behalten, solange sie frei ist - sonst pendelte der VT vor einer Wand (Tuer zu, S37): vorn 17 m
         * versperrt -> zurueck, ein paar Meter weiter vorn frei -> vor, ... (28 s) */
        int dir = (s->park_dir < 0) != (k == 1) ? -1 : 1;
        if (!park_lane(c, dir, &cap, &cl)) {
            if (cl) { col = 1; break; } /* W734: Vordermann der Kolonne steht - warten (Budget), nicht zurueck */
            continue;
        }
        s->park_dir = dir;
        /* W696: neben einem Nachbarn ohne Lenken - schon 0,15 rad ergaben bei der kleinen Drehrate Vollausschlag, der Rumpf schrammte am
         * Nachbarn (Spur T7b: Seite 0 in der Reihe 8 s mit 0,3-1,5 m/s) */
        c->want_heading = c->own->hull_yaw + (dir > 0 && !side_touch ? bclamp(rel, -0.15, 0.15) : 0.0);
        c->want_speed = dir * bmin((dir > 0 ? 0.45 : 0.35) * c->me->v_max, cap);
        c->want_face = 99.0;
        s->ctr.park_out++;
        s->park_block = -1;
        s->dbg_park = dir > 0 ? 2 : 3;
        return 1;
    }
    /* W696: vorn und hinten versperrt (bzw. W734: Vordermann der Kolonne steht) - stehen, nicht drehen (der drehende Rumpf stoesst im Gedraenge
     * an, Spur T2b: Platz 1 eingekeilt zwischen VTs und Hauswand, drehte im Feinplaner hin und her); wer frei ist, faehrt zuerst. Grenze: Budget. */
    if (s->park_block < 0) s->park_block = (int)c->tick;
    c->want_speed = 0.0;
    c->want_heading = c->own->hull_yaw;
    c->want_face = 99.0;
    c->nav_active = 0; /* Warten ist begrenzt (Budget) - nicht als Festfahren werten */
    s->ctr.park_wait++;
    s->park_wsum++;
    s->dbg_park = col ? 6 : 4;
    return 1;
}

/* W698: Wegfolge ab der eigenen Lage (hoechstens nmax Punkte, je mindestens 5 m Abstand): Feinwegpunkte, Feinziel, danach der Grobweg
 * und das Ziel - das Feinziel ist oft ein Grobwegpunkt am Knick, der Feinweg endet dort, die Kurve dahinter kennt nur der Grobweg (S34) */
static int path_pts(const bot_ctx *c, bot_vec3 *pt, int nmax)
{
    const bot_state *s = c->s;
    int n = 0, k;
    pt[n++] = c->own->pos;
    for (k = c->fine ? s->fine_i : s->fine_n; k <= s->fine_n + s->path_n - s->path_i && n < nmax; k++) {
        bot_vec3 p;
        if (k < s->fine_n) { p.x = s->fine_wp[k][0]; p.z = s->fine_wp[k][1]; p.y = s->fine_wy[k]; }
        else if (k == s->fine_n) { if (!c->fine) continue; p = s->fine_tgt; }
        else p = path_pt(c, s->path_i + k - s->fine_n - 1);
        if (dist2d(pt[n - 1], p) > 5.0) pt[n++] = p;
    }
    if (n < nmax && dist2d(pt[n - 1], s->path_goal) > 5.0) pt[n++] = s->path_goal;
    return n;
}

/* W698 Kurvenfahrt (Hindernisraster): Hoechsttempo aus Drehrate und Platz, wie ein Fahrer vor einem Knick.
 *  1) Kurswechsel im Lauf (bis 90 Grad): der Bogen (Radius v / Drehrate) muss vor die naechste Wand passen - sonst langsamer bzw. im
 *     Stand drehen; mehr als 90 Grad immer im Stand.
 *  2) Knicke voraus (Wegfolge path_pts; dicht folgende Knicke gleicher Richtung als eine Kurve): Bogenradius, mit dem ein VT der halben
 *     Breite hw die Innenecke eines Gangs der Breite W beim Richtungswechsel th freihaelt, R = (W/2 - hw cos(th/2)) / (1 - cos(th/2))
 *     (90 Grad, 20 m: ~25 m), Kurventempo 0,8 x Drehrate x R, davor auf der Wegstrecke mit ~1,5 m/s^2 heruntergebremst. Vorher fuhren die
 *     Bots mit voller Fahrt (VT 41-59 m/s, Drehrate 0,15-0,3 rad/s) in 20-m-Tunnelknicke, prallten, setzten zurueck und wendeten
 *     (W697 e17: Wand 899, Wenden 1511 Ereignisse; S34 ~80 s am Knick). */
static double turn_om(const bot_ctx *c) /* Drehrate des Rumpfs (rad/s) nach Profil */
{
    return bmax(c->me->turn_rate * c->m->vm.turn_full * bclamp(c->s->prof.turn_frac, 0.1, 1.0), 0.03);
}

/* Knick an pt[k]: Richtungswechsel th (dicht folgende Knicke < 40 m gleicher Richtung zusammen - Grobwegpunkte teilen einen 90-Grad-Knick
 * oft in 2 x 45 Grad; *ke = letzter beteiligter Punkt) und Kurventempo 0,8 x Drehrate x R (R aus Gangbreite, s. oben), mindestens 1,5 */
static double knick_v(const bot_ctx *c, const bot_vec3 *pt, int n, int k, int *ke, double *th_out)
{
    double th = bot_wrap(bearing(pt[k], pt[k + 1]) - bearing(pt[k - 1], pt[k])), hw = c->me->half_w, ch, w2, r;
    int k0 = k;
    while (k + 2 < n && dist2d(pt[k], pt[k + 1]) < 40.0) {
        double t2 = bot_wrap(bearing(pt[k + 1], pt[k + 2]) - bearing(pt[k], pt[k + 1]));
        if (t2 * th < 0.0 && fabs(t2) > 0.2) break;
        th += t2;
        k++;
    }
    *ke = k;
    *th_out = th = fabs(th);
    ch = bot_cos(bmin(th, 3.0) * 0.5);
    w2 = bmax(bot_fine_room(c->m, c->s->lay, pt[k0].x, pt[k0].z, 10.0) - 2.5, hw + 1.0); /* Zellmitte -> Hinderniszelle ~ halbe Gangbreite + 2,5 m */
    /* W732: Radius bis 2000 m (vorher 400): auf offener Strecke (Freiraum bis 250 m) begrenzte die 400-m-Kappe jeden Knick ab 0,2 rad ueber das
     * Gleichgewicht (Hebel 0,22 ab 20 m/s) auf ~20 m/s - auch Grobweg-Stufen, die ein Fahrer im weiten Bogen nimmt. Gaenge/Tunnel: R aus der Breite */
    r = bclamp((w2 - hw * ch) / bmax(1.0 - ch, 0.02), 3.0, 2000.0);
    return bmax(bot_bal_speed(&c->m->vm, turn_om(c) * r * 0.8), 1.5); /* W702: bei Fahrt nur L(v) des Hebels (Gleichgewicht) */
}

/* W814 Bogen auf der Anfahrt (Merkmal BOT_F_MARCHARC, LOC_BOT_AI §45): Blickweite nach freiem Raum fuer den Bogen in corner_cap und im Fahrer. Bisher
 * fest 150 m - auf offener Strecke ist das selbst die Kappe (Spur W814, Godlike, Anfahrt mit Ziel > 500 m: 276 von 391 Kurven-Ticks lagen genau auf
 * dem Kurventempo mit f = 150 m). Nur auf der Anfahrt (kein Ziel bzw. weiter als 1,3 x Reichweite der Direktwaffen, wie 5. Gang und Wegschneiden),
 * nicht im Feinplaner (Bebauung), nicht auf Ebenenkarten. Stufe: Ass/Godlike 400 m, Veteran 250 m, Rekrut 150 m (wie bisher). */
double bot_arc_look(const bot_ctx *c)
{
    const bot_profile *p = &c->s->prof;
    if (!(p->feat & BOT_F_MARCHARC) || p->model < 1 || c->fine || (c->m->valid & BOT_M_LAYERS) || !(c->m->valid & BOT_M_OCC)) return 150.0;
    if (c->has_target && c->tdist <= 1.3 * bot_direct_rmax(c)) return 150.0;
    return p->model >= 2 ? 400.0 : 250.0;
}

static double corner_cap(const bot_ctx *c, double h, const bot_vec3 *pt, int n)
{
    const bot_map *m = c->m;
    double om = turn_om(c), hw = c->me->half_w;
    double cap = 1e9, e = fabs(bot_wrap(h - c->own->hull_yaw)), sacc = 0.0;
    int k;
    if (e > 1.5708) return 0.0; /* mehr als 90 Grad: im Stand drehen (ein Wendebogen passt in Gaenge/Hoefe kaum, S32) */
    if (e > 0.1) { /* Bogen um e: vorwaerts R sin(e) muss vor die naechste Wand passen */
        double f = bot_fine_free(m, c->s->lay, c->own->pos.x, c->own->pos.z, c->own->hull_yaw, bot_arc_look(c), hw + 1.0); /* 1 m Abstand wie bot_fine_clear; W814 Blick */
        cap = bot_bal_speed(&m->vm, om * bmax(f - 4.0, 0.0) / bot_sin(e)) + 0.5;
    }
    for (k = 1; k + 1 < n && sacc < 300.0; k++) {
        double th, s0, vk;
        int ke;
        sacc += dist2d(pt[k - 1], pt[k]);
        s0 = sacc;
        vk = knick_v(c, pt, n, k, &ke, &th);
        for (; k < ke; k++) sacc += dist2d(pt[k], pt[k + 1]);
        if (th < 0.2) continue;
        cap = bmin(cap, sqrt(vk * vk + 2.0 * 1.5 * bmax(s0 - 8.0, 0.0)));
    }
    return cap;
}

/* Punkt p in Gaengen (< 60 m) quer zur Richtung dir von der Wand weg, wenn er zu nah an ihr liegt (< halbe Breite + 2,5 m; nur so weit, hoechstens
 * zur Mitte - das Raster liegt bis eine halbe Zelle neben der echten Wand, S19): die
 * Feinwegpunkte sind Zellmitten (10 m) - im 20-m-Gang 5 m neben der Mitte, der VT fuhr an der Innenwand und streifte im Knick die Ecke
 * (S36). Nicht bei Platz (S33: in der 44-m-Gasse zog die Mitte den VT in den stehenden Verbuendeten). Nur bei freier Linie dorthin. */
static bot_vec3 lane_mid(const bot_ctx *c, bot_vec3 p, double dir)
{
    int lq = bot_fine_lay(c->m, p.x, p.z, p.y);
    double fl = bot_fine_free(c->m, lq, p.x, p.z, dir - 1.5708, 40.0, 0.0), fr = bot_fine_free(c->m, lq, p.x, p.z, dir + 1.5708, 40.0, 0.0);
    double want = c->me->half_w + 2.5;
    if (fl + fr < 60.0 && bmin(fl, fr) < want && fabs(fr - fl) > 1.0) {
        bot_vec3 q = p;
        double sh = bmin(want - bmin(fl, fr), 0.5 * fabs(fr - fl)) * (fr > fl ? 1.0 : -1.0); /* nur so weit wie noetig, hoechstens zur Mitte */
        q.x += bot_sin(dir + 1.5708) * sh;
        q.z += bot_cos(dir + 1.5708) * sh;
        if (bot_fine_clear(c->m, c->s->lay, c->own->pos, q, c->me->half_w)) return q;
    }
    return p;
}

/* W698 Innenkurve: Lenkziel = der entfernteste Punkt der Wegfolge (bis look m Wegstrecke, Schritt 5 m), zu dem die gerade Linie fuer
 * den VT frei ist (Feinraster) - der VT faehrt den Knick als Bogen an und schneidet ihn so weit, wie die Innenecke es zulaesst, statt bis
 * 8 m an den Knickpunkt geradeaus und dann quer (vorher: Feinwegpunkt erst 8 m davor weiter, voller Ausschlag am Knick). Enger Knick
 * (Kurventempo < 6 m/s: im 20-m-Gang ~4 m/s bei 0,2 rad/s - der Bogen dauert so lange wie Drehen im Stand, streift aber die Ecke): nicht
 * schneiden, Lenkziel hoechstens der Knickpunkt (Gangmitte), dort im Stand drehen (corner_cap). 0 = keiner. */
static int carrot(const bot_ctx *c, const bot_vec3 *pt, int n, double look, bot_vec3 *out)
{
    double sacc = 0.0;
    int k, got = 0;
    /* der naechste Wegpunkt selbst muss (mit Abstand) frei sichtbar sein, sonst ihm direkt nach - das Lenkziel darf ueber ihn hinaus
     * schneiden, aber nicht vor ihm von der geplanten Linie wegziehen (S19: 7-m-VT in 22-m-Gassen, Raster 5 m neben den Haeusern) */
    if (n < 2 || !bot_fine_clear(c->m, c->s->lay, c->own->pos, lane_mid(c, pt[1], bearing(pt[0], pt[1])), c->me->half_w)) return 0;
    for (k = 1; k < n && sacc < look; k++) {
        double l = dist2d(pt[k - 1], pt[k]), t, dir = bearing(pt[k - 1], pt[k]);
        int tight = 0;
        if (k + 1 < n) {
            double th;
            int ke;
            tight = knick_v(c, pt, n, k, &ke, &th) < 6.0 && th > 0.6;
        }
        for (t = 5.0; t <= l + 0.01 && sacc + t <= look; t += 5.0) {
            bot_vec3 p;
            double u = bmin(t / bmax(l, 1e-6), 1.0);
            p.x = pt[k - 1].x + (pt[k].x - pt[k - 1].x) * u;
            p.z = pt[k - 1].z + (pt[k].z - pt[k - 1].z) * u;
            p.y = pt[k - 1].y + (pt[k].y - pt[k - 1].y) * u; /* W698: Hoehe fuer die Ebenenpruefung */
            if (!bot_fine_clear(c->m, c->s->lay, c->own->pos, p, c->me->half_w)) return got;
            *out = lane_mid(c, p, dir);
            got = 1;
        }
        if (tight) {
            if (sacc + l <= look && bot_fine_clear(c->m, c->s->lay, c->own->pos, pt[k], c->me->half_w)) { *out = lane_mid(c, pt[k], dir); got = 1; }
            return got;
        }
        sacc += l;
    }
    return got;
}

void bot_nav_steer(bot_ctx *c, bot_vec3 goal, double speed, double arrive_r)
{
    bot_state *s = c->s;
    const bot_map *m = c->m;
    bot_vec3 wp = goal, pt[7];
    double d = dist2d(c->own->pos, goal), h;
    int npt = 0;
    if (s->avoid_until < c->tick) s->avoid_side = 0;
    c->nav_active = 1;
    c->nav_v = speed; /* W806: Fahrwunsch vor Kurven-/Ankunftsgrenzen (rueckwaerts zur Stellung, face_in_contact) */
    c->nav_why = speed < 0.9 * c->me->v_max ? BOT_NW_TACTIC : BOT_NW_FREE; /* W732 Kennzahl */
    s->lay = bot_fine_lay(m, c->own->pos.x, c->own->pos.z, c->own->pos.y); /* W698: eigene Ebene aus der Hoehe */
    /* W663: Ziel in einem Hindernis (Raster) - nicht endlos am Rand kreisen: Ankunft schon am Hindernisrand */
    if ((m->valid & BOT_M_OCC) && !c->nav_exact && bot_occ_max(m, goal.x, goal.z, 8.0) > 0) arrive_r = bmax(arrive_r, 45.0);
    if (s->unstuck_phase) { /* Rueckfahrt, dann seitlich weg vom Hindernis */
        c->nav_why = BOT_NW_UNSTUCK;
        if (c->tick >= s->unstuck_until) {
            if (s->unstuck_phase == 1) { s->unstuck_phase = 2; s->unstuck_until = (int)c->tick + 50; s->unstuck_yaw = bot_wrap(c->own->hull_yaw + 1.3 * s->unstuck_dir); }
            else { s->unstuck_phase = 0; s->ctr.unstuck++; }
        }
        if (s->unstuck_phase == 1) { /* W690: weg von der Wand - zurueck, nach festem Zuruecksetzen vor */
            c->want_heading = c->own->hull_yaw;
            c->want_speed = (s->unstuck_back < 0 ? 0.6 : -1.0) * c->me->v_max;
            return;
        }
        if (s->unstuck_phase == 2) {
            c->want_heading = avoid(c, s->unstuck_yaw);
            c->want_speed = 0.6 * c->me->v_max;
            return;
        }
        if (s->unstuck_phase == 3) { /* W663: im Wasser fest - langsam (1. Gang) Richtung flacheres Wasser */
            c->want_heading = s->unstuck_yaw;
            c->want_speed = 0.12 * c->me->v_max;
            return;
        }
    }
    if (s->unstuck_phase == 0) c->nav_why = c->nav_why == BOT_NW_UNSTUCK ? BOT_NW_FREE : c->nav_why;
    if (d <= arrive_r) {
        c->nav_why = BOT_NW_ARRIVED;
        c->nav_active = 0;
        c->want_speed = 0.0;
        c->want_heading = c->own->hull_yaw;
        return;
    }
    if (c->nav_exact && d < BOT_NAV_EXACT_R) { /* W890: genau anfahren (CTC-Holer: der Container steht selbst im Hindernisraster, der Abtaststrahl
                                                 * trifft ihn) - die letzten Meter direkt und langsam darauf zu, kein Ausweichen */
        c->nav_why = BOT_NW_ARRIVE;
        c->want_heading = bearing(c->own->pos, goal);
        c->want_speed = bmin(speed, bmax(6.0, 0.5 * c->me->v_max));
        if (fabs(bot_wrap(c->want_heading - c->own->hull_yaw)) > 1.2) c->want_speed = 0.0, c->want_face = c->want_heading;
        return;
    }
    if (park_out(c, bearing(c->own->pos, s->path_n > s->path_i ? path_pt(c, s->path_i) : goal))) {
        c->nav_why = BOT_NW_PARK;
        return; /* W690 */
    }
    if (!(s->prof.feat & BOT_F_CONVOY)) { /* W663: gestaffelt ausruecken (ohne Kolonne, Stand vor der Kolonne) - am Start-/Ausrueckplatz stehen VTs ~15 m nebeneinander und blockierten sich beim
       * gleichzeitigen Wenden (Lauf I5M4: Drehen mit vollem Hebel, Ausweichseite wechselte). Bots mit hoeherem Platz warten
       * je 25 Ticks je naeherem Verbuendeten mit kleinerem Platz (< 35 m) und richten sich im Stand schon aus. */
        int i, rank = 0;
        for (i = 0; i < s->platz && i < BOT_MAX_VT; i++)
            if (bot_ally(c, i) && dist2d(c->own->pos, c->w->vt[i].pos) < 35.0) rank++;
        if (rank > 0 && c->tick - s->run_since < 25 * rank) {
            c->nav_why = BOT_NW_STAGGER;
            c->want_speed = 0.0;
            c->want_face = bearing(c->own->pos, s->path_n > s->path_i ? path_pt(c, s->path_i) : goal);
            c->want_heading = c->want_face;
            return;
        }
    }
    /* Gebaeude unbekannt: Treffpunkte der Hindernissonde als Hindernispunkte lernen */
    if ((c->w->valid & BOT_W_OWN_PROBE) && !(m->valid & BOT_M_BUILDINGS) && (c->tick % 5) == 0) {
        int k;
        for (k = 0; k < 3; k++) {
            double a = c->own->hull_yaw + (k - 1) * 0.6, pr = c->own->probe[k];
            double hx = c->own->pos.x + bot_sin(a) * (pr + 6.0), hz = c->own->pos.z + bot_cos(a) * (pr + 6.0);
            if (pr >= 40.0) continue;
            /* W663: mit Hindernisraster nur Unbekanntes lernen (vorn, kein Rasterhindernis in 20 m um den Treffer) - in
             * Gassen sieht die Sonde sonst staendig Waende und der Bot verstopft sich die Wege mit Lernpunkten */
            if ((m->valid & BOT_M_OCC) && (k != 1 || bot_occ_max(m, hx, hz, 20.0) > 0)) continue;
            if (learn_static(c, hx, hz)) s->path_tick = -1000; /* neu planen */
        }
    }
    /* Weg planen: direkt, wenn frei; sonst A* (gestaffelt, hoechstens alle 2 s) */
    if (s->path_n == 0 || dist2d(s->path_goal, goal) > 60.0 || c->tick >= s->path_tick + 40 + s->platz) {
        if (d < 400.0 && line_clear(c, c->own->pos, goal)) {
            s->path_n = s->path_i = 0;
            s->path_goal = goal;
            s->path_tick = (int)c->tick;
        } else if (c->tick >= s->path_tick + 10 || dist2d(s->path_goal, goal) > 60.0) {
            /* W662: ohne gefundenen Weg (path_n = 0) nicht jeden Tick neu planen (Spiel: p95 1,7 ms bei 5 Bots) */
            plan(c, goal);
        }
    }
    path_cut(c); /* W732 */
    while (s->path_i < s->path_n) {
        bot_vec3 p = path_pt(c, s->path_i);
        if (dist2d(c->own->pos, p) < bmax(m->n_cell * 0.6, 25.0) && s->path_i < s->path_n &&
            (!(m->valid & BOT_M_LAYERS) || fabs(c->own->pos.y - p.y) < 2.0 * BOT_LAY_STEP)) { s->path_i++; continue; } /* W698: gleiche Ebene */
        wp = p;
        break;
    }
    if (s->path_rg && s->path_part && s->path_n > 0 && s->path_i >= s->path_n) { /* W698: Ziel unerreichbar, am zielnaechsten Punkt angekommen - warten */
        c->nav_why = BOT_NW_PART;
        c->nav_active = 0;
        c->want_speed = 0.0;
        c->want_heading = c->own->hull_yaw;
        return;
    }
    if (s->path_i >= s->path_n) wp = goal;
    {   /* W696: Ziel des Feinplaners. Die Grob-Wegpunkte sind Feldmitten (50-62 m) und liegen in Gassen oft auf oder jenseits der
         * Wand - der Feinplaner fuhr dann aussen herum bzw. rueckwaerts aus der Gasse (S33, W697 Karte 20 Labyrinth). Er kennt Waende,
         * Wasser und Hang selbst (640-m-Fenster): Ziel <= 600 m oder Grobweg (entferntester Wegpunkt in 250 m) etwa 50-75 Grad neben
         * der Zielrichtung -> direkt aufs Ziel (Punkt in 300 m auf der Linie), sonst dem Grobweg nach (Umweg um grosse Hindernisse). */
        bot_vec3 ft = wp, far = wp;
        int k, tl = s->path_rg && s->path_i < s->path_n ? s->path_lay[s->path_i] : bot_fine_lay(m, goal.x, goal.z, goal.y);
        for (k = s->path_i; k < s->path_n; k++) {
            bot_vec3 p = path_pt(c, k);
            if (dist2d(c->own->pos, p) > 250.0) break;
            far = p;
        }
        {   /* Hysterese: direkt ab <= 50 Grad, zurueck zum Grobweg erst ab > 75 Grad (sonst kippte das Feinziel an der Grenze hin und her, S19/2) */
            double dev = fabs(bot_wrap(bearing(c->own->pos, far) - bearing(c->own->pos, goal)));
            if (m->valid & BOT_M_LAYERS) s->fine_direct = s->path_n == 0; /* W698: Tunnelkarten - die Bereichs-Wegpunkte kennen Tueren und
                                                                            * Ebenen, die Luftlinie nicht; direkt nur ohne Grobweg. Sonst
                                                                            * die W696-Regel (S33: Feinziel auf Bereichspunkten neben dem
                                                                            * stehenden Verbuendeten -> Ausweichen rueckwaerts) */
            else if (d <= 600.0 || dev <= 0.87) s->fine_direct = 1;
            else if (dev > 1.31) s->fine_direct = 0;
            if (s->fine_direct) ft = goal, tl = bot_fine_lay(m, goal.x, goal.z, goal.y);
        }
        c->fine = bot_fine_steer(c, ft, tl, &h); /* W663: bebautes Gebiet -> Feinplaner auf dem 10-m-Raster */
    }
    if (!c->fine) h = bearing(c->own->pos, wp);
    c->nav_d = c->fine ? 0.0 : dist2d(c->own->pos, wp); /* W814: Abstand zum Lenkpunkt (Bogen auf der Anfahrt) */
    if (m->valid & BOT_M_OCC) npt = path_pts(c, pt, 7);
    if (c->fine && npt > 1) { /* W698: Innenkurve - Lenkziel frei sichtbar voraus, so weit wie der Wenderadius beim jetzigen Tempo (v / Drehrate,
                               * 15-80 m): die Kurve beginnt dort, wo ein Bogen sie noch schafft */
        double om = turn_om(c) * bot_bal_lever(&m->vm, c->speed); /* W702: Wenderadius mit dem bei diesem Tempo erlaubten Hebel */
        bot_vec3 cp;
        if (carrot(c, pt, npt, bclamp(c->speed / om, 15.0, 80.0), &cp)) h = bearing(c->own->pos, cp);
    }
    if (s->prof.feat & BOT_F_CONVOY) { /* W663: Kolonne (folgen / Vorfahrt nach Lage) */
        double cap = speed, nd;
        int cv = convoy(c, h, &cap, &nd);
        if (cv == 2) { /* warten; im Stand nur drehen, wenn kein Verbuendeter den Rumpf streift */
            c->nav_active = 2; /* W685: Warten zaehlt fuer den Fortschrittswaechter (gegenseitige Sperre am Startplatz) */
            c->nav_why = BOT_NW_CONVOY;
            c->want_speed = 0.0;
            c->want_heading = h;
            c->want_face = nd > 2.0 * c->me->radius + 4.0 ? h : 99.0;
            return;
        }
        if (cv == 1 && cap < speed) { speed = cap; if (cap < 0.9 * c->me->v_max) c->nav_why = BOT_NW_CONVOY; }
    }
    c->avoid_hold = 0;
    c->want_heading = avoid(c, h);
    c->want_speed = c->avoid_hold ? 0.0 : speed; /* W696: kurz warten, Rumpf nicht drehen */
    if (c->avoid_hold) { c->want_face = 99.0; c->nav_active = 2; c->nav_why = BOT_NW_AVOID; return; }
    if (c->fine) {
        c->want_speed = bmin(speed, bmax(8.0, c->me->v_max * 0.6)); /* W663: Gassen gedrosselt */
        if (c->want_speed < speed - 1e-6) c->nav_why = BOT_NW_FINE;
    }
    if (m->valid & BOT_M_OCC) { /* W698: Kurvenfahrt nach Drehrate und Platz (ersetzt "ab 0,6 rad Fehler im Stand ausrichten") */
        double cap = corner_cap(c, c->want_heading, pt, npt);
        /* kein Platz fuer einen Bogen: im Stand drehen - die Drehung dauert e / Drehrate so oder so, ein ganz langsamer Bogen bringt kaum
         * Weg, streift aber Ecken und Nachbarn (S32: drei VTs im Hof, Ziel hinter ihnen) */
        if (cap < 1.5) c->want_speed = 0.0, c->want_face = c->want_heading, c->nav_why = BOT_NW_CORNER;
        else if (c->want_speed > cap) c->want_speed = cap, c->nav_why = BOT_NW_CORNER;
    }
    if (d < arrive_r * 3.0) c->want_speed = speed * bclamp(d / (arrive_r * 3.0), 0.3, 1.0), c->nav_why = BOT_NW_ARRIVE;
}

/* Haengenbleiben: < 2 m in 5 s trotz Fahrbefehl -> Ruecksetzen, Feld lernen, neu planen */
void bot_nav_stuck_check(bot_ctx *c, int moving)
{
    bot_state *s = c->s;
    int k;
    int hit = 0;
    if (s->unstuck_phase) { s->ctr.stuck_ticks++; s->stuck_life++; } /* W690; W691 je Leben (Ausstieg) */
    /* W668 (Lauf B1M2: B9 stand 8000 Ticks mit gleicher Gier zwischen Hausecken): im Stand drehen wollen (Feinplaner
     * richtet erst aus, am Ziel zum Gegner drehen), der Rumpf dreht sich aber 5 s lang nicht -> festgeklemmt, wie Haengen */
    if (!s->unstuck_phase && !c->dodge && c->want_speed <= 1.0 && c->want_speed >= -1.0 && c->want_face < 9.0 && c->speed < 0.5 &&
        fabs(bot_wrap(c->want_face - c->own->hull_yaw)) > 0.5) {
        if (s->turn_since < 0 || fabs(bot_wrap(c->own->hull_yaw - s->turn_yaw0)) > 0.1) {
            s->turn_since = (int)c->tick;
            s->turn_yaw0 = c->own->hull_yaw;
        } else if (c->tick - s->turn_since >= 100) {
            s->turn_since = -1;
            hit = 1;
            moving = 1;
        }
    } else s->turn_since = -1;
    /* W685 Fortschrittswaechter (Lauf AV0: zwei Bots der Seite 1 blieben 270 s am Startplatz neben einer Halle - Gas im
     * Wechsel mit Drehen im Stand, Lenkrichtung pendelte; die Dreh-Erkennung setzte sich bei jedem Pendeln zurueck und die
     * Wegregel lief nur bei Gas; folge: Seite 1 spielte zu dritt, "Seitenvorteil" W668). Will der Bot in 10 s ueberwiegend
     * fahren (Wegziel nicht erreicht, Gas oder Ausrichten oder Warten in der Kolonne) und kommt keine 8 m weit -> festgefahren. */
    {
        int act = !s->unstuck_phase && !c->dodge && c->nav_active &&
                  (c->nav_active == 2 || c->want_speed > 1.0 || c->want_speed < -1.0 ||
                   (c->want_face < 9.0 && fabs(bot_wrap(c->want_face - c->own->hull_yaw)) > 0.5));
        if (s->unstuck_phase || c->tick - s->prog_tick >= BOT_PROGRESS_TICKS || c->tick < s->prog_tick) {
            /* W698: Drehen im Stand ist Fortschritt, solange sich der Rumpf dreht (S37: schwerer VT, 0,16 rad/s, 180 Grad ~20 s) */
            if (!s->unstuck_phase && c->tick - s->prog_tick >= BOT_PROGRESS_TICKS && s->prog_n >= BOT_PROGRESS_TICKS * 4 / 5 &&
                dist2d(c->own->pos, s->prog_pos) < BOT_PROGRESS_MIN && fabs(bot_wrap(c->own->hull_yaw - s->prog_yaw)) < 0.5) {
                hit = 1;
                moving = 1;
            }
            s->prog_tick = (int)c->tick;
            s->prog_pos = c->own->pos;
            s->prog_yaw = c->own->hull_yaw;
            s->prog_n = 0;
        }
        if (act) s->prog_n++;
    }
    if (!moving || s->unstuck_phase) { s->poshist_n = 0; s->block_ticks = 0; return; }
    /* schnell: Gas bei passender Richtung, aber Stillstand ueber 1,5 s - W696: nicht in den ersten 4 s nach dem Loslaufen (der VT
     * beschleunigt aus dem Stand langsam - Spur T7: nach 1 s erst 0,3 m/s; die Befreiung setzte zurueck und lernte Schein-Waende) */
    if (c->speed < 0.5 && fabs(bot_wrap(c->want_heading - c->own->hull_yaw)) < 0.5 && c->tick - s->run_since > 80) s->block_ticks++;
    else s->block_ticks = 0;
    if (s->block_ticks >= 30) hit = 1;
    if ((c->tick % 20) == 0) { /* Regel: < 2 m in 5 s */
        for (k = BOT_POSHIST - 1; k > 0; k--) s->poshist[k] = s->poshist[k - 1];
        s->poshist[0] = c->own->pos;
        if (s->poshist_n < BOT_POSHIST) s->poshist_n++;
        if (s->poshist_n >= BOT_POSHIST && dist2d(s->poshist[0], s->poshist[BOT_POSHIST - 1]) < 2.0) hit = 1;
    }
    if (hit && (c->m->valid & BOT_M_WATER) && c->m->water_level - c->own->pos.y > 1.0) {
        /* W663: im Wasser festgefahren (Lauf I8M2: leichte VTs in ~9 m Tiefe, auch im 3. Gang und rueckwaerts) - Tiefe
         * merken (Wege planen darum herum) und langsam zur flachsten Richtung (12 Richtungen, 60 m) */
        const bot_map *m = c->m;
        double dep = m->water_level - c->own->pos.y, best = 1e9, by = c->own->hull_yaw;
        double fl = bmax(2.0, dep - 1.5);
        s->ford_learn = s->ford_learn > 0.0 && c->tick <= s->ford_until ? bmin(s->ford_learn, fl) : fl;
        s->ford_until = (int)c->tick + 1200;
        for (k = 0; k < 12; k++) {
            double a = k * (BOT_PI / 6.0), dd = m->water_level - bot_ground(m, c->own->pos.x + bot_sin(a) * 60.0, c->own->pos.z + bot_cos(a) * 60.0);
            if (dd < best) { best = dd; by = a; }
        }
        s->ctr.stuck++;
        s->unstuck_phase = 3;
        s->unstuck_yaw = bot_wrap(by);
        s->unstuck_until = (int)c->tick + 140;
        s->path_n = 0;
        s->path_tick = -1000;
        s->fine_n = 0;
        s->poshist_n = 0;
        s->block_ticks = 0;
        return;
    }
    if (hit) {
        /* W690: die Wand liegt in Fahrtrichtung - beim Zuruecksetzen hinter dem Heck */
        double sg = c->want_speed < -1.0 ? -1.0 : 1.0, fx = sg * bot_sin(c->own->hull_yaw), fz = sg * bot_cos(c->own->hull_yaw);
        s->ctr.stuck++;
        s->unstuck_phase = 1;
        s->unstuck_until = (int)c->tick + 50;
        s->unstuck_dir = (bot_rand(s->seed, c->tick, s->platz, BR_ZIG) & 1) ? 1 : -1;
        if (c->m->valid & BOT_M_OCC) { /* W698: zur Seite mit mehr Platz (Raster) statt zufaellig - im Tunnelknick drehte die Befreiung
                                       * sonst halb in die Wand und der VT wendete (S34) */
            double fl = bot_fine_free(c->m, c->s->lay, c->own->pos.x, c->own->pos.z, c->own->hull_yaw - 1.3, 80.0, c->me->half_w);
            double fr = bot_fine_free(c->m, c->s->lay, c->own->pos.x, c->own->pos.z, c->own->hull_yaw + 1.3, 80.0, c->me->half_w);
            if (fabs(fl - fr) > 5.0) s->unstuck_dir = fr > fl ? 1 : -1;
        }
        s->unstuck_back = sg > 0.0 ? 1 : -1;
        {   /* kurze Wandstrecke quer vor dem Bug lernen - W696: nicht, wenn ein VT den Rumpf beruehrt (dann ist er das Hindernis; die
             * aeusseren Punkte +-24 m lagen ausserhalb seines Radius und wurden als Wand gelernt - Spur T7: Umweg am Startplatz) */
            double d = c->me->radius + BOT_LEARN_R, rx = fz, rz = -fx;
            int k, i, vt_touch = 0;
            for (i = 0; i < BOT_MAX_VT; i++)
                if (i != s->platz && c->w->vt[i].present && c->w->vt[i].alive &&
                    dist2d(c->own->pos, c->w->vt[i].pos) < c->me->radius + c->m->vcaps[c->w->vt[i].type].radius + 5.0)
                    vt_touch = 1;
            /* W698: mit Hindernisraster nur Unbekanntes lernen - liegt eine bekannte Wand vor dem Bug, war es die (Kurve zu weit/zu schnell),
             * und Lernpunkte quer im Gang (+-24 m) sperrten Tunnel und Knicke fuer Grob- und Feinplaner (S34: Wenden am Knick) */
            if ((c->m->valid & BOT_M_OCC) && bot_occ_max(c->m, c->own->pos.x + fx * d, c->own->pos.z + fz * d, c->me->radius + 6.0) > 0) vt_touch = 1;
            for (k = -2; k <= 2 && !vt_touch; k++)
                learn_static(c, c->own->pos.x + fx * d + rx * 12.0 * k, c->own->pos.z + fz * d + rz * 12.0 * k);
        }
        s->path_n = 0;
        s->path_tick = -1000;
        s->poshist_n = 0;
        s->block_ticks = 0;
    }
}
