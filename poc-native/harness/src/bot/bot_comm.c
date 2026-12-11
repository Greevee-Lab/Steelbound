/* bot_comm.c - W731 BOT-COMMS (F1): Befehle an verbuendete Bots ueber COMM1-4 wie SB1 (Handbuch Kap. 10), LOC_BOT_AI §23.
 *
 * Bedienung: Tuner Kanal 4 = der naechste verbuendete Bot, Kanal 5 = alle verfuegbaren (W737), dann COMM-Taste
 *   COMM1 BACKUP    folgen (Keil: erste Reihe 60 m hinter, 70 m neben dem Fuehrer, jede weitere Reihe einen Reihenabstand weiter hinten
 *                   und halb so weit aussen, Seiten abwechselnd; der Fuehrer wartet nicht)
 *   COMM2 ATTACK    Ziel des Fuehrers angreifen (sein Lock, sonst das Ziel auf seiner Armlinie); ohne Ziel Kampf in Fuehrernaehe
 *   COMM3 DISPERSE  auffaechern (links/rechts vom Fuehrer, weitere Reihen auf dem Faecher weiter hinten), eigenstaendig kaempfen in Fuehrernaehe
 *   COMM4 DISENGAGE zurueck zur naechsten eigenen Basis (ohne Basenliste: eigener Startpunkt), danach zurueck zum Fuehrer (BACKUP)
 * Fuehrungsregel (W737): wer zuerst befiehlt, fuehrt; Kanal 4 holt den naechsten freien oder eigenen Bot, Kanal 5 alle freien und eigenen;
 * ein von einem anderen Menschen gefuehrter Bot bleibt bei ihm, niemand nimmt einem anderen Bots weg. Ende: Fuehrer zerstoert/ausgestiegen/weg, laenger als 30 s weiter als 800 m (nicht auf dem
 * Rueckweg zur Basis), Bot zerstoert. Gleichzeitige Befehle im selben Tick: kleinere Platznummer zuerst.
 *
 * Determinismus: Eingang sind die Saetze des letzten verrechneten Spielticks (im Spiel der Satzpuffer des Ticks, auf allen Rechnern gleich)
 * und das Weltbild; Zustand nur in bot_state (ord_*, Formationsplatz ord_wing/ord_row) und bot_squad (Flanken). Kein Zufall, keine Uhr. Rueckmeldungen sind Ereignisse
 * (bot_squad.ev), die Anzeige macht die Spielanbindung (nur lokal). Sicht: das ATTACK-Ziel ist das Ziel des Fuehrers (er teilt es mit),
 * sonst nichts Verborgenes. */
#include "bot_internal.h"

static const int k_tuner[16] = { 0, 1, 2, 3, 4, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1 }; /* LoC FUN_00070840 */

int bot_comm_channel(int raste) { return k_tuner[raste & 15] + 1; }

void bot_squad_init(bot_squad *q)
{
    if (!q) return;
    memset(q, 0, sizeof(*q));
    q->magic = BOT_MAGIC ^ 0x00510000u;
    q->version = BOT_STATE_VERSION;
    q->tick = -1;
}

void bot_order_set(bot_state *s, int leader, int ord, int wing, int row, int tgt, int64_t tick)
{
    if (!s) return;
    if (leader < 0 || ord <= BOT_ORD_NONE || ord > BOT_ORD_DISENGAGE) {
        if (s->ord_leader >= 0) s->ctr.ord_n[0]++;
        s->ord_leader = -1;
        s->ord = BOT_ORD_NONE;
        s->ord_tgt = -1;
        s->ord_far_since = -1;
        s->ord_phase = 0;
        s->ord_flags = 0;
        s->ord_wing = s->ord_row = 0;
        s->ord_pt = -1;
        s->ord_tick = (int)tick; /* Taktik sofort neu (zurueck zu den Missionszielen) */
        return;
    }
    if (s->ord_leader != leader) {
        s->ord_since = (int)tick;
        s->ord_far_since = -1;
        s->ord_flags = 0;
        s->ord_wing = wing & 1;
        s->ord_row = row > 0 ? row : 0;
    }
    s->ord_leader = leader;
    s->ord = ord;
    s->ord_tgt = tgt;
    s->ord_tick = (int)tick;
    s->ord_phase = 0;
    s->ord_pt = -1; /* Sollpunkt neu waehlen */
    s->ord_flags &= ~(2 | 4 | 8 | 16); /* Wirkung neu zaehlen, Rueckweg-Ziel neu waehlen, Anfahrt neu */
    s->ctr.ord_n[ord]++;
}

/* ------------------------------------------------------------------ Befehls-Tick (alle Bots eines Rechners) */
static int vt_ok(const bot_world *w, int i)
{
    return i >= 0 && i < BOT_MAX_VT && w->vt[i].present && w->vt[i].alive;
}

static void ev_add(bot_squad *q, int kind, int leader, int bot, int ord, int n)
{
    if (kind > 0 && kind < BOT_EV_COUNT) q->n_ev_kind[kind]++;
    if (q->n_ev >= BOT_COMM_EV_MAX) return;
    q->ev[q->n_ev].kind = kind;
    q->ev[q->n_ev].leader = leader;
    q->ev[q->n_ev].bot = bot;
    q->ev[q->n_ev].ord = ord;
    q->ev[q->n_ev].n = n;
    q->n_ev++;
}

/* Ziel des Fuehrers: sein Lock (Spielzustand), sonst der Gegner auf seiner Armlinie (Gier, ~3 Grad + 12 m Halbbreite, <= 2500 m, freie Sicht
 * vom Fuehrer aus) - was er gerade anvisiert. -1 = keines. */
static int leader_target(const bot_world *w, const bot_map *m, const bot_squad_in *in, int h)
{
    const bot_vt *L = &w->vt[h];
    int lk = in->lock[h], i, best = -1;
    double ba = 1e9;
    if (lk >= 0 && lk < BOT_MAX_VT && lk != h && vt_ok(w, lk) && (L->side < 0 || w->vt[lk].side != L->side)) return lk;
    if (!(w->valid & BOT_W_VT_AIM)) return -1;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &w->vt[i];
        double d, a;
        if (i == h || !vt_ok(w, i) || (L->side >= 0 && v->side == L->side)) continue;
        d = dist2d(L->pos, v->pos);
        if (d < 10.0 || d > 2500.0) continue;
        a = fabs(bot_wrap(bearing(L->pos, v->pos) - L->aim_yaw));
        if (a > 0.05 + 12.0 / d) continue;
        if (m && (m->valid & BOT_M_HEIGHT) && !bot_los(m, L->pos, 12.0, v->pos, 6.0)) continue;
        if (a < ba) { ba = a; best = i; }
    }
    return best;
}

/* Fahrtrichtung des Fuehrers: Bewegung ab 2 m/s, sonst Rumpf */
static double lead_heading(const bot_vt *L, double *speed)
{
    double v = bot_hypot2(L->vel.x, L->vel.z);
    if (speed) *speed = v;
    return v > 2.0 ? bot_atan2(L->vel.x, L->vel.z) : L->hull_yaw;
}

/* Formationsplatz eines neu zugeordneten Bots: die schwaechere Seite, bei Gleichstand die Seite, auf der er gerade zum Fuehrer steht
 * (kein Kreuzen hinter dem Fuehrer); Reihe = hinten angehaengt (Reihen sind beim Befehl verdichtet, squad_pack). */
static void new_slot(bot_state *const *bots, int n, const bot_world *w, int leader, const bot_state *self, int *wing, int *row)
{
    const bot_vt *L = &w->vt[leader], *me = &w->vt[self->platz];
    double h = lead_heading(L, 0), lat = (me->pos.x - L->pos.x) * bot_cos(h) - (me->pos.z - L->pos.z) * bot_sin(h);
    int k, cnt[2] = { 0, 0 };
    for (k = 0; k < n; k++)
        if (bots[k] && bots[k] != self && bots[k]->ord_leader == leader) cnt[bots[k]->ord_wing & 1]++;
    *wing = cnt[0] != cnt[1] ? cnt[1] < cnt[0] : lat > 0.0; /* Seite 1 = +rechts in lead_point (r = (cos h, -sin h)) */
    *row = cnt[*wing];
}

/* Formationsplaetze je Fuehrer verdichten: Reihen je Seite lueckenlos 0..n-1 in bisheriger Reihenfolge (Gleichstand: Platz), Seiten hoechstens
 * um einen Bot verschieden (der hinterste der staerkeren Seite wechselt ans Ende der schwaecheren). Nur aus dem Zustand der Bots. */
static void squad_pack(bot_state *const *bots, int n)
{
    int k, j, L;
    for (k = 0; k < n; k++) {
        bot_state *m[2][BOT_MAX_VT];
        int c[2] = { 0, 0 }, sd;
        if (!bots[k] || (L = bots[k]->ord_leader) < 0) continue;
        for (j = 0; j < k; j++) if (bots[j] && bots[j]->ord_leader == L) break;
        if (j < k) continue; /* Fuehrer schon bearbeitet */
        for (j = k; j < n; j++) {
            bot_state *s = bots[j];
            int i;
            if (!s || s->ord_leader != L) continue;
            sd = s->ord_wing & 1;
            for (i = c[sd]; i > 0 && (m[sd][i - 1]->ord_row > s->ord_row || (m[sd][i - 1]->ord_row == s->ord_row && m[sd][i - 1]->platz > s->platz)); i--)
                m[sd][i] = m[sd][i - 1];
            m[sd][i] = s;
            c[sd]++;
        }
        while (c[0] - c[1] >= 2 || c[1] - c[0] >= 2) {
            sd = c[0] > c[1] ? 0 : 1;
            m[!sd][c[!sd]++] = m[sd][--c[sd]];
        }
        for (sd = 0; sd < 2; sd++)
            for (j = 0; j < c[sd]; j++) {
                if (m[sd][j]->ord_wing != sd || m[sd][j]->ord_row != j) m[sd][j]->ord_pt = -1; /* neuer Platz: Sollpunkt neu waehlen */
                m[sd][j]->ord_wing = sd;
                m[sd][j]->ord_row = j;
            }
    }
}

/* Befehl eines Menschen h an die naechsten n_want verbuendeten Bots, die frei sind oder ihm schon folgen (Kanal 4: einer, Kanal 5: alle);
 * von einem anderen Menschen gefuehrte Bots bleiben bei diesem. Reihenfolge nach Abstand (Gleichstand: Platz) - die naechsten vorn. */
static void issue(bot_squad *q, bot_state *const *bots, int n, const bot_world *w, const bot_map *m, const bot_squad_in *in, int h,
                  int ord, int n_want, int64_t tick)
{
    bot_state *cand[BOT_MAX_VT];
    double cd[BOT_MAX_VT];
    int nc = 0, any = 0, k, j, side = w->vt[h].side, tgt;
    if (side < 0) { ev_add(q, BOT_EV_NO_UNITS, h, -1, ord, 0); return; } /* Battle Royal: keine Verbuendeten */
    for (k = 0; k < n; k++) {
        bot_state *s = bots[k];
        double d;
        if (!s || s->platz == h || !vt_ok(w, s->platz) || w->vt[s->platz].side != side) continue;
        any = 1;
        if (s->ord_leader >= 0 && s->ord_leader != h) continue; /* gehoert einem anderen Fuehrer */
        d = dist2d(w->vt[h].pos, w->vt[s->platz].pos);
        for (j = nc; j > 0 && (cd[j - 1] > d || (cd[j - 1] == d && cand[j - 1]->platz > s->platz)); j--) {
            cand[j] = cand[j - 1];
            cd[j] = cd[j - 1];
        }
        cand[j] = s;
        cd[j] = d;
        nc++;
    }
    if (nc > n_want) nc = n_want;
    if (!nc) { ev_add(q, any ? BOT_EV_ALL_ASSIGNED : BOT_EV_NO_UNITS, h, -1, ord, 0); return; }
    tgt = ord == BOT_ORD_ATTACK ? leader_target(w, m, in, h) : -1;
    for (k = 0; k < nc; k++) {
        bot_state *s = cand[k];
        int wing = s->ord_wing, row = s->ord_row;
        if (s->ord_leader != h) new_slot(bots, n, w, h, s, &wing, &row);
        bot_order_set(s, h, ord, wing, row, tgt, tick);
        if (cd[k] <= BOT_ORD_FAR_M) s->ord_flags |= 16; /* schon in Reichweite */
        ev_add(q, BOT_EV_COPY, h, s->platz, ord, nc);
    }
}

int bot_squad_tick(bot_squad *q, bot_state *const *bots, int n_bots, const bot_world *w, const bot_map *map,
                   const bot_squad_in *in, int64_t tick)
{
    int k, h;
    if (!q || !w || !in || tick <= q->tick) return 0;
    q->tick = tick;
    q->n_ev = 0;
    if (n_bots > BOT_MAX_VT) n_bots = BOT_MAX_VT;
    /* 1. Zuordnungen pruefen (vor neuen Befehlen: ein frei gewordener Bot ist sofort wieder ansprechbar) */
    for (k = 0; k < n_bots; k++) {
        bot_state *s = bots[k];
        int L;
        double d;
        if (!s || s->ord_leader < 0) continue;
        L = s->ord_leader;
        if (!vt_ok(w, s->platz) || !vt_ok(w, L)) {
            ev_add(q, BOT_EV_RELEASED, L, s->platz, s->ord, 1);
            bot_order_set(s, -1, 0, 0, 0, -1, tick);
            continue;
        }
        if (s->ord == BOT_ORD_DISENGAGE && s->ord_phase == 1 && !(s->ord_flags & 8)) {
            s->ord_flags |= 8;
            ev_add(q, BOT_EV_ARRIVED, L, s->platz, s->ord, 1);
        }
        d = dist2d(w->vt[L].pos, w->vt[s->platz].pos);
        /* Entfernung: Rueckweg zur Basis und zurueck zum Fuehrer zaehlt nicht (wieder in Reichweite -> weiter als BACKUP). Die 30-s-Regel gilt erst,
         * wenn der Bot seit dem Befehl einmal aufgeschlossen hat (der Fuehrer entfernt sich); bis dahin hat die Anfahrt BOT_ORD_ROUTE_TICKS */
        if (d <= BOT_ORD_FAR_M) s->ord_flags |= 16;
        if (s->ord == BOT_ORD_DISENGAGE && s->ord_phase == 1 && d <= BOT_ORD_FAR_M) s->ord = BOT_ORD_BACKUP;
        if (s->ord == BOT_ORD_DISENGAGE) s->ord_far_since = -1;
        else if (!(s->ord_flags & 16)) {
            s->ord_far_since = -1;
            if (tick - s->ord_tick >= BOT_ORD_ROUTE_TICKS) {
                ev_add(q, BOT_EV_LOST, L, s->platz, s->ord, 1);
                bot_order_set(s, -1, 0, 0, 0, -1, tick);
                continue;
            }
        } else if (d > BOT_ORD_FAR_M) {
            if (s->ord_far_since < 0) s->ord_far_since = (int)tick;
            else if (tick - s->ord_far_since >= BOT_ORD_FAR_TICKS) {
                ev_add(q, BOT_EV_LOST, L, s->platz, s->ord, 1);
                bot_order_set(s, -1, 0, 0, 0, -1, tick);
                continue;
            }
        } else s->ord_far_since = -1;
        if (!(s->ord_flags & 1) && (w->valid & BOT_W_VT_HP) && w->vt[s->platz].hp_max > 0.0 &&
            w->vt[s->platz].hp < BOT_ORD_HELP_HP * w->vt[s->platz].hp_max) {
            s->ord_flags |= 1;
            ev_add(q, BOT_EV_HELP, L, s->platz, s->ord, 1);
        }
    }
    squad_pack(bots, n_bots); /* Luecken frei gewordener Plaetze schliessen; neue Bots werden hinten angehaengt */
    /* 2. COMM-Flanken nach Platznummer */
    for (h = 0; h < BOT_MAX_VT; h++) {
        const bot_cmd *c = &in->cmd[h];
        uint8_t cur = (uint8_t)((bot_cmd_button(c, BOT_BTN_COMM1) ? 1 : 0) | (bot_cmd_button(c, BOT_BTN_COMM1 + 1) ? 2 : 0) |
                                (bot_cmd_button(c, BOT_BTN_COMM1 + 2) ? 4 : 0) | (bot_cmd_button(c, BOT_BTN_COMM1 + 3) ? 8 : 0));
        uint8_t edge = (uint8_t)(cur & ~q->prev[h]);
        int ord, ch, n_want;
        q->prev[h] = cur;
        if (!edge || !((in->humans >> h) & 1u) || !vt_ok(w, h)) continue;
        ord = (edge & 1) ? BOT_ORD_BACKUP : (edge & 2) ? BOT_ORD_ATTACK : (edge & 4) ? BOT_ORD_DISPERSE : BOT_ORD_DISENGAGE;
        ch = bot_comm_channel(c->b[8] >> 4);
        n_want = ch == 5 ? BOT_MAX_VT : ch == 4 ? 1 : 0; /* andere Kanaele gehoeren dem Spiel (Funk zu Mitspielern) */
        if (!n_want) continue;
        q->n_cmd++;
        issue(q, bots, n_bots, w, map, in, h, ord, n_want, tick);
    }
    return q->n_ev;
}

/* ------------------------------------------------------------------ Verhalten des Bots (in bot_think) */
/* Sollpunkt befahrbar: Grobraster frei, kein Gebaeude naeher als BOT_ORD_PT_WALL_M. W737: vorher Trefferradius + 4 m - in einer 22-m-Gasse
 * war kein Punkt gueltig (Ersatzwelt S63F, Hindernisraster ragt zellweise in die Gasse), die Bots fuhren auf den Fuehrer selbst zu. Ob der
 * VT hindurchpasst, entscheidet die Navigation (Ankunft 12 m); hier zaehlt nur: der Punkt liegt im Freien. */
static int comm_point_ok(const bot_ctx *c, bot_vec3 p)
{
    if (!bot_nav_passable(c->m, c->me->mclass, p.x, p.z)) return 0;
    if (bot_building_hit(c->m, p.x, p.z, BOT_ORD_PT_WALL_M)) return 0;
    return 1;
}

/* W737: zwischen Fuehrer und Sollpunkt keine Wand (gerade Linie, Feinraster mit Ebenen wie der Feinplaner, bot_fine_clear; ohne
 * Feinraster die Gebaeudeliste alle 10 m), Rand BOT_ORD_PT_WALL_M. Ein Punkt in der Nachbargasse hinter einem Haeuserblock zaehlt nicht. */
static int comm_line_ok(const bot_ctx *c, bot_vec3 a, bot_vec3 b)
{
    const bot_map *m = c->m;
    double d = dist2d(a, b);
    int n, k;
    if ((m->valid & BOT_M_OCC) && m->o_cell > 0.0) return bot_fine_clear(m, c->s->lay, a, b, BOT_ORD_PT_WALL_M - 1.0); /* + 1 m in bot_fine_clear */
    if (!(m->valid & BOT_M_BUILDINGS)) return 1;
    n = (int)(d / 10.0) + 1;
    for (k = 1; k <= n; k++) {
        double t = (double)k / (double)n;
        if (bot_building_hit(m, a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t, BOT_ORD_PT_WALL_M)) return 0;
    }
    return 1;
}

/* Fuehrer gueltig (im Weltbild sichtbar fuer das Team: Verbuendeter, lebt) */
int bot_comm_leader_ok(const bot_ctx *c)
{
    int L = c->s->ord_leader;
    return L >= 0 && L < BOT_MAX_VT && L != c->s->platz && c->w->vt[L].present && c->w->vt[L].alive;
}

/* Sollpunkt beim Fuehrer. Kandidaten je Befehl (Seite ord_wing, Reihe ord_row, Reihenabstand nach VT-Groesse = 6 Rumpfradien + 8 m):
 *   BACKUP   0 Keil (erste Reihe 60 m hinter, 70 m neben dem Fuehrer; jede weitere Reihe einen Reihenabstand weiter hinten und halb so weit
 *              aussen), 1 derselbe Punkt naeher an der Fahrspur (40 % seitlich)
 *   DISPERSE 0 Faecher (erste Reihe 30 m vor, 160 m neben dem Fuehrer; jede weitere Reihe BOT_ORD_ARC_RAD weiter nach hinten, hoechstens
 *              165 Grad, Radius + Reihenabstand), 1 enger (40 m hinter, 120 m neben), 2 querab 90 m (beide ebenso je Reihe versetzt)
 * Gueltig ist ein Punkt im Freien, zwischen dem und dem Fuehrer keine Wand liegt (comm_point_ok, comm_line_ok) - ein Punkt in der Nachbargasse
 * hinter einem Haeuserblock zaehlt nicht. Ist keiner gueltig (Gassen, enge Taeler): Abstand halten - Punkt im Halteabstand (30 m + Platz x
 * (2 Rumpfradien + 16 m), Platz = 2 x Reihe + Seite) auf der Linie vom Fuehrer zum Bot; so bleibt jeder Bot in seiner Gasse und faehrt
 * neben bzw. hinter dem Fuehrer mit, ohne dass sich alle in dessen Gasse einfaedeln (W737, Ersatzwelt S63F: vorher sprang der Sollpunkt
 * zwischen Nachbargasse und Fuehrer, die Bots fuhren dicht auf ihn auf; eine Kolonne in der Fuehrergasse staute an den Kreuzungen).
 * Gewaehlt wird alle BOT_ORD_PT_TICKS (je Bot versetzt) und nach jedem Befehl/Platzwechsel; dazwischen folgt der gewaehlte Kandidat dem
 * Fuehrer (kein Springen, wenige Linienpruefungen). */
static bot_vec3 lead_cand(const bot_ctx *c, int spread, int k, double row, double step)
{
    const bot_vt *L = &c->w->vt[c->s->ord_leader];
    double h = lead_heading(L, 0), fx = bot_sin(h), fz = bot_cos(h), rx = fz, rz = -fx, side = c->s->ord_wing ? 1.0 : -1.0, b, l;
    bot_vec3 p;
    if (spread) {
        static const double B[3] = { -30.0, 40.0, 0.0 }, Lt[3] = { BOT_ORD_SPREAD_M, 0.75 * BOT_ORD_SPREAD_M, 90.0 };
        double rho = bot_hypot2(B[k], Lt[k]) + row * step, a = bmin(bot_atan2(Lt[k], -B[k]) + row * BOT_ORD_ARC_RAD, 2.88);
        l = rho * bot_sin(a);
        b = -rho * bot_cos(a);
    } else {
        b = BOT_ORD_BEHIND_M + row * step;
        l = (BOT_ORD_SIDE_M + row * step * BOT_ORD_ROW_LAT) * (k == 1 ? 0.4 : 1.0);
    }
    p.x = L->pos.x - fx * b + rx * side * l;
    p.z = L->pos.z - fz * b + rz * side * l;
    p.y = L->pos.y;
    return p;
}

static bot_vec3 lead_point(const bot_ctx *c, int spread, double *arrive)
{
    bot_state *s = c->s;
    const bot_vt *L = &c->w->vt[s->ord_leader];
    double row = s->ord_row > 0 ? (double)s->ord_row : 0.0, step = 6.0 * c->me->radius + BOT_ORD_ROW_GAP_M, dx, dz, d, hold;
    int k, nk = spread ? 3 : 2;
    bot_vec3 p;
    *arrive = 12.0;
    if (s->ord_pt < 0 || s->ord_pt > BOT_ORD_PT_HOLD || (c->tick + s->platz) % BOT_ORD_PT_TICKS == 0) {
        for (k = 0; k < nk; k++) {
            p = lead_cand(c, spread, k, row, step);
            if (comm_point_ok(c, p) && comm_line_ok(c, L->pos, p)) break;
        }
        s->ord_pt = k < nk ? k : BOT_ORD_PT_HOLD;
    }
    if (s->ord_pt < nk) return lead_cand(c, spread, s->ord_pt, row, step);
    /* Abstand halten (vorher Ziel = Fuehrer selbst: der Bot rueckte ihm beim Mitfahren immer naeher, S63F 14 m) */
    hold = 30.0 + (2.0 * row + (s->ord_wing & 1)) * (2.0 * c->me->radius + 16.0);
    dx = c->own->pos.x - L->pos.x;
    dz = c->own->pos.z - L->pos.z;
    d = bot_hypot2(dx, dz);
    p = L->pos;
    if (d > 1.0) { p.x += dx * hold / d; p.z += dz * hold / d; }
    return p;
}

/* DISENGAGE: naechste eigene Basis (Conquest), sonst eigener Startpunkt; 0 = keines (dann gleich zurueck zum Fuehrer) */
static int disengage_goal(const bot_ctx *c, bot_vec3 *out)
{
    const bot_world *w = c->w;
    double bd = 1e18;
    int i, found = 0;
    if ((w->valid & BOT_W_BASES) && c->s->side >= 0) {
        for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
            double d = dist2d(c->own->pos, w->base[i].pos);
            if (w->base[i].owner != c->s->side || d >= bd) continue;
            bd = d;
            *out = w->base[i].pos;
            found = 1;
        }
        if (found) return 1;
    }
    for (i = 0; i < c->m->n_goals; i++) {
        double d;
        if (c->m->goal_kind[i] != BOT_GOAL_SPAWN || c->m->goal_side[i] != c->s->side) continue;
        d = dist2d(c->own->pos, c->m->goal[i]);
        if (d < bd) { bd = d; *out = c->m->goal[i]; found = 1; }
    }
    return found;
}

/* Taktik vor der Absicht: ATTACK uebernimmt das Ziel des Fuehrers, solange es lebt (dann wie ohne Ziel: Kampf in Fuehrernaehe) */
void bot_comm_target(bot_ctx *c)
{
    bot_state *s = c->s;
    int t = s->ord_tgt;
    if (s->ord != BOT_ORD_ATTACK || !bot_comm_leader_ok(c) || t < 0) return;
    if (t >= BOT_MAX_VT || !bot_enemy(c, t)) { s->ord_tgt = -1; return; }
    if (!(s->known & (1u << t)) && c->tick - s->last_seen_tick[t] > 80) return; /* gerade nicht bekannt: eigene Wahl */
    if (s->target != t) {
        s->target = t;
        s->target_since = (int)c->tick;
        s->react_until = (int)c->tick + (int)(s->prof.reaction_s * 20.0);
    }
}

/* Taktik nach der Absicht: Befehl legt die Bewegung fest. Rueckzug der Taktik (LP/Beschuss) bleibt, ausser beim Rueckweg zur Basis. */
void bot_comm_post(bot_ctx *c)
{
    bot_state *s = c->s;
    int follow = 0;
    if (s->ord_leader < 0 || !bot_comm_leader_ok(c)) return;
    if (s->ord == BOT_ORD_DISENGAGE && !(s->ord_flags & 4)) {
        s->ord_flags |= 4;
        if (!disengage_goal(c, &s->ord_goal)) s->ord_phase = 1;
    }
    switch (s->ord) {
    case BOT_ORD_DISENGAGE:
        follow = 1; /* Rueckweg: auch gegen den Rueckzug der Taktik; danach (Phase 1) wie BACKUP */
        break;
    case BOT_ORD_BACKUP:
        follow = s->intent != BOT_INT_RETREAT;
        break;
    case BOT_ORD_ATTACK:
        follow = !c->has_target && s->intent != BOT_INT_RETREAT;
        break;
    case BOT_ORD_DISPERSE:
        follow = s->intent != BOT_INT_RETREAT &&
                 (!c->has_target || dist2d(c->own->pos, c->w->vt[s->ord_leader].pos) > BOT_ORD_LEASH_M);
        break;
    default:
        break;
    }
    if (!follow) return;
    s->intent = BOT_INT_FOLLOW;
    s->goal = c->w->vt[s->ord_leader].pos; /* bot_comm_move setzt den Sollpunkt je Tick */
    s->goal_face = 99.0;
    s->flank_hold = 0;
}

/* Bewegung BOT_INT_FOLLOW (jeden Tick): Sollpunkt beim Fuehrer bzw. Rueckweg zur Basis */
void bot_comm_move(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_vt *L;
    bot_vec3 p;
    double arrive, d, lv, lh, vmax = c->me->v_max;
    int spread;
    if (!bot_comm_leader_ok(c)) { bot_nav_steer(c, s->goal, vmax * 0.85, 40.0); return; }
    L = &c->w->vt[s->ord_leader];
    if (s->ord == BOT_ORD_DISENGAGE && s->ord_phase == 0) {
        d = dist2d(c->own->pos, s->ord_goal);
        if (d < 90.0) { /* im Basisradius (100 m), auch wenn die Mitte verbaut ist */
            s->ord_phase = 1;
            if (!(s->ord_flags & 2)) { s->ord_flags |= 2; s->ctr.ord_eff_n[4]++; s->ctr.ord_eff_sum[4] += (uint32_t)(c->tick - s->ord_tick); }
        } else {
            s->goal = s->ord_goal;
            bot_nav_steer(c, s->ord_goal, vmax, 40.0);
            return;
        }
    }
    spread = s->ord == BOT_ORD_DISPERSE || s->ord == BOT_ORD_ATTACK;
    p = lead_point(c, spread, &arrive);
    s->goal = p;
    lh = lead_heading(L, &lv);
    d = dist2d(c->own->pos, p);
    bot_nav_steer(c, p, vmax, arrive);
    if (s->unstuck_phase || c->fine) return; /* Befreiung/Feinplaner nicht ueberstimmen */
    if (d <= arrive + 13.0) { /* am Sollpunkt: mit dem Fuehrer fahren bzw. in seine Richtung stehen */
        if (lv > 1.0) { c->want_heading = lh; c->want_speed = bmin(vmax, lv + 0.1 * d); }
        else { c->want_speed = 0.0; c->want_face = lh; }
    } else if (d < 90.0 && c->want_speed > 0.0) {
        c->want_speed = bmin(vmax, bmax(lv + 0.15 * d, 3.0)); /* aufschliessen, nicht ueberholen */
    }
}

/* Kennzahlen je Lebens-Tick (nur Zaehler) */
static void eff(bot_state *s, int o, int64_t tick)
{
    if (s->ord_flags & 2) return;
    s->ord_flags |= 2;
    s->ctr.ord_eff_n[o]++;
    s->ctr.ord_eff_sum[o] += (uint32_t)(tick - s->ord_tick);
}

void bot_comm_count(bot_ctx *c)
{
    bot_state *s = c->s;
    int o = s->ord_leader >= 0 && s->ord >= 0 && s->ord <= BOT_ORD_DISENGAGE ? s->ord : 0;
    double dl;
    s->ctr.ord_ticks[o]++;
    if (!o || !bot_comm_leader_ok(c)) return;
    dl = dist2d(c->own->pos, c->w->vt[s->ord_leader].pos);
    s->ctr.ord_lead_n++;
    s->ctr.ord_lead_sum += (uint32_t)bmin(dl, 1e6);
    if (o == BOT_ORD_BACKUP && s->intent == BOT_INT_FOLLOW) {
        double df = dist2d(c->own->pos, s->goal);
        if (df <= 40.0) eff(s, o, c->tick);
        if (s->ord_flags & 2) { /* Formation halten: erst nach dem Aufschliessen */
            s->ctr.ord_fol_n++;
            s->ctr.ord_fol_sum += (uint32_t)bmin(df, 1e6);
        }
    }
    if (s->intent == BOT_INT_FOLLOW && dist2d(c->own->pos, s->goal) > 40.0 && bot_hypot2(c->own->vel.x, c->own->vel.z) < 1.5)
        s->ctr.ord_jam++; /* Stau/Feststecken: soll fahren, steht */
    if (s->intent == BOT_INT_FOLLOW && s->ord_pt >= 0 && s->ord_pt <= BOT_ORD_PT_HOLD) s->ctr.ord_pt_n[s->ord_pt]++;
    {
        int i;
        double rr = 2.0 * c->me->radius + 6.0;
        for (i = 0; i < BOT_MAX_VT; i++) {
            const bot_vt *v = &c->w->vt[i];
            if (i == s->platz || !v->present || !v->alive || v->side != s->side || dist2d(c->own->pos, v->pos) >= rr) continue;
            s->ctr.ord_close++; /* Gedraenge: ein Verbuendeter (Bot oder Fuehrer) dichter als 2 Rumpfradien + 6 m */
            break;
        }
    }
    if (o == BOT_ORD_DISPERSE && dl >= 100.0 && dl <= 300.0) eff(s, o, c->tick);
    if (o == BOT_ORD_ATTACK && s->ord_tgt >= 0 && s->target == s->ord_tgt && (c->fire_main || c->fire_sub)) {
        s->ctr.ord_tgt_fire++;
        eff(s, o, c->tick);
    }
}
