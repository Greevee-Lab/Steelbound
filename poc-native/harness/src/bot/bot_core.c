/* bot_core.c - W661 BOT-AI: Einstieg (Missionsstart, Bot anlegen, Tick), eingebaute Profile, Platzhalter fuer
 * bot_vehicle_model, VT-Wahl. Ablauf je Tick: Wahrnehmung -> (Startsequenz) -> Taktik -> Waffenwahl -> Bewegung ->
 * Ausweichen -> Feuer -> Haengenbleiben -> Fahrer (Satz). */
#include "bot_internal.h"

/* Schwierigkeit als Daten (Konzept §3.1): Rekrut reagiert spaet, zielt breit, flankiert nie, verschiesst viel;
 * Ass nutzt alles. Feinabstimmung im Labor (bot_selftest Liga) und spaeter im Spiel (W662/BOT-SMART). */
static const bot_profile PROFILES[BOT_PROFILE_COUNT] = {
    /* name       react  spread turn  fire  ammo  ev_re ev_p  ev_t  energ retr  flank cover targ  aggr  lead gear model eject feat arm_track w_team dodge_margin jitter w_pos */
    /* W723: w_pos = Stellungsguete (Bausteine Sichtlinien-Stellung, Kreisen, Rueckzug Ueberzahl/Munition, Fokus halten; LOC_BOT_AI §21) - fuer alle
     * Stufen 0: kein belegter Gewinn. Spiel-Turnier Godlike-Ass Mission 2 (6 Laeufe) Basis 4:2, Abschuesse:Tode 27:17 -> mit Godlike 1 / Ass 0,5
     * 2:4, 16:23 -> mit beiden 0,5 2:4, 23:25; Ass-Veteran 8:4 -> 7:5, erhaltene Treffer des Ass +23 %; Ersatzwelt alle Spiegel im Rauschen */
    /* W699: arm_track = Stufenmerkmal Armfuehrung (Anteil der Ablage je Tick ueber die Hebel-Vorsteuerung): Ass schnell und ruhig,
     * Veteran halb so schnell, Rekrut stellt den Hebel direkt aufs Soll (der Arm kriecht im Spiel die letzten Hundertstel heran) */
    /* W663: Fertigkeiten aus den Spielmessungen als Stufenmerkmal (im Spiel zielt der Lock fuer alle gleich - K1M2: Rekrut ~ Veteran):
     * Rekrut ohne Arm-Freigabe/Regelkreis; LEADFREE fuer alle aus (L5M2: Ass mit 90 % Vorhalt verzichtete fast immer auf den
     * Lock und traf frei kaum - 29 Schuss, 480 Schaden, 0 Abschuesse) */
    /* W685: max_gear gilt im Gefecht und in Bebauung; auf freier Marschstrecke nutzen Veteran/Ass den 5. Gang (bot_pilot_drive) */
    { "Recruit",  0.90,  0.050, 0.60, 0.08, 0.10, 0.90, 0.30, 0.10, 0.00, 0.10, 0.00, 0.20, 0.40, 1.00, 0.0, 3, 0, 0.00,
      BOT_F_ALL & ~(BOT_F_AIMGATE | BOT_F_AIMLOOP | BOT_F_LEADFREE | BOT_F_FSS | BOT_F_HUMANDODGE), 0.0, 0.0, 2.5, 1.0, 0.0 }, /* W685: Rekrut ohne FSS (Stufenmerkmal) */
    { "Veteran",  0.45,  0.022, 0.85, 0.15, 0.55, 0.45, 0.80, 0.60, 0.20, 0.22, 0.70, 0.60, 0.80, 0.95, 0.5, 4, 1, 0.25, BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_HUMANDODGE), 0.45, 0.5, 2.5, 1.0, 0.0 },
    /* W663: Ass = Veteran-Taktik (Rueckzug, Ausstieg, Flanke, Deckung, Munition) mit besseren Fertigkeiten (Reaktion, Streuung,
     * Drehrate, Ausweichen, Vorhalt, Feuerschwelle) - das W661-Laborprofil (Flanke 1, Rueckzug 0,25, Ausstieg 0,20, Munition
     * 0,78) verlor im Spiel gegen Veteranen (L1M2/L2M2: 0-1 Abschuesse / 5-6 Tode gegen 6 / 1-2) */
    { "Ace",      0.20,  0.008, 1.00, 0.12, 0.55, 0.20, 0.95, 0.73, 0.30, 0.22, 0.70, 0.60, 0.90, 0.95, 0.9, 5, 2, 0.30, BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_HUMANDODGE), 0.85, 0.8, 2.5, 1.0, 0.0 },
    /* W691 Godlike (Nutzer 2.12.: "instant Reaktionen, nur halb dodgen, Taktik besser"): Reaktion und Ausweich-Reaktion 1 Tick ohne Streuung
     * (Spiellimit, framegenau), kleinste Streuung, Armfuehrung voll, Vorhalt voll, Seitenschritt nur gegen echte Treffer und nur so weit,
     * dass das Geschoss knapp vorbeigeht (1,5 m Reserve statt 2,5 m), volle Team- und Ass-Taktik. Fair:
     * dieselbe Wahrnehmung wie alle Stufen (Team-Sicht, beobachtete Waffen, grobe LP). */
    /* Turnier t2 (Spiel): mit Raketen-Timing 1,0 (Schritt erst ~0,45 s vor dem Einschlag) wirkten nur 73 von 91 noetigen Schritten (Ass mit 0,73:
     * 98 von 105) - die Querbewegung kommt zu spaet. 0,9 = Fenster 0,45-0,8 s vor dem Einschlag (Ass 0,45-1,4 s; Ersatzwelt S45 mit 0,75 4:8,
     * mit 0,9 9:3 gegen das Ass), Reserve 1,5 m */
    { "Godlike",  0.05,  0.004, 1.00, 0.10, 0.45, 0.05, 1.00, 0.90, 0.45, 0.22, 0.85, 0.70, 1.00, 1.00, 1.0, 5, 2, 0.35,
      BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_HUMANDODGE), 1.0, 1.0, 1.5, 0.0, 0.0 },
    /* W690 Referenz-Gegner (nur Labor): geuebter Mensch - Reaktion ~0,3 s, Lock+FSS, wenig Munitionsdisziplin, weicht Raketen meist
     * aus (Timing mittel) und tritt nach Treffern zur Seite, kaum Rueckzug, Gang 5, volles Modell ohne Ass-Merkmale */
    { "Reference", 0.30, 0.018, 1.00, 0.06, 0.20, 0.35, 0.75, 0.45, 0.10, 0.12, 0.40, 0.50, 0.80, 1.00, 0.6, 5, 1, 0.20,
      BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_TEAM), 0.6, 0.0, 2.5, 1.0, 0.0 },
};

const bot_profile *bot_profile_builtin(int level)
{
    if (level < 0 || level >= BOT_PROFILE_COUNT) return 0;
    return &PROFILES[level];
}

/* W690: Querweg-Tabelle fuer einen Seitenschritt mit konstantem Quertempo, der beim Loslassen endet (Ersatzwelt): nach der
 * Vorbereitung je gehaltenem Tick dodge_speed x Tick, hoechstens dodge_ticks Ticks; kein Nachlauf */
void bot_dodge_table_linear(bot_vehicle_model *vm)
{
    int h;
    for (h = 0; h <= BOT_DODGE_HMAX; h++) {
        int mv = h - vm->dodge_prep_ticks;
        mv = mv < 0 ? 0 : (mv > vm->dodge_ticks ? vm->dodge_ticks : mv);
        vm->dodge_lat[h] = vm->dodge_speed * BOT_TICK_S * mv;
    }
    vm->dodge_coast = 1.0;
    vm->dodge_end_max = vm->dodge_prep_ticks + vm->dodge_ticks;
}

void bot_vehicle_model_defaults(bot_vehicle_model *vm)
{
    memset(vm, 0, sizeof(*vm));
    vm->pedal_max = 255;
    vm->pedal_dead = 12;
    vm->gear_speed[0] = -0.25; /* R */
    vm->gear_speed[1] = 0.0;   /* N */
    vm->gear_speed[2] = 0.20;
    vm->gear_speed[3] = 0.40;
    vm->gear_speed[4] = 0.60;
    vm->gear_speed[5] = 0.80;
    vm->gear_speed[6] = 1.00;
    vm->lever_max = 127;
    vm->lever_dead = 25.6;               /* FUN_0001B0A0 */
    vm->turn_full = 1.0;
    vm->aim_x_per_unit = 0.01636246219277382; /* loc_aim_law: Betrag belegt, Vorzeichen misst W660 */
    vm->aim_y_per_unit = 0.006135923322290182;
    vm->aim_gain_x = 0.23873241245746613;
    vm->aim_gain_y = 0.6366197466850281;
    vm->arm_pitch_rate = 0.05235987901687622;
    vm->dodge_prep_ticks = 6;
    vm->dodge_ticks = 12;
    vm->dodge_speed = 22.0;
    vm->dodge_reserve_min = 0.40;        /* KENTEUSH29 §5 */
    vm->dodge_cost_tick = 0.5;
    bot_dodge_table_linear(vm);          /* W690: Ersatzwelt - Querweg waechst nur, solange das Pedal gehalten wird */
    vm->weapon_switch_ticks = 30;
    vm->reload_ticks = 60;
    vm->lock_range = 1500.0;
    vm->lock_cone = 0.35;
    vm->lock_lead = 0.0;
    vm->weapon_height = 14.0;
    vm->target_height = 9.0;
    vm->view_range = 3000.0;
    vm->hatch_ticks = 3;
    vm->turn_sign = 1.0;                 /* Ersatzwelt; LoC: -1 (LOC_BOT §5.1) */
    vm->water_gear_max = 5;              /* Ersatzwelt ohne Gangwirkung; LoC: 3 (W663) */
    vm->steep_slope = 0.35;
    vm->steep_gear_max = 5;
    vm->deep_depth = 999.0;
    vm->deep_gear_max = 5;
    vm->bal_v0 = vm->bal_v1 = 0.0;       /* W702: Ersatzwelt ohne Kippen (S42 schaltet das Kippmodell und die Regel zu); LoC: 12/20/0,22 */
    vm->bal_lever_hi = 1.0;
}

int bot_mission_init(bot_map *map, uint32_t seed)
{
    if (!map) return -1;
    map->ready = 0;
    map->seed = seed;
    if (map->n_weapons < 0 || map->n_weapons > BOT_MAX_WEAPONS) return -2;
    if (map->n_vts < 0 || map->n_vts > BOT_MAX_VT_TYPES) return -3;
    if (map->n_buildings < 0 || map->n_buildings > BOT_MAX_BUILDINGS) return -4;
    if (map->n_goals < 0 || map->n_goals > BOT_MAX_GOALS) return -5;
    if ((map->valid & BOT_M_HEIGHT) && (map->hw < 2 || map->hh < 2 || map->hw > BOT_HMAX || map->hh > BOT_HMAX || map->h_cell <= 0.0))
        return -6;
    if (!(map->valid & BOT_M_VMODEL)) bot_vehicle_model_defaults(&map->vm);
    bot_caps_compute(map);
    bot_fine_build(map); /* W696: vor dem Grobraster (Freiraum entscheidet, ob ein bebautes Feld gesperrt ist) */
    bot_nav_build(map);
    map->ready = 1;
    return 0;
}

int bot_init(bot_state *s, const bot_map *map, int platz, int side, const bot_profile *prof, int vt_type,
             uint32_t seed)
{
    int i;
    if (!s || !map || !map->ready || !prof || platz < 0 || platz >= BOT_MAX_VT || vt_type < 0 || vt_type >= map->n_vts)
        return -1;
    memset(s, 0, sizeof(*s));
    s->magic = BOT_MAGIC;
    s->version = BOT_STATE_VERSION;
    s->platz = platz;
    s->yield_since = -1;
    s->turn_since = -1;
    s->park_since = -1;
    s->park_block = -1;
    s->side = side;
    s->vt_type = vt_type;
    s->seed = seed;
    s->prof = *prof;
    s->last_tick = -1000000;
    bot_cmd_clear(&s->last_cmd);
    s->target = -1;
    s->team_focus = -1; /* W691 */
    s->wsel_tick[0] = s->wsel_tick[1] = -1000;
    s->nolock_since = s->nolock_tgt = -1; /* W717 */
    s->wreck_since = -1;
    s->life_t0 = s->life_base = s->rsp_sb_t0 = s->rsp_hold_until = -1; /* W727 */
    for (i = 0; i < BOT_MAX_VT; i++) s->dodge_seen[i] = -100000;
    s->leash = 1.0;
    s->intent = BOT_INT_IDLE;
    s->goal_face = 99.0;
    s->want_main = -1;
    s->want_sub = -1;
    s->next_sense = platz % 5;
    s->next_tactic = platz % 10;
    s->path_tick = -1000;
    for (i = 0; i < BOT_MAX_VT; i++) {
        s->last_seen_tick[i] = -1000000;
        s->obs_weapon[i] = BOT_NONE;
    }
    for (i = 0; i < BOT_WSLOTS; i++) s->prev_rounds[i] = 0.0;
    return 0;
}

int bot_think(bot_state *s, const bot_world *w, const bot_map *map, int64_t tick, bot_cmd *out)
{
    bot_ctx c;
    if (!out) return -1;
    if (!s || s->magic != BOT_MAGIC || !w || !map || !map->ready) { bot_cmd_clear(out); return -1; }
    if (tick == s->last_tick) { *out = s->last_cmd; return 0; } /* Entnahme wiederholt (Stau) */
    memset(&c, 0, sizeof(c));
    c.s = s;
    c.w = w;
    c.m = map;
    c.tick = tick;
    c.own = &w->own;
    c.me = &map->vcaps[s->vt_type];
    c.speed = bot_hypot2(w->own.vel.x, w->own.vel.z);
    c.want_face = 99.0;
    c.convoy = -1;
    c.want_heading = w->own.hull_yaw;
    bot_cmd_clear(out);
    s->ctr.ticks++;
    if (s->mission_time0 <= 0.0 && (w->valid & BOT_W_TIME) && w->time_left > 0.0) s->mission_time0 = w->time_left;
    if (s->ctr.ticks == 1) { /* Bestand als Ausgang der Schusserkennung */
        int k;
        for (k = 0; k < BOT_WSLOTS; k++) s->prev_rounds[k] = (double)bot_slot_rounds(&w->own.slot[k], map);
    }
    bot_sense_update(&c);
    bot_respawn_track(&c); /* W727: Leben/frueher Tod (vor dem Ausstieg, s->last_tick ist noch der vorige Tick) */
    if ((w->valid & BOT_W_OWN_WRECK) && w->own.wreck) { /* W691: VT zerstoert - nur noch der Ausstieg */
        bot_eject_wreck(&c, out);
        s->last_tick = tick;
        s->last_cmd = *out;
        return 0;
    }
    s->wreck_since = -1;
    if (bot_pilot_startup(&c, out) && (!(w->valid & BOT_W_OWN_HP) || w->own.hp > 0.0)) {
        bot_tactic_update(&c);
        bot_fire_select(&c);
        bot_tactic_move(&c);
        bot_evade_update(&c);
        bot_fire_decide(&c);
        bot_nav_stuck_check(&c, c.want_speed > 1.0 && !c.dodge);
        /* W696 Kennzahlen (nur Zaehler): Zeit nach dem ersten Kontakt, Drehen auf der Stelle, Pendeln zwischen Bewegungszielen */
        if (s->first_contact >= 0) s->ctr.post_contact++;
        if (c.want_speed > 2.0 && c.speed < 1.5 && !c.dodge && !s->unstuck_phase &&
            fabs(bot_wrap(c.want_heading - w->own.hull_yaw)) > 0.6)
            s->ctr.spin++;
        if (dist2d(s->goal, s->g_prev) > 120.0) {
            if (dist2d(s->goal, s->g_prev2) < 60.0 && tick - s->g_jump_tick < 100) s->ctr.goal_osc++;
            s->g_prev2 = s->g_prev;
            s->g_prev = s->goal;
            s->g_jump_tick = (int)tick;
        }
        bot_pilot_drive(&c, out);
        bot_pilot_aim(&c, out);
        bot_pilot_weapons(&c, out);
        bot_ammo_reload(&c, out);
        if ((w->valid & BOT_W_OWN_FIRE) && w->own.on_fire) bot_cmd_set_button(out, BOT_BTN_EXTINGUISH, (int)(tick & 1));
        bot_eject_alive(&c, out); /* W691: Ausstieg vor der Zerstoerung nur mit Nutzen */
    }
    s->last_tick = tick;
    s->last_cmd = *out;
    return 0;
}

int bot_pick_vt(int archetype, const bot_map *map, const bot_profile *prof, uint32_t seed, int platz)
{
    return bot_pick_vt_mask(archetype, map, prof, seed, platz, ~(uint64_t)0);
}

int bot_pick_vt_mask(int archetype, const bot_map *map, const bot_profile *prof, uint32_t seed, int platz,
                     uint64_t allow)
{
    int i, n = 0, pick;
    int cand[BOT_MAX_VT_TYPES];
    (void)prof;
    if (!map || !map->ready) return -1;
    for (i = 0; i < map->n_vts; i++) {
        if (map->vt[i].hp <= 0.0 || !((allow >> i) & 1u)) continue;
        if ((map->vt[i].valid & BOT_VD_ALLOWED) && !map->vt[i].allowed) continue; /* ohne Waffenliste nicht spielbar */
        if (archetype >= 0 && map->vcaps[i].archetype != archetype) continue;
        cand[n++] = i;
    }
    if (n == 0) {
        if (archetype >= 0) return bot_pick_vt_mask(-1, map, prof, seed, platz, allow);
        return -1;
    }
    pick = (int)(bot_rand(seed, 0, platz, BR_PICK) % (uint32_t)n);
    return cand[pick];
}

/* W662: Wunsch-Gefechtsdistanz je Archetyp (Prior, m); das Verhalten entsteht danach aus dem Gefechtsmodell */
static double loadout_range(int at)
{
    switch (at) {
    case BOT_AT_SCOUT: case BOT_AT_LIGHT: return 320.0;
    case BOT_AT_MELEE: return 150.0;
    case BOT_AT_ASSAULT: return 450.0;
    case BOT_AT_SNIPER: return 1400.0;
    case BOT_AT_SUPPORT: case BOT_AT_FORTRESS: return 900.0;
    default: return 600.0;
    }
}

static double loadout_score(const bot_map *m, int at, int w, int is_sub, double want_r)
{
    const bot_weapon_caps *wc = &m->wcaps[w];
    double sc, dr;
    if (!wc->usable || m->weapon[w].is_sub != is_sub) return -1.0;
    if (wc->cls == BOT_WC_MARKER || wc->cls == BOT_WC_CHAFF) return -1.0;
    if (at != BOT_AT_MELEE && (wc->melee || wc->cls == BOT_WC_FLAME || wc->cls == BOT_WC_MINE)) return -1.0;
    if (wc->needs_still && at != BOT_AT_FORTRESS && at != BOT_AT_ASSAULT) return -1.0;
    dr = (wc->r_eff - want_r) / bmax(want_r, 100.0);
    sc = bmax(wc->dps, 1.0) * (1.0 / (1.0 + dr * dr)) * (0.6 + 0.4 * bclamp(wc->ammo_total / 40.0, 0.0, 1.0));
    if (at == BOT_AT_SNIPER && wc->cls == BOT_WC_SNIPER) sc *= 4.0;
    if ((at == BOT_AT_SUPPORT || at == BOT_AT_FORTRESS) && (wc->indirect || wc->cls == BOT_WC_MLR)) sc *= 4.0;
    if ((at == BOT_AT_LIGHT || at == BOT_AT_SCOUT) && (wc->cls == BOT_WC_MG || wc->cls == BOT_WC_ASSAULT)) sc *= 1.6;
    if ((at == BOT_AT_LIGHT || at == BOT_AT_SCOUT || at == BOT_AT_ASSAULT) &&
        (wc->cls == BOT_WC_GUIDED || wc->cls == BOT_WC_ROCKET))
        sc *= 1.4;
    if (at == BOT_AT_MELEE && (wc->melee || wc->cls == BOT_WC_FLAME)) sc *= 3.0;
    if (at != BOT_AT_SNIPER && wc->cls == BOT_WC_SNIPER) sc *= 0.3; /* Fernrohr-Zwang passt nur zur Stellung */
    if (at != BOT_AT_SUPPORT && at != BOT_AT_FORTRESS && wc->indirect) sc *= 0.3;
    return sc;
}

int bot_pick_loadout(const bot_map *map, int vt_type, const bot_profile *prof, uint32_t seed, int platz, int n_main,
                     int n_sub, uint16_t out[BOT_WSLOTS])
{
    int k, blk, n = 0, at;
    const bot_vt_data *vd;
    (void)prof;
    for (k = 0; k < BOT_WSLOTS; k++) out[k] = BOT_NONE;
    if (!map || !map->ready || vt_type < 0 || vt_type >= map->n_vts) return 0;
    vd = &map->vt[vt_type];
    at = map->vcaps[vt_type].archetype;
    n_main = iclamp(n_main, 1, 3);
    n_sub = iclamp(n_sub, 0, 3);
    for (blk = 0; blk < 2; blk++) {
        int lim = blk ? n_sub : n_main, used = 0;
        double want = loadout_range(at);
        for (k = 0; k < lim; k++) {
            int w, best = -1, prev_cls = used ? map->wcaps[out[blk * 3 + used - 1]].cls : -1;
            double bs = 0.0;
            for (w = 0; w < map->n_weapons && w < 64; w++) {
                double sc;
                int j, dup = 0;
                if ((vd->valid & BOT_VD_ALLOWED) && !((vd->allowed >> w) & 1u)) continue;
                for (j = 0; j < used; j++)
                    if (out[blk * 3 + j] == (uint16_t)w) dup = 1;
                if (dup) continue;
                sc = loadout_score(map, at, w, blk, want);
                if (sc <= 0.0) continue;
                if (map->wcaps[w].cls == prev_cls) sc *= 0.35; /* Zweitwaffe ergaenzt die erste */
                sc *= 1.0 + 0.10 * bot_rand01(seed, w, platz, BR_LOADOUT + 16u * (uint32_t)(blk * 3 + k)); /* Vielfalt */
                if (sc > bs) { bs = sc; best = w; }
            }
            if (best < 0) break;
            out[blk * 3 + used] = (uint16_t)best;
            used++;
            n++;
            /* Zweitwaffe fuer eine andere Distanz (Sniper -> Nahbereich, Nahbereich -> etwas weiter) */
            want = map->wcaps[best].r_eff > 900.0 ? 400.0 : bmax(want, map->wcaps[best].r_eff * 1.6);
        }
    }
    return n;
}

uint32_t bot_version(const bot_profile *prof)
{
    uint32_t h = 2166136261u;
    const uint8_t *b = (const uint8_t *)prof;
    size_t i;
    h ^= BOT_API_VERSION;
    h *= 16777619u;
    h ^= BOT_STATE_VERSION;
    h *= 16777619u;
    for (i = 0; prof && i < sizeof(*prof); i++) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}
