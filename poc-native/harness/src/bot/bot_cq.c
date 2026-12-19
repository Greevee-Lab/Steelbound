/* bot_cq.c - W893 BOT-CQ-BASES: Conquest - Bots spielen um die Basen (Einnahme, Halten, Wert).
 *
 * Regeln des Spiels (FUN_0002BB20, LOC_BOT_AI §48): je Platz waechst ein Einnahme-Fortschritt um 1 je Tick (mit Zusatzteil 0x1D um 2), solange der
 * VT lebt und im Radius der Basis steht (3D um das Basisobjekt); wer den Radius verlaesst, faellt auf 0. Stehen beide Seiten im Radius, wird die
 * Basis neutral und alle Fortschritte fallen auf 0 (Halten = drinstehen). Steht nur eine Seite drin, ist die Basis neutral, bis einer ihrer Plaetze
 * 600 erreicht (30 s); dann gehoert sie dieser Seite. Der Basiswert liegt in der Kasse der Seite, die zuletzt eingenommen hat: eine Einnahme durch
 * die andere Seite zieht ihn dort ab und schreibt ihn der Einnehmerseite gut (Unterschied 2 x Wert). Abschuesse kosten den VT-Preis. Eine leere
 * Kasse verliert die Partie, am Zeitende entscheidet die Kasse.
 *
 * Rollen je Taktik-Takt (jeder Bot rechnet dieselbe Verteilung aus dem geteilten Weltbild: Basenstand des Spiels wie auf der Karte, Lagen der
 * Verbuendeten, Gegner in Sicht des Teams (known); Reihenfolge bei Gleichstand nach Platz):
 *   TAKE    Einnehmer: in den Radius der Zielbasis und drin bleiben, bis sie uns gehoert; kaempft von dort.
 *   ESCORT  Begleiter: im Radius auf der Seite der Bedrohung (sein eigener Fortschritt laeuft mit - faellt der Einnehmer, nimmt er weiter ein).
 *   DEFEND  Verteidiger: in den Radius einer bedrohten eigenen Basis (ein Gegner nimmt sie gerade ein bzw. ist nahe) - drinstehen setzt den
 *           Fortschritt des Gegners auf 0.
 *   (die uebrigen spielen wie bisher: Front, Gefecht, Basen im Vorbeifahren)
 * Zielwahl nach Gewinn (Wert, doppelt bei einer Basis in der gegnerischen Kasse), Weg des naechsten Teammitglieds (Distanzfeld des Navigators) und
 * Gefahr (in den letzten 60 s gesehene Gegner nahe der Basis); eine angefangene Einnahme und das bisherige Ziel halten (kein Pendeln, vgl. W891).
 * Stufen: Rekrut nur ein Einnehmer; Veteran feste Rollen; Ass/Godlike zusaetzlich nach Kasse und Restzeit (Rueckstand, wenig Zeit: alle auf die
 * Zielbasis; Vorsprung, wenig Zeit: halten; eine Einnahme, die die gegnerische Kasse leert, zuerst; eine bedrohte Basis, deren Verlust die eigene
 * Kasse leert, zuerst verteidigen).
 */
#include "bot_internal.h"
#include <math.h>
#include <string.h>

#define CQ_CAP_T 600            /* Fortschritt bis zur Einnahme (Spiel) */
#define CQ_LATE_S 180.0         /* Ass: "wenig Restzeit" */
#define CQ_DANGER_R 600.0       /* Gefahr: bekannte Gegner bis hier um die Basis */
#define CQ_THREAT_R 450.0       /* eigene Basis bedroht: bekannter Gegner bis hier um den Radius */
#define CQ_KEEP 1.35            /* Haltefaktor bisheriges Ziel / angefangene Einnahme */
#define CQ_MEM_T 1200           /* Gefahr: zuletzt gesehene Gegner zaehlen so lange (Ticks, 60 s) */

static int cq_valid_base(const bot_base *b) { return b->value > 0 && b->zone_r > 1.0 && !b->locked; }

int bot_cq_active(const bot_ctx *c)
{
    const bot_world *w = c->w;
    int i;
    if (c->s->side < 0 || c->s->side > 1 || !(c->s->prof.feat & BOT_F_CQ)) return 0;
    if (!(w->valid & BOT_W_MODE) || w->mode != BOT_MODE_CONQUEST || !(w->valid & BOT_W_BASES) || !(w->valid & BOT_W_VTS)) return 0;
    for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++)
        if (cq_valid_base(&w->base[i])) return 1;
    return 0;
}

typedef struct cq_lage {
    int team[BOT_MAX_VT], n;     /* lebende Verbuendete mit mir, nach Platz */
    int tier;                    /* 0 Rekrut, 1 Veteran, 2 Ass/Godlike */
    double lead;                 /* eigene Kasse - gegnerische (0 = unbekannt) */
    double cash_me, cash_en;     /* Kassen (< 0 = unbekannt) */
    double tl;                   /* Restzeit (s), 1e9 = unbekannt */
    int att, def;                /* Index in w->base: Angriffsziel / bedrohte eigene Basis, -1 */
    double def_v;                /* Wert der Verteidigung (0 = keine) */
} cq_lage;

static int cq_mine(const bot_ctx *c, int j) { return j == c->s->platz || bot_ally(c, j); }

/* Weg von a zur Basis b (m): Distanzfeld des Navigators (Dijkstra je Basis und Mobilitaetsklasse ueber das Grobraster, Wasser/Hang kosten nach
 * Tiefe/Steigung, bot_nav_build) - eine Basis jenseits eines Flusses ist "weiter" als ihre Luftlinie (Labor c2 M02: der Einnehmer der Seite 1
 * stand 150 s im Wasser auf dem Weg zu einer 1,8 km entfernten Basis). Ohne Distanzfeld die Luftlinie; < 0 = unerreichbar */
static double cq_path_d(const bot_ctx *c, const bot_base *b, bot_vec3 a, int type)
{
    const bot_map *m = c->m;
    int k, ci, cj, mc = type >= 0 && type < m->n_vts ? m->vcaps[type].mclass : c->me->mclass;
    double d = dist2d(a, b->pos);
    if (!(m->valid & BOT_M_GOALS) || mc < 0 || mc >= BOT_NAV_CLASSES || !bot_nav_cell(m, a.x, a.z, &ci, &cj)) return d;
    for (k = 0; k < m->n_goals && k < BOT_MAX_GOALS; k++) {
        unsigned v;
        if (m->goal_kind[k] != BOT_GOAL_BASE || dist2d(m->goal[k], b->pos) > 1.0) continue;
        v = m->dist[mc][k][cj * m->nw + ci];
        if (v >= 0xFFFFu) return -1.0;
        return bmax(d, (double)v / 10.0 * m->n_cell);
    }
    return d;
}

/* Weg des naechsten Teammitglieds zur Basis b (m), < 0 = fuer keinen erreichbar */
static double cq_team_d(const bot_ctx *c, const cq_lage *L, const bot_base *b)
{
    double bd = 1e18;
    int i;
    for (i = 0; i < L->n; i++) {
        const bot_vt *v = &c->w->vt[L->team[i]];
        double d = cq_path_d(c, b, v->pos, v->type);
        if (d >= 0.0) bd = bmin(bd, d);
    }
    return bd < 1e17 ? bd : -1.0;
}

/* bekannte (Team-Sicht) Gegner bis r um p */
static int cq_enemies_near(const bot_ctx *c, bot_vec3 p, double r)
{
    int i, n = 0;
    for (i = 0; i < BOT_MAX_VT; i++)
        if (bot_enemy(c, i) && (c->s->known & (1u << i)) && dist2d(c->w->vt[i].pos, p) <= r) n++;
    return n;
}

/* Gefahr an einer Basis: lebende Gegner, die das Team in den letzten CQ_MEM_T Ticks bis r um p gesehen hat (letzte bekannte Lage, bot_sense
 * last_seen) - auch wenn sie gerade niemand sieht. Labor c3 M00/M09: der Einnehmer der Seite 1 nahm die naechste Gegnerbasis, an der Seite 0
 * nach ihrer Neustartregel (W702) immer wieder ausrueckte; er fiel dort ein ums andere Mal, die Gefahr galt nur im Blick */
static int cq_danger(const bot_ctx *c, bot_vec3 p, double r)
{
    int i, n = 0;
    for (i = 0; i < BOT_MAX_VT; i++) {
        if (!bot_enemy(c, i)) continue;
        if ((c->s->known & (1u << i)) ? dist2d(c->w->vt[i].pos, p) <= r
                                      : c->tick - c->s->last_seen_tick[i] <= CQ_MEM_T && dist2d(c->s->last_seen[i], p) <= r) n++;
    }
    return n;
}

/* Gewinn einer Einnahme fuer meine Seite (in Kassenpunkten): Wert aus der gegnerischen Kasse zaehlt doppelt; eine eigene, neutral gewordene Basis
 * zurueckholen bringt keine Punkte, nimmt dem Gegner aber die Einnahme (sein Gewinn waere 2 x Wert) und gibt den Neustartpunkt zurueck */
static double cq_gain(const bot_ctx *c, const bot_base *b)
{
    int me = c->s->side;
    if (b->owner == me || !cq_valid_base(b)) return 0.0;
    if (b->holder == 1 - me) return 2.0 * b->value;
    if (b->holder == me) return 0.75 * b->value;
    return (double)b->value;
}

static void cq_read(const bot_ctx *c, cq_lage *L)
{
    const bot_world *w = c->w;
    int j, me = c->s->side;
    memset(L, 0, sizeof *L);
    for (j = 0; j < BOT_MAX_VT; j++)
        if (cq_mine(c, j)) L->team[L->n++] = j;
    L->tier = c->s->prof.model < 0 ? 0 : c->s->prof.model > 2 ? 2 : c->s->prof.model;
    L->cash_me = L->cash_en = -1.0;
    if (w->valid & BOT_W_SIDE_PTS) {
        L->cash_me = w->side_pts[me];
        L->cash_en = w->side_pts[1 - me];
        L->lead = L->cash_me - L->cash_en;
    }
    L->tl = (w->valid & BOT_W_TIME) && w->time_left >= 0.0 ? w->time_left : 1e9;
    L->att = L->def = -1;
}

/* Angriffsziel: hoechster Gewinn / (Weg, Gefahr); angefangene Einnahme (eigener Fortschritt) und das bisherige Ziel halten */
static void cq_pick_attack(const bot_ctx *c, cq_lage *L)
{
    const bot_world *w = c->w;
    double best = 0.0;
    int i;
    for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
        const bot_base *b = &w->base[i];
        double g = cq_gain(c, b), d, sc;
        int nd;
        if (g <= 0.0) continue;
        d = cq_team_d(c, L, b);
        if (d < 0.0) continue; /* unerreichbar */
        nd = cq_danger(c, b->pos, CQ_DANGER_R);
        sc = g / (1.0 + d / 1500.0) / (1.0 + 0.5 * nd);
        if (b->cap_own > 0) sc *= CQ_KEEP + (double)b->cap_own / CQ_CAP_T; /* schon angefangen: dranbleiben */
        if (c->s->cq_tgt == b->gi + 1) sc *= CQ_KEEP;                       /* bisheriges Ziel */
        if (L->tier >= 2 && L->cash_en >= 0.0 && b->holder == 1 - c->s->side && b->value >= L->cash_en) sc *= 3.0; /* leert die gegnerische Kasse */
        if (sc > best + 1e-9) { best = sc; L->att = i; }
    }
}

/* bedrohte eigene Basis (meine Kasse haelt ihren Wert, bzw. sie gehoert uns): ein Gegner nimmt sie ein (Kartenanzeige) oder ist bekannt nahe */
static void cq_pick_defend(const bot_ctx *c, cq_lage *L)
{
    const bot_world *w = c->w;
    int i, me = c->s->side;
    double best = 0.0;
    for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
        const bot_base *b = &w->base[i];
        double v, sc;
        int ne;
        if (!cq_valid_base(b) || (b->owner != me && b->holder != me)) continue;
        ne = cq_enemies_near(c, b->pos, b->zone_r + CQ_THREAT_R);
        if (b->cap_enemy <= 0 && ne == 0) continue;
        v = b->holder == me ? 2.0 * b->value : (double)b->value; /* Verlust: Wert weg und beim Gegner */
        sc = v * (1.0 + (double)b->cap_enemy / CQ_CAP_T) / (1.0 + bmax(cq_team_d(c, L, b), 0.0) / 1500.0);
        if (L->tier >= 2 && L->cash_me >= 0.0 && b->holder == me && b->value >= L->cash_me) sc *= 3.0; /* Verlust leert meine Kasse */
        if (sc > best + 1e-9) { best = sc; L->def = i; L->def_v = v; }
    }
}

/* k naechste noch freie Teammitglieder zu p bekommen die Rolle r (Gleichstand: kleinerer Platz) */
static void cq_assign_near(const bot_ctx *c, const cq_lage *L, int role[BOT_MAX_VT], bot_vec3 p, int k, int r)
{
    while (k-- > 0) {
        int i, best = -1;
        double bd = 1e18;
        for (i = 0; i < L->n; i++) {
            int j = L->team[i];
            double d;
            if (role[j] != BOT_CQ_NONE) continue;
            d = dist2d(c->w->vt[j].pos, p);
            if (d < bd - 1e-6) { bd = d; best = j; }
        }
        if (best < 0) return;
        role[best] = r;
    }
}

static int cq_free(const cq_lage *L, const int role[BOT_MAX_VT])
{
    int i, n = 0;
    for (i = 0; i < L->n; i++) n += role[L->team[i]] == BOT_CQ_NONE;
    return n;
}

/* Rollen fuer das ganze Team (dieselbe Rechnung auf jedem Bot) */
static void cq_assign(const bot_ctx *c, cq_lage *L, int role[BOT_MAX_VT])
{
    const bot_world *w = c->w;
    int i, k, late = L->tier >= 2 && L->tl < CQ_LATE_S;
    for (i = 0; i < BOT_MAX_VT; i++) role[i] = BOT_CQ_NONE;
    cq_pick_attack(c, L);
    if (L->tier >= 1) cq_pick_defend(c, L);
    if (L->def >= 0) { /* Verteidigung zuerst: ein Verteidiger, Ass bei laufender Einnahme bzw. Vorsprung kurz vor Schluss zwei */
        k = 1;
        if (L->tier >= 2 && L->n >= 4 && (w->base[L->def].cap_enemy > CQ_CAP_T / 2 || (late && L->lead > 0.0))) k = 2;
        cq_assign_near(c, L, role, w->base[L->def].pos, k, BOT_CQ_DEFEND);
    }
    if (L->att >= 0 && cq_free(L, role) > 0) {
        if (late && L->lead > 0.0 && L->def < 0 && cq_free(L, role) >= 2) { /* Ass, Vorsprung, wenig Zeit: halten - nur der Einnehmer greift an */
            cq_assign_near(c, L, role, w->base[L->att].pos, 1, BOT_CQ_TAKE);
            return;
        }
        cq_assign_near(c, L, role, w->base[L->att].pos, 1, BOT_CQ_TAKE);
        if (L->tier >= 1) {
            k = L->n >= 4 ? 2 : L->n >= 3 ? 1 : 0;
            if (late && L->lead < 0.0) k = BOT_MAX_VT; /* Rueckstand, wenig Zeit: alle auf die Zielbasis */
            cq_assign_near(c, L, role, w->base[L->att].pos, k, BOT_CQ_ESCORT);
        }
    }
}

static int cq_ok(const bot_ctx *c, bot_vec3 p)
{
    return bot_nav_passable(c->m, c->me->mclass, p.x, p.z) && !bot_building_hit(c->m, p.x, p.z, c->me->radius + 4.0);
}

static bot_vec3 cq_polar(bot_vec3 o, double yaw, double d)
{
    bot_vec3 p;
    p.x = o.x + bot_sin(yaw) * d;
    p.z = o.z + bot_cos(yaw) * d;
    p.y = o.y;
    return p;
}

/* befahrbarer Punkt im Radius nahe p (Ringe um p, hoechstens rmax um die Basismitte o), sonst p */
static bot_vec3 cq_near_ok(const bot_ctx *c, bot_vec3 o, bot_vec3 p, double rmax)
{
    int k;
    if (cq_ok(c, p)) return p;
    for (k = 0; k < 24; k++) {
        bot_vec3 q = cq_polar(p, (k % 8) * 0.785398163, 15.0 * (1 + k / 8));
        if (dist2d(q, o) <= rmax && cq_ok(c, q)) return q;
    }
    return p;
}

/* naechster bekannter Gegner zu p, sonst Mitte der gegnerischen Basen (bzw. die Basis selbst) */
static bot_vec3 cq_threat(const bot_ctx *c, bot_vec3 p)
{
    const bot_world *w = c->w;
    bot_vec3 t = p;
    double bd = 1e18, ex = 0.0, ez = 0.0;
    int i, ne = 0;
    for (i = 0; i < BOT_MAX_VT; i++) {
        double d;
        if (!bot_enemy(c, i) || !(c->s->known & (1u << i))) continue;
        d = dist2d(w->vt[i].pos, p);
        if (d < bd) { bd = d; t = w->vt[i].pos; }
    }
    if (bd < 1e17) return t;
    for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++)
        if (w->base[i].owner == 1 - c->s->side) { ex += w->base[i].pos.x; ez += w->base[i].pos.z; ne++; }
    if (ne) { t.x = ex / ne; t.z = ez / ne; }
    return t;
}

/* W918 Block 3 (Profil w_escort, LOC_BOT_AI §52.7): Begleiter schirmt den Einnehmer ab. Messung main: Einnehmer kommen spaet an (erster Fortschritt
 * ~300 s), die Begleiter fahren direkt in den Radius der Zielbasis und sind auf dem Weg nicht beim Einnehmer. Ist der verbuendete Einnehmer derselben
 * Basis noch unterwegs (ausserhalb Radius + 150 m) und ein bekannter Gegner (Team-Weltbild) hoechstens BOT_ESC_SCREEN_R x w_escort vom Einnehmer weg,
 * faehrt der Begleiter auf einen Punkt BOT_ESC_SCREEN_D m (hoechstens halber Abstand) vor dem Einnehmer Richtung des naechsten solchen Gegners,
 * seitlich je Begleiter (+-0,35 rad) - zwischen Einnehmer und Gegner. Aufwand: eine Schleife ueber die Plaetze je Taktik-Takt. 1 = Ziel gesetzt. */
static int cq_screen(bot_ctx *c, const cq_lage *L, const int role[BOT_MAX_VT], const bot_base *b, int idx)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    double r = BOT_ESC_SCREEN_R * bclamp(s->prof.w_escort, 0.0, 1.0), bd = 1e18, d;
    int i, tk = -1;
    bot_vec3 tp, ep = {0};
    for (i = 0; i < L->n; i++)
        if (role[L->team[i]] == BOT_CQ_TAKE && L->team[i] != s->platz && w->vt[L->team[i]].alive && w->vt[L->team[i]].present) { tk = L->team[i]; break; }
    if (tk < 0) return 0;
    tp = w->vt[tk].pos;
    if (dist2d(tp, b->pos) < b->zone_r + 150.0) return 0; /* Einnehmer schon an der Basis: Begleiter in den Radius wie vorher */
    s->ctr.es_plan++;
    for (i = 0; i < BOT_MAX_VT; i++) {
        if (!bot_enemy(c, i) || !(s->known & (1u << i)) || !w->vt[i].alive) continue;
        d = dist2d(w->vt[i].pos, tp);
        if (d < bd) { bd = d; ep = w->vt[i].pos; }
    }
    if (bd > r) return 0;
    d = bmin(BOT_ESC_SCREEN_D, 0.5 * bd);
    s->cq_goal = cq_near_ok(c, tp, cq_polar(tp, bearing(tp, ep) + ((idx & 1) ? -0.35 : 0.35), d), d + 45.0);
    s->ctr.es_screen++;
    s->es_on = 1;
    return 1;
}

void bot_cq_plan(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    cq_lage L;
    int role[BOT_MAX_VT], r, i, idx = 0, bi;
    bot_vec3 me;
    if (!bot_cq_active(c)) { s->cq_role = BOT_CQ_NONE; s->cq_tgt = 0; return; }
    s->es_on = 0; /* W918 Block 6: wird nur von cq_screen gesetzt */
    cq_read(c, &L);
    cq_assign(c, &L, role);
    r = role[s->platz];
    me = w->vt[s->platz].pos;
    if (r != s->cq_role) s->cq_t = (int)c->tick;
    s->cq_role = r;
    if (r >= 0 && r < BOT_CQ_N) s->ctr.cq_role[r]++;
    bi = r == BOT_CQ_DEFEND ? L.def : r == BOT_CQ_NONE ? -1 : L.att;
    s->cq_tgt = bi >= 0 ? w->base[bi].gi + 1 : 0;
    if (bi < 0) return;
    {
        const bot_base *b = &w->base[bi];
        double rin = bmax(b->zone_r * 0.45, 10.0);
        switch (r) {
        case BOT_CQ_TAKE:
        case BOT_CQ_DEFEND:
            /* in den Radius: zur Mitte; wer schon einnimmt (Fortschritt), bleibt stehen, solange er gut drin ist */
            if (b->cap_me > 0 && dist2d(me, b->pos) < rin) s->cq_goal = me;
            else s->cq_goal = cq_near_ok(c, b->pos, b->pos, rin);
            break;
        case BOT_CQ_ESCORT: /* im Radius Richtung Bedrohung, seitlich je Begleiter */
            for (i = 0; i < L.n && L.team[i] != s->platz; i++) idx += role[L.team[i]] == BOT_CQ_ESCORT;
            if (s->prof.w_escort > 0.0 && cq_screen(c, &L, role, b, idx)) break; /* W918 Block 3: Einnehmer abschirmen */
            s->cq_goal = cq_near_ok(c, b->pos, cq_polar(b->pos, bearing(b->pos, cq_threat(c, b->pos)) + ((idx & 1) ? -0.8 : 0.8), rin), rin);
            break;
        default:
            break;
        }
    }
}

static const bot_base *cq_base(const bot_ctx *c)
{
    int i;
    for (i = 0; c->s->cq_tgt > 0 && i < c->w->n_bases && i < BOT_MAX_BASES; i++)
        if (c->w->base[i].gi + 1 == c->s->cq_tgt) return &c->w->base[i];
    return 0;
}

/* W918 Begleiter kaempft im Kontakt (w_escfight, cq_esc_fight) in W938 entfernt (Standard 0, verworfen, LOC_BOT_AI §52.3, §54) */

/* Modusziel vor dem Kampf: 1 = Absicht/Ziel gesetzt (Waffen feuern weiter auf das Ziel der Zielwahl) */
int bot_cq_decide(bot_ctx *c, int combat)
{
    bot_state *s = c->s;
    const bot_base *b;
    double d;
    int tier;
    if (s->cq_role == BOT_CQ_NONE || !bot_cq_active(c) || !(b = cq_base(c))) return 0;
    tier = s->prof.model < 0 ? 0 : s->prof.model > 2 ? 2 : s->prof.model;
    d = dist2d(c->own->pos, b->pos);
    switch (s->cq_role) {
    case BOT_CQ_TAKE:
        /* der Rekrut laesst sich auf dem Weg in Gefechte ziehen; Veteran/Ass fahren weiter und feuern im Fahren; im Radius bleibt jeder drin */
        if (combat && tier == 0 && d > b->zone_r + 300.0) return 0;
        break;
    case BOT_CQ_DEFEND:
        /* Gegner nimmt ein: hinein (drinstehen setzt seinen Fortschritt auf 0); sonst an der Leine kaempfen */
        if (combat && b->cap_enemy <= 0 && d < b->zone_r + 250.0 && dist2d(c->tpos, b->pos) < b->zone_r + 450.0) return 0;
        break;
    case BOT_CQ_ESCORT:
        if (combat && d < b->zone_r + 150.0 && dist2d(c->tpos, b->pos) < b->zone_r + 400.0) return 0; /* an der Basis: normal kaempfen */
        break;
    default:
        return 0;
    }
    s->intent = BOT_INT_BASE;
    s->goal = s->cq_goal;
    return 1;
}

/* Ankunftsradius der Bewegung mit Absicht BOT_INT_BASE: Einnehmer/Verteidiger nahe an die Mitte (im Radius), sonst wie bisher */
double bot_cq_arrive(const bot_ctx *c)
{
    const bot_base *b;
    if (c->s->cq_role == BOT_CQ_NONE || !(b = cq_base(c))) return 20.0;
    return bclamp(b->zone_r * 0.2, 6.0, 20.0);
}

/* im Radius der Rollenbasis (2D mit Abstand zur Kante) - Einnehmer/Verteidiger bleiben stehen und drehen zum Ziel */
int bot_cq_holding(const bot_ctx *c)
{
    const bot_base *b;
    if ((c->s->cq_role != BOT_CQ_TAKE && c->s->cq_role != BOT_CQ_DEFEND) || !(b = cq_base(c))) return 0;
    return dist2d(c->own->pos, b->pos) < b->zone_r * 0.6 && (b->cap_me > 0 || b->owner == c->s->side);
}
