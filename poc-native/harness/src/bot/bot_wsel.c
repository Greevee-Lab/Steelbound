/* bot_wsel.c - W815 BOT-WEAPON: Waffenwahl nach gemessener Trefferchance je Entfernung (LOC_BOT_AI §43).
 *  - Messtabelle: Trefferquote je Schuss je Waffenklasse x Entfernungsband, mit Lock / frei (Spiel-Turniere mit Schussdiagnose, BOT_WS_TAB unten).
 *    Die Waffenwahl (bot_fire.c slot_value) mischt sie mit dem Anteil u = w_wsel in die Trefferchance des Modells (bot_p_hit_u); u = 0 laesst alles
 *    wie vorher (bitgleich).
 *  - Lenkwaffen: zwei Zeilen - Raketen ohne Chaff-Taeuschung (gilt fuer Ziele, an denen der Bot keinen Chaff sah) und alle Raketen gegen Bots, die Chaff
 *    werfen (gilt, wenn der Bot Chaff an diesem Gegner selbst wahrgenommen hat: eigene Sicht auf Wurf/Wolke - die Fehlschuesse gegen Bots kommen von dort).
 *    Kein Wissen aus dem Spielzustand.
 *  - Feuer halten: ein Schuss ohne realistische Chance (Tabelle < BOT_WS_LOW x u) wartet, wenn eine bessere Gelegenheit absehbar ist (Lock wird
 *    gesucht, oder das Ziel kommt binnen BOT_WS_AHEAD s naeher; dort mindestens die Schwelle und die doppelte Chance von jetzt) - hoechstens
 *    BOT_WS_HOLD_MAX Ticks am Stueck, dann frei (nie passiv). Bewegung/Stellung bleiben unberuehrt (nur die Feuerfreigabe).
 *  - Zaehler ws_* (Messung, unabhaengig von u): Kontakt mit wirksamerer Waffe zurueckgehalten, aktive Waffe ausserhalb ihres Bands, Schuesse ohne Chance
 *    (Patronen, Zyklus-Zeit), Chaff wahrgenommen.
 * Nur Wahrnehmung der Stufe (eigene Sicht, eigener Lock) und eigene Waffenwerte; deterministisch (keine Zufallszahlen). */
#include "bot_internal.h"

/* Bandgrenzen (m) wie die W810-Messung (LOCBOT: Waffendistanz) und die Bandmitten fuer die Interpolation */
static const double WS_EDGE[7] = { 150.0, 300.0, 450.0, 600.0, 800.0, 1000.0, 1300.0 };
static const double WS_MID[8] = { 75.0, 225.0, 375.0, 525.0, 700.0, 900.0, 1150.0, 1500.0 };
#define WS_NMIN 12               /* Schuesse je Zelle, ab denen sie gilt (darunter: keine Messung, Modell) */

typedef struct {
    int cls;                     /* BOT_WC_* */
    double r_max, v_proj, dmg;   /* Kennung der Waffe im Waffensatz (Reichweite m, Geschoss m/s, Schaden je Patrone) */
    int chaff;                   /* Lenkwaffen: 0 = Raketen ohne Chaff-Taeuschung (Ziel ohne Chaff), 1 = alle Raketen gegen Bots, die Chaff werfen */
    short n[2][8];               /* Schuesse je [frei, Lock][Band] */
    double p[2][8];              /* Trefferquote je Schuss */
} ws_row;

/* Messtabelle je Waffe (docs/belege/W815/tabelle.md). Quelle: Turniere gespiegelt, main + Schussdiagnose (loc_bots_projdiag=2), Treffer je Geschoss
 * (LOCBOT-HIT/-HITF des Schuetzen auf sein Ziel im Einschlag-Tick); Lenkrakete: nur Raketen ohne Chaff-Taeuschung (LOCBOT-GM dec = -1). Je Waffe statt je
 * Klasse: dieselbe Klasse trifft sehr verschieden (MG 200 m / Streuung 0,07 rad gegen MG 400 m / 0,035 rad). Eine Waffe ohne Zeile (andere VTs, Ersatzwelt)
 * behaelt das Modell. Klassenzeilen (r_max 0) tragen nur freie Schuesse: ohne Lock sind sie je Waffe zu selten (W808: freie Fernschuesse nach einem
 * Lock-Abriss), je Klasse messbar. */
static const ws_row WS_TAB[] = {
#include "bot_wsel_tab.h"
};
#define WS_NTAB ((int)(sizeof WS_TAB / sizeof WS_TAB[0]))

static int ws_band(double d)
{
    int b = 0;
    while (b < 7 && d >= WS_EDGE[b]) b++;
    return b;
}

double bot_wsel_use(const bot_profile *p)
{
    if (!p || !(p->feat & BOT_F_WSEL)) return 0.0;
    return bclamp(p->w_wsel, 0.0, 1.0);
}

/* Zeile der Waffe (Kennung), r_max 0 = Klassenzeile (nur freie Schuesse, Rueckfall fuer eine Waffe ohne eigene Messung frei - W808: freie Fernschuesse) */
static const ws_row *ws_find(const bot_weapon_caps *wc, int chaff)
{
    int i;
    for (i = 0; i < WS_NTAB; i++)
        if (WS_TAB[i].cls == wc->cls && WS_TAB[i].chaff == chaff && WS_TAB[i].r_max > 0.0 && fabs(WS_TAB[i].r_max - wc->r_max) < 1.0 && fabs(WS_TAB[i].v_proj - wc->v_proj) < 1.0 &&
            fabs(WS_TAB[i].dmg - wc->dmg_per_round) < 1.0)
            return &WS_TAB[i];
    return NULL;
}

static const ws_row *ws_find_cls(int cls)
{
    int i;
    for (i = 0; i < WS_NTAB; i++)
        if (WS_TAB[i].cls == cls && WS_TAB[i].r_max <= 0.0) return &WS_TAB[i];
    return NULL;
}

/* Wert einer Zeile: zwischen den Bandmitten linear, nur zwischen gemessenen Zellen; ausserhalb (erste/letzte Mitte) der Randwert. Liegt eine
 * Nachbarzelle ohne Messung, gilt die gemessene Zelle nur in ihrem eigenen Band. < 0 = keine Messung. */
static double ws_row_p(const ws_row *r, int lk, double d)
{
    int i1, i0, b;
    double f;
    b = ws_band(d);
    if (d <= WS_MID[0]) return r->n[lk][0] >= WS_NMIN ? r->p[lk][0] : -1.0;
    if (d >= WS_MID[7]) return r->n[lk][7] >= WS_NMIN ? r->p[lk][7] : -1.0;
    for (i1 = 1; i1 < 8 && WS_MID[i1] <= d; i1++) {}
    i0 = i1 - 1;
    if (r->n[lk][i0] >= WS_NMIN && r->n[lk][i1] >= WS_NMIN) {
        f = (d - WS_MID[i0]) / (WS_MID[i1] - WS_MID[i0]);
        return r->p[lk][i0] + f * (r->p[lk][i1] - r->p[lk][i0]);
    }
    if (b == i0 && r->n[lk][i0] >= WS_NMIN) return r->p[lk][i0];
    if (b == i1 && r->n[lk][i1] >= WS_NMIN) return r->p[lk][i1];
    return -1.0;
}

/* gemessene Trefferchance je Schuss (Zeile der Waffe; frei ohne eigene Messung die Klassenzeile). < 0 = keine Messung. */
double bot_wsel_ptab(const bot_weapon_caps *wc, double d, int locked, int chaff)
{
    const ws_row *r = ws_find(wc, chaff);
    double p = r ? ws_row_p(r, locked ? 1 : 0, d) : -1.0;
    if (p < 0.0 && !locked && !wc->guided) {
        r = ws_find_cls(wc->cls);
        if (r) p = ws_row_p(r, 0, d);
    }
    return p;
}

/* Lage fuer die Waffenwahl: mit Lock - im Kontakt fallen ~80 % der Schuesse unter Lock (W806), der Lock kommt nach der Wahl; frei nur Fernrohr-Waffen
 * (das Fernrohr loest den Lock). Die freien Zellen (und Klassenzeilen) gelten nur fuer die Feuerfreigabe des Augenblicks (bot_wsel_hold): in der Wahl
 * hielten sie eine Lenkwaffe ohne Lock gegen eine frei schwache Kanone (S52, W717). */
static int ws_sel_locked(const bot_weapon_caps *wc)
{
    return !wc->needs_scope;
}

/* wahrgenommener Chaff am Ziel: dieselbe Wahrnehmung wie die Kampfentfernung (W810 chaff_seen, bot_sense.c - eigene Sicht auf Wurf oder Wolke) */
static int ws_chaff_seen(const bot_ctx *c)
{
    int e = c->s->target;
    return e >= 0 && e < BOT_MAX_VT && ((c->s->chaff_seen >> e) & 1u);
}

/* Schadensanteil fuer die Waffenwahl: Trefferchance p (Modell) -> p + u (Tabelle - p), Schadensanteil frac im selben Verhaeltnis (Flaeche bleibt
 * anteilig). Lenkwaffe: Tabelle (ohne Chaff; ohne Messung das Modell) x (1 - BOT_WS_CHAFF), wenn Chaff am Ziel wahrgenommen. */
double bot_wsel_frac(const bot_ctx *c, const bot_weapon_caps *wc, double d, double p, double frac)
{
    double u = bot_wsel_use(&c->s->prof), pt, pn;
    if (u <= 0.0 || !c->has_target || wc->melee) return frac;
    /* W921 Block 3 (GMCH): jeder VT traegt Chaff (Vorrat 10 je Leben, Dekompilat 0x106334) - ein Spieler weiss das, ohne einen Wurf gesehen zu haben.
     * Labor W921: Lenkraketen gegen Ziele ohne vorherigen Wurf trafen gleich selten wie gegen Ziele mit (22 % / 23 %, 151 Raketen); die Zeile ohne
     * Taeuschung (z. B. Waffe 54 auf 300-450 m 0,71 statt 0,29) ueberschaetzt die Lenkwaffe gegen jedes Ziel, an dem der Bot noch keinen Wurf sah.
     * Anteil q (Staerke nach Stufe): Chance = q x Chaff-Zeile + (1 - q) x Zeile ohne Taeuschung; gesehener Wurf wie bisher voll. */
    if (wc->guided && (ws_chaff_seen(c) || bot_w921_use(c->s, BOT_W921_GMCH) > 0.0)) {
        /* gegen Chaff: gemessen gegen Bots, die Chaff werfen (alle Raketen); ohne Zeile die Chance ohne Chaff x (1 - BOT_WS_CHAFF) */
        double p0 = bot_wsel_ptab(wc, d, 1, 0), q = ws_chaff_seen(c) ? 1.0 : (c->s->prof.model >= 2 ? 1.0 : 0.5); /* Staerke wie bot_w921_use */
        pt = bot_wsel_ptab(wc, d, 1, 1);
        if (pt < 0.0) pt = (p0 >= 0.0 ? p0 : p) * (1.0 - BOT_WS_CHAFF);
        if (q < 1.0) pt = q * pt + (1.0 - q) * (p0 >= 0.0 ? p0 : p);
        c->s->ctr.ws_gm_low++;
    } else {
        pt = bot_wsel_ptab(wc, d, ws_sel_locked(wc), 0);
        if (wc->guided && pt < 0.0) pt = p;
    }
    if (pt < 0.0) return frac;
    pn = p + u * (pt - p);
    return bclamp(p > 1e-6 ? frac * pn / p : pn, 0.0, 1.0);
}

/* Zeitgeber fuers begrenzte Halten (W815): 1 = halten erlaubt; hoechstens max Ticks am Stueck je Ziel, danach
 * BOT_WS_HOLD_REL Ticks frei (nie Dauer-Halten) */
static int ws_hold_timer(bot_state *s, int t, int max)
{
    if (t - s->ws_rel_t < BOT_WS_HOLD_REL) return 0;
    if (s->ws_hold_tgt != s->target || t - s->ws_hold_last > 1) {
        s->ws_hold_t0 = t;
        s->ws_hold_tgt = s->target;
    }
    s->ws_hold_last = t;
    if (t - s->ws_hold_t0 >= max) {
        s->ws_rel_t = t;
        s->ws_hold_t0 = -1;
        s->ws_hold_last = -1000000;
        s->ctr.ws_hold_rel++;
        return 0;
    }
    return 1;
}

/* Schuss ohne Chance halten? Nur ungelenktes Direktfeuer (Lenkwaffen, Steilfeuer, Fernrohr und Nahkampf haben eigene Regeln). */
int bot_wsel_hold(bot_ctx *c, int k, const bot_weapon_caps *wc, int locked)
{
    bot_state *s = c->s;
    double u = bot_wsel_use(&s->prof), thr, pt, best, nx, nz, vc, da;
    int t = (int)c->tick;
    (void)k;
    if (u < 0.25 || wc->guided || wc->indirect || wc->melee || wc->needs_scope || !c->has_target || !c->t_seen) return 0;
    pt = bot_wsel_ptab(wc, c->tdist, locked, 0);
    thr = BOT_WS_LOW * u;
    if (pt < 0.0 || pt >= thr) return 0;
    /* bessere Gelegenheit absehbar: (a) Lock wird gesucht (bot_fire_decide want_lock) und gelockt ist die Chance hier hoeher, (b) das Ziel kommt mit der
     * Annaeherung (Peilung, eigene und wahrgenommene Fahrt) binnen BOT_WS_AHEAD s naeher - dort mindestens die Schwelle und die doppelte Chance von jetzt */
    best = 0.0;
    if (!locked && c->want_lock && (c->w->valid & BOT_W_OWN_LOCK)) best = bmax(best, bot_wsel_ptab(wc, c->tdist, 1, 0));
    nx = bot_sin(c->tbear);
    nz = bot_cos(c->tbear);
    vc = (c->own->vel.x - c->tvel.x) * nx + (c->own->vel.z - c->tvel.z) * nz; /* > 0: der Abstand schrumpft */
    if (vc > 1.0) {
        da = bmax(c->tdist - vc * BOT_WS_AHEAD, wc->r_min);
        best = bmax(best, bot_wsel_ptab(wc, da, locked, 0));
    }
    if (best < bmax(2.0 * pt, thr)) return 0;
    /* nie Dauer-Halten: hoechstens BOT_WS_HOLD_MAX Ticks am Stueck je Ziel, danach BOT_WS_HOLD_REL Ticks frei */
    if (!ws_hold_timer(s, t, BOT_WS_HOLD_MAX)) return 0;
    s->ctr.ws_hold++;
    if (!locked) s->ctr.ws_hold_free++;
    return 1;
}

void bot_wsel_shot(bot_ctx *c, int k)
{
    bot_state *s = c->s;
    const bot_wslot *sl = &c->own->slot[k];
    const bot_weapon_caps *wc;
    double pt;
    int lk;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || !c->has_target) return;
    wc = &c->m->wcaps[sl->weapon];
    lk = wc->guided || ((c->w->valid & BOT_W_OWN_LOCK) && c->own->lock_target == s->target);
    pt = bot_wsel_ptab(wc, c->tdist, lk, wc->guided && ws_chaff_seen(c));
    if (pt < 0.0 && wc->guided) pt = bot_wsel_ptab(wc, c->tdist, lk, 0);
    if (pt < 0.0) return;
    s->ctr.ws_shots++;
    s->ctr.ws_band[ws_band(c->tdist)]++;
    if (pt < BOT_WS_LOW) {
        s->ctr.ws_low++;
        if (!lk) s->ctr.ws_low_free++;
        s->ctr.ws_low_rounds++;
        if (wc->cycle_s >= 1.0) s->ctr.ws_low_ticks += (uint32_t)(wc->cycle_s / BOT_TICK_S + 0.5);
    }
}

/* Wert einer Waffe nach Tabelle fuer die Zaehler (Schaden je s x Trefferchance), < 0 = keine Messung bzw. nicht einsatzbereit */
static double ws_tab_value(const bot_ctx *c, int k, double *pt_out)
{
    const bot_wslot *sl = &c->own->slot[k];
    const bot_weapon_caps *wc;
    double pt;
    if (pt_out) *pt_out = -1.0;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) return -1.0;
    wc = &c->m->wcaps[sl->weapon];
    if (!wc->usable || wc->melee || !bot_wcaps_firable(wc) || bot_slot_rounds(sl, c->m) <= 0) return -1.0;
    if (c->tdist > wc->r_max || c->tdist < wc->r_min || (!c->t_seen && !wc->indirect)) return -1.0;
    if (wc->guided && ws_chaff_seen(c)) {
        double p0 = bot_wsel_ptab(wc, c->tdist, 1, 0);
        pt = bot_wsel_ptab(wc, c->tdist, 1, 1);
        if (pt < 0.0 && p0 >= 0.0) pt = p0 * (1.0 - BOT_WS_CHAFF);
    } else {
        pt = bot_wsel_ptab(wc, c->tdist, ws_sel_locked(wc), 0);
    }
    if (pt_out) *pt_out = pt;
    return pt < 0.0 ? -1.0 : wc->dps * pt;
}

void bot_wsel_tick(bot_ctx *c)
{
    bot_state *s = c->s;
    int i, g;
    /* Zaehler je 10 Ticks, versetzt zum Takt der Waffenwahl (KI-Zeit): wirksamere Waffe zurueckgehalten / aktive Waffe ausserhalb ihres Bands. Feuerbereit
     * hier = Munition, Reichweite, Sicht (ohne die Lagepruefungen von bot_slot_ready - Deckungssuche je Lenkwaffe) */
    if (((c->tick + s->platz) % 10) != 5 || !c->has_target || !c->t_seen || !(c->w->valid & BOT_W_OWN_WEAPONS)) return;
    {
        int any = 0;
        for (i = 0; i < BOT_WSLOTS && !any; i++) any = ws_tab_value(c, i, NULL) >= 0.0;
        if (!any) return;
    }
    s->ctr.ws_n++;
    if (ws_chaff_seen(c)) s->ctr.ws_chaff++;
    for (g = 0; g < 2; g++) {
        int base = g * 3, cur = g ? c->own->active_sub : c->own->active_main;
        double cv, cp, bv = -1.0;
        if (cur < base || cur >= base + 3) continue;
        cv = ws_tab_value(c, cur, &cp);
        if (cv < 0.0) continue;
        if (cp < BOT_WS_LOW) s->ctr.ws_out[g]++;
        for (i = base; i < base + 3; i++)
            if (i != cur) bv = bmax(bv, ws_tab_value(c, i, NULL));
        if (bv > 0.0 && bv >= 1.5 * cv) s->ctr.ws_better[g]++;
    }
}

/* ---- W921 BOT-WEAPONS (LOC_BOT_AI §53) ---- */
/* Labor-A/B (loc_bots_ab_w921): Bausteine je Seite gegenueber dem Standard BOT_W921_DEFAULT umgeschaltet - nur Labor, im Spiel 0/0 (Standard) */
static unsigned w921_lab_tog[2];
void bot_w921_lab(unsigned tog_side0, unsigned tog_side1)
{
    w921_lab_tog[0] = tog_side0;
    w921_lab_tog[1] = tog_side1;
}
/* Staerke eines W921-Bausteins: Rekrut (Gefechtsmodell 0) nichts, Veteran (1) halb, Ass/Godlike (2) voll; 0 wenn nicht an (Standard bzw. Labor-A/B je Seite) */
/* DIAG (Block 2, Seitenbeleg): Abfragen je Platz, in denen ein Baustein wirkte (Staerke > 0) - belegt im Labor, welche Seite ihn wirklich nutzt */
static uint32_t w921_used[BOT_MAX_VT];
uint32_t bot_w921_used(int platz)
{
    return platz >= 0 && platz < BOT_MAX_VT ? w921_used[platz] : 0u;
}
double bot_w921_use(const bot_state *s, uint32_t bit)
{
    unsigned on = BOT_W921_DEFAULT ^ (s && (s->side == 0 || s->side == 1) ? w921_lab_tog[s->side] : 0u);
    double q;
    if (!s || !(on & bit)) return 0.0;
    q = s->prof.model >= 2 ? 1.0 : (s->prof.model == 1 ? 0.5 : 0.0);
    if (q > 0.0 && s->platz >= 0 && s->platz < BOT_MAX_VT) w921_used[s->platz]++;
    return q;
}
