/* bot_melee.c - W805 BOT-GAPS: Nahkampfmodell (LOC_BOT_AI §36).
 *
 * Spielregel (B: Dekompilat w245_decall, loc.xbe; nur Ableitungen):
 *  - Nahkampfwaffen sind Nebenwaffen mit Flugbahntyp 5 und Zuender 5 (Waffensatz +0x50/+0x4C), Magazin 0. Der Abzug wirkt nur mit voller
 *    Energie (FUN_000B4410: VT+0x528 >= VT+0x524, Feuerpause VT+0x2AE abgelaufen) und versetzt den VT in den Schlag (Zustand 2/10); waehrend des
 *    Schlags zieht das Spiel 0,5 Energie je Tick ab (Vorrat 10 -> ~20 Ticks) und legt je Tick einen Schlag an (FUN_000CD7B0 ohne Munition).
 *  - Trefferpruefung (FUN_000D3C50 -> Zuender 5 FUN_000D61F0): 3 x 3 Strahlen nach vorn, seitlich 0 / +3 / -3 m, in der Hoehe 0 / +3 / -1 m
 *    (Rumpfwaffen 0 / +-3 m), Laenge Waffe+0x18 (Cut-B 20 m), bei den Rumpf-Nahkampfwaffen (Bang-N, beide Shld-B) doppelt (40 / 50 m), vom
 *    Waffenknoten in Waffenrichtung bzw. vom Rumpfknoten. Der erste getroffene Gegner nimmt den Schaden (FUN_000D52A0) und wird erschuettert
 *    (VT+0x98 Bits 0/4, VT+0xA0 Bit 19).
 * Daraus folgt fuer die KI: Schlag nur, wenn das Ziel (Mittelpunkt) naeher als Strahllaenge + Teil des Zielradius liegt und der Arm (Rumpf)
 * innerhalb der Strahlbreite auf das Ziel zeigt; vorher Energie voll halten (kein Seitenschritt ohne Not - das regelt das Ausweichen ueber die
 * Energie-Disziplin) und bis auf Schlagweite heranfahren, moeglichst aus dem toten Winkel des Ziels.
 *
 * Fairness: nur Wahrgenommenes - Ziel in eigener Sicht (s->seen / c->t_seen), Lage und Armrichtung des Ziels nur, wenn es sichtbar ist (ein Mensch
 * sieht den VT drehen). Nahkaempfer erkennt der Bot am VT-Typ (feste Waffe aus den Spieltabellen, wie ein Mensch den Jaralaccs erkennt).
 * Dosierung je Stufe ueber bot_melee_use (aus Gefechtsmodell und Streuung, kein neues Profilfeld). Zufall nur bot_rand(seed, tick, platz, BR_MELEE).
 */
#include "bot_internal.h"

#define MEL_LAT 3.0          /* seitliche Strahlen +-3 m (FUN_000D61F0: 300 cm) */
#define MEL_TGT_R 0.6        /* Anteil des Zielradius, der sicher im Strahl liegt (Trefferkoerper) */
#define MEL_COOL 60          /* nach einem Abbruch 3 s keine neue Anfahrt */
#define MEL_GO_MAX 240       /* Anfahrt hoechstens 12 s */
#define MEL_FACE 0.35        /* Ziel "zu mir gedreht": Arm des Ziels weniger als 20 Grad neben mir */
#define MEL_EN_GO 0.5        /* Anfahrt ab halber Energie - sie laedt bis zur Ankunft nach (Labor: ~1-2 s nach einem Schlag) */
#define MEL_THREAT_YAW 1.0   /* Abstand halten nur vor einem Nahkaempfer, dessen Rumpf hoechstens ~57 Grad neben mir zeigt (Schlag in Rumpfrichtung) */
#define MEL_SEL_M 60.0      /* Nahkampfwaffe ab Schlagweite + 60 m waehlen (Wechsel ~2 s bei ~30 m/s Annaeherung) */
#define MEL_EN_FIRE 0.999    /* Abzug: volle Energie (FUN_000B4410) */

/* Dosierung je Stufe: Godlike 1, Ass 0,9, Veteran 0,5, Rekrut 0,15 (nur Gelegenheit, keine Anfahrt). 0 = Modell aus (Labor-A/B). */
double bot_melee_use(const bot_profile *p)
{
    if (!p || !(p->feat & BOT_F_MELEE)) return 0.0;
    if (p->model >= 2) return 1.0 - 0.1 * bclamp(p->jitter, 0.0, 1.0);
    return p->model == 1 ? 0.5 : 0.15;
}

/* Mittelpunktabstand, bis zu dem der Schlag sicher trifft: Strahllaenge + Teil des Zielradius (der Waffen-/Rumpfknoten liegt vor der Mitte des
 * eigenen VT - das bleibt als Reserve unberuecksichtigt) */
double bot_melee_reach(const bot_weapon_caps *wc, const bot_vt_caps *tc)
{
    double r = tc && tc->radius > 0.5 ? tc->radius : BOT_HIT_R;
    if (!wc || !wc->melee) return 0.0;
    return wc->melee_len + MEL_TGT_R * r;
}

static int melee_slot(const bot_ctx *c)
{
    int k;
    if (!(c->w->valid & BOT_W_OWN_WEAPONS)) return -1;
    for (k = 3; k < BOT_WSLOTS; k++) {
        uint16_t w = c->own->slot[k].weapon;
        if (w != BOT_NONE && w < c->m->n_weapons && c->m->wcaps[w].melee && c->m->wcaps[w].usable) return k;
    }
    return -1;
}

static double energy_frac(const bot_ctx *c)
{
    return (c->w->valid & BOT_W_OWN_ENERGY) && c->own->energy_max > 0.0 ? c->own->energy / c->own->energy_max : 1.0;
}

/* Armrichtung eines VT (Welt-Gier), ohne Armdaten die Rumpfgier */
static double vt_arm(const bot_ctx *c, int i)
{
    return (c->w->valid & BOT_W_VT_AIM) ? c->w->vt[i].aim_yaw : c->w->vt[i].hull_yaw;
}

/* Feste Nahkampfwaffe eines VT-Typs (Spieltabellen, BOT_VD_FIXED), sonst BOT_NONE */
static uint16_t type_melee(const bot_map *m, int type)
{
    int k;
    if (type < 0 || type >= m->n_vts || !(m->vt[type].valid & BOT_VD_FIXED)) return BOT_NONE;
    for (k = 3; k < BOT_WSLOTS; k++) {
        uint16_t w = m->vt[type].fixed[k];
        if (w != BOT_NONE && w < m->n_weapons && m->wcaps[w].melee && m->wcaps[w].usable) return w;
    }
    return BOT_NONE;
}

static int intent_ok(int intent)
{
    return intent == BOT_INT_ATTACK || intent == BOT_INT_FLANK || intent == BOT_INT_IDLE || intent == BOT_INT_SEARCH || intent == BOT_INT_ESCORT;
}

static void mel_stop(bot_ctx *c, int why)
{
    bot_state *s = c->s;
    if (s->mel_phase != BOT_MEL_IDLE && why >= 0 && why < BOT_MEL_AB_N) s->ctr.mel_abort[why]++;
    s->mel_phase = BOT_MEL_IDLE;
    s->mel_turn = 0;
    if (why >= 0) s->mel_cool = (int)c->tick + MEL_COOL;
}

/* Abstand halten vor einem Nahkaempfer, der anfaehrt (Veteran+): sichtbarer Gegner mit fester Nahkampfwaffe im Wahrnehmungskegel der Stufe
 * (evade_view um den Arm), naeher als seine Schlagweite + Rand und naeher kommend -> mit voller Fahrt schraeg von ihm weg (60 Grad zur
 * Fluchtrichtung, auf der Seite, zu der der Rumpf schon steht). Die Strahlen sind nur +-3 m breit: Querfahrt nimmt ihm den Schlag. */
static int keep_away(bot_ctx *c, double use)
{
    bot_state *s = c->s;
    int i, best = -1;
    double bd = 1e9, margin = use >= 0.85 ? 30.0 : 12.0;
    if (use < 0.5 || s->intent == BOT_INT_FOLLOW || s->unstuck_phase) return 0;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &c->w->vt[i];
        uint16_t w;
        double d, reach, close, rel;
        if (!v->present || !v->alive || !bot_enemy(c, i) || !(s->seen & (1u << i))) continue;
        w = type_melee(c->m, v->type);
        if (w == BOT_NONE) continue;
        d = dist2d(c->own->pos, v->pos);
        reach = bot_melee_reach(&c->m->wcaps[w], c->me);
        if (d > reach + margin) continue;
        rel = fabs(bot_wrap(bearing(c->own->pos, v->pos) - c->own->aim_yaw));
        if (rel > s->prof.evade_view) continue; /* W735: nur im Wahrnehmungskegel der Stufe */
        if (fabs(bot_wrap(v->hull_yaw - bearing(v->pos, c->own->pos))) > MEL_THREAT_YAW) continue; /* sein Rumpf zeigt nicht zu mir: kein Schlag */
        close = d > 1.0 ? ((v->vel.x - c->own->vel.x) * (c->own->pos.x - v->pos.x) + (v->vel.z - c->own->vel.z) * (c->own->pos.z - v->pos.z)) / d : 0.0;
        if (close < 2.0 && d > reach) continue;
        if (d < bd) { bd = d; best = i; }
    }
    if (best < 0) return 0;
    {
        double away = bearing(c->w->vt[best].pos, c->own->pos), a1 = bot_wrap(away + 1.047), a2 = bot_wrap(away - 1.047);
        c->want_heading = fabs(bot_wrap(a1 - c->own->hull_yaw)) <= fabs(bot_wrap(a2 - c->own->hull_yaw)) ? a1 : a2;
        c->want_speed = c->me->v_max;
        c->want_face = 99.0;
        s->ctr.mel_away++;
    }
    return 1;
}

/* Weite der Anfahrt je Stufe: Godlike Schlagweite + 220 m, Ass + 200, Veteran + 110 (nur Gelegenheit: Ziel kaempft mit einem anderen) */
static double go_dist(double reach, double use)
{
    return reach + (use >= 0.5 ? 220.0 * use : 0.0);
}

/* Ein weiterer sichtbarer Gegner (nicht das Ziel) zielt auf mich (Arm < MEL_FACE neben mir, <= 600 m): die Anfahrt waere ungedeckt */
static int other_on_me(const bot_ctx *c, int tgt)
{
    int i;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &c->w->vt[i];
        if (i == tgt || !v->present || !v->alive || !bot_enemy(c, i) || !(c->s->seen & (1u << i))) continue;
        if (dist2d(c->own->pos, v->pos) > 600.0) continue;
        if (fabs(bot_wrap(vt_arm(c, i) - bearing(v->pos, c->own->pos))) < MEL_FACE) return 1;
    }
    return 0;
}

void bot_melee_update(bot_ctx *c)
{
    bot_state *s = c->s;
    double use = bot_melee_use(&s->prof), en, reach, d, fa, phi;
    const bot_weapon_caps *wc;
    int k, tgt;
    if (use <= 0.0) { s->mel_phase = BOT_MEL_IDLE; return; }
    k = melee_slot(c);
    en = energy_frac(c);
    if (k < 0) {
        s->mel_phase = BOT_MEL_IDLE;
        keep_away(c, use);
        return;
    }
    if (c->own->active_sub == k) s->ctr.mel_sel++;
    wc = &c->m->wcaps[c->own->slot[k].weapon];
    tgt = s->target;
    if (!c->has_target || tgt < 0 || tgt >= BOT_MAX_VT) {
        if (s->mel_phase != BOT_MEL_IDLE) mel_stop(c, BOT_MEL_AB_LOST);
        keep_away(c, use);
        return;
    }
    reach = bot_melee_reach(wc, c->tcaps);
    d = c->tdist;
    phi = bot_wrap(bearing(c->tpos, c->own->pos) - c->tyaw);           /* meine Lage zur Nase des Ziels */
    fa = c->t_seen ? fabs(bot_wrap(vt_arm(c, tgt) - bearing(c->tpos, c->own->pos))) : BOT_PI; /* Arm des Ziels zu mir */
    /* nach dem Abzug: Waffe halten, bis das Spiel die Energie zieht (Schlag laeuft), hoechstens 1 s; dann frei fuer die Waffenwahl */
    if (s->mel_phase == BOT_MEL_HIT) {
        if (en < 0.5 || c->tick - s->mel_t0 > 20) { s->mel_phase = BOT_MEL_IDLE; s->mel_cool = (int)c->tick + MEL_COOL; }
        else { s->want_sub = k; return; }
    }
    /* Abbruch der laufenden Anfahrt (Energie bricht nicht ab: sie laedt in ~1-2 s nach, der Schlag wartet darauf) */
    if (s->mel_phase == BOT_MEL_GO) {
        int react = (int)(s->prof.reaction_s * 20.0 + 0.5);
        if (s->mel_tgt != tgt) mel_stop(c, BOT_MEL_AB_SWITCH);
        else if (!intent_ok(s->intent)) mel_stop(c, BOT_MEL_AB_INTENT);
        else if (!c->t_seen && c->tick - s->last_seen_tick[tgt] > 10) mel_stop(c, BOT_MEL_AB_LOST);
        else if (c->tick - s->mel_t0 > MEL_GO_MAX) mel_stop(c, BOT_MEL_AB_TIME);
        else if (d > 1.3 * go_dist(reach, use) + 20.0) mel_stop(c, BOT_MEL_AB_FAR);
        else if (other_on_me(c, tgt)) mel_stop(c, BOT_MEL_AB_EXPOSED);
        else {
            /* Ziel dreht sich zu mir, waehrend ich noch nicht in Schlagweite bin (Anfahrt aus der Flanke): nach der eigenen Reaktionszeit abbrechen */
            if (c->t_seen && fa < MEL_FACE && d > 1.2 * reach && s->mel_side != 0) {
                if (s->mel_turn <= 0) s->mel_turn = (int)c->tick + 1;
                if (c->tick + 1 - s->mel_turn >= react) mel_stop(c, BOT_MEL_AB_TURN);
            } else s->mel_turn = 0;
        }
    }
    /* Beginn: Ziel sichtbar, kein Abbruch kurz zuvor, Absicht Kampf, Energie mindestens halb; Anfahrt nur, wenn das Ziel nicht zu mir gedreht ist
     * (es kaempft mit einem anderen) oder ich schon fast in Schlagweite bin, und kein weiterer Gegner auf mich zielt; Weite je Stufe (Rekrut nur in
     * Schlagweite). Veteran zoegert (Wurf je 0,5 s mit use + 0,5). */
    if (s->mel_phase == BOT_MEL_IDLE && c->t_seen && d <= go_dist(reach, use)) { /* Kennzahl: was die Anfahrt verhindert */
        s->ctr.mel_win[0]++;
        if (fa < MEL_FACE && d > 1.5 * reach) s->ctr.mel_win[1]++;
        if (other_on_me(c, tgt)) s->ctr.mel_win[2]++;
    }
    if (s->mel_phase == BOT_MEL_IDLE && c->t_seen && en >= MEL_EN_GO && c->tick >= s->mel_cool && intent_ok(s->intent) &&
        d <= go_dist(reach, use) && (fa >= MEL_FACE || d <= 1.5 * reach) && !other_on_me(c, tgt) &&
        bot_rand01(s->seed, c->tick / 10, s->platz, BR_MELEE) < bmin(1.0, use + 0.5)) {
        s->mel_phase = BOT_MEL_GO;
        s->mel_tgt = tgt;
        s->mel_t0 = (int)c->tick;
        s->mel_turn = 0;
        /* Anfahrt aus der Flanke (Ass/Godlike, Ziel nicht zu mir gedreht und noch nicht in Schlagweite): Seite, auf der ich schon stehe */
        s->mel_side = (use >= 0.85 && fa >= MEL_FACE && d > 1.2 * reach) ? (phi >= 0.0 ? 1 : -1) : 0;
        s->ctr.mel_go++;
    }
    if (s->mel_phase != BOT_MEL_GO) { keep_away(c, use); return; }
    s->ctr.mel_ticks++;
    /* Nahkampfwaffe erst kurz vor dem Ziel waehlen: mit Cut-B aktiv folgt der Arm fest dem Rumpf (Labor W805: |Arm - Rumpf| 0,01 rad), die
     * Hauptwaffe zielt dann nur geradeaus; der Wechsel dauert ~2 s (weapon_switch_ticks + Sperre) */
    if (d <= reach + MEL_SEL_M) s->want_sub = k;
    if (use < 0.5) return; /* Rekrut: nur Gelegenheit, keine Anfahrt */
    {
        double ds = 0.6 * reach, lead = use >= 0.85 ? bmin(d / bmax(c->me->v_max, 5.0), 2.0) : 0.0;
        if (s->mel_side != 0 && d > 1.5 * reach) {
            /* weit: Schlagpunkt im toten Winkel - hinter dem Armbereich des Ziels auf meiner Seite (Rumpf des Ziels als Bezug), mit Vorhalt */
            double ph = bmin(BOT_PI, c->tcaps->arm_range + 0.35), gyaw;
            bot_vec3 p;
            if (fabs(phi) > ph) ph = fabs(phi);
            gyaw = c->tyaw + (double)s->mel_side * ph;
            p.x = c->tpos.x + c->tvel.x * lead + ds * bot_sin(gyaw);
            p.z = c->tpos.z + c->tvel.z * lead + ds * bot_cos(gyaw);
            p.y = c->tpos.y;
            bot_nav_steer(c, p, c->me->v_max, 5.0);
        } else if (d > reach) {
            /* nah: gerade auf das Ziel (mit Vorhalt), damit der Rumpf bei der Ankunft zum Ziel zeigt - der Schlag geht in Rumpfrichtung */
            bot_vec3 p;
            p.x = c->tpos.x + c->tvel.x * 0.5 * lead;
            p.z = c->tpos.z + c->tvel.z * 0.5 * lead;
            p.y = c->tpos.y;
            bot_nav_steer(c, p, c->me->v_max, 2.0);
        } else {
            /* in Schlagweite: Rumpf zum Ziel drehen, mit dem Ziel mitfahren (nicht drauffahren - Kontaktabstand ~16 m) */
            double tv = (c->tvel.x * bot_sin(c->tbear) + c->tvel.z * bot_cos(c->tbear));
            c->want_heading = c->tbear;
            c->want_speed = bclamp(tv + (d - ds) * 0.5, 0.0, c->me->v_max);
            if (fabs(bot_wrap(c->tbear - c->own->hull_yaw)) > 0.3) c->want_speed = 0.0;
            c->want_face = c->tbear;
        }
    }
}

/* Feuerfreigabe fuer den Nahkampf-Slot (aus want_fire): volle Energie, Ziel sichtbar in Schlagweite, Arm (Rumpfwaffen: Rumpf) zeigt innerhalb der
 * Strahlbreite auf das Ziel. Rekrut grob (Weite x 1,15, Breite x 1,5 - schlaegt auch mal daneben). */
int bot_melee_want(bot_ctx *c, int k)
{
    bot_state *s = c->s;
    const bot_wslot *sl = &c->own->slot[k];
    const bot_weapon_caps *wc;
    double use = bot_melee_use(&s->prof), reach, tol, err, r;
    if (use <= 0.0 || sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) { c->why = BOT_FS_NOWPN; return 0; }
    wc = &c->m->wcaps[sl->weapon];
    if (!wc->melee || !wc->usable) { c->why = BOT_FS_NOWPN; return 0; }
    if (!c->has_target || !c->t_seen) { c->why = BOT_HOLD_UNSEEN; c->s->ctr.hold_why[BOT_HOLD_UNSEEN]++; return 0; }
    reach = bot_melee_reach(wc, c->tcaps) * (use < 0.5 ? 1.15 : 1.0);
    if (c->tdist > reach) { c->why = BOT_HOLD_RANGE; s->ctr.hold_why[BOT_HOLD_RANGE]++; return 0; }
    if (energy_frac(c) < MEL_EN_FIRE) { c->why = BOT_HOLD_ENERGY; s->ctr.hold_why[BOT_HOLD_ENERGY]++; return 0; }
    r = c->tcaps->radius > 0.5 ? c->tcaps->radius : BOT_HIT_R;
    tol = bot_atan2(MEL_LAT + MEL_TGT_R * r, bmax(c->tdist, 1.0)) * (use < 0.5 ? 1.5 : 1.0);
    /* Richtung: Rumpf - die Rumpfwaffen schlagen vom Rumpfknoten, und mit Cut-B aktiv folgt der Arm fest dem Rumpf (Labor W805) */
    err = fabs(bot_wrap(c->own->hull_yaw - c->tbear));
    if (err > tol) { c->why = BOT_HOLD_AIM; s->ctr.hold_why[BOT_HOLD_AIM]++; return 0; }
    if (!bot_cmd_button(&s->last_cmd, BOT_BTN_FIRE_SUB)) {
        s->ctr.mel_strike++;
        if (s->mel_phase == BOT_MEL_GO) s->ctr.mel_strike_go++;
    }
    if (s->mel_phase != BOT_MEL_HIT) s->mel_t0 = (int)c->tick; /* Schlag ausgeloest: Waffe noch kurz halten, bis das Spiel die Energie zieht */
    s->mel_phase = BOT_MEL_HIT;
    s->mel_turn = 0;
    return 1;
}
