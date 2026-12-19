/* bot_evade.c - W661 BOT-AI: Ausweichen (Konzept §3.1).
 * Ausloeser: echte Raketenwarnung (VT+0x9C Bit 30, nie Bit 18 von VT+0x98), gelockt, schneller LP-Verlust.
 * Mittel: Seitenschritt (linkes Pedal, Richtung ueber den Drehhebel; nur Reserve > 40 %), Chaff nur bei echter
 * Raketenwarnung, Haken (Zickzack) bei Lock ohne Rakete, Deckung/Lock brechen (Taktik).
 * Profil: Reaktionszeit, Wahrscheinlichkeit, Timing (Ass kurz vor dem Einschlag, Rekrut zu frueh oder gar nicht),
 * Energie-Disziplin (Reserve fuer den naechsten Seitenschritt). */
#include "bot_internal.h"

static double missile_speed(const bot_ctx *c)
{
    int i;
    double v = 0.0;
    for (i = 0; i < BOT_MAX_VT; i++) {
        uint16_t ow = c->s->obs_weapon[i];
        if (((c->own->locked_by >> i) & 1) && ow != BOT_NONE && ow < c->m->n_weapons && c->m->wcaps[ow].guided)
            v = bmax(v, c->m->wcaps[ow].v_proj);
    }
    return v > 1.0 ? v * 1.5 : 60.0; /* Raketen beschleunigen: mittlere Geschwindigkeit ~1,5 x Start */
}

/* W690: Schaden eines Treffers durch dieses Geschoss (Waffe bekannt: was da fliegt, sieht auch ein Mensch - Leuchtspur, Rakete,
 * Granate), < 0 = unbekannt */
static double proj_damage(const bot_ctx *c, const bot_proj *pj)
{
    if (pj->weapon == BOT_NONE || pj->weapon >= c->m->n_weapons) return -1.0;
    return c->m->wcaps[pj->weapon].dmg_per_round > 0.0 ? c->m->wcaps[pj->weapon].dmg_per_round : c->m->weapon[pj->weapon].damage;
}

/* W690: lohnt ein Seitenschritt gegen dieses Geschoss? Lenkrakete auf mich immer; sonst ab BOT_DODGE_MIN_DMG Schaden je Treffer
 * (Kanone, Rakete, Granate) - nicht gegen einzelne MG-/Sturmgewehr-Kugeln (Lauf B0: Strom von Kugeln = je Kugel eine "Bedrohung",
 * jeder Seitenschritt kostet Energie, die dann fuer die naechste Rakete fehlt). Unbekannte Waffe zaehlt (Ersatzwelt). */
static int proj_worth(const bot_ctx *c, const bot_proj *pj)
{
    double dmg = proj_damage(c, pj);
    if (pj->target == c->s->platz) return 1;
    return dmg < 0.0 || dmg >= BOT_DODGE_MIN_DMG;
}

/* W690: Platz fuer einen Seitenschritt (dir +1 rechts, -1 links): Punkte auf halber und voller Schrittweite quer zum Rumpf ohne
 * Hindernis (Raster/Gebaeude), passierbar, in der Zone und nicht in tieferem Wasser als jetzt (nie in die Wand, den Fluss oder aus
 * der Karte ausweichen - Nutzerziel W690) */
int bot_dodge_room(const bot_ctx *c, int dir, double lat_m)
{
    const bot_map *m = c->m;
    double reach = lat_m + c->me->radius;
    double rx = bot_cos(c->own->hull_yaw) * dir, rz = -bot_sin(c->own->hull_yaw) * dir, dep0 = 0.0;
    int k;
    if ((m->valid & BOT_M_WATER) && (m->valid & BOT_M_HEIGHT))
        dep0 = m->water_level - bot_ground(m, c->own->pos.x, c->own->pos.z);
    for (k = 1; k <= 2; k++) {
        double x = c->own->pos.x + rx * reach * 0.5 * k, z = c->own->pos.z + rz * reach * 0.5 * k;
        if (bot_building_hit(m, x, z, c->me->radius * 0.6) && !bot_occ_deck(m, x, z, 5.0)) return 0;
        if (!bot_nav_passable(m, c->me->mclass, x, z)) return 0;
        if ((m->valid & BOT_M_ZONE) && (x < m->zone_x0 + 20.0 || x > m->zone_x1 - 20.0 || z < m->zone_z0 + 20.0 || z > m->zone_z1 - 20.0))
            return 0;
        if ((m->valid & BOT_M_WATER) && (m->valid & BOT_M_HEIGHT) && m->water_level - bot_ground(m, x, z) > bmax(dep0, 0.0) + 1.0 &&
            !bot_occ_deck(m, x, z, 5.0))
            return 0;
    }
    return 1;
}

/* W690 Teil-Seitenschritt (Probe P2: der Querweg haengt nur von der Pedal-Haltedauer ab, Loslassen bricht ab, Energie 0,5 je Tick):
 * Ende der Bewegung nach h Ticks Pedal (Nachlauf), linear angenaehert ab der Vorbereitung */
static int dodge_end(const bot_vehicle_model *vm, int h)
{
    int e = vm->dodge_prep_ticks + (int)(vm->dodge_coast * (h - vm->dodge_prep_ticks) + 0.5);
    if (e < h) e = h;
    return e > vm->dodge_end_max ? vm->dodge_end_max : e;
}

/* kuerzeste Haltedauer, deren Querweg need (m) bis zum Einschlag in t_s erreicht ist; 0 = keine reicht */
static int dodge_hold(const bot_vehicle_model *vm, double need, double t_s)
{
    double t = t_s / BOT_TICK_S, p = vm->dodge_prep_ticks;
    int h;
    for (h = 1; h <= BOT_DODGE_HMAX; h++) {
        double d = vm->dodge_lat[h], e = dodge_end(vm, h);
        double got = e > p ? d * bclamp((t - p) / (e - p), 0.0, 1.0) : d;
        if (d >= need && got >= need) return h;
    }
    return 0;
}

/* voller Schritt: kuerzeste Haltedauer mit (fast) dem groessten Querweg */
static int dodge_hold_full(const bot_vehicle_model *vm)
{
    int h;
    for (h = 1; h < BOT_DODGE_HMAX; h++)
        if (vm->dodge_lat[h] >= 0.97 * vm->dodge_lat[BOT_DODGE_HMAX]) return h;
    return BOT_DODGE_HMAX;
}

/* W735: Wahrnehmung eines anfliegenden Geschosses (LOC_BOT_AI §28). Was ein Mensch im VT hat:
 *  - Hauptmonitor (60 Grad waagerecht, Sicht folgt dem Waffenarm): das Geschoss selbst oder der Schuetze (Muendungsfeuer, Leuchtspur von ihm her;
 *    Schuetze nur mit eigener Sichtlinie, bot_sense) liegt im Kegel um die Arm-Gier;
 *  - Warnung des Spiels (FUN_000CDD90 -> FUN_000BFCA0: Warnton + HUD-Farbe, ohne Richtung): jedes Geschoss, das unter Lock auf mich abgefeuert
 *    wurde (VT+0x98 Bit 18, solange es fliegt), Lenkrakete auf mich naeher als 1000 m (VT+0x9C Bit 30).
 * Rueckgabe: Klasse BOT_PV_SEEN / BOT_PV_WARN / BOT_PV_BLIND fuer diesen Tick; *in_cone: im Kegel (half, Halbwinkel); *front: Geschoss oder
 * Schuetze in der vorderen Haelfte (bis 90 Grad, Kennzahl "von hinten") */
static int pv_class(const bot_ctx *c, const bot_proj *pj, double half, int *in_cone, int *front)
{
    const bot_own *o = c->own;
    double view = (c->w->valid & BOT_W_OWN_AIM) ? o->aim_yaw : o->hull_yaw, rp, ro = 9.0;
    int hm = pj->target == c->s->platz, warn;
    rp = bot_rel_angle(view, o->pos, pj->pos);
    if (pj->owner >= 0 && pj->owner < BOT_MAX_VT && ((c->s->seen >> pj->owner) & 1u))
        ro = bot_rel_angle(view, o->pos, c->w->vt[pj->owner].pos);
    warn = hm && (!pj->guided || sqrt((pj->pos.x - o->pos.x) * (pj->pos.x - o->pos.x) + (pj->pos.y - o->pos.y) * (pj->pos.y - o->pos.y) +
                                      (pj->pos.z - o->pos.z) * (pj->pos.z - o->pos.z)) <= BOT_MISSILE_ALARM_M);
    *in_cone = rp <= half || ro <= half;
    *front = rp <= 0.5 * BOT_PI || ro <= 0.5 * BOT_PI;
    if (rp <= BOT_VIEW_MONITOR || ro <= BOT_VIEW_MONITOR) return BOT_PV_SEEN;
    return warn ? BOT_PV_WARN : BOT_PV_BLIND;
}

/* W735: Treffer-Pruefung nach dem Vorbeiflug und Zaehlung je Klasse (Eintrag frei) */
static void pv_close(bot_ctx *c, bot_pv *e)
{
    bot_counters *q = &c->s->ctr;
    int hit = (c->w->valid & BOT_W_OWN_HP) && e->hp - c->own->hp >= 0.5 * e->dmg;
    q->pv_thr[e->cls]++;
    q->pv_dodge[e->cls] += e->dodged;
    q->pv_hit[e->cls] += (uint32_t)hit;
    q->pv_hitd[e->cls] += (uint32_t)(hit && e->dodged);
    if (e->gm) { q->pv_gm[0]++; q->pv_gm[1] += e->dodged; q->pv_gm[2] += (uint32_t)hit; } /* W918 */
    if (e->skipped && !e->dodged) { q->pv_skip++; q->pv_skiphit += (uint32_t)hit; }
    if (e->back && e->cls == BOT_PV_BLIND) { q->pv_back[0]++; q->pv_back[1] += e->dodged; q->pv_back[2] += (uint32_t)hit; }
    e->used = 0;
}

/* W735: Gedaechtnis-Eintrag eines Geschosses (anlegen, *fresh = 1; voll: aeltesten abschliessen) */
static bot_pv *pv_get(bot_ctx *c, const bot_proj *pj, int *fresh)
{
    bot_pv *e = 0;
    int i;
    *fresh = 0;
    for (i = 0; i < BOT_PV_N; i++)
        if (c->s->pv[i].used && c->s->pv[i].id == pj->id) return &c->s->pv[i];
    *fresh = 1;
    for (i = 0; i < BOT_PV_N; i++)
        if (!c->s->pv[i].used) { e = &c->s->pv[i]; break; }
    if (!e) {
        e = &c->s->pv[0];
        for (i = 1; i < BOT_PV_N; i++)
            if (c->s->pv[i].last < e->last) e = &c->s->pv[i];
        pv_close(c, e);
    }
    memset(e, 0, sizeof *e);
    e->used = 1;
    e->id = pj->id;
    e->gm = (uint8_t)(pj->guided != 0); /* W918 */
    e->cls = BOT_PV_BLIND;
    e->back = 1;
    e->perc_age = -1.0;
    e->last = (int)c->tick;
    return e;
}

/* W735: Treffer-Aufmerksamkeit (Profil aware_hits/aware_delay_s, Nutzer 8.12.): wer von hinten ohne Warnung beschossen wird, merkt es an den Treffern.
 * Ein Treffer = LP-Verlust >= BOT_AWARE_MIN_HP seit dem letzten Tick; Treffer mit hoechstens BOT_AWARE_TICKS Abstand zaehlen in Folge. Ab aware_hits
 * Treffern in Folge gilt nach aware_delay_s die Wahrnehmung BOT_AWARE_TICKS lang rundum (jeder weitere Treffer verlaengert). Nur Spielzustand, Tick
 * und Profil - deterministisch, Teil des Blocks. */
static void aw_update(bot_ctx *c)
{
    bot_state *s = c->s;
    int t = (int)c->tick;
    if (!(c->w->valid & BOT_W_OWN_HP)) return;
    if (s->aw_hp >= 0.0 && s->aw_hp - c->own->hp >= BOT_AWARE_MIN_HP) {
        if (s->aw_hits > 0 && t - s->aw_last > BOT_AWARE_TICKS) s->aw_hits = 0;
        s->aw_hits++;
        s->aw_last = t;
        if (s->aw_hits >= s->prof.aware_hits) {
            int from = t + (int)(s->prof.aware_delay_s / BOT_TICK_S + 0.5);
            if (s->aw_until <= t) { s->aw_from = from; s->ctr.aw_on++; } /* neu (sonst laeuft sie schon bzw. ist schon angesetzt) */
            s->aw_until = from + BOT_AWARE_TICKS;
        }
    }
    s->aw_hp = c->own->hp;
    if (s->aw_until > t && t >= s->aw_from) s->ctr.aw_ticks++;
}

/* W735: Wahrnehmungskegel dieses Ticks (Halbwinkel): Profil, waehrend der Treffer-Aufmerksamkeit rundum */
static double aw_half(const bot_ctx *c)
{
    const bot_state *s = c->s;
    if (s->aw_until > (int)c->tick && (int)c->tick >= s->aw_from) return BOT_PI;
    return s->prof.evade_view;
}

/* W735: Kandidat dieses Ticks notieren (Klasse, Wahrnehmung, LP vor dem Einschlag); Rueckgabe: vom Bot wahrgenommen. half = Wahrnehmungskegel
 * (>= BOT_PI: rundum); die Warnung des Spiels zaehlt nur mit BOT_F_EVWARN. Die Reaktion zaehlt ab der Wahrnehmung: im ersten Kandidaten-Tick
 * wahrgenommen = ab dem Abschuss (Schuetze bzw. Warnung von Anfang an), spaeter = ab dieser Flugzeit. */
static int pv_note(bot_ctx *c, const bot_proj *pj, double half)
{
    int first, in_cone = 0, front = 0, k = pv_class(c, pj, half, &in_cone, &front);
    bot_pv *e = pv_get(c, pj, &first);
    double dmg = proj_damage(c, pj);
    int warn = k == BOT_PV_WARN && (c->s->prof.feat & BOT_F_EVWARN);
    if (k < e->cls) e->cls = (uint8_t)k;
    if (front) e->back = 0;
    if (e->perc_age < 0.0 && (half >= BOT_PI || in_cone || warn)) e->perc_age = first ? 0.0 : pj->age;
    e->last = (int)c->tick;
    e->hp = (c->w->valid & BOT_W_OWN_HP) ? c->own->hp : 0.0;
    e->dmg = dmg > 0.0 ? dmg : 300.0;
    return e->perc_age >= 0.0;
}

/* W735: Ausweichen gegen dieses Geschoss begonnen (Kennzahl) */
static void pv_dodged(bot_ctx *c, uint32_t id)
{
    int i;
    for (i = 0; i < BOT_PV_N; i++)
        if (c->s->pv[i].used && c->s->pv[i].id == id) c->s->pv[i].dodged = 1;
}

/* W735: "geht vorbei" ohne Schritt (Kennzahl) */
static void pv_skipped(bot_ctx *c, uint32_t id)
{
    int i;
    for (i = 0; i < BOT_PV_N; i++)
        if (c->s->pv[i].used && c->s->pv[i].id == id) c->s->pv[i].skipped = 1;
}

/* W735: Flugzeit seit der Wahrnehmung (Reaktion), < 0 = nicht wahrgenommen */
static double pv_seen_for(const bot_ctx *c, const bot_proj *pj)
{
    int i;
    for (i = 0; i < BOT_PV_N; i++)
        if (c->s->pv[i].used && c->s->pv[i].id == pj->id)
            return c->s->pv[i].perc_age < 0.0 ? -1.0 : pj->age - c->s->pv[i].perc_age;
    return -1.0;
}

/* W668 Reaktives Ausweichen: gefaehrlichstes fremdes Geschoss aus der Geschossliste (bot_world.proj).
 * Ungelenkt: naechste Annaeherung der Bahn relativ zu uns (linear) innerhalb von 4 s und naeher als Trefferradius + 6 m;
 * gelenkt auf uns: Abstand / Annaeherungsgeschwindigkeit. Geschosse, die einen anderen Platz verfolgen, zaehlen nicht.
 * Rueckgabe: Index in proj (frueheste Bedrohung) oder -1; *tti Zeit bis zum Einschlag (s), *mx/*mz Ausweichrichtung
 * (Einheitsvektor Boden-Ebene): quer zur Flugbahn, weg vom Annaeherungspunkt; ohne klare Seite fest je Geschoss. */
static int proj_threat(bot_ctx *c, double *tti, double *mx, double *mz, double *miss)
{
    const bot_world *w = c->w;
    double best = 1e9, hr = c->me->radius > 1.0 ? c->me->radius : BOT_HIT_R, half = aw_half(c);
    int i, found = -1;
    if (!(w->valid & BOT_W_PROJ) || !(w->valid & BOT_W_OWN_POS)) return -1;
    for (i = 0; i < w->n_proj && i < BOT_MAX_PROJ; i++) {
        const bot_proj *pj = &w->proj[i];
        double rx = pj->pos.x - c->own->pos.x, rz = pj->pos.z - c->own->pos.z;
        double ry = pj->pos.y - (c->own->pos.y + 0.5 * c->m->vm.target_height);
        double vx = pj->vel.x - c->own->vel.x, vy = pj->vel.y, vz = pj->vel.z - c->own->vel.z;
        double vv = vx * vx + vy * vy + vz * vz, t, cx, cy, cz, el, ex, ez, lat;
        int hm = pj->target == c->s->platz;
        if (pj->owner == c->s->platz || (pj->owner >= 0 && pj->owner < BOT_MAX_VT && !bot_enemy(c, pj->owner))) continue;
        if (pj->target >= 0 && !hm) continue; /* lenkt auf einen anderen Platz */
        if (vv < 25.0 || !proj_worth(c, pj)) continue;
        t = -(rx * vx + ry * vy + rz * vz) / vv; /* Zeitpunkt der naechsten Annaeherung */
        if (t <= 0.0 || t > 4.0) continue;
        cx = rx + vx * t;
        cy = ry + vy * t;
        cz = rz + vz * t;
        if (!hm && sqrt(cx * cx + cy * cy + cz * cz) > hr + 6.0) continue;
        if (hm) { /* Rakete auf uns: Abstand / Annaeherung (sie lenkt nach, die Bahn sagt nichts) */
            double d = sqrt(rx * rx + ry * ry + rz * rz), vc = -(rx * vx + ry * vy + rz * vz) / bmax(d, 1.0);
            if (vc < 5.0) continue;
            t = d / vc;
        }
        /* W735: jeder Kandidat ins Gedaechtnis (Klasse, Wahrnehmung, Treffer-Pruefung); ausweichen nur vor Wahrgenommenem - was der Bot nicht
         * kommen sieht (ausserhalb seines Kegels, ohne Warnung, nicht durch Treffer aufmerksam), trifft ihn; danach greift die normale Trefferreaktion */
        if (!pv_note(c, pj, half)) continue;
        el = bot_hypot2(vx, vz);
        if (el < 1.0 || t >= best) continue;
        ex = -vz / el;
        ez = vx / el;
        lat = cx * ex + cz * ez; /* Seite, auf der das Geschoss vorbeigeht */
        if (!hm && fabs(lat) > 0.5) {
            if (lat > 0.0) { ex = -ex; ez = -ez; }
        } else if (bot_rand(c->s->seed, (int64_t)pj->id, c->s->platz, BR_THREAT) & 1u) {
            ex = -ex;
            ez = -ez;
        }
        best = t;
        *mx = ex;
        *mz = ez;
        *miss = hm ? 0.0 : fabs(lat);
        found = i;
    }
    if (found >= 0) *tti = best;
    return found;
}

void bot_evade_update(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_vehicle_model *vm = &c->m->vm;
    double en = (c->w->valid & BOT_W_OWN_ENERGY) && c->own->energy_max > 0.0 ? c->own->energy / c->own->energy_max : 0.0;
    /* W668: mit Geschossliste entscheidet die Liste (Raketen auf uns sind darin); die Warnlampe nur ohne */
    int alarm = (c->w->valid & BOT_W_OWN_MISSILE) && c->own->missile_alarm && !(c->w->valid & BOT_W_PROJ);
    double prep_s = vm->dodge_prep_ticks * BOT_TICK_S;
    double tti = 0.0, mx = 0.0, mz = 0.0, miss = 0.0;
    int i, k;
    c->dodge = 0;
    c->chaff = 0;
    /* W735: Geschoss-Gedaechtnis - 4 Ticks nach dem letzten Kandidaten-Tick (Vorbeiflug bzw. Einschlag) Treffer pruefen und zaehlen; die Liste wird
     * jeden Tick gelesen (auch waehrend eines Seitenschritts), damit Wahrnehmung und LP vor dem Einschlag stimmen */
    aw_update(c);
    for (i = 0; i < BOT_PV_N; i++)
        if (s->pv[i].used && c->tick > s->pv[i].last + 4) pv_close(c, &s->pv[i]);
    k = proj_threat(c, &tti, &mx, &mz, &miss);
    /* W727 (#224): Chaff nur gegen eine LENKWAFFE auf mich. target ist das Lock-Ziel des Schuetzen und steht bei jedem unter Lock abgefeuerten
     * Geschoss (Kanone, ungelenkte Rakete) - vorher warf der Bot bei jedem gelockten Beschuss Chaff. Zaehler chaff_unguided: so oft haette die alte
     * Regel geworfen. W738: eigener Schritt vor dem Seitenschritt mit eigener Reaktion/Entscheidung je Stufe (Profil chaff_reaction_s/chaff_prob;
     * Nutzer 8.12.: Veteran und Godlike chaffen sehr gut, Rekrut spaet und unsicher). Vorher hing der Wurf an der Ausweich-Entscheidung
     * (evade_reaction_s, evade_prob) und fiel waehrend eines laufenden Seitenschritts aus - der Veteran taeuschte im Spiel 74 % der Lenkraketen,
     * das Ass 92 %. Fenster weiter ueber evade_timing (Rekrut wirft zu frueh, die Wolke ist vor der Rakete verbraucht). */
    if (k >= 0) {
        const bot_proj *pj = &c->w->proj[k];
        if (pj->target == s->platz && c->own->chaff > 0 && (c->w->valid & BOT_W_OWN_CHAFF) && s->chaff_id != pj->id &&
            pv_seen_for(c, pj) >= p->chaff_reaction_s * (1.0 - 0.3 * p->jitter + 0.6 * p->jitter * bot_rand01(s->seed, (int64_t)pj->id, s->platz, BR_REACT)) &&
            tti <= 1.5 + (1.0 - p->evade_timing) * bot_rand01(s->seed, (int64_t)pj->id, s->platz, BR_EVADE_TIME) * 3.0) {
            s->chaff_id = pj->id; /* je Geschoss einmal entscheiden */
            if (!pj->guided) s->ctr.chaff_unguided++;
            else if (bot_rand01(s->seed, (int64_t)pj->id, s->platz, BR_CHAFF) < p->chaff_prob) { c->chaff = 1; s->ctr.chaff_proj++; }
        }
    }
    /* W690: Wirkung des letzten Seitenschritts - kein Treffer (LP-Verlust < halber Geschoss-Schaden) bis kurz nach dem Vorbeiflug */
    if (s->dchk_until && c->tick >= s->dchk_until) {
        if ((c->w->valid & BOT_W_OWN_HP) && s->dchk_hp - c->own->hp < 0.5 * s->dchk_dmg) {
            s->ctr.dodge_ok++;
            s->ctr.dodge_saved += (uint32_t)s->dchk_dmg;
        }
        s->dchk_until = 0;
    }
    if (s->evade_until > c->tick) { /* laufender Seitenschritt */
        c->dodge = s->evade_dir;
        return;
    }
    if (s->thr_speed_until > c->tick) /* W668: laufendes Ausweichen ueber das Tempo */
        c->want_speed = s->thr_speed_dir > 0 ? c->me->v_max : 0.0;
    if (s->steer_until > c->tick) /* W690: laufendes Ausweichen durch Lenken (Fahrt halten) */
        c->want_heading = c->own->hull_yaw + 0.9 * s->steer_dir;
    {
        if (k >= 0) {
            const bot_proj *pj = &c->w->proj[k];
            int hm = pj->target == s->platz;
            if (pj->id != s->thr_id) {
                s->thr_id = pj->id;
                s->ctr.threats++;
                if (c->w->valid & BOT_W_OWN_ENERGY) { s->ctr.thr_n++; s->ctr.thr_en += (uint32_t)(1000.0 * bclamp(en, 0.0, 1.0)); }
            }
            /* Profil: Reaktion ab dem Abschuss (Flugzeit des Geschosses), Entscheidung je Geschoss fest (Kennung). W690: menschliche
             * Streuung der Reaktion je Geschoss (0,7..1,3 x Profil) - auch das Ass ist schnell, aber nicht framegenau gleich. W735: Reaktion ab
             * der Wahrnehmung (Schuetze im Blick bzw. Warnung: ab dem Abschuss; Geschoss kommt erst spaeter in den Blick: ab da) */
            if (pv_seen_for(c, pj) >= p->evade_reaction_s * (1.0 - 0.3 * p->jitter + 0.6 * p->jitter * bot_rand01(s->seed, (int64_t)pj->id, s->platz, BR_REACT)) &&
                bot_rand01(s->seed, (int64_t)pj->id, s->platz, BR_EVADE_DECIDE) < p->evade_prob) {
                double lat = mx * bot_cos(c->own->hull_yaw) - mz * bot_sin(c->own->hull_yaw); /* quer zum Rumpf (+ = rechts) */
                double fwd = mx * bot_sin(c->own->hull_yaw) + mz * bot_cos(c->own->hull_yaw);
                /* Rakete: spaet (Ass kurz vor dem Einschlag, Rekrut zu frueh); Granate: sofort, solange der Schritt noch wirkt */
                double win = hm ? prep_s + 0.45 + (1.0 - p->evade_timing) *
                                  bot_rand01(s->seed, (int64_t)pj->id, s->platz, BR_EVADE_TIME) * 3.5
                                : prep_s + 0.9;
                /* W690 Dodge-Oekonomie: reicht die Zeit, aus der Bahn LENKEN statt springen (keine Energie). Querweg beim Eindrehen
                 * mit Drehrate w in Fahrt v ueber die Zeit t ~ v w t^2 / 2 (x 0,6 Sicherheit); nur bei Fahrt, Granaten von vorn/hinten
                 * (Seitenschritt-Richtung quer zum Rumpf), Platz auf der Seite. Wird es knapp, folgt der Schritt (unten). */
                if (!hm && fabs(lat) >= 0.45 && c->speed > 6.0 && s->steer_until <= c->tick && tti > win) {
                    double hr0 = c->me->radius > 1.0 ? c->me->radius : BOT_HIT_R;
                    double om = c->me->turn_rate * p->turn_frac, need = hr0 + 1.5 - miss;
                    int sd = lat > 0.0 ? 1 : -1;
                    if (0.6 * 0.5 * c->speed * om * tti * tti >= need && bot_dodge_room(c, sd, need)) {
                        s->steer_dir = sd;
                        s->steer_until = (int)c->tick + (int)(tti / BOT_TICK_S) + 2;
                        s->ctr.dodge_steer++;
                        pv_dodged(c, pj->id);
                    }
                }
                if (tti <= win && tti >= 0.5 * prep_s) {
                    /* W690: Schritt nur, wenn er rechtzeitig wirkt (Querweg bis zum Einschlag reicht am Trefferradius vorbei) und die
                     * Seite frei ist; ein Geschoss genau auf die Mitte erlaubt beide Seiten. Sonst Tempo-Ausweichen. */
                    /* W690 Dodge-Oekonomie: so kurz wie moeglich - Pedal nur so lange, wie der noetige Querweg (am Trefferradius
                     * vorbei + 1 m Reserve) braucht; gegen eine Lenkrakete auf mich der volle Schritt. Menschliche Ungenauigkeit:
                     * je Geschoss 0..1 (Ass), 0..2 (Veteran), 0..3 (Rekrut) Ticks laenger. */
                    /* W691: Reserve ueber den Trefferradius je Profil (dodge_margin: 2,5 m, Godlike 0,8 m = knapp aus der Bahn). Geht das
                     * Geschoss nach der Bahn ohnehin mit dieser Reserve vorbei (need <= 0), kein Schritt (Dodge-Oekonomie: vorher ein
                     * 1-2-Tick-Schritt ohne Wirkung) */
                    double hr = c->me->radius > 1.0 ? c->me->radius : BOT_HIT_R;
                    double need = hr + p->dodge_margin - miss, lat_m, cost;
                    int hold = hm ? dodge_hold_full(vm) : (need > 0.0 ? dodge_hold(vm, need, tti) : 0);
                    int dir = lat > 0.0 ? 1 : -1, ok = hold > 0;
                    if (!hm && need <= 0.0) { if (s->skip_id != pj->id) { s->skip_id = pj->id; s->ctr.dodge_skip++; } pv_skipped(c, pj->id); return; }
                    if (ok && !hm && p->jitter >= 0.5) {
                        hold += (int)(bot_rand(s->seed, (int64_t)pj->id, s->platz, BR_HOLD) % (uint32_t)(p->model >= 2 ? 2 : p->model == 1 ? 3 : 4));
                        if (hold > BOT_DODGE_HMAX) hold = BOT_DODGE_HMAX;
                    }
                    lat_m = ok ? vm->dodge_lat[hold] : 0.0;
                    cost = (c->w->valid & BOT_W_OWN_ENERGY) && c->own->energy_max > 0.0 && hold > 1
                               ? vm->dodge_cost_tick * (hold - 1) / c->own->energy_max : 0.0;
                    if (ok && fabs(lat) >= 0.45 && !bot_dodge_room(c, dir, lat_m)) {
                        if ((hm || miss < 0.5 * hr) && bot_dodge_room(c, -dir, lat_m)) { dir = -dir; s->ctr.dodge_swap++; }
                        else { ok = 0; s->ctr.dodge_blocked++; }
                    }
                    /* W690: Energie einplanen - gegen Granaten nur mit Reserve fuer einen weiteren Schritt (Profil: Energie-Disziplin),
                     * gegen eine Lenkrakete auf mich bis zur Mindestreserve */
                    if (ok && fabs(lat) >= 0.45 && en > vm->dodge_reserve_min + 0.02 &&
                        (hm || en - cost > vm->dodge_reserve_min + 0.3 * p->energy_discipline)) {
                        s->evade_dir = dir;
                        s->evade_until = (int)c->tick + hold;
                        s->ctr.dodge_hold += (uint32_t)hold;
                        s->ctr.evades++;
                        s->ctr.dodges_proj++;
                        s->steer_until = 0;
                        pv_dodged(c, pj->id);
                        if (c->w->valid & BOT_W_OWN_HP) { /* W690: Wirkung pruefen (kurz nach dem Vorbeiflug) */
                            double dmg = proj_damage(c, pj);
                            s->dchk_until = (int)c->tick + (int)(tti / BOT_TICK_S) + 6;
                            s->dchk_hp = c->own->hp;
                            s->dchk_dmg = dmg > 0.0 ? dmg : 300.0;
                        }
                        c->dodge = s->evade_dir;
                        return;
                    }
                    if (fabs(lat) < 0.45 && s->thr_speed_until <= c->tick) { /* Geschoss von der Seite: Gas oder Bremse */
                        s->thr_speed_dir = fwd >= 0.0 ? 1 : -1;
                        s->thr_speed_until = (int)c->tick + (int)(tti / BOT_TICK_S) + 4;
                        s->ctr.dodge_speed++;
                        pv_dodged(c, pj->id);
                        c->want_speed = s->thr_speed_dir > 0 ? c->me->v_max : 0.0;
                    }
                }
            }
            return;
        }
    }
    if (!alarm) { s->missile_prev = 0.0; s->missile_vc = 0.0; }
    /* naechste Rakete deutlich weiter weg als zuletzt -> die vorige ist vorbei, neue Rakete im Anflug */
    if (alarm && s->alarm_prev && (c->w->valid & BOT_W_OWN_MISSILE_DIST) && s->missile_prev > 0.0 &&
        c->own->missile_dist > s->missile_prev + 60.0) {
        s->alarm_prev = 0;
        s->missile_prev = 0.0;
        s->missile_vc = 0.0;
    }
    /* ohne Abstand: nach dem Seitenschritt erneut entscheiden, solange der Alarm anhaelt */
    if (alarm && s->alarm_prev && !(c->w->valid & BOT_W_OWN_MISSILE_DIST) && !(s->evade_armed & 1) &&
        c->tick > s->evade_until + 40)
        s->alarm_prev = 0;
    if (alarm && !s->alarm_prev) { /* neue Warnung: entscheiden, ob und wann */
        s->evade_seen_tick = (int)c->tick;
        s->evade_decided = bot_rand01(s->seed, c->tick, s->platz, BR_EVADE_DECIDE) < p->evade_prob;
        s->evade_r = bot_rand01(s->seed, c->tick, s->platz, BR_EVADE_TIME);
        s->evade_armed = 3; /* Bit 0: Seitenschritt offen, Bit 1: Chaff offen */
    }
    s->alarm_prev = alarm;
    if (alarm && s->evade_decided && c->tick - s->evade_seen_tick >= (int)(p->evade_reaction_s * 20.0)) {
        double vm_s = missile_speed(c), tti;
        if (c->w->valid & BOT_W_OWN_MISSILE_DIST) {
            /* Annaeherung aus der Abstandsaenderung (Raketen beschleunigen) */
            if (s->missile_prev > 0.0 && s->missile_prev > c->own->missile_dist) {
                double vc = (s->missile_prev - c->own->missile_dist) / BOT_TICK_S;
                s->missile_vc = s->missile_vc > 0.0 ? 0.5 * s->missile_vc + 0.5 * vc : vc;
            }
            s->missile_prev = c->own->missile_dist;
            tti = c->own->missile_dist / bmax(s->missile_vc > 1.0 ? s->missile_vc : vm_s, 1.0);
        }
        else tti = 1000.0 / vm_s - (c->tick - s->evade_seen_tick) * BOT_TICK_S;
        /* ideal: Seitenschritt beginnt (nach der Vorbereitung), wenn die Rakete ~0,45 s entfernt ist */
        if ((s->evade_armed & 1) && tti <= prep_s + 0.45 + (1.0 - p->evade_timing) * s->evade_r * 3.5 &&
            en > vm->dodge_reserve_min + 0.02) {
            double side;
            if ((c->w->valid & BOT_W_OWN_PROBE) && fabs(c->own->probe[0] - c->own->probe[2]) > 10.0)
                side = c->own->probe[0] > c->own->probe[2] ? -1.0 : 1.0;
            else side = (bot_rand(s->seed, c->tick, s->platz, BR_EVADE_SIDE) & 1) ? 1.0 : -1.0;
            int hold = dodge_hold_full(vm);
            double lat_m = 0.8 * vm->dodge_lat[hold];
            if (!bot_dodge_room(c, (int)side, lat_m) && bot_dodge_room(c, -(int)side, lat_m)) { side = -side; s->ctr.dodge_swap++; } /* W690 */
            s->evade_dir = (int)side;
            s->evade_until = (int)c->tick + hold;
            s->ctr.dodge_hold += (uint32_t)hold;
            s->evade_armed &= ~1;
            s->ctr.evades++;
            c->dodge = s->evade_dir;
        }
        if ((s->evade_armed & 2) && c->own->chaff > 0 && (c->w->valid & BOT_W_OWN_CHAFF) &&
            tti <= 1.5 + (1.0 - p->evade_timing) * s->evade_r * 3.0) {
            c->chaff = 1;
            s->ctr.chaff_alarm++; /* W727: Ursache Raketenwarnung (nur ohne Geschossliste) */
            s->evade_armed &= ~2;
        }
        return;
    }
    /* schneller LP-Verlust (> 6 % in 1 s): freiwilliger Seitenschritt, Reserve-Disziplin beachten. W690: nur ohne Geschossliste
     * (Ersatzwelt) - mit Liste kommt jede echte Bedrohung ueber die Liste; ein Schritt nach dem Treffer weicht nichts mehr aus
     * (Nutzerziel "nicht sinnfrei dodgen"); Zaehler dodges_blind */
    if ((!(c->w->valid & BOT_W_PROJ) || (p->feat & BOT_F_HUMANDODGE)) && (c->w->valid & BOT_W_OWN_HP) && c->own->hp_max > 0.0 && s->hp_hist[1] - s->hp_hist[0] > 0.06 * c->own->hp_max &&
        s->hp_hist_tick == (int)c->tick && en > vm->dodge_reserve_min + p->energy_discipline * 0.5 &&
        bot_rand01(s->seed, c->tick, s->platz, BR_EVADE_DECIDE) < p->evade_prob * 0.7) {
        int hold = dodge_hold_full(vm);
        double lat_m = 0.8 * vm->dodge_lat[hold];
        s->evade_dir = (bot_rand(s->seed, c->tick, s->platz, BR_EVADE_SIDE) & 1) ? 1 : -1;
        if (!bot_dodge_room(c, s->evade_dir, lat_m)) s->evade_dir = -s->evade_dir;
        if (bot_dodge_room(c, s->evade_dir, lat_m)) {
            s->evade_until = (int)c->tick + hold;
            s->ctr.dodge_hold += (uint32_t)hold;
            s->ctr.evades++;
            s->ctr.dodges_blind++;
            c->dodge = s->evade_dir;
            return;
        }
    }
    /* gelockt ohne Rakete: Haken schlagen (Veteran/Ass), nur in Fahrt */
    if ((c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by && p->model >= 1 && c->want_speed > 3.0 &&
        s->intent != BOT_INT_SNIPE && s->intent != BOT_INT_ARTY) {
        if (c->tick >= s->zig_until) {
            s->zig_dir = s->zig_dir > 0 ? -1 : 1;
            s->zig_until = (int)c->tick + 25 + (int)(bot_rand(s->seed, c->tick, s->platz, BR_ZIG) % 20u);
        }
        c->want_heading += s->zig_dir * 0.35;
    }
}
