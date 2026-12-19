/* bot_ctc.c - W890 BOT-CTC (GitHub #264): Capture the Container - Bots spielen das Modusziel.
 *
 * Regeln des Spiels (FUN_00017E00, LOC_BOTS_VERHALTEN §CTC): je Seite ein Container an ihrer Heimatbasis. Ein VT nimmt einen Container beim
 * Beruehren auf (VT+0xA0 Bit 18/17); gewertet wird der GEGNERISCHE Container innerhalb 50 m einer Basis der eigenen Seite - nur solange der
 * eigene Container nicht beim Gegner ist. Die Wertung senkt den Bestand der Gegenseite und setzt den Container heim; ein liegengelassener
 * Container kehrt nach 2400 Ticks heim.
 *
 * Rollen je Taktik-Takt (jeder Bot rechnet dieselbe Verteilung aus dem geteilten Weltbild: Lagen der Verbuendeten, Traeger, Container - nur
 * Spielzustand, auf allen Clients gleich; Reihenfolge bei Gleichstand nach Platz):
 *   RUN        Traeger des gegnerischen Containers: auf dem kuerzesten Weg zur naechsten Wertungsbasis, Kampf nur nebenbei.
 *   INTERCEPT  eigener Container beim Gegner: Traeger abfangen (Veteran: vorausberechnete Lage, Ass: Schnittpunkt auf seinem Heimweg).
 *   ESCORT     Begleiter des eigenen Traegers (vor ihm Richtung Bedrohung).
 *   FETCH      Holer: zum gegnerischen Container (daheim oder liegengelassen) und darueber fahren.
 *   DEFEND     Verteidiger: vor dem eigenen Container Richtung Gegner, an der Leine.
 * Stufen: Rekrut holt und bringt heim (alle ausser dem Traeger holen, Kampf geht vor); Veteran feste Rollen; Ass/Godlike zusaetzlich nach Lage
 * (Rueckstand und wenig Restzeit: alle holen; Vorsprung und wenig Restzeit: halten; mehr Abfaenger, Schnittpunkt statt Hinterherfahren).
 */
#include "bot_internal.h"
#include <math.h>
#include <string.h>

#define CTC_HOME_R 40.0        /* Container gilt als daheim (m, eben) */
#define CTC_RUN_ARRIVE 12.0    /* Traeger: Ankunft an der Basismitte (Wertung bei 50 m in 3D, der Container sitzt ueber dem VT) */
#define CTC_FETCH_ARRIVE 2.0   /* Holer: ueber den Container fahren (Aufnahme beim Beruehren) */
#define CTC_DEF_R 110.0        /* Verteidiger: Abstand vor dem eigenen Container Richtung Gegner */
#define CTC_ESC_R 60.0         /* Begleiter: Abstand vor dem Traeger Richtung Bedrohung */
#define CTC_LATE_S 150.0       /* Ass: "wenig Restzeit" */
#define CTC_STAGE_R 1200.0     /* Holer: ab hier (Abstand zum gegnerischen Container) nur mit Begleitern weiter */
#define CTC_GROUP_R 220.0      /* Begleiter gilt als dabei */
#define CTC_WAIT_T 600         /* Holer wartet hoechstens so viele Ticks (30 s) */

static double ctc_hyp(double x, double z) { return sqrt(x * x + z * z); }

static int ctc_find(const bot_world *w, int side)
{
    int k;
    for (k = 0; k < w->n_containers && k < BOT_MAX_CONTAINERS; k++)
        if (w->container[k].side == side) return k;
    return -1;
}

int bot_ctc_active(const bot_ctx *c)
{
    const bot_world *w = c->w;
    if (c->s->side < 0 || c->s->side > 1 || !(c->s->prof.feat & BOT_F_CTC)) return 0;
    if (!(w->valid & BOT_W_MODE) || w->mode != BOT_MODE_CTC || !(w->valid & BOT_W_CONTAINERS) || !(w->valid & BOT_W_VTS)) return 0;
    return ctc_find(w, 0) >= 0 && ctc_find(w, 1) >= 0;
}

typedef struct ctc_lage {
    const bot_container *own, *en;
    int team[BOT_MAX_VT], n;     /* lebende Verbuendete mit mir, nach Platz */
    int runner;                  /* Verbuendeter (oder ich), der den gegnerischen Container traegt, -1 */
    int ecar;                    /* Gegner, der meinen Container traegt, -1 */
    int own_held;                /* mein Container bei einem Verbuendeten (bzw. mir) */
    int tier;                    /* Gefechtsmodell der Stufe: 0 Rekrut, 1 Veteran, 2 Ass/Godlike */
    double lead;                 /* Vorsprung (eigener Bestand - gegnerischer), 0 = unbekannt/gleich */
    double tl;                   /* Restzeit (s), 1e9 = unbekannt */
} ctc_lage;

static int ctc_mine(const bot_ctx *c, int j) { return j == c->s->platz || bot_ally(c, j); }

static void ctc_read(const bot_ctx *c, ctc_lage *L)
{
    const bot_world *w = c->w;
    int j, me = c->s->side;
    memset(L, 0, sizeof *L);
    L->own = &w->container[ctc_find(w, me)];
    L->en = &w->container[ctc_find(w, 1 - me)];
    for (j = 0; j < BOT_MAX_VT; j++)
        if (ctc_mine(c, j)) L->team[L->n++] = j;
    L->runner = L->en->carrier >= 0 && L->en->carrier < BOT_MAX_VT && ctc_mine(c, L->en->carrier) ? L->en->carrier : -1;
    L->ecar = L->own->carrier >= 0 && L->own->carrier < BOT_MAX_VT && bot_enemy(c, L->own->carrier) ? L->own->carrier : -1;
    L->own_held = L->own->carrier >= 0 && L->own->carrier < BOT_MAX_VT && ctc_mine(c, L->own->carrier);
    L->tier = c->s->prof.model < 0 ? 0 : c->s->prof.model > 2 ? 2 : c->s->prof.model;
    L->lead = L->own->stock >= 0 && L->en->stock >= 0 ? (double)(L->own->stock - L->en->stock) : 0.0;
    L->tl = (w->valid & BOT_W_TIME) && w->time_left >= 0.0 ? w->time_left : 1e9;
}

/* k naechste noch freie Teammitglieder zu p bekommen die Rolle r (Gleichstand: kleinerer Platz) */
static void ctc_pick(const bot_ctx *c, const ctc_lage *L, int role[BOT_MAX_VT], bot_vec3 p, int k, int r)
{
    while (k-- > 0) {
        int i, best = -1;
        double bd = 1e18;
        for (i = 0; i < L->n; i++) {
            int j = L->team[i];
            double d;
            if (role[j] != BOT_CTC_NONE) continue;
            d = dist2d(c->w->vt[j].pos, p);
            if (d < bd - 1e-6) { bd = d; best = j; }
        }
        if (best < 0) return;
        role[best] = r;
    }
}

static int ctc_free(const ctc_lage *L, const int role[BOT_MAX_VT])
{
    int i, n = 0;
    for (i = 0; i < L->n; i++) n += role[L->team[i]] == BOT_CTC_NONE;
    return n;
}

/* Spitze der Gruppe: Traeger, sonst der (erste) Holer; -1 = keiner */
static int ctc_lead(const ctc_lage *L, const int role[BOT_MAX_VT])
{
    int i;
    if (L->runner >= 0) return L->runner;
    for (i = 0; i < L->n; i++)
        if (role[L->team[i]] == BOT_CTC_FETCH) return L->team[i];
    return -1;
}

/* Rollen fuer das ganze Team (dieselbe Rechnung auf jedem Bot) */
static void ctc_assign(const bot_ctx *c, const ctc_lage *L, int role[BOT_MAX_VT])
{
    int i, rem, k;
    for (i = 0; i < BOT_MAX_VT; i++) role[i] = BOT_CTC_NONE;
    if (L->runner >= 0) role[L->runner] = BOT_CTC_RUN;
    if (L->own_held && L->own->carrier != L->runner) role[L->own->carrier] = BOT_CTC_DEFEND; /* eigener Container bei uns: daheim halten */
    rem = ctc_free(L, role);
    if (L->tier == 0) { /* Rekrut: alle holen (bzw. dem Traeger meines Containers hinterher), Kampf geht vor */
        if (L->ecar >= 0) ctc_pick(c, L, role, c->w->vt[L->ecar].pos, (rem + 1) / 2, BOT_CTC_INTERCEPT);
        ctc_pick(c, L, role, L->en->pos, BOT_MAX_VT, L->runner >= 0 ? BOT_CTC_ESCORT : BOT_CTC_FETCH);
        return;
    }
    if (L->ecar >= 0) { /* ohne den eigenen Container wertet unser Traeger nicht: Abfangen hat Vorrang */
        if (L->runner >= 0) k = rem >= 2 ? rem - 1 : rem;                          /* einer bleibt beim Traeger */
        else k = (rem + 1) / 2 + (L->tier >= 2 && rem >= 4 ? 1 : 0); /* Ass: einer mehr */
        if (k < 1) k = 1;
        ctc_pick(c, L, role, c->w->vt[L->ecar].pos, k, BOT_CTC_INTERCEPT);
    }
    if (L->runner >= 0) {
        k = L->n >= 4 ? 2 : L->n >= 3 ? 1 : 0;
        if (L->tier >= 2 && L->tl < CTC_LATE_S && L->lead >= 0.0) k++; /* Ass: Wertung sichern */
        ctc_pick(c, L, role, c->w->vt[L->runner].pos, k, BOT_CTC_ESCORT);
    } else { /* Angriff in der Gruppe: ein Holer + Begleiter (Laufspur v2_C4A3L: ein einzelner Holer kam gegen zwei Verteidiger in 20 min nie
              * naeher als 576 m an den Container) */
        int f;
        k = L->n >= 5 ? 3 : L->n >= 3 ? 2 : 1;
        if (L->tier >= 2 && L->tl < CTC_LATE_S) {
            if (L->lead < 0.0) k = BOT_MAX_VT;           /* Rueckstand, wenig Zeit: alle greifen an */
            else if (L->lead > 0.0) k = 1;               /* Vorsprung, wenig Zeit: halten */
        }
        ctc_pick(c, L, role, L->en->pos, 1, BOT_CTC_FETCH);
        f = ctc_lead(L, role);
        if (f >= 0) ctc_pick(c, L, role, c->w->vt[f].pos, k - 1, BOT_CTC_ESCORT);
    }
    ctc_pick(c, L, role, L->own->pos, BOT_MAX_VT, BOT_CTC_DEFEND);
}

static int ctc_ok(const bot_ctx *c, bot_vec3 p)
{
    return bot_nav_passable(c->m, c->me->mclass, p.x, p.z) && !bot_building_hit(c->m, p.x, p.z, c->me->radius + 4.0);
}

static bot_vec3 ctc_polar(bot_vec3 o, double yaw, double d)
{
    bot_vec3 p;
    p.x = o.x + bot_sin(yaw) * d;
    p.z = o.z + bot_cos(yaw) * d;
    p.y = o.y;
    return p;
}

/* befahrbarer Punkt nahe p (Ringe um p), sonst p */
static bot_vec3 ctc_near_ok(const bot_ctx *c, bot_vec3 p)
{
    int k;
    if (ctc_ok(c, p)) return p;
    for (k = 0; k < 24; k++) {
        bot_vec3 q = ctc_polar(p, (k % 8) * 0.785398163, 30.0 * (1 + k / 8));
        if (ctc_ok(c, q)) return q;
    }
    return p;
}

/* naechster bekannter Gegner zu p, sonst gegnerische Heimat */
static bot_vec3 ctc_threat(const bot_ctx *c, const ctc_lage *L, bot_vec3 p)
{
    bot_vec3 t = L->en->home;
    double bd = 1e18;
    int i;
    for (i = 0; i < BOT_MAX_VT; i++) {
        double d;
        if (!bot_enemy(c, i) || !(c->s->known & (1u << i))) continue;
        d = dist2d(c->w->vt[i].pos, p);
        if (d < bd) { bd = d; t = c->w->vt[i].pos; }
    }
    return t;
}

/* naechste Wertungsbasis fuer den Traeger von ct (zone), sonst meine Heimat */
static bot_vec3 ctc_zone(const bot_container *ct, bot_vec3 from, bot_vec3 fallback)
{
    bot_vec3 z = fallback;
    double bd = 1e18;
    int k;
    for (k = 0; k < ct->n_zone && k < BOT_CTC_ZONES; k++) {
        double d = dist2d(from, ct->zone[k]);
        if (d < bd) { bd = d; z = ct->zone[k]; }
    }
    return z;
}

/* Abfangpunkt: Veteran die vorausberechnete Lage (Tempo x Fahrzeit, hoechstens 8 s), Ass der erste Punkt auf dem Heimweg des Traegers (zu seiner
 * naechsten Wertungsbasis), den ich vor ihm erreiche */
static bot_vec3 ctc_intercept(const bot_ctx *c, const ctc_lage *L)
{
    const bot_vt *e = &c->w->vt[L->ecar];
    bot_vec3 me = c->w->vt[c->s->platz].pos, p = e->pos;
    double vm = bmax(c->me->v_max, 5.0), d = dist2d(me, e->pos), t = bclamp(d / vm, 0.0, 8.0);
    if (L->tier >= 2) {
        bot_vec3 z = ctc_zone(L->own, e->pos, L->en->home);
        double ve = bmax(ctc_hyp(e->vel.x, e->vel.z), 8.0), len = dist2d(e->pos, z);
        int k;
        for (k = 1; k <= 8; k++) {
            bot_vec3 q;
            double f = (double)k / 8.0;
            q.x = e->pos.x + (z.x - e->pos.x) * f;
            q.z = e->pos.z + (z.z - e->pos.z) * f;
            q.y = e->pos.y;
            if (dist2d(me, q) / vm <= f * len / ve) return q;
        }
        return z; /* nicht vor ihm: an seiner Wertungsbasis stellen */
    }
    p.x += e->vel.x * t;
    p.z += e->vel.z * t;
    return p;
}

void bot_ctc_plan(bot_ctx *c)
{
    bot_state *s = c->s;
    ctc_lage L;
    int role[BOT_MAX_VT], r, i, idx = 0;
    bot_vec3 me;
    s->ctc_hold = 0;
    if (!bot_ctc_active(c)) { s->ctc_role = BOT_CTC_NONE; s->ctc_wait = 0; return; }
    ctc_read(c, &L);
    ctc_assign(c, &L, role);
    r = role[s->platz];
    me = c->w->vt[s->platz].pos;
    if (r != s->ctc_role) s->ctc_t = (int)c->tick;
    if (r != BOT_CTC_FETCH) s->ctc_wait = 0;
    s->ctc_role = r;
    switch (r) {
    case BOT_CTC_RUN:
        s->ctc_goal = ctc_zone(L.en, me, L.own->home);
        break;
    case BOT_CTC_FETCH: {
        /* vor der gegnerischen Verteidigung (CTC_STAGE_R) auf die Begleiter warten (hoechstens CTC_WAIT_T), dann gemeinsam hinein */
        double de = 1e18, dc = dist2d(me, L.en->pos);
        int n_esc = 0;
        for (i = 0; i < L.n; i++)
            if (role[L.team[i]] == BOT_CTC_ESCORT) { n_esc++; de = bmin(de, dist2d(me, c->w->vt[L.team[i]].pos)); }
        if (dc > CTC_STAGE_R + 300.0) s->ctc_wait = 0;
        s->ctc_hold = 0;
        if (L.tier >= 1 && n_esc > 0 && dc < CTC_STAGE_R && de > CTC_GROUP_R &&
            (s->ctc_wait == 0 || c->tick - s->ctc_wait < CTC_WAIT_T)) {
            if (s->ctc_wait == 0) s->ctc_wait = (int)c->tick;
            s->ctc_hold = 1;
        }
        s->ctc_goal = s->ctc_hold ? me : L.en->pos;
        break;
    }
    case BOT_CTC_ESCORT: {
        int f = ctc_lead(&L, role);
        bot_vec3 cp = f >= 0 ? c->w->vt[f].pos : L.en->pos;
        if (L.runner >= 0) s->ctc_goal = ctc_near_ok(c, ctc_polar(cp, bearing(cp, ctc_threat(c, &L, cp)), CTC_ESC_R));
        else { /* neben dem Holer Richtung Container, Seiten je Begleiter */
            for (i = 0; i < L.n && L.team[i] != s->platz; i++) idx += role[L.team[i]] == BOT_CTC_ESCORT;
            s->ctc_goal = ctc_near_ok(c, ctc_polar(cp, bearing(cp, L.en->pos) + ((idx & 1) ? -0.9 : 0.9), CTC_ESC_R));
        }
        break;
    }
    case BOT_CTC_INTERCEPT:
        s->ctc_goal = L.ecar >= 0 ? ctc_intercept(c, &L) : L.own->pos;
        break;
    case BOT_CTC_DEFEND: {
        bot_vec3 o = L.own_held ? L.own->home : L.own->pos;
        double lat;
        for (i = 0; i < L.n && L.team[i] != s->platz; i++) idx += role[L.team[i]] == BOT_CTC_DEFEND; /* Auffaechern je Verteidiger */
        lat = 0.6 * (double)((idx % 3) == 0 ? 0 : (idx % 3) == 1 ? 1 : -1);
        s->ctc_goal = ctc_near_ok(c, ctc_polar(o, bearing(o, L.en->home) + lat, L.own_held || dist2d(L.own->pos, L.own->home) > CTC_HOME_R ? 40.0 : CTC_DEF_R));
        break;
    }
    default:
        break;
    }
}

/* Modusziel vor dem Kampf: 1 = Absicht/Ziel gesetzt (Waffen feuern weiter auf das Ziel der Zielwahl) */
int bot_ctc_decide(bot_ctx *c, int combat)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    ctc_lage L;
    bot_vec3 me;
    int tier;
    if (s->ctc_role == BOT_CTC_NONE || !bot_ctc_active(c)) return 0;
    ctc_read(c, &L);
    tier = L.tier;
    me = w->vt[s->platz].pos;
    switch (s->ctc_role) {
    case BOT_CTC_RUN: /* immer heim */
        s->intent = BOT_INT_CONTAINER;
        s->goal = s->ctc_goal;
        return 1;
    case BOT_CTC_FETCH: {
        double d = dist2d(me, L.en->pos);
        if (s->ctc_hold) { /* wartet auf die Begleiter: kaempfen erlaubt, sonst stehen */
            if (combat) return 0;
            s->intent = BOT_INT_ESCORT;
            s->goal = s->ctc_goal;
            return 1;
        }
        /* Veteran/Ass fahren weiter und feuern im Fahren (Laufspur post_C2V5: Holer bogen 2 km vor dem Container ins Gefecht ab, starben und
         * begannen an der Heimat neu); der Rekrut laesst sich unterwegs in Gefechte ziehen */
        if (combat && tier == 0 && d > 400.0) return 0;
        s->intent = BOT_INT_CONTAINER;
        s->goal = s->ctc_goal;
        return 1;
    }
    case BOT_CTC_INTERCEPT:
        if (combat && s->target == L.ecar && c->t_seen && c->tdist < 400.0) return 0; /* Traeger im Gefecht: normal kaempfen */
        if (combat && tier == 0) return 0;
        s->intent = BOT_INT_CONTAINER;
        s->goal = s->ctc_goal;
        return 1;
    case BOT_CTC_ESCORT:
        if (combat && dist2d(me, s->ctc_goal) < 250.0) return 0; /* bei der Spitze (Traeger/Holer): normal kaempfen */
        s->intent = BOT_INT_ESCORT;
        s->goal = s->ctc_goal;
        return 1;
    case BOT_CTC_DEFEND:
        { /* Leine: kaempfen nur nahe am eigenen Container und gegen Gegner, die ihm nahe kommen (sonst zurueck auf den Posten) */
            double lea = tier >= 2 ? 450.0 : 600.0;
            if (combat && dist2d(me, L.own->pos) < lea && dist2d(c->tpos, L.own->pos) < lea + 200.0) return 0;
        }
        s->intent = BOT_INT_ESCORT;
        s->goal = s->ctc_goal;
        return 1;
    default:
        return 0;
    }
}

double bot_ctc_target_f(const bot_ctx *c, int i)
{
    const bot_vt *v = &c->w->vt[i];
    double f;
    if (c->s->side < 0 || v->carrying != c->s->side + 1) return 1.0;
    f = c->s->prof.model >= 2 ? 0.35 : c->s->prof.model >= 1 ? 0.45 : 0.7;
    if (c->s->ctc_role == BOT_CTC_INTERCEPT) f *= 0.5;
    return f;
}

double bot_ctc_arrive(const bot_ctx *c)
{
    switch (c->s->ctc_role) {
    case BOT_CTC_RUN: return CTC_RUN_ARRIVE;
    case BOT_CTC_FETCH: return CTC_FETCH_ARRIVE;
    case BOT_CTC_INTERCEPT: return 10.0;
    default: return 25.0;
    }
}
