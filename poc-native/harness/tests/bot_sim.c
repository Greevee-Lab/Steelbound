/* bot_sim.c - W661 BOT-AI: Ersatzwelt fuer bot_selftest (synthetisch, erfundene Werte, kein Spielcode).
 * Alle Rechnungen mit bot_math (deterministisch). Zufall der Welt ueber bot_rand mit eigenem Zweckraum. */
#define _CRT_SECURE_NO_WARNINGS
#include "bot_sim.h"
#include <math.h>
#include <string.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define DT 0.05
enum { SR_SPREAD_Y = 1000, SR_SPREAD_P, SR_CHAFF, SR_HATCH, SR_SWT, SR_LEVEL };

static double cl(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
static double toward(double cur, double tgt, double mx)
{
    double d = tgt - cur;
    if (d > mx) return cur + mx;
    if (d < -mx) return cur - mx;
    return tgt;
}

/* ------------------------------------------------------------------ Karte */
static void wpn(bot_map *m, int i, int sub, double rmin, double rmax, double v, double dmg, int mag, int mags, int pps,
                int spb, int bt, int pt, double spread, double g)
{
    bot_weapon_data *w = &m->weapon[i];
    memset(w, 0, sizeof(*w));
    w->valid = BOT_WD_PROJ | BOT_WD_BURST | BOT_WD_SPREAD | BOT_WD_GRAVITY | BOT_WD_INDIRECT | BOT_WD_GUIDED |
               BOT_WD_SCOPE | BOT_WD_STILL | BOT_WD_MELEE | BOT_WD_AREA | BOT_WD_ENERGY;
    w->is_sub = sub;
    w->r_min = rmin;
    w->r_max = rmax;
    w->v_proj = v;
    w->damage = dmg;
    w->mag = mag;
    w->mags = mags;
    w->proj_per_shot = pps;
    w->shots_per_burst = spb;
    w->burst_ticks = bt;
    w->pause_ticks = pt;
    w->spread_deg = spread;
    w->gravity = g;
}

static void vtd(bot_map *m, int i, double vmax, double hp, double turn, int role, double accel, double arm, double climb,
                uint64_t allowed)
{
    bot_vt_data *v = &m->vt[i];
    memset(v, 0, sizeof(*v));
    v->valid = BOT_VD_ACCEL | BOT_VD_ARM | BOT_VD_CLIMB | BOT_VD_FORD | BOT_VD_DODGE | BOT_VD_GEN | BOT_VD_ALLOWED |
               BOT_VD_ROLE | BOT_VD_RADIUS | BOT_VD_HALFW;
    v->v_max = vmax;
    v->hp = hp;
    v->turn_rate = turn;
    v->role = role;
    v->accel = accel;
    v->arm_range = arm;
    v->arm_rate = 1.4;
    v->climb = climb;
    v->ford_depth = 10.2;
    v->dodge_cost = 0.2;
    v->gen = 2;
    v->allowed = allowed;
    v->radius = 7.0;
    v->half_w = 7.0; /* W698: Ersatzwelt-Rumpf ist ein Kreis mit 7 m (blocked) */
}

void sim_map_tables(bot_map *m)
{
    uint64_t all = (1ull << SW_COUNT) - 1ull;
    m->n_weapons = SW_COUNT;
    /*        idx         sub rmin  rmax  v     dmg  mag mags pps spb bt pt  spread g */
    wpn(m, SW_CANNON,  0, 0,    800,  210,  400, 20, 4,  1,  1,  0, 60, 1.5,  1.0);
    wpn(m, SW_MG,      0, 0,    400,  400,  45,  200, 3, 1,  10, 4, 30, 2.0,  1.5);
    wpn(m, SW_SNIPER,  0, 0,    2200, 800,  650, 10, 3,  1,  1,  0, 60, 0.15, 1.0);
    wpn(m, SW_MISSILE, 1, 0,    1500, 36,   800, 8,  1,  1,  1,  0, 80, 1.0,  0.0);
    wpn(m, SW_ARTY,    1, 300,  1500, 160,  600, 12, 1,  1,  1,  0, 120, 1.0, 16.0);
    wpn(m, SW_SALVO,   1, 0,    400,  150,  300, 32, 1,  4,  1,  0, 100, 2.5, 1.0);
    wpn(m, SW_ASSAULT, 0, 0,    500,  180,  250, 20, 3,  1,  5,  6, 75, 2.0,  1.0);
    wpn(m, SW_CHAFF,   2, 0,    0,    0,    0,   6,  1,  1,  1,  0, 20, 0.0,  0.0);
    wpn(m, SW_LONG,    0, 0,    1200, 210,  600, 20, 4,  1,  1,  0, 60, 0.8,  1.0);
    wpn(m, SW_SUBMG,   1, 0,    350,  400,  35,  150, 1, 1,  10, 4, 30, 2.0,  1.5);
    m->weapon[SW_MISSILE].guided = 1;
    m->weapon[SW_ARTY].indirect = 1;
    m->weapon[SW_ARTY].area = 1;
    m->weapon[SW_ARTY].area_radius = 22.0;
    m->weapon[SW_SNIPER].needs_scope = 1;
    m->n_vts = ST_COUNT;
    /*        idx        vmax  hp    turn   role accel arm  climb allowed */
    vtd(m, ST_SCOUT,  31.0, 1800, 0.38, 8, 9.0, 2.0, 0.70, all);
    vtd(m, ST_LIGHT,  27.0, 2000, 0.36, 7, 8.0, 2.0, 0.60, all);
    vtd(m, ST_MEDIUM, 21.0, 3200, 0.22, 4, 5.0, 2.0, 0.45, all);
    vtd(m, ST_HEAVY,  15.0, 6000, 0.157, 3, 3.0, 1.6, 0.30, all);
    vtd(m, ST_SNIPER, 19.0, 2500, 0.20, 9, 4.5, 2.0, 0.45, all);
    vtd(m, ST_ARTY,   15.0, 2200, 0.17, 5, 3.5, 2.0, 0.35, all);
    bot_vehicle_model_defaults(&m->vm);
    m->vm.lock_lead = 0.3;
    m->valid |= BOT_M_WEAPONS | BOT_M_VTS | BOT_M_VMODEL;
}

void sim_map_flat(bot_map *m)
{
    int i;
    m->hw = m->hh = 128;
    m->h_cell = 32.0;
    m->h_x0 = m->h_z0 = -2048.0;
    for (i = 0; i < m->hw * m->hh; i++) m->height[i] = 0.0f;
    m->zone_x0 = m->zone_z0 = -2000.0;
    m->zone_x1 = m->zone_z1 = 2000.0;
    m->water_level = -5.0;
    m->n_buildings = 0;
    m->n_goals = 0;
    m->valid |= BOT_M_HEIGHT | BOT_M_ZONE | BOT_M_WATER;
}

void sim_map_hill(bot_map *m, double cx, double cz, double h, double r)
{
    int i, j;
    for (j = 0; j < m->hh; j++)
        for (i = 0; i < m->hw; i++) {
            double x = m->h_x0 + i * m->h_cell - cx, z = m->h_z0 + j * m->h_cell - cz;
            m->height[j * m->hw + i] += (float)(h * bot_exp(-(x * x + z * z) / (r * r)));
        }
}

void sim_map_lake(bot_map *m, double cx, double cz, double r, double depth)
{
    int i, j;
    m->water_level = 0.0;
    for (j = 0; j < m->hh; j++)
        for (i = 0; i < m->hw; i++) {
            double x = m->h_x0 + i * m->h_cell - cx, z = m->h_z0 + j * m->h_cell - cz, d = sqrt(x * x + z * z);
            if (d < r) m->height[j * m->hw + i] -= (float)(depth * (1.0 - (d / r) * (d / r)) + 0.5);
        }
}

void sim_map_building(bot_map *m, double cx, double cz, double hx, double hz, double yaw, double height)
{
    bot_building *b;
    if (m->n_buildings >= BOT_MAX_BUILDINGS) return;
    b = &m->building[m->n_buildings++];
    b->cx = cx; b->cz = cz; b->hx = hx; b->hz = hz; b->yaw = yaw; b->height = height;
    m->valid |= BOT_M_BUILDINGS;
}

/* ------------------------------------------------------------------ Welt */
double sim_ground(const sim_world *w, double x, double z)
{
    const bot_map *m = w->map;
    double fx = cl((x - m->h_x0) / m->h_cell, 0.0, m->hw - 1.000001), fz = cl((z - m->h_z0) / m->h_cell, 0.0, m->hh - 1.000001);
    int i = (int)fx, j = (int)fz;
    double tx = fx - i, tz = fz - j;
    double a = m->height[j * m->hw + i], b = m->height[j * m->hw + i + 1];
    double c = m->height[(j + 1) * m->hw + i], d = m->height[(j + 1) * m->hw + i + 1];
    return (a * (1 - tx) + b * tx) * (1 - tz) + (c * (1 - tx) + d * tx) * tz;
}

static int in_building_sq(const bot_map *m, double x, double z, double r, double y) /* Sonde: Quader eckig um r (wie W661) */
{
    int k;
    for (k = 0; k < m->n_buildings; k++) {
        const bot_building *b = &m->building[k];
        double c = bot_cos(b->yaw), s = bot_sin(b->yaw), dx = x - b->cx, dz = z - b->cz;
        double u = dx * c - dz * s, v = dx * s + dz * c;
        if (u >= -(b->hx + r) && u <= b->hx + r && v >= -(b->hz + r) && v <= b->hz + r) {
            if (y < -1e8 || y < b->height) return 1;
        }
    }
    return 0;
}

static int in_building(const bot_map *m, double x, double z, double r, double y)
{
    int k;
    for (k = 0; k < m->n_buildings; k++) {
        const bot_building *b = &m->building[k];
        double c = bot_cos(b->yaw), s = bot_sin(b->yaw), dx = x - b->cx, dz = z - b->cz;
        double u = dx * c - dz * s, v = dx * s + dz * c;
        /* W663: Abstand Punkt-Quader (runde Ecken wie ein runder VT; vorher eckig um r aufgeblaeht) */
        double eu = fabs(u) - b->hx, ev = fabs(v) - b->hz;
        eu = eu > 0.0 ? eu : 0.0;
        ev = ev > 0.0 ? ev : 0.0;
        if (eu * eu + ev * ev <= r * r) {
            if (y < -1e8 || y < b->height) return 1;
        }
    }
    return 0;
}

/* W698 Ebenen (BOT_M_LAYERS): Zelle des Hindernisrasters, Bodenhoehe der Lage, Lage mit stetigem Anschluss an Hoehe h (-1 = Absatz/Fels) */
static int lay_cell(const bot_map *m, double x, double z)
{
    int i = (int)floor((x - m->o_x0) / m->o_cell), j = (int)floor((z - m->o_z0) / m->o_cell);
    return i < 0 || j < 0 || i >= m->ow || j >= m->oh ? -1 : j * m->ow + i;
}

static double lay_floor(const bot_map *m, int k, int l) { return m->ofh_y0 + m->ofh[l < m->onl[k] ? l : 0][k]; }

static int lay_join(const bot_map *m, int k, double h)
{
    int q, b = -1;
    double bd = BOT_LAY_STEP;
    if (k < 0) return -1;
    for (q = 0; q < m->onl[k] && q < 2; q++) {
        double d = fabs(lay_floor(m, k, q) - h);
        if (d <= bd) { bd = d; b = q; }
    }
    if (b >= 0 && (b ? m->occ1[k] : m->occ[k]) > BOT_OCC_DECK) return -1;
    return b;
}

static double vt_floor(const sim_world *w, int i)
{
    const bot_map *m = w->map;
    int k;
    if (!(m->valid & BOT_M_LAYERS) || (k = lay_cell(m, w->vt[i].x, w->vt[i].z)) < 0 || !m->onl[k]) return sim_ground(w, w->vt[i].x, w->vt[i].z);
    return lay_floor(m, k, w->vt[i].lay);
}

static bot_vec3 vpos(const sim_world *w, int i)
{
    bot_vec3 p;
    p.x = w->vt[i].x;
    p.z = w->vt[i].z;
    p.y = vt_floor(w, i);
    return p;
}

int sim_los(const sim_world *w, int a, int b)
{
    /* W719: Augen-/Zielknoten je Typ (ohne BOT_VD_GEO = vm.weapon_height/target_height wie bisher) */
    return bot_los(w->map, vpos(w, a), w->map->vcaps[w->vt[a].type].eye_h, vpos(w, b), w->map->vcaps[w->vt[b].type].aim_h);
}

/* W663: Lock-Kandidat wie im Spiel - der Gegner, den ein Lock-Druck jetzt aufschalten wuerde (Kegel um den Arm, Sicht) */
int sim_lock_cand(const sim_world *w, int p)
{
    const sim_vt *v = &w->vt[p];
    const bot_vehicle_model *vm = &w->map->vm;
    int i, best = -1;
    double ba = vm->lock_cone, ay = v->yaw + v->arm_rel;
    if (w->lock_block) return -1;
    if (w->lock_game) { /* W717: Strahl in 3D, naechstes Ziel gewinnt (FUN_000B4C90) */
        bot_vec3 e = vpos(w, p);
        double ux = bot_cos(v->arm_pitch) * bot_sin(ay), uy = bot_sin(v->arm_pitch), uz = bot_cos(v->arm_pitch) * bot_cos(ay), bd = 1e18;
        e.y += w->map->vcaps[v->type].eye_h; /* W719 */
        for (i = 0; i < BOT_MAX_VT; i++) {
            const sim_vt *o = &w->vt[i];
            bot_vec3 t;
            double tx, ty, tz, td, al, mx, my, mz, R, r;
            if (i == p || !o->present || !o->alive || o->side == v->side) continue;
            t = vpos(w, i);
            tx = t.x - e.x; ty = t.y + w->map->vcaps[o->type].aim_h - e.y; tz = t.z - e.z;
            td = sqrt(tx * tx + ty * ty + tz * tz);
            al = tx * ux + ty * uy + tz * uz;
            mx = tx - al * ux; my = ty - al * uy; mz = tz - al * uz;
            R = w->map->vt[o->type].lock_r > 0.5 ? w->map->vt[o->type].lock_r : 9.0;
            r = R > 0.004363636 * td * R ? R : 0.004363636 * td * R;
            if (al <= 0.0 || td > vm->lock_range || mx * mx + my * my + mz * mz > r * r || td >= bd || !sim_los(w, p, i)) continue;
            bd = td;
            best = i;
        }
        return best;
    }
    for (i = 0; i < BOT_MAX_VT; i++) {
        const sim_vt *o = &w->vt[i];
        double dd, a;
        if (i == p || !o->present || !o->alive || o->side == v->side) continue;
        dd = sqrt((o->x - v->x) * (o->x - v->x) + (o->z - v->z) * (o->z - v->z));
        a = fabs(bot_wrap(bot_atan2(o->x - v->x, o->z - v->z) - ay));
        if (dd > vm->lock_range || a > ba || !sim_los(w, p, i)) continue;
        ba = a;
        best = i;
    }
    return best;
}

void sim_init(sim_world *w, bot_map *m, uint32_t seed, double time_left)
{
    memset(w, 0, sizeof(*w));
    w->map = m;
    w->seed = seed;
    w->time_left = time_left;
    w->mode = BOT_MODE_TEAM;
    w->shot_watch = -1;
    {
        const char *e = getenv("BOT_TRACE");
        w->trace = e ? atoi(e) : 0;
    }
}

static void trace_line(const sim_world *w)
{
    int p = w->trace - 1, t;
    const sim_vt *v;
    const bot_state *s;
    if (p < 0 || p >= BOT_MAX_VT || !w->vt[p].present || (w->tick % 20) != 0) return;
    v = &w->vt[p];
    s = &w->bot[p];
    t = s->target;
    printf("    T%5d pos %6.0f %6.0f yaw %5.2f v %5.1f arm %5.2f hp %6.0f int %d tgt %d d %6.0f nose %4.0f goal %6.0f %6.0f"
           " shots %d hits %d lock %d sel %d/%d hold %u st %u\n",
           (int)w->tick, v->x, v->z, v->yaw, v->speed, v->arm_rel, v->hp, s->intent, t,
           t >= 0 ? sqrt((w->vt[t].x - v->x) * (w->vt[t].x - v->x) + (w->vt[t].z - v->z) * (w->vt[t].z - v->z)) : -1.0,
           t >= 0 ? 57.2958 * fabs(bot_wrap(bot_atan2(v->x - w->vt[t].x, v->z - w->vt[t].z) - w->vt[t].yaw)) : -1.0,
           s->goal.x, s->goal.z, v->shots, v->hits, v->lock, v->active_main, s->want_main, s->ctr.holds_fire, s->ctr.stuck);
}

void sim_loadout(sim_world *w, int p, int main0, int main1, int sub0, int sub1)
{
    sim_vt *v = &w->vt[p];
    int ids[BOT_WSLOTS], k;
    ids[0] = main0; ids[1] = main1; ids[2] = -1; ids[3] = sub0; ids[4] = sub1; ids[5] = SW_CHAFF;
    for (k = 0; k < BOT_WSLOTS; k++) {
        if (ids[k] < 0) { v->slot[k].weapon = BOT_NONE; v->slot[k].mag = v->slot[k].reserve = 0; continue; }
        v->slot[k].weapon = (uint16_t)ids[k];
        v->slot[k].mag = w->map->weapon[ids[k]].mag;
        v->slot[k].reserve = w->map->weapon[ids[k]].mags - 1;
    }
    v->slot[5].weapon = BOT_NONE; /* Chaff ist ein Vorrat, kein Slot */
    v->chaff = 6;
    v->active_main = v->pre_main = 0;
    v->active_sub = v->pre_sub = sub0 >= 0 ? 3 : (sub1 >= 0 ? 4 : 3);
}

int sim_add(sim_world *w, int p, int side, int type, int ctl, const bot_profile *prof, double x, double z, double yaw)
{
    sim_vt *v = &w->vt[p];
    const bot_vt_data *d = &w->map->vt[type];
    int k;
    memset(v, 0, sizeof(*v));
    v->present = v->alive = 1;
    v->side = side;
    v->type = type;
    v->ctl = ctl;
    v->x = x;
    v->z = z;
    v->yaw = yaw;
    v->hp = v->hp_max = d->hp;
    v->energy = v->energy_max = 30.0;
    v->lock = -1;
    v->last_attacker = -1;
    v->script_target = -1;
    bot_cmd_clear(&v->cmd);
    bot_cmd_clear(&v->prev);
    v->ck.stage = v->ck.stage_req = -1;
    v->ck.level_threshold = 0.62;
    for (k = 0; k < 5; k++) v->ck.sw[k] = BOT_SW_DOWN;
    if (!w->cockpit || ctl != SIM_CTL_BOT) {
        v->ck.running = 1;
        v->ck.stage = v->ck.stage_req = 2;
        for (k = 0; k < 5; k++) v->ck.sw[k] = BOT_SW_UP;
    }
    sim_loadout(w, p, SW_CANNON, -1, -1, -1);
    if (ctl == SIM_CTL_BOT) {
        if (bot_init(&w->bot[p], w->map, p, side, prof, type, w->seed * 2654435761u + (uint32_t)p) != 0) return -1;
        w->n_bots++;
    }
    return 0;
}

static int rising(const sim_vt *v, int bit) { return bot_cmd_button(&v->cmd, bit) && !bot_cmd_button(&v->prev, bit); }

void sim_fill_world(const sim_world *w, int p, bot_world *bw)
{
    const sim_vt *v = &w->vt[p];
    const bot_map *m = w->map;
    int i, k;
    memset(bw, 0, sizeof(*bw));
    bw->valid = 0xFFFFFFFFu & ~w->world_valid_mask;
    bw->mode = w->mode;
    bw->time_left = w->time_left;
    bw->n_bases = w->n_bases;
    for (i = 0; i < w->n_bases; i++) { bw->base[i] = w->base[i]; bw->base[i].gi = i; } /* W727: Spiel-Basisindex wie lb_world */
    bw->own.pos = vpos(w, p);
    bw->own.vel.x = bot_sin(v->yaw) * v->speed + bot_cos(v->yaw) * v->lat_v;
    bw->own.vel.z = bot_cos(v->yaw) * v->speed - bot_sin(v->yaw) * v->lat_v;
    bw->own.hull_yaw = bot_wrap(v->yaw);
    bw->own.aim_yaw = bot_wrap(v->yaw + v->arm_rel);
    bw->own.aim_pitch = v->arm_pitch;
    bw->own.hp = v->hp;
    bw->own.hp_max = v->hp_max;
    bw->own.energy = v->energy;
    bw->own.energy_max = v->energy_max;
    for (k = 0; k < BOT_WSLOTS; k++) bw->own.slot[k] = v->slot[k];
    bw->own.active_main = v->active_main;
    bw->own.active_sub = v->active_sub;
    bw->own.switching = (w->tick < v->switch_until) || v->pre_main != v->active_main || v->pre_sub != v->active_sub;
    bw->own.chaff = v->chaff;
    bw->own.lock_target = v->lock;
    bw->own.lock_cand = sim_lock_cand(w, p);
    for (i = 0; i < BOT_MAX_VT; i++)
        if (w->vt[i].present && w->vt[i].alive && w->vt[i].lock == p) bw->own.locked_by |= (uint16_t)(1u << i);
    bw->own.missile_alarm = v->missile_alarm;
    bw->own.missile_dist = v->missile_dist;
    if (w->balance) /* W702: Lampe BLNC / Kippen wie VT+0x98 Bit 22 / Bit 6 */
        bw->own.balance = (v->bal_load >= 10 || w->tick < v->fall_until ? BOT_BAL_WARN : 0) | (v->bal_load >= 25 || w->tick < v->fall_until ? BOT_BAL_TIP : 0);
    /* W668: Geschossliste wie loc_bot.c - fremde, anfliegende Geschosse bis 1500 m, naechste zuerst */
    for (k = 0; k < SIM_PROJ; k++) {
        const sim_proj *pr = &w->proj[k];
        double rx, rz, d2, sp;
        int j;
        if (!pr->alive || pr->owner == p) continue;
        rx = pr->x - bw->own.pos.x;
        rz = pr->z - bw->own.pos.z;
        d2 = rx * rx + rz * rz;
        if (d2 > 1500.0 * 1500.0 || rx * (pr->vx - bw->own.vel.x) + rz * (pr->vz - bw->own.vel.z) >= 0.0) continue;
        for (j = bw->n_proj; j > 0; j--) {
            const bot_proj *e = &bw->proj[j - 1];
            double ex = e->pos.x - bw->own.pos.x, ez = e->pos.z - bw->own.pos.z;
            if (ex * ex + ez * ez <= d2) break;
            if (j < BOT_MAX_PROJ) bw->proj[j] = *e;
        }
        if (j >= BOT_MAX_PROJ) continue;
        sp = sqrt(pr->vx * pr->vx + pr->vy * pr->vy + pr->vz * pr->vz);
        bw->proj[j].id = pr->serial;
        bw->proj[j].pos.x = pr->x; bw->proj[j].pos.y = pr->y; bw->proj[j].pos.z = pr->z;
        bw->proj[j].vel.x = pr->vx; bw->proj[j].vel.y = pr->vy; bw->proj[j].vel.z = pr->vz;
        bw->proj[j].age = sp > 1.0 ? pr->travelled / sp : 0.0;
        bw->proj[j].owner = pr->owner;
        bw->proj[j].target = pr->guided ? pr->target : -1; /* Ersatzwelt: Lock-Ziel nur bei Lenkwaffen (das Spiel traegt es fuer jede Waffe ein, W727 S53) */
        bw->proj[j].weapon = (uint16_t)pr->weapon; /* W690 */
        bw->proj[j].guided = pr->guided;           /* W727 */
        if (bw->n_proj < BOT_MAX_PROJ) bw->n_proj++;
    }
    bw->own.last_attacker = v->last_attacker;
    bw->own.scope = v->scope;
    bw->own.fuel = 1.0;
    bw->own.cockpit = v->ck;
    /* Hindernissonde: links/vorn/rechts bis 60 m gegen Gebaeude und unpassierbares Gelaende */
    for (k = 0; k < 3; k++) {
        double a = v->yaw + (k - 1) * 0.6, d;
        bw->own.probe[k] = 60.0;
        for (d = 5.0; d <= 60.0; d += 5.0) {
            double x = v->x + bot_sin(a) * d, z = v->z + bot_cos(a) * d;
            if (in_building_sq(m, x, z, 7.0, -1e9) || m->water_level - sim_ground(w, x, z) >= 10.2) { bw->own.probe[k] = d; break; }
        }
    }
    for (i = 0; i < BOT_MAX_VT; i++) {
        const sim_vt *o = &w->vt[i];
        bot_vt *b = &bw->vt[i];
        if (!o->present) continue;
        b->present = 1;
        b->alive = o->alive;
        b->side = o->side;
        b->type = o->type;
        b->pos = vpos(w, i);
        b->vel.x = bot_sin(o->yaw) * o->speed + bot_cos(o->yaw) * o->lat_v;
        b->vel.z = bot_cos(o->yaw) * o->speed - bot_sin(o->yaw) * o->lat_v;
        b->hull_yaw = bot_wrap(o->yaw);
        b->aim_yaw = bot_wrap(o->yaw + o->arm_rel);
        b->hp = o->hp;
        b->hp_max = o->hp_max;
        b->firing = o->firing;
        b->fired_weapon = o->firing ? o->fired_weapon : BOT_NONE;
    }
}

/* ---- Skript-Steuerung (Gegner ohne KI) ---- */
static int nearest_enemy(const sim_world *w, int p)
{
    int i, best = -1;
    double bd = 1e18;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const sim_vt *o = &w->vt[i];
        double d;
        if (i == p || !o->present || !o->alive || o->side == w->vt[p].side) continue;
        d = (o->x - w->vt[p].x) * (o->x - w->vt[p].x) + (o->z - w->vt[p].z) * (o->z - w->vt[p].z);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static void script_cmd(sim_world *w, int p)
{
    sim_vt *v = &w->vt[p];
    const bot_vehicle_model *vm = &w->map->vm;
    bot_cmd *c = &v->cmd;
    int t;
    bot_cmd_clear(c);
    switch (v->ctl) {
    case SIM_CTL_LINE: {
        double lim = 1700.0;
        if ((v->x > lim && bot_sin(v->yaw) > 0) || (v->x < -lim && bot_sin(v->yaw) < 0) ||
            (v->z > lim && bot_cos(v->yaw) > 0) || (v->z < -lim && bot_cos(v->yaw) < 0)) v->yaw += BOT_PI;
        bot_cmd_set_gear(c, 5);
        bot_cmd_set_pedals(c, 0, 0, (int)(255.0 * cl(v->script_speed / w->map->vt[v->type].v_max, 0.0, 1.0)));
        break;
    }
    case SIM_CTL_CIRCLE:
        bot_cmd_set_gear(c, 5);
        bot_cmd_set_pedals(c, 0, 0, (int)(255.0 * cl(v->script_speed / w->map->vt[v->type].v_max, 0.0, 1.0)));
        bot_cmd_set_turn(c, (int)v->script_param);
        break;
    case SIM_CTL_TURRET:
        t = v->script_target >= 0 ? v->script_target : nearest_enemy(w, p);
        if (t >= 0 && w->vt[t].alive) {
            double b = bot_atan2(w->vt[t].x - v->x, w->vt[t].z - v->z), rel = bot_wrap(b - v->yaw);
            double d = sqrt((w->vt[t].x - v->x) * (w->vt[t].x - v->x) + (w->vt[t].z - v->z) * (w->vt[t].z - v->z));
            double arm = w->map->vt[v->type].arm_range;
            if (fabs(rel) > 0.2 * v->script_param) bot_cmd_set_turn(c, rel > 0 ? 127 : -127);
            bot_cmd_set_aim(c, (int)(cl(rel, -arm, arm) / vm->aim_x_per_unit), 0);
            if (fabs(rel) < arm && v->slot[v->active_main].weapon != BOT_NONE && d < w->map->weapon[v->slot[v->active_main].weapon].r_max && sim_los(w, p, t))
                bot_cmd_set_button(c, BOT_BTN_FIRE_MAIN, 1);
        }
        break;
    case SIM_CTL_MISSILER:
        t = v->script_target >= 0 ? v->script_target : nearest_enemy(w, p);
        if (t >= 0 && w->vt[t].alive) {
            double b = bot_atan2(w->vt[t].x - v->x, w->vt[t].z - v->z), rel = bot_wrap(b - v->yaw);
            if (fabs(rel) > 0.05) bot_cmd_set_turn(c, rel > 0 ? 127 : -127);
            bot_cmd_set_aim(c, (int)(cl(rel, -1.0, 1.0) / vm->aim_x_per_unit), 0);
            if (v->lock != t && !bot_cmd_button(&v->prev, BOT_BTN_LOCK)) bot_cmd_set_button(c, BOT_BTN_LOCK, 1);
            if (v->lock == t && (w->tick % (int64_t)(v->script_param > 1 ? v->script_param : 200)) == 0)
                bot_cmd_set_button(c, BOT_BTN_FIRE_SUB, 1);
        }
        break;
    default:
        break;
    }
}

/* ---- Cockpit-Startsequenz (Nachbildung KENTEUSH29 §4, erfundene Zeiten in den belegten Grenzen) ---- */
static void cockpit_step(sim_world *w, int p)
{
    sim_vt *v = &w->vt[p];
    bot_cockpit *ck = &v->ck;
    int k, all;
    if (ck->running) {
        if (!bot_cmd_button(&v->cmd, BOT_BTN_OXYGEN)) { if (++v->ox_bad >= 1800) { v->hp = 0.0; } }
        else v->ox_bad = 0;
        return;
    }
    for (k = 0; k < 5; k++) { /* Schalter */
        int up = bot_cmd_button(&v->cmd, bot_switch_bits[k]);
        if (ck->sw[k] == BOT_SW_NEED_DOWN) { if (!up) ck->sw[k] = BOT_SW_DOWN; continue; }
        if (up && ck->stage < 1) { ck->sw[k] = BOT_SW_NEED_DOWN; continue; } /* zu frueh hoch -> erst runter */
        if (up && ck->sw[k] == BOT_SW_DOWN) ck->sw[k] = BOT_SW_MOVING;
        else if (up && ck->sw[k] == BOT_SW_MOVING) ck->sw[k] = BOT_SW_UP;
        else if (!up) ck->sw[k] = BOT_SW_DOWN;
    }
    if (ck->stage_req == -1 && ck->stage == -1 && rising(v, BOT_BTN_HATCH)) {
        ck->stage_req = 0;
        v->ck_timer = 100 + (int)(bot_rand(w->seed, w->tick, p, SR_HATCH) % 31u);
    } else if (ck->stage == 0 && ck->stage_req == 0 && rising(v, BOT_BTN_IGNITION)) {
        ck->stage_req = 1;
        v->ck_timer = 80;
    }
    for (all = 1, k = 0; k < 5; k++) if (ck->sw[k] != BOT_SW_UP) all = 0;
    if (ck->stage == 1 && ck->stage_req == 1 && all) { ck->stage_req = 2; v->ck_timer = 61 + (int)(bot_rand(w->seed, w->tick, p, SR_SWT) % 95u); }
    if (ck->stage_req == 2 && !all && ck->stage < 2) { ck->stage_req = 1; }
    if (v->ck_timer > 0 && --v->ck_timer == 0) ck->stage = ck->stage_req;
    for (k = 0; k < 5; k++) /* Pegel pendeln */
        ck->level[k] = 0.5 + 0.5 * bot_sin(0.7 * k + (double)w->tick * (0.11 + 0.023 * k));
    if (ck->stage == 2 && rising(v, BOT_BTN_START)) {
        for (all = 1, k = 0; k < 5; k++) if (ck->level[k] <= ck->level_threshold) all = 0;
        if (all) { ck->start_state = 3; v->ck_timer = 20; ck->stage_req = 3; }
        else ck->start_state = 2;
    }
    if (ck->stage_req == 3 && v->ck_timer == 0) { ck->running = 1; ck->start_state = 6; }
}

static void spawn(sim_world *w, int p, int slot)
{
    sim_vt *v = &w->vt[p];
    const bot_weapon_data *wd = &w->map->weapon[v->slot[slot].weapon];
    double ay = v->yaw + v->arm_rel;
    int n, k;
    for (n = 0; n < (wd->proj_per_shot > 0 ? wd->proj_per_shot : 1); n++) {
        sim_proj *pr = 0;
        double sy, sp, yaw, pitch, sprd = wd->spread_deg * (BOT_PI / 180.0);
        for (k = 0; k < SIM_PROJ; k++) if (!w->proj[k].alive) { pr = &w->proj[k]; break; }
        if (!pr) return;
        sy = (bot_rand01(w->seed, w->tick, p * 16 + n, SR_SPREAD_Y) * 2.0 - 1.0) * sprd;
        sp = (bot_rand01(w->seed, w->tick, p * 16 + n, SR_SPREAD_P) * 2.0 - 1.0) * sprd * 0.5;
        yaw = ay + sy;
        pitch = v->arm_pitch + sp;
        memset(pr, 0, sizeof(*pr));
        pr->alive = 1;
        pr->owner = p;
        pr->weapon = v->slot[slot].weapon;
        pr->guided = wd->guided;
        pr->indirect = wd->indirect;
        pr->target = wd->guided ? v->lock : -1;
        pr->serial = (uint32_t)(w->tick * 64 + p * 8 + n) * 2654435761u + 1u; /* W668: eindeutig je Abschuss */
        pr->x = v->x + bot_sin(yaw) * 6.0;
        pr->z = v->z + bot_cos(yaw) * 6.0;
        pr->y = sim_ground(w, v->x, v->z) + w->map->vcaps[v->type].muzzle_h[slot >= 3 ? 1 : 0]; /* W719 */
        pr->speed = wd->v_proj;
        pr->vx = bot_cos(pitch) * bot_sin(yaw) * wd->v_proj;
        pr->vz = bot_cos(pitch) * bot_cos(yaw) * wd->v_proj;
        pr->vy = bot_sin(pitch) * wd->v_proj;
        pr->rmax = wd->r_max * 1.1 + 50.0;
        if (pr->guided && pr->target >= 0) w->vt[pr->target].missiles_in++;
    }
}

static void damage(sim_world *w, int victim, int att, double dmg)
{
    sim_vt *v = &w->vt[victim];
    if (!v->alive) return;
    v->hp -= dmg;
    v->dmg_taken += dmg;
    v->last_attacker = att;
    if (att >= 0) { w->vt[att].dmg_dealt += dmg; }
    if (v->hp <= 0.0) {
        v->alive = 0;
        v->deaths++;
        if (att >= 0 && att != victim) w->vt[att].kills++;
    }
}

static void proj_step(sim_world *w)
{
    int k, i;
    for (k = 0; k < SIM_PROJ; k++) {
        sim_proj *pr = &w->proj[k];
        const bot_weapon_data *wd;
        double ox, oy, oz, g;
        if (!pr->alive) continue;
        wd = &w->map->weapon[pr->weapon];
        ox = pr->x; oy = pr->y; oz = pr->z;
        if (pr->guided) {
            double yaw = bot_atan2(pr->vx, pr->vz);
            pr->speed = toward(pr->speed, 150.0, 30.0 * DT);
            if (pr->target >= 0 && w->vt[pr->target].alive) {
                const sim_vt *t = &w->vt[pr->target];
                double b = bot_atan2(t->x - pr->x, t->z - pr->z), ty = sim_ground(w, t->x, t->z) + 9.0;
                yaw += cl(bot_wrap(b - yaw), -0.18 * DT, 0.18 * DT); /* erfundene Wendigkeit */
                pr->y = toward(pr->y, ty, 20.0 * DT);
            }
            pr->vx = bot_sin(yaw) * pr->speed;
            pr->vz = bot_cos(yaw) * pr->speed;
            pr->vy = 0.0;
        } else {
            g = wd->gravity;
            pr->vy -= g * DT;
        }
        pr->x += pr->vx * DT;
        pr->y += pr->vy * DT;
        pr->z += pr->vz * DT;
        pr->travelled += sqrt((pr->x - ox) * (pr->x - ox) + (pr->z - oz) * (pr->z - oz));
        /* Treffer: Abstand Strecke - VT-Achse */
        for (i = 0; i < BOT_MAX_VT && pr->alive; i++) {
            sim_vt *v = &w->vt[i];
            double sx = pr->x - ox, sz = pr->z - oz, l2 = sx * sx + sz * sz, t, cx, cz, gy, r = w->map->vt[v->type].radius;
            if (!v->present || !v->alive || i == pr->owner) continue;
            t = l2 > 0 ? cl(((v->x - ox) * sx + (v->z - oz) * sz) / l2, 0.0, 1.0) : 0.0;
            cx = ox + sx * t - v->x;
            cz = oz + sz * t - v->z;
            gy = sim_ground(w, v->x, v->z);
            if (cx * cx + cz * cz < r * r && oy + (pr->y - oy) * t > gy - 2.0 && oy + (pr->y - oy) * t < gy + 22.0) {
                if (pr->indirect && wd->area) { pr->y = gy - 1.0; break; } /* Einschlag -> Flaechenwirkung unten */
                damage(w, i, pr->owner, wd->damage);
                w->vt[pr->owner].hits++;
                if (pr->weapon >= 0 && pr->weapon < SW_COUNT) w->vt[pr->owner].hits_w[pr->weapon]++;
                if (pr->guided && pr->target == i) v->missiles_hit++;
                pr->alive = 0;
            }
        }
        if (!pr->alive) continue;
        if (pr->y < sim_ground(w, pr->x, pr->z) || in_building(w->map, pr->x, pr->z, 0.0, pr->y - sim_ground(w, pr->x, pr->z))) {
            if (wd->area) {
                for (i = 0; i < BOT_MAX_VT; i++) {
                    sim_vt *v = &w->vt[i];
                    double d = sqrt((v->x - pr->x) * (v->x - pr->x) + (v->z - pr->z) * (v->z - pr->z));
                    if (!v->present || !v->alive || d > wd->area_radius) continue;
                    damage(w, i, pr->owner, wd->damage * (1.0 - 0.5 * d / wd->area_radius));
                    if (i != pr->owner) w->vt[pr->owner].hits++;
                }
            }
            pr->alive = 0;
            continue;
        }
        if (!pr->indirect && pr->travelled > pr->rmax) pr->alive = 0;
        if (pr->travelled > 6000.0) pr->alive = 0;
    }
}

static int blocked(const sim_world *w, int p, double nx, double nz)
{
    const bot_map *m = w->map;
    const sim_vt *v = &w->vt[p];
    double r = m->vt[v->type].radius, g0 = sim_ground(w, v->x, v->z), g1 = sim_ground(w, nx, nz), step;
    int i;
    if (nx < m->zone_x0 || nx > m->zone_x1 || nz < m->zone_z0 || nz > m->zone_z1) return 1;
    if (in_building(m, nx, nz, r, -1e9)) return 1;
    if (m->water_level - g1 >= 10.2) return 1;
    if (m->valid & BOT_M_LAYERS) { /* W698: Rumpfkreis (Mitte + 8 Punkte auf r) braucht stetigen Boden ohne Wand in der Lage */
        double h0 = vt_floor(w, p);
        int a;
        if (lay_join(m, lay_cell(m, nx, nz), h0) < 0) return 1;
        for (a = 0; a < 8; a++)
            if (lay_join(m, lay_cell(m, nx + r * bot_sin(a * 0.785398), nz + r * bot_cos(a * 0.785398)), h0) < 0) return 1;
    }
    step = sqrt((nx - v->x) * (nx - v->x) + (nz - v->z) * (nz - v->z));
    if (step > 1e-6 && (g1 - g0) / step > m->vt[v->type].climb) return 1;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const sim_vt *o = &w->vt[i];
        double d0, d1;
        if (i == p || !o->present || !o->alive) continue;
        d1 = (o->x - nx) * (o->x - nx) + (o->z - nz) * (o->z - nz);
        d0 = (o->x - v->x) * (o->x - v->x) + (o->z - v->z) * (o->z - v->z);
        if (d1 < 4.0 * r * r && d1 < d0) return 1;
    }
    return 0;
}

static void vt_step(sim_world *w, int p)
{
    sim_vt *v = &w->vt[p];
    const bot_map *m = w->map;
    const bot_vehicle_model *vm = &m->vm;
    const bot_vt_data *d = &m->vt[v->type];
    const bot_cmd *c = &v->cmd;
    int gear = bot_cmd_gear(c), thr = c->b[7], brk = c->b[6], lever = (int8_t)c->b[9], k, fallen = 0;
    double tgt, nx, nz, fx, fz, rx, rz, lv;
    v->firing = 0;
    if (w->cockpit) cockpit_step(w, p);
    if (v->hp <= 0.0) { damage(w, p, -1, 0.0); if (v->alive) { v->alive = 0; v->deaths++; } return; }
    if (!v->ck.running) { v->speed = 0.0; return; }
    /* Waffenwahl */
    for (k = 0; k < 2; k++) {
        int bit = k == 0 ? BOT_BTN_SEL_MAIN : BOT_BTN_SEL_SUB, base = k == 0 ? 0 : 3, n;
        int *pre = k == 0 ? &v->pre_main : &v->pre_sub, *act = k == 0 ? &v->active_main : &v->active_sub;
        int *last = k == 0 ? &v->sel_last_main : &v->sel_last_sub;
        if (rising(v, bit)) {
            for (n = 1; n <= 3; n++) {
                int s = base + ((*pre - base + n) % 3);
                if (v->slot[s].weapon != BOT_NONE) { *pre = s; break; }
            }
            *last = (int)w->tick;
        }
        if (*pre != *act && w->tick - *last >= vm->weapon_switch_ticks) {
            *act = *pre;
            v->switch_until = (int)w->tick + 20;
            v->cooldown[*act] = 20;
        }
    }
    if (rising(v, BOT_BTN_MAGAZINE)) {
        bot_wslot *s = &v->slot[v->active_main];
        if (s->weapon != BOT_NONE && s->reserve > 0) { s->mag = m->weapon[s->weapon].mag; s->reserve--; v->reload_until = (int)w->tick + 20; }
    }
    for (k = 0; k < BOT_WSLOTS; k++) { /* selbsttaetig nachladen, wenn leer */
        bot_wslot *s = &v->slot[k];
        if (s->weapon == BOT_NONE || s->mag > 0 || s->reserve <= 0) continue;
        if (v->burst_gap[k] == 0) v->burst_gap[k] = (int)w->tick + vm->reload_ticks;
        else if (w->tick >= v->burst_gap[k]) { s->mag = m->weapon[s->weapon].mag; s->reserve--; v->burst_gap[k] = 0; }
    }
    /* W717: wie im Spiel beobachtet (Lauf M_A2N) kein Fernrohr unter eigenem Lock; das Fernrohr loest den Lock (FUN_000B8B00) */
    if (rising(v, BOT_BTN_F1) && v->slot[v->active_main].weapon != BOT_NONE && m->weapon[v->slot[v->active_main].weapon].needs_scope &&
        (v->lock < 0 || v->scope))
        v->scope = !v->scope;
    if (v->scope) v->lock = -1;
    if (v->scope && fabs(v->speed) > 3.0) v->scope = 0;
    if (rising(v, BOT_BTN_LOCK) && v->lock >= 0 && !v->scope) { /* W717: Umschalter wie im Spiel - ohne anderen Kandidaten loesen */
        int best = sim_lock_cand(w, p);
        if (best < 0 || best == v->lock) v->lock = -1;
        else v->lock = best;
    } else if (rising(v, BOT_BTN_LOCK) && !v->scope) {
        int best = sim_lock_cand(w, p);
        (void)vm;
        if (best >= 0) { v->lock = best; v->lock_lost = 0; }
    }
    if (v->lock >= 0) {
        const sim_vt *o = &w->vt[v->lock];
        double dd = sqrt((o->x - v->x) * (o->x - v->x) + (o->z - v->z) * (o->z - v->z));
        if (!o->alive || dd > vm->lock_range * 1.1) v->lock = -1;
        else if (!sim_los(w, p, v->lock)) { if (++v->lock_lost > 20) v->lock = -1; }
        else v->lock_lost = 0;
    }
    if (rising(v, BOT_BTN_CHAFF) && v->chaff > 0) {
        v->chaff--;
        for (k = 0; k < SIM_PROJ; k++) {
            sim_proj *pr = &w->proj[k];
            if (pr->alive && pr->guided && pr->target == p &&
                sqrt((pr->x - v->x) * (pr->x - v->x) + (pr->z - v->z) * (pr->z - v->z)) < 1000.0 &&
                bot_rand01(w->seed, w->tick, k, SR_CHAFF) < 0.5)
                pr->target = -1;
        }
    }
    /* Fahrt */
    tgt = vm->gear_speed[gear + 1] * d->v_max * (thr > vm->pedal_dead ? thr / (double)vm->pedal_max : 0.0);
    if (w->water_gears) { /* W663: Wasser wie im Spiel gemessen - im Wasser kein Vortrieb im 4./5. Gang, ab 6 m Tiefe auch
                           * nicht im 3. Gang/rueckwaerts (leichte VTs, Lauf I8M2) */
        double dep = m->water_level - sim_ground(w, v->x, v->z);
        if (dep > 0.5 && gear >= 4) tgt = 0.0;
        if (dep >= 6.0 && (gear >= 3 || gear < 0)) tgt = 0.0;
    }
    fx = bot_sin(v->yaw);
    fz = bot_cos(v->yaw);
    {
        double sg = tgt >= 0 ? 1.0 : -1.0;
        double dh = (sim_ground(w, v->x + fx * 6.0 * sg, v->z + fz * 6.0 * sg) - sim_ground(w, v->x, v->z)) / 6.0;
        if (dh > 0.0) tgt *= cl(1.0 - 0.5 * dh / d->climb, 0.2, 1.0);
    }
    if (brk > vm->pedal_dead) v->speed = toward(v->speed, 0.0, 2.0 * d->accel * DT * brk / 255.0);
    else v->speed = toward(v->speed, tgt, d->accel * DT);
    if (lever > -vm->lever_dead && lever < vm->lever_dead) lever = 0;
    if (w->balance) { /* W702 Kippmodell: Hebel ueber der Kippgrenze laedt auf, darunter klingt die Last ab; Sturz = Stillstand */
        double av = fabs(v->speed), lim = av <= w->tip_v0 ? 1.0 : av >= w->tip_v1 ? w->tip_hi
                    : 1.0 - (1.0 - w->tip_hi) * (av - w->tip_v0) / (w->tip_v1 > w->tip_v0 + 1e-3 ? w->tip_v1 - w->tip_v0 : 1e-3);
        if (w->tick < v->fall_until) { v->speed = 0.0; lever = 0; fallen = 1; }
        else if (fabs(lever) / 127.0 > lim) { if (++v->bal_load >= 40) { v->fall_until = (int)w->tick + 320; v->falls++; v->bal_load = 0; v->speed = 0.0; } }
        else v->bal_load = v->bal_load > 2 ? v->bal_load - 2 : 0;
    }
    v->yaw = bot_wrap(v->yaw + lever / 127.0 * d->turn_rate * vm->turn_full * DT);
    /* Seitenschritt */
    if (fallen) { v->dodge_prep = 0; v->dodge_left = 0; } /* W702: gestuerzt - kein Seitenschritt */
    else if (c->b[5] > 128 && v->dodge_left == 0) {
        if (v->dodge_prep == 0) { if (v->energy >= vm->dodge_reserve_min * v->energy_max) v->dodge_prep = 1; }
        else if (++v->dodge_prep > vm->dodge_prep_ticks) {
            v->dodge_left = vm->dodge_ticks;
            v->dodge_dir = lever > 0 ? 1 : (lever < 0 ? -1 : 0);
            v->dodge_prep = 0;
        }
    } else if (c->b[5] <= 128) { v->dodge_prep = 0; v->dodge_left = 0; } /* W690: Loslassen bricht ab (wie im Spiel, Probe P2) */
    lv = 0.0;
    if (v->dodge_left > 0) {
        v->dodge_left--;
        v->energy -= vm->dodge_cost_tick;
        lv = v->dodge_dir * vm->dodge_speed;
    } else v->energy = v->energy + 0.04 > v->energy_max ? v->energy_max : v->energy + 0.04;
    v->lat_v = lv;
    rx = bot_cos(v->yaw);
    rz = -bot_sin(v->yaw);
    nx = v->x + (fx * v->speed + rx * lv) * DT;
    nz = v->z + (fz * v->speed + rz * lv) * DT;
    if (blocked(w, p, nx, nz)) { v->speed = 0.0; v->lat_v = 0.0; }
    else {
        double h0 = vt_floor(w, p);
        v->x = nx;
        v->z = nz;
        if (m->valid & BOT_M_LAYERS) { int l = lay_join(m, lay_cell(m, nx, nz), h0); if (l >= 0) v->lay = l; } /* W698 */
    }
    /* Waffenarm */
    {
        double arm = d->arm_range, rel_t, pt;
        int law = 0;
        if (v->lock >= 0) {
            const sim_vt *o = &w->vt[v->lock];
            double dd = sqrt((o->x - v->x) * (o->x - v->x) + (o->z - v->z) * (o->z - v->z));
            const bot_weapon_data *aw = v->slot[v->active_main].weapon != BOT_NONE ? &m->weapon[v->slot[v->active_main].weapon] : 0;
            double tf = aw && aw->v_proj > 1 ? dd / aw->v_proj : 0.0;
            double ex = o->x + (bot_sin(o->yaw) * o->speed + bot_cos(o->yaw) * o->lat_v) * tf * vm->lock_lead;
            double ez = o->z + (bot_cos(o->yaw) * o->speed - bot_sin(o->yaw) * o->lat_v) * tf * vm->lock_lead;
            rel_t = bot_wrap(bot_atan2(ex - v->x, ez - v->z) - v->yaw);
            pt = bot_atan2(sim_ground(w, o->x, o->z) - sim_ground(w, v->x, v->z) - 5.0, dd > 1 ? dd : 1);
            if (!aw || aw->indirect || (int8_t)c->b[11] != 0) pt = (int8_t)c->b[11] * vm->aim_y_per_unit;
        } else {
            rel_t = (int8_t)c->b[10] * vm->aim_x_per_unit;
            pt = (int8_t)c->b[11] * vm->aim_y_per_unit;
            law = 1;
        }
        rel_t = cl(rel_t, -arm, arm);
        if (law) { /* W699: Zielhebel wie im Spiel (loc_aim_law.h): quadratische Annaeherung d * min(|d| * K, 1,5), Rate begrenzt */
            double dx = rel_t - v->arm_rel, dy = pt - v->arm_pitch;
            v->arm_rel = toward(v->arm_rel, v->arm_rel + dx * cl(fabs(dx) * vm->aim_gain_x, 0.0, 1.5), d->arm_rate * DT);
            v->arm_pitch = toward(v->arm_pitch, v->arm_pitch + dy * cl(fabs(dy) * vm->aim_gain_y, 0.0, 1.5), vm->arm_pitch_rate);
        } else {
            v->arm_rel = toward(v->arm_rel, rel_t, d->arm_rate * DT);
            v->arm_pitch = toward(v->arm_pitch, pt, vm->arm_pitch_rate);
        }
    }
    /* Feuer */
    for (k = 0; k < BOT_WSLOTS; k++) if (v->cooldown[k] > 0) v->cooldown[k]--;
    for (k = 0; k < 2; k++) {
        int slot = k == 0 ? v->active_main : v->active_sub, bit = k == 0 ? BOT_BTN_FIRE_MAIN : BOT_BTN_FIRE_SUB;
        bot_wslot *s = &v->slot[slot];
        const bot_weapon_data *wd;
        if (slot < 0 || s->weapon == BOT_NONE) continue;
        wd = &m->weapon[s->weapon];
        if (!bot_cmd_button(c, bit)) { v->burst_left[slot] = 0; continue; }
        if (w->tick < v->switch_until || v->cooldown[slot] > 0 || s->mag <= 0) continue;
        if (wd->needs_scope && !v->scope) continue;
        if (wd->needs_still && fabs(v->speed) > 1.0) continue;
        if (wd->guided && v->lock < 0) continue;
        if (p == w->shot_watch) { /* Beobachtung: Verbuendeter in der Linie, Eigengeschwindigkeit */
            int j;
            double ay = v->yaw + v->arm_rel;
            for (j = 0; j < BOT_MAX_VT; j++) {
                const sim_vt *o = &w->vt[j];
                double dx, dz, al, cr;
                if (j == p || !o->present || !o->alive || o->side != v->side) continue;
                dx = o->x - v->x; dz = o->z - v->z;
                al = dx * bot_sin(ay) + dz * bot_cos(ay);
                cr = fabs(dx * bot_cos(ay) - dz * bot_sin(ay));
                if (al > 0.0 && cr < 9.0) w->shot_ally_in_line++;
            }
            if (fabs(v->speed) + fabs(v->lat_v) > w->shot_speed_max) w->shot_speed_max = fabs(v->speed) + fabs(v->lat_v);
        }
        spawn(w, p, slot);
        s->mag--;
        v->shots++;
        if (s->weapon < SW_COUNT) v->shots_w[s->weapon]++;
        v->firing = 1;
        v->fired_weapon = s->weapon;
        if (v->burst_left[slot] <= 0) v->burst_left[slot] = wd->shots_per_burst > 0 ? wd->shots_per_burst : 1;
        v->burst_left[slot]--;
        v->cooldown[slot] = v->burst_left[slot] > 0 ? (wd->burst_ticks > 0 ? wd->burst_ticks : 1) : wd->pause_ticks;
    }
}

void sim_step(sim_world *w)
{
    int i, k;
    bot_world bw;
    for (i = 0; i < BOT_MAX_VT; i++) {
        sim_vt *v = &w->vt[i];
        if (!v->present) continue;
        v->prev = v->cmd;
        if (v->ctl == SIM_CTL_BOT) {
            if (!v->alive) { bot_cmd_clear(&v->cmd); continue; }
            sim_fill_world(w, i, &bw);
            if (w->think_us && w->think_n < w->think_cap) {
                LARGE_INTEGER f, a, b;
                QueryPerformanceFrequency(&f);
                QueryPerformanceCounter(&a);
                bot_think(&w->bot[i], &bw, w->map, w->tick, &v->cmd);
                QueryPerformanceCounter(&b);
                w->think_us[w->think_n++] = (double)(b.QuadPart - a.QuadPart) * 1e6 / (double)f.QuadPart;
            } else {
                bot_think(&w->bot[i], &bw, w->map, w->tick, &v->cmd);
            }
            w->hash = bot_cmd_hash(w->hash, &v->cmd);
        } else if (v->alive) {
            script_cmd(w, i);
        }
    }
    for (i = 0; i < BOT_MAX_VT; i++) if (w->vt[i].present && w->vt[i].alive) vt_step(w, i);
    proj_step(w);
    if (w->trace) trace_line(w);
    for (i = 0; i < BOT_MAX_VT; i++) { /* Raketenwarnung < 1000 m */
        sim_vt *v = &w->vt[i];
        v->missile_alarm = 0;
        v->missile_dist = 1e9;
        for (k = 0; k < SIM_PROJ; k++) {
            const sim_proj *pr = &w->proj[k];
            double d;
            if (!pr->alive || !pr->guided || pr->target != i) continue;
            d = sqrt((pr->x - v->x) * (pr->x - v->x) + (pr->z - v->z) * (pr->z - v->z));
            if (d < 1000.0) { v->missile_alarm = 1; if (d < v->missile_dist) v->missile_dist = d; }
        }
    }
    w->tick++;
    w->time_left -= DT;
}
