/* bot_team.c - W691 BOT-SQUAD: Teamtaktik aus dem gemeinsamen Lagebild.
 *
 * Nutzer 2.12.: "taktisches Verstaendnis, in Gruppen arbeiten wo es geht". Jeder Bot rechnet dasselbe Lagebild aus dem, was sein
 * Team gemeinsam sieht - Positionen und Bewegung der Verbuendeten (Karte), Gegner in Sicht irgendeines Verbuendeten (bot_sense
 * known), Arm-/Rumpfrichtung und Muendungsfeuer sichtbarer VTs, grobe LP. Kein Austausch von KI-Zustand, keine Funksprueche, die ein
 * menschliches Team nicht haette: die Abstimmung entsteht wie bei einem eingespielten Trupp aus gemeinsamer Doktrin (gleiche
 * Rechnung, gleiche Eingaben -> gleiche Antwort). Deterministisch (nur Weltbild, Karte, Platz).
 *
 * Bausteine (Gewicht Profil w_team, Verhaltensbit BOT_F_TEAM):
 *  - Rollen nach VT/Bewaffnung: Spitze (Sturm/Mittel/Festung/Nahkampf/Basis), Unterstuetzung (schnell/leicht: Flanke, Schutz),
 *    Artillerie (Steilfeuer), Scharfschuetze (Zielfernrohr).
 *  - Fokusziel: der bekannte Gegner, den die meisten Verbuendeten bald wirksam bekaempfen koennen (Reichweite ihres Typs), beschaedigt
 *    und gefaehrlich (feuert) bevorzugt, mit Hysterese je Bot.
 *  - Bindung: wer ein Ziel sichtbar bindet (Arm auf ihn bzw. er zielt auf ihn). Bindet ein Verbuendeter das Ziel, ist eine Stellung
 *    aus anderer Richtung sicherer (Kreuzfeuer: Umschwenken kostet das Ziel Zeit, zwei Schuetzen weicht kein Seitenschritt aus) und
 *    die Flanke lohnt (Flanke zu zweit mit Deckungsfeuer).
 *  - Schutz: Gegner, der einen angeschlagenen Verbuendeten (LP-Viertel <= 1/4 .. 2/4) in der Naehe bedraengt.
 *  - Zusammenhalt beim Vorruecken (ohne Ziel): wer der Gruppe weit voraus ist und dem der Naechste folgt, nimmt Tempo heraus -
 *    die Gruppe trifft geschlossen ein (sonst Gefecht einzeln gegen mehrere).
 *  - Ziele: fremde Basis im Vorbeifahren nur, wenn kein Verbuendeter naeher dran ist (CTC-Rollen: bot_ctc.c, W890).
 */
#include "bot_internal.h"

int bot_team_role(const bot_map *m, int vt_type, const bot_wslot *slots)
{
    const bot_vt_caps *vc;
    int k, ind = 0, scope = 0;
    if (vt_type < 0 || vt_type >= m->n_vts) return BOT_ROLE_POINT;
    vc = &m->vcaps[vt_type];
    if (slots) {
        for (k = 0; k < BOT_WSLOTS; k++) {
            const bot_weapon_caps *wc;
            if (slots[k].weapon == BOT_NONE || slots[k].weapon >= m->n_weapons || bot_slot_rounds(&slots[k], m) <= 0) continue;
            wc = &m->wcaps[slots[k].weapon];
            if (!wc->usable) continue;
            if (wc->indirect) ind = 1;
            if (wc->needs_scope) scope = 1;
        }
        if (ind) return BOT_ROLE_ARTY;
        if (scope) return BOT_ROLE_SNIPER;
    }
    switch (vc->archetype) {
    case BOT_AT_SUPPORT: return slots ? BOT_ROLE_POINT : BOT_ROLE_ARTY; /* eigener VT ohne Steilfeuer: Spitze */
    case BOT_AT_SNIPER: return slots ? BOT_ROLE_POINT : BOT_ROLE_SNIPER;
    case BOT_AT_SCOUT:
    case BOT_AT_LIGHT: return BOT_ROLE_SUPPORT;
    default: return BOT_ROLE_POINT;
    }
}

/* LP-Anteil eines VTs grob in Vierteln (wie die Anzeige; Fairness gilt auch fuer Verbuendete) */
static double hp_q(const bot_ctx *c, int i)
{
    const bot_vt *v = &c->w->vt[i];
    if (!(c->w->valid & BOT_W_VT_HP) || v->hp_max <= 0.0) return 1.0;
    return bmax(0.25, -floor(-v->hp / v->hp_max * 4.0) / 4.0);
}

/* a bindet e sichtbar: Arm von a auf e (in Reichweite seines Typs) oder e feuert/zielt auf a und a ist nah */
static int binds(const bot_ctx *c, int a, int e)
{
    const bot_vt *va = &c->w->vt[a], *ve = &c->w->vt[e];
    double d = dist2d(va->pos, ve->pos), rmax = bmax(c->m->vcaps[va->type].prior_rmax, 300.0);
    if (d > 1.1 * rmax) return 0;
    if ((c->w->valid & BOT_W_VT_AIM) && fabs(bot_wrap(bearing(va->pos, ve->pos) - va->aim_yaw)) < 0.08 + 6.0 / bmax(d, 10.0)) return 1;
    if ((c->w->valid & BOT_W_VT_AIM) && fabs(bot_wrap(bearing(ve->pos, va->pos) - ve->aim_yaw)) < 0.08 + 6.0 / bmax(d, 10.0)) return 1;
    return 0;
}

void bot_team_update(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    const bot_map *m = c->m;
    bot_team *t = &c->team;
    double best = 0.0, wt = (s->prof.feat & BOT_F_TEAM) ? s->prof.w_team : 0.0;
    int i, j;
    memset(t, 0, sizeof(*t));
    t->focus = t->protect = -1;
    t->w = wt;
    s->team_role = bot_team_role(m, s->vt_type, c->own->slot);
    if (wt <= 0.0 || !(w->valid & BOT_W_VTS) || s->side < 0) { s->team_focus = -1; return; }
    t->valid = 1;
    for (i = 0; i < BOT_MAX_VT; i++) t->binder[i] = -1;
    /* Bindung je bekanntem Gegner: wer ihn von vorn haelt (der Verbuendete, zu dem er gedreht ist, sonst der naechste bindende) */
    for (i = 0; i < BOT_MAX_VT; i++) {
        double bd = 1e18;
        if (!bot_enemy(c, i) || !(s->known & (1u << i))) continue;
        for (j = 0; j < BOT_MAX_VT; j++) {
            double dd;
            if (!bot_ally(c, j) || !binds(c, j, i)) continue;
            t->engaged[i]++;
            /* wen e bekaempft: auf wen sein Arm zeigt, sonst zu wem sein Rumpf gedreht ist */
            dd = (w->valid & BOT_W_VT_AIM) ? fabs(bot_wrap(bearing(w->vt[i].pos, w->vt[j].pos) - w->vt[i].aim_yaw))
                                            : fabs(bot_wrap(bearing(w->vt[i].pos, w->vt[j].pos) - w->vt[i].hull_yaw));
            if (dd < bd) { bd = dd; t->binder[i] = j; }
        }
    }
    /* Fokusziel: Summe der Verbuendeten (mit mir), die ihn mit ihrem Typ in ~1,3 x Wirkreichweite haben, x Schwaeche x Gefahr */
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *e = &w->vt[i];
        double sc = 0.0;
        if (!bot_enemy(c, i) || !(s->known & (1u << i))) continue;
        for (j = 0; j < BOT_MAX_VT; j++) {
            const bot_vt *a = &w->vt[j];
            double r, d;
            if (j != s->platz && !bot_ally(c, j)) continue;
            r = bmax(m->vcaps[a->type].prior_reff, 250.0);
            d = dist2d(a->pos, e->pos);
            sc += d < 1.3 * r ? 1.0 : bmax(0.0, 1.0 - (d - 1.3 * r) / (1.5 * r));
        }
        sc *= 1.0 + 0.8 * (1.0 - hp_q(c, i));                       /* beschaedigt: schneller aus dem Spiel */
        if ((w->valid & BOT_W_VT_FIRING) && e->firing) sc *= 1.15;   /* schiesst gerade */
        if (s->side >= 0 && e->carrying == s->side + 1) sc *= 1.5;   /* traegt unseren Container (W890: vorher nie gesetzt) */
        sc *= 1.0 + 0.25 * t->engaged[i];                            /* schon gebunden: dranbleiben */
        if (i == s->team_focus) sc *= 1.25;                          /* Hysterese */
        if (sc > best + 1e-9) { best = sc; t->focus = i; }
    }
    s->team_focus = t->focus;
    /* Schutz: angeschlagener Verbuendeter (<= 2/4 LP) und ein bekannter Gegner nahe bei ihm (in seiner Reichweite), ich in Reichweite */
    {
        double bp = 1e18;
        for (j = 0; j < BOT_MAX_VT; j++) {
            if (!bot_ally(c, j) || hp_q(c, j) > 0.5) continue;
            if (dist2d(c->own->pos, w->vt[j].pos) > 900.0) continue;
            for (i = 0; i < BOT_MAX_VT; i++) {
                double d;
                if (!bot_enemy(c, i) || !(s->known & (1u << i))) continue;
                d = dist2d(w->vt[i].pos, w->vt[j].pos);
                if (d > bmax(m->vcaps[w->vt[i].type].prior_rmax, 300.0)) continue;
                d *= hp_q(c, j); /* je schwaecher der Verbuendete, desto dringender */
                if (d < bp) { bp = d; t->protect = i; }
            }
        }
    }
    /* Schwerpunkt der Verbuendeten (mit mir) */
    {
        double sx = c->own->pos.x, sz = c->own->pos.z;
        int n = 1;
        for (j = 0; j < BOT_MAX_VT; j++)
            if (bot_ally(c, j)) { sx += w->vt[j].pos.x; sz += w->vt[j].pos.z; n++; }
        t->n_ally = n;
        t->cx = sx / n;
        t->cz = sz / n;
    }
}

/* Kreuzfeuer: bindet ein Verbuendeter das Ziel e (e zielt bzw. ist zu ihm gedreht), muss e fuer einen Schuss auf eine Stellung cand aus einer
 * anderen Richtung erst Arm/Rumpf umschwenken (Armrate im Spiel 0,7 rad/s, Lock neu) - und einem Beschuss aus zwei Richtungen weicht ein
 * Seitenschritt nicht aus. Der Waffenarm reicht im Spiel +-2 rad, ein echter toter Winkel entsteht so kaum; die Wirkung ist Zeit. Faktor auf
 * den erlittenen Schaden der Stellung: 1 bis 0,5 rad Trennung (vom Ziel aus), bis 1 - 0,45 x w_team ab 1,5 rad. */
double bot_team_cross(const bot_ctx *c, int e, bot_vec3 cand)
{
    const bot_team *t = &c->team;
    const bot_vt *ve;
    int a;
    double sep;
    if (!t->valid || e < 0 || e >= BOT_MAX_VT || (a = t->binder[e]) < 0 || a == c->s->platz) return 1.0;
    ve = &c->w->vt[e];
    sep = fabs(bot_wrap(bearing(ve->pos, cand) - bearing(ve->pos, c->w->vt[a].pos)));
    return 1.0 - 0.45 * t->w * bclamp((sep - 0.5) / 1.0, 0.0, 1.0);
}

/* Winkel (rad) zwischen meiner Stellung cand und dem naechsten Verbuendeten, der e bindet, vom Ziel aus gesehen; 9 = keiner */
double bot_team_sep(const bot_ctx *c, int e, bot_vec3 cand)
{
    const bot_world *w = c->w;
    double best = 9.0;
    int j;
    if (!c->team.valid || e < 0) return 9.0;
    for (j = 0; j < BOT_MAX_VT; j++) {
        double d;
        if (!bot_ally(c, j) || !binds(c, j, e)) continue;
        d = fabs(bot_wrap(bearing(w->vt[e].pos, cand) - bearing(w->vt[e].pos, w->vt[j].pos)));
        if (d < best) best = d;
    }
    return best;
}

/* Zusammenhalt beim Vorruecken: Lage auf der Achse (Meter ab o Richtung u) - bin ich dem naechsten Verbuendeten, der ebenfalls nach vorn
 * faehrt (> 4 m/s auf der Achse), um mehr als 300 m voraus, Tempo-Anteil < 1 (bis 0,35 ab 600 m). Wer niemanden hinter sich hat, der
 * folgt, faehrt voll (kein Warten auf Neustarts an der Heimatbasis). Budget je Leben 40 s. */
double bot_team_leash(bot_ctx *c, double ox, double oz, double ux, double uz)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    double me = (c->own->pos.x - ox) * ux + (c->own->pos.z - oz) * uz, gap = 1e18, f;
    int j;
    if (!c->team.valid || s->cohes_ticks >= 800) return 1.0;
    for (j = 0; j < BOT_MAX_VT; j++) {
        double pa, va;
        if (!bot_ally(c, j)) continue;
        pa = (w->vt[j].pos.x - ox) * ux + (w->vt[j].pos.z - oz) * uz;
        va = w->vt[j].vel.x * ux + w->vt[j].vel.z * uz;
        if (pa >= me - 1.0) return 1.0;                /* jemand ist vorn oder gleichauf: kein Spitzenreiter */
        if (va > 4.0 && me - pa < gap) gap = me - pa;  /* naechster, der folgt */
    }
    if (gap > 1e17 || gap < 300.0) return 1.0;
    f = 1.0 - c->team.w * bclamp((gap - 300.0) / 300.0, 0.0, 1.0) * 0.65;
    return f;
}

/* Kennzahl Kreuzfeuer: ein Verbuendeter bindet e aus einer Richtung, die von meiner (vom Ziel aus) >= 45 Grad abweicht */
int bot_team_crossfire(const bot_ctx *c, int e)
{
    const bot_world *w = c->w;
    int j;
    if (e < 0 || e >= BOT_MAX_VT || !(w->valid & BOT_W_VTS) || !bot_enemy(c, e)) return 0;
    for (j = 0; j < BOT_MAX_VT; j++) {
        if (!bot_ally(c, j) || !binds(c, j, e)) continue;
        if (fabs(bot_wrap(bearing(w->vt[e].pos, c->own->pos) - bearing(w->vt[e].pos, w->vt[j].pos))) >= 0.785) return 1;
    }
    return 0;
}
