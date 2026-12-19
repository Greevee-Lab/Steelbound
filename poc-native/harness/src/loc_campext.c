/* loc_campext.c - W824 KAMP-K04/K31/K32/K33: Erweiterungskanal zum Kampagnenserver - reiner Kern (loc_campext.h). */
#include "loc_campext.h"
#include "loc_camp.h"
#include "loc_botload.h"

#include <stdio.h>
#include <string.h>

/* ---- Lesen/Schreiben mit Grenzen ---- */
typedef struct { const uint8_t *b; int n, i, bad; } lce_rd;
typedef struct { uint8_t *b; int cap, n, bad; } lce_wr;

static unsigned rd8(lce_rd *r)
{
    if (r->i + 1 > r->n) { r->bad = 1; return 0; }
    return r->b[r->i++];
}
static unsigned rd16(lce_rd *r)
{
    unsigned v;
    if (r->i + 2 > r->n) { r->bad = 1; return 0; }
    v = (unsigned)r->b[r->i] << 8 | r->b[r->i + 1];
    r->i += 2;
    return v;
}
static uint32_t rd32(lce_rd *r)
{
    uint32_t hi = rd16(r);
    return hi << 16 | rd16(r);
}
static uint64_t rd64(lce_rd *r)
{
    uint64_t hi = rd32(r);
    return hi << 32 | rd32(r);
}
static int rd_end(const lce_rd *r) { return !r->bad && r->i == r->n; }

static void wr8(lce_wr *w, unsigned v)
{
    if (w->n + 1 > w->cap) { w->bad = 1; return; }
    w->b[w->n++] = (uint8_t)v;
}
static void wr16(lce_wr *w, unsigned v) { wr8(w, v >> 8 & 0xFF); wr8(w, v & 0xFF); }
static void wr32(lce_wr *w, uint32_t v) { wr16(w, v >> 16); wr16(w, v & 0xFFFF); }
static void wr64(lce_wr *w, uint64_t v) { wr32(w, (uint32_t)(v >> 32)); wr32(w, (uint32_t)v); }
static int wr_done(const lce_wr *w) { return w->bad ? -1 : w->n; }

static int lce_type_known(int t)
{
    return t == LCE_T_PLAN_REQ || t == LCE_T_RESULT || t == LCE_T_COUNTS_REQ || t == LCE_T_KEY || t == LCE_T_ITEM ||
           t == LCE_T_ITEM_RESP || t == LCE_T_PLAN_RESP ||
           t == LCE_T_RESULT_ACK || t == LCE_T_COUNTS_RESP || t == LCE_T_KEY_ACK || t == LCE_T_ERROR;
}
static int lce_side_faction(unsigned f) { return f >= LCE_F_HSD && f <= LCE_F_RB; }
/* spielbarer VT-Typ (0..31 ohne 4 "Dammy", wie lbl_playable und der Server) */
static int lce_vt_ok(unsigned v) { return v < LCE_VT_TYPES && lbl_playable((int)v); }

/* ---- Vorspann und Rahmen ---- */
int lce_prelude(const uint8_t *ticket, int tlen, uint8_t *out, int cap)
{
    int n = loccamp_preamble(ticket, tlen, out, cap);
    if (n < LOCCAMP_PRE_HEAD) return -1;
    out[5] = (uint8_t)LCE_PRE_FLAG_EXT;
    return n;
}

int lce_frame_build_v(int ver, int type, uint32_t id, const uint8_t *p, int n, uint8_t *out, int cap)
{
    lce_wr w = {out, cap, 0, 0};
    int i;
    if (!out || ver < LCE_VER1 || ver > LCE_VER_MAX || n < 0 || n > LCE_MAX_PAYLOAD || (n && !p) || !lce_type_known(type))
        return -1;
    wr8(&w, 'S'); wr8(&w, 'B'); wr8(&w, 'X'); wr8(&w, 'F');
    wr8(&w, (unsigned)ver);
    wr8(&w, (unsigned)type);
    wr32(&w, id);
    wr16(&w, (unsigned)n);
    for (i = 0; i < n; i++) wr8(&w, p[i]);
    return wr_done(&w);
}

int lce_frame_build(int type, uint32_t id, const uint8_t *p, int n, uint8_t *out, int cap)
{
    return lce_frame_build_v(LCE_VER1, type, id, p, n, out, cap);
}

int lce_frame_parse_v(const uint8_t *b, int n, int *ver, int *type, uint32_t *id, const uint8_t **p, int *plen)
{
    int len;
    if (!b || n < 0) return -1;
    /* Kopf so frueh wie moeglich pruefen: jedes schon da liegende Byte der Magie/Version/des Typs */
    if (n >= 1 && b[0] != 'S') return -1;
    if (n >= 2 && b[1] != 'B') return -1;
    if (n >= 3 && b[2] != 'X') return -1;
    if (n >= 4 && b[3] != 'F') return -1;
    if (n >= 5 && (b[4] < LCE_VER1 || b[4] > LCE_VER_MAX)) return -1; /* W863: 1 oder 2 */
    if (n >= 6 && !lce_type_known(b[5])) return -1;
    if (n < LCE_HEAD) return 0;
    len = b[10] << 8 | b[11];
    if (len > LCE_MAX_PAYLOAD) return -1;
    if (n < LCE_HEAD + len) return 0;
    if (ver) *ver = b[4];
    if (type) *type = b[5];
    if (id) *id = (uint32_t)b[6] << 24 | (uint32_t)b[7] << 16 | (uint32_t)b[8] << 8 | b[9];
    if (p) *p = b + LCE_HEAD;
    if (plen) *plen = len;
    return LCE_HEAD + len;
}

int lce_frame_parse(const uint8_t *b, int n, int *type, uint32_t *id, const uint8_t **p, int *plen)
{
    return lce_frame_parse_v(b, n, NULL, type, id, p, plen);
}

/* ---- bot_plan_req ---- */
int lce_plan_req_valid(const lce_plan_req *r)
{
    int s, i, j, k, humans = 0;
    uint32_t acc[2 * LCE_SIDE_CAP];
    int na = 0;
    if (!r) return 0;
    for (s = 0; s < 2; s++) {
        const lce_side_req *q = &r->s[s];
        if (!lce_side_faction(q->faction) || q->nh > LCE_SIDE_CAP || q->nh + q->bot_slots > LCE_SIDE_CAP) return 0;
        for (i = 0; i < q->nh; i++) {
            if (!lce_vt_ok(q->h[i].vt)) return 0;
            if (q->h[i].account) acc[na++] = q->h[i].account;
        }
        humans += q->nh;
    }
    if (r->s[0].faction == r->s[1].faction || humans == 0 || r->s[0].bot_slots + r->s[1].bot_slots > LCE_MAX_BOTS) return 0;
    for (j = 0; j < na; j++)
        for (k = j + 1; k < na; k++)
            if (acc[j] == acc[k]) return 0;
    return 1;
}

int lce_plan_req_build(const lce_plan_req *r, uint8_t *out, int cap)
{
    lce_wr w = {out, cap, 0, 0};
    int s, i;
    if (!out || !lce_plan_req_valid(r)) return -1;
    wr16(&w, r->turn);
    wr8(&w, r->map);
    wr8(&w, 0);
    for (s = 0; s < 2; s++) {
        wr8(&w, r->s[s].faction);
        wr8(&w, r->s[s].bot_slots);
        wr8(&w, r->s[s].nh);
        for (i = 0; i < r->s[s].nh; i++) {
            wr32(&w, r->s[s].h[i].account);
            wr16(&w, r->s[s].h[i].vt);
        }
    }
    return wr_done(&w);
}

/* ---- bot_plan_resp ---- */
int lce_plan_parse_v(const uint8_t *p, int n, int ver, const lce_plan_req *req, lce_plan *out)
{
    lce_rd r = {p, n, 0, 0};
    lce_plan pl;
    int s, i;
    if (!p || !out || !req || n < 0 || n > LCE_MAX_PAYLOAD || (ver != LCE_VER1 && ver != LCE_VER2)) return 0;
    memset(&pl, 0, sizeof pl);
    pl.plan_id = rd64(&r);
    pl.table_version = (uint16_t)rd16(&r);
    for (s = 0; s < 2; s++) {
        unsigned fac = LCE_F_NONE, power, cnt;
        if (ver == LCE_VER2) { /* W863: Fraktion der Seite - genau die angefragte (Server: plan_matches) */
            fac = rd8(&r);
            if (r.bad || !lce_side_faction(fac) || fac != req->s[s].faction) return 0;
        }
        power = rd16(&r);
        cnt = rd8(&r);
        if (r.bad || power > LCE_MAX_POWER || cnt > LCE_SIDE_CAP || cnt != req->s[s].bot_slots) return 0;
        pl.s[s].faction = (uint8_t)fac;
        pl.s[s].power = (uint16_t)power;
        pl.s[s].n = (uint8_t)cnt;
        for (i = 0; i < (int)cnt; i++) {
            unsigned v = rd16(&r);
            if (r.bad || !lce_vt_ok(v)) return 0;
            pl.s[s].vt[i] = (uint16_t)v;
        }
    }
    if (!rd_end(&r) || pl.plan_id == 0) return 0;
    *out = pl;
    return 1;
}

int lce_plan_parse(const uint8_t *p, int n, const lce_plan_req *req, lce_plan *out)
{
    return lce_plan_parse_v(p, n, LCE_VER1, req, out);
}

int lce_plan_build_v(const lce_plan *pl, int ver, uint8_t *out, int cap)
{
    lce_wr w = {out, cap, 0, 0};
    int s, i;
    if (!pl || !out || (ver != LCE_VER1 && ver != LCE_VER2)) return -1;
    wr64(&w, pl->plan_id);
    wr16(&w, pl->table_version);
    for (s = 0; s < 2; s++) {
        if (pl->s[s].n > LCE_SIDE_CAP) return -1;
        if (ver == LCE_VER2) {
            if (!lce_side_faction(pl->s[s].faction)) return -1;
            wr8(&w, pl->s[s].faction);
        }
        wr16(&w, pl->s[s].power);
        wr8(&w, pl->s[s].n);
        for (i = 0; i < pl->s[s].n; i++) wr16(&w, pl->s[s].vt[i]);
    }
    return wr_done(&w);
}

int lce_plan_build(const lce_plan *pl, uint8_t *out, int cap) { return lce_plan_build_v(pl, LCE_VER1, out, cap); }

int lce_gen1_vt(int faction)
{
    switch (faction) {
    case LCE_F_HSD: return 0;  /* Vitzh */
    case LCE_F_PRF: return 7;  /* Decider */
    case LCE_F_RB: return 27;  /* Colt */
    default: return -1;
    }
}

void lce_fallback(const lce_plan_req *r, lce_plan *out)
{
    int s, i;
    memset(out, 0, sizeof *out);
    for (s = 0; s < 2; s++) {
        int v = lce_gen1_vt(r->s[s].faction);
        out->s[s].faction = (uint8_t)(v < 0 ? LCE_F_NONE : r->s[s].faction); /* W958: Bots zeigen die Seite auch ohne Server */
        out->s[s].power = LCE_FALLBACK_POWER;
        out->s[s].n = r->s[s].bot_slots > LCE_SIDE_CAP ? LCE_SIDE_CAP : r->s[s].bot_slots;
        for (i = 0; i < out->s[s].n; i++) out->s[s].vt[i] = (uint16_t)(v < 0 ? 0 : v);
    }
}

static uint32_t lce_mix(uint32_t a, uint32_t b)
{
    uint32_t h = a ^ (b * 0x9E3779B9u);
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    return h ^ (h >> 16);
}

int lce_apply(const lce_plan *pl, uint32_t seed, lbr_roster *out)
{
    lbr_roster r;
    int s, i, k = 0;
    if (!pl || !out) return 0;
    lbr_clear(&r, seed);
    /* W863: Fraktion je Seite (nur Plan v2; beide oder keine, verschieden) - geprueft in lbr_set_factions */
    if (!lbr_set_factions(&r, pl->s[0].faction, pl->s[1].faction)) return 0;
    for (s = 0; s < 2; s++) {
        int side = s == 0 ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY;
        if (pl->s[s].power > LCE_MAX_POWER || pl->s[s].n > LCE_SIDE_CAP) return 0;
        for (i = 0; i < pl->s[s].n; i++, k++) {
            int vt = pl->s[s].vt[i];
            if (pl->s[s].faction && lbr_vt_faction(vt) != pl->s[s].faction) return 0; /* W958: nur VTs der Seitenfraktion */
            /* Preset reproduzierbar aus Plan und Seed (alle Teilnehmer bekommen die Liste vom Host; die Wahl muss nur
             * beim Host gleich bleiben, damit derselbe Plan dieselbe Liste ergibt) */
            int preset = lbl_pick_auto(vt, lce_mix(seed ^ (uint32_t)pl->plan_id ^ (uint32_t)(pl->plan_id >> 32), (uint32_t)k));
            if (preset < 0) preset = 0;
            if (!lbr_add_single(&r, side, vt, preset, LBR_SK_VETERAN)) return 0;
            if (!lbr_set_power(&r.b[r.n - 1], pl->s[s].power)) return 0;
        }
    }
    if (!lbr_valid(&r)) return 0;
    *out = r;
    return 1;
}

/* ---- W958 HOTFIX-CAMPBOTS: Paarung aus dem Spiel, fraktionsreine Liste ---- */
int lce_pair_from_game(uint64_t attr0, uint64_t attr1, int own, int shown, int host_side, int *ally, int *enemy)
{
    uint64_t mine, other;
    if (ally) *ally = 0;
    if (enemy) *enemy = 0;
    if (host_side != 0 && host_side != 1) return LCE_PAIR_SIDE;
    if (attr0 > 2u) return LCE_PAIR_ANY0; /* beliebig (0x7FFFFFFF_FFFFFFFF, -1), JAR 3, neutral 4, sonst ungueltig */
    if (attr1 > 2u) return LCE_PAIR_ANY1;
    if (attr0 == attr1) return LCE_PAIR_SAME;
    mine = host_side ? attr1 : attr0;
    other = host_side ? attr0 : attr1;
    /* eigene Seite muss die angezeigte Fraktion sein (Fall 9 bzw. FUN_000F4E70); eigene Fraktion gleich oder JAR (3) */
    if (shown < 0 || shown > 2 || (uint64_t)shown != mine || (own != shown && own != 3)) return LCE_PAIR_OWN;
    if (ally) *ally = (int)mine + 1;
    if (enemy) *enemy = (int)other + 1;
    return LCE_PAIR_OK;
}

int lce_capture_filter(uint8_t *tab, int n, uint32_t bot_mask, int32_t *count)
{
    int i, rm = 0;
    if (!tab || n <= 0 || n > LCE_CAP_N || !(bot_mask & 0x3FFu)) return 0;
    for (i = 0; i < n; i++) {
        uint8_t *e = tab + 8 * i;
        if ((e[0] & 1u) && e[1] < 10u && (bot_mask >> e[1] & 1u)) {
            memset(e, 0, 8);
            rm++;
        }
    }
    if (count && rm) *count = *count > rm ? *count - rm : 0;
    return rm;
}

uint32_t lce_bot_slot_mask(const int *slots, int n)
{
    uint32_t m = 0;
    int k;
    for (k = 0; slots && k < n; k++)
        if (slots[k] >= 0 && slots[k] <= 9) m |= 1u << slots[k];
    return m;
}

uint64_t lce_vt_mask_faction(uint64_t allow, int ntypes, int fac)
{
    uint64_t f = 0;
    int t;
    if (fac < LCE_F_HSD || fac > LCE_F_RB) return allow;
    for (t = 0; t < ntypes && t < 64; t++)
        if ((allow >> t & 1u) && lbr_vt_faction(t) == fac) f |= (uint64_t)1 << t;
    return f;
}

int lce_apply_plan(const lce_plan *pl, const lce_plan_req *req, uint32_t seed, lbr_roster *out, lce_plan *fb)
{
    lbr_roster r;
    if (!pl || !out) return LCE_AP_NONE;
    if (lce_apply(pl, seed, &r)) {
        *out = r;
        return LCE_AP_PLAN;
    }
    if (!fb || !req || !pl->plan_id) return LCE_AP_NONE;
    lce_fallback(req, fb);
    if (!lce_apply(fb, seed, &r)) return LCE_AP_NONE;
    *out = r;
    return LCE_AP_FALLBACK;
}

int lce_plan_source(int lab_set, int camp)
{
    return camp ? LCE_PSRC_GAME : lab_set ? LCE_PSRC_LAB : LCE_PSRC_NONE; /* Nachtrag 3: Kampagne immer aus dem Spiel */
}

const char *lce_pair_name(int why)
{
    switch (why) {
    case LCE_PAIR_OK: return "ok";
    case LCE_PAIR_SIDE: return "eigene Spielseite unbekannt";
    case LCE_PAIR_ANY0: return "Sitzungsattribut Seite 0 beliebig bzw. ungueltig";
    case LCE_PAIR_ANY1: return "Sitzungsattribut Seite 1 beliebig bzw. ungueltig";
    case LCE_PAIR_SAME: return "beide Seiten dieselbe Fraktion";
    case LCE_PAIR_OWN: return "eigene Fraktion passt nicht zur eigenen Seite";
    case LCE_PAIR_READ: return "Spielspeicher nicht lesbar";
    default: return "?";
    }
}

int lce_fill_factions(lbr_roster *r, int ally, int enemy)
{
    lbr_roster t;
    int i, ch = 0, newpair;
    if (!r || !lbr_valid(r) || ally < LCE_F_HSD || ally > LCE_F_RB || enemy < LCE_F_HSD || enemy > LCE_F_RB || ally == enemy)
        return -1;
    t = *r;
    if (!t.n) { /* ohne Bots keine Fraktion (SBBT: Byte 25 nur mit Bots, lbr_parse) */
        ch = t.fac[0] || t.fac[1] || t.fac_lab;
        t.fac[0] = t.fac[1] = t.fac_lab = 0;
        *r = t;
        return ch;
    }
    newpair = t.fac[LBR_SIDE_ALLY] != ally || t.fac[LBR_SIDE_ENEMY] != enemy;
    if (newpair) {
        if (!lbr_set_factions(&t, ally, enemy)) return -1;
        ch++;
    }
    for (i = 0; i < t.n; i++) {
        lbr_bot *b = &t.b[i];
        int fac = b->side == LBR_SIDE_ALLY ? ally : enemy, vt = lce_gen1_vt(fac), preset;
        if (!newpair && b->vt == LBR_VT_SINGLE && lbr_vt_faction(b->vtype) == fac) continue; /* Plan bzw. schon gesetzt */
        preset = lbl_pick_auto(vt, lce_mix(t.seed ^ 0x57958u, (uint32_t)i));
        b->vt = LBR_VT_SINGLE;
        b->vtype = (uint8_t)vt;
        b->preset = (uint8_t)(preset < 0 ? 0 : preset);
        ch++;
    }
    if (!lbr_valid(&t)) return -1;
    *r = t;
    return ch;
}

int lce_roster_faction_pure(const lbr_roster *r)
{
    int i;
    if (!r) return 0;
    if (!r->n) return 1; /* keine Bots */
    if (!r->fac[LBR_SIDE_ALLY] || !r->fac[LBR_SIDE_ENEMY]) return 0;
    for (i = 0; i < r->n; i++)
        if (r->b[i].vt != LBR_VT_SINGLE || lbr_vt_faction(r->b[i].vtype) != r->fac[r->b[i].side]) return 0;
    return 1;
}

/* ---- bot_result ---- */
int lce_result_valid(const lce_result *r)
{
    int i, a = 0, b = 0;
    if (!r || (r->fallback != 0) != (r->plan_id == 0) || r->winner > LCE_WIN_SIDE1 || !lce_side_faction(r->faction[0]) ||
        !lce_side_faction(r->faction[1]) || r->faction[0] == r->faction[1] || r->n > LCE_MAX_BOTS)
        return 0;
    for (i = 0; i < r->n; i++) {
        const lce_bot_out *o = &r->b[i];
        if (o->side > 1 || !lce_vt_ok(o->vt) || o->kills > LCE_MAX_KILLS || o->losses > LCE_MAX_LOSSES ||
            o->bases > LCE_MAX_BASES)
            return 0;
        if (o->side) b++;
        else a++;
    }
    return a <= LCE_SIDE_CAP && b <= LCE_SIDE_CAP;
}

int lce_result_build(const lce_result *r, uint8_t *out, int cap)
{
    lce_wr w = {out, cap, 0, 0};
    int i;
    if (!out || !lce_result_valid(r)) return -1;
    wr64(&w, r->plan_id);
    wr8(&w, r->fallback ? 1u : 0u);
    wr8(&w, r->winner);
    wr16(&w, r->turn);
    wr8(&w, r->map);
    wr8(&w, r->faction[0]);
    wr8(&w, r->faction[1]);
    wr8(&w, r->n);
    for (i = 0; i < r->n; i++) {
        wr8(&w, r->b[i].side);
        wr16(&w, r->b[i].vt);
        wr16(&w, r->b[i].kills);
        wr16(&w, r->b[i].losses);
        wr8(&w, r->b[i].bases);
    }
    return wr_done(&w);
}

int lce_result_parse(const uint8_t *p, int n, lce_result *out)
{
    lce_rd r = {p, n, 0, 0};
    lce_result x;
    unsigned flags;
    int i;
    if (!p || !out || n < 0 || n > LCE_MAX_PAYLOAD) return 0;
    memset(&x, 0, sizeof x);
    x.plan_id = rd64(&r);
    flags = rd8(&r);
    if (flags & ~1u) return 0;
    x.fallback = (int)(flags & 1u);
    x.winner = (uint8_t)rd8(&r);
    x.turn = (uint16_t)rd16(&r);
    x.map = (uint8_t)rd8(&r);
    x.faction[0] = (uint8_t)rd8(&r);
    x.faction[1] = (uint8_t)rd8(&r);
    x.n = (uint8_t)rd8(&r);
    if (r.bad || x.n > LCE_MAX_BOTS) return 0;
    for (i = 0; i < x.n; i++) {
        x.b[i].side = (uint8_t)rd8(&r);
        x.b[i].vt = (uint16_t)rd16(&r);
        x.b[i].kills = (uint16_t)rd16(&r);
        x.b[i].losses = (uint16_t)rd16(&r);
        x.b[i].bases = (uint8_t)rd8(&r);
    }
    if (!rd_end(&r) || !lce_result_valid(&x)) return 0;
    *out = x;
    return 1;
}

int lce_ack_parse(const uint8_t *p, int n)
{
    if (!p || n != 1 || p[0] > 1) return -1;
    return p[0];
}

int lce_key_build(const uint8_t key[LCE_KEY_LEN], uint8_t *out, int cap)
{
    int i, any = 0;
    if (!key || !out || cap < LCE_KEY_LEN) return -1;
    for (i = 0; i < LCE_KEY_LEN; i++) any |= key[i];
    if (!any) return -1; /* der Server lehnt einen Null-Schluessel ab */
    memcpy(out, key, LCE_KEY_LEN);
    return LCE_KEY_LEN;
}

/* ---- side_counts ---- */
int lce_counts_parse(const uint8_t *p, int n, lce_counts *out)
{
    lce_rd r = {p, n, 0, 0};
    lce_counts c;
    int s;
    if (!p || !out || n != 24) return 0;
    c.season = (uint16_t)rd16(&r);
    c.round = (uint16_t)rd16(&r);
    c.turn = (uint16_t)rd16(&r);
    for (s = 0; s < 3; s++) {
        c.side[s].recent = (uint16_t)rd16(&r);
        c.side[s].today = (uint16_t)rd16(&r);
        c.side[s].turn = (uint16_t)rd16(&r);
    }
    if (!rd_end(&r)) return 0;
    *out = c;
    return 1;
}

int lce_counts_build(const lce_counts *c, uint8_t *out, int cap)
{
    lce_wr w = {out, cap, 0, 0};
    int s;
    if (!c || !out) return -1;
    wr16(&w, c->season);
    wr16(&w, c->round);
    wr16(&w, c->turn);
    for (s = 0; s < 3; s++) {
        wr16(&w, c->side[s].recent);
        wr16(&w, c->side[s].today);
        wr16(&w, c->side[s].turn);
    }
    return wr_done(&w);
}

int lce_error_parse(const uint8_t *p, int n)
{
    if (!p || n != 1 || p[0] < LCE_E_MALFORMED || p[0] > LCE_E_NOBOTS) return -1;
    return p[0];
}

int lce_psm_resp(const lce_psm *m, const uint8_t *fr, int len, const lce_plan_req *q, lce_plan *out, int *err)
{
    int t = 0, pl = 0, ver = 0;
    uint32_t id = 0;
    const uint8_t *p = NULL;
    if (err) *err = -1;
    if (!m || lce_frame_parse_v(fr, len, &ver, &t, &id, &p, &pl) <= 0) return LCE_PR_BAD;
    /* nur die Version der Anfrage */
    if (t == LCE_T_PLAN_RESP && id == m->req_id && ver == LCE_PLAN_VER && out && lce_plan_parse_v(p, pl, ver, q, out))
        return LCE_PR_PLAN;
    if (t == LCE_T_ERROR) {
        int e = lce_error_parse(p, pl);
        /* W923: "keine Bots" nimmt der Host nur als Antwort genau dieser Anfrage (Id + Version); sonst kaputt = Rueckfall */
        if (e == LCE_E_NOBOTS && (id != m->req_id || ver != LCE_PLAN_VER)) return LCE_PR_BAD;
        if (err) *err = e;
        return LCE_PR_ERROR;
    }
    return LCE_PR_BAD;
}

int lce_plan_outcome(int pr, int err, int nobots_seen)
{
    if (pr == LCE_PR_PLAN) return LCE_OUT_PLAN;
    if (pr == LCE_PR_ERROR && err == LCE_E_NOBOTS) return LCE_OUT_NOBOTS;
    return nobots_seen ? LCE_OUT_NOBOTS : LCE_OUT_FALLBACK;
}

const char *lce_error_name(int code)
{
    switch (code) {
    case LCE_E_MALFORMED: return "malformed";
    case LCE_E_UNKNOWN: return "unknown_type";
    case LCE_E_RATE: return "rate_limited";
    case LCE_E_UNAVAIL: return "unavailable";
    case LCE_E_REFUSED: return "refused";
    case LCE_E_NOBOTS: return "no_bots";
    default: return "?";
    }
}

int lce_key_verdict(int type, const uint8_t *p, int n)
{
    if (type == LCE_T_KEY_ACK) return lce_ack_parse(p, n) >= 0 ? LCE_KV_DONE : LCE_KV_RETRY;
    if (type != LCE_T_ERROR) return LCE_KV_RETRY;
    switch (lce_error_parse(p, n)) {
    case LCE_E_RATE: return LCE_KV_RATE;
    case LCE_E_MALFORMED:
    case LCE_E_UNKNOWN:
    case LCE_E_REFUSED: return LCE_KV_GIVEUP;
    default: return LCE_KV_RETRY; /* UNAVAIL bzw. kaputter Fehlerrahmen: voruebergehend */
    }
}

uint32_t lce_key_delay(int tries, int rate)
{
    uint32_t d = LCE_KEY_RETRY_MS;
    int i;
    for (i = 1; i < tries && d < LCE_KEY_BACKOFF_MAX_MS; i++) d *= 2u;
    if (d > LCE_KEY_BACKOFF_MAX_MS) d = LCE_KEY_BACKOFF_MAX_MS;
    if (rate && d < LCE_KEY_RATE_MS) d = LCE_KEY_RATE_MS;
    return d;
}

int lce_key_bridge(int bridge_state, int camp, uint32_t waited_ms)
{
    if (bridge_state == LOCCAMP_ST_READY) return 1;
    if (bridge_state == LOCCAMP_ST_OFF || !camp) return -1;
    return waited_ms < LCE_KEY_BRIDGE_MS ? 0 : -1;
}

int lce_key_stale(uint32_t key_mission, uint32_t cur_mission)
{
    return key_mission != cur_mission;
}

int lce_item_resp_parse(const uint8_t *p, int n, int *item, int *tier)
{
    unsigned it;
    if (!p || n != 4 || p[0] > 1) return 0;
    it = (unsigned)p[1] << 8 | p[2];
    if (p[0] == 0 && it != 0xFFFFu) return 0;
    if (p[0] == 1 && it >= LCE_ITEMS) return 0;
    if (item) *item = p[0] ? (int)it : -1;
    if (tier) *tier = p[3];
    return 1;
}

int lce_item_verdict(int type, const uint8_t *p, int n)
{
    if (type == LCE_T_ITEM_RESP) return lce_item_resp_parse(p, n, NULL, NULL) ? LCE_KV_DONE : LCE_KV_RETRY;
    if (type != LCE_T_ERROR) return LCE_KV_RETRY;
    switch (lce_error_parse(p, n)) {
    case LCE_E_RATE: return LCE_KV_RATE;
    case LCE_E_MALFORMED:
    case LCE_E_UNKNOWN:
    case LCE_E_UNAVAIL:
    case LCE_E_REFUSED: return LCE_KV_GIVEUP;
    default: return LCE_KV_RETRY;
    }
}

int lce_item_end_go(int armed, int *seen0, uint32_t end_flag, int kick)
{
    if (!armed || !seen0) return 0;
    if (kick) return 1;
    if (end_flag == 0) {
        *seen0 = 1;
        return 0;
    }
    return *seen0;
}

int lce_item_own(int dec, int item, int code)
{
    if (dec != 1 || (code != 0 && code != 1)) return -1;
    return item >= 0 && item < LCE_ITEMS ? item : -1;
}

const char *lce_item_name(int item)
{
    static const char *const k[LCE_ITEMS] = {
        "Adv. Balancer Lv1",    "Adv. Balancer Lv2",    "Adv. Balancer Lv3",    "Additional Mount Lv1",
        "Additional Mount Lv2", "Additional Mount Lv3", "Advanced Mount Lv1",   "Advanced Mount Lv2",
        "Advanced Mount Lv3",   "Tactician Lv1",        "Tactician Lv2",        "Tactician Lv3",
        "Strategic Unit Lv1",   "Strategic Unit Lv2",   "Strategic Unit Lv3",   "Supply Battalion Lv1",
        "Supply Battalion Lv2", "Supply Battalion Lv3", "Power Cell Lv1",       "Power Cell Lv2",
        "Power Cell Lv3",       "Mechanic Unit Lv1",    "Mechanic Unit Lv2",    "Mechanic Unit Lv3",
        "Anti-Shock Body",      "General's Inspection", "Goddess of War",       "Advanced Radar",
        "Advanced Armor",       "Surveillance System",
    };
    return item >= 0 && item < LCE_ITEMS ? k[item] : "";
}

int lce_item_note(int item, int held, const wchar_t *ft, const wchar_t *fd, wchar_t *t1, int c1, wchar_t *t2, int c2)
{
    wchar_t name[40];
    const char *n = lce_item_name(item);
    int k;
    if (!t1 || c1 <= 0 || !t2 || c2 <= 0) return 0;
    t1[0] = 0;
    t2[0] = 0;
    if (!n[0] || !ft || !ft[0]) return 0;
    for (k = 0; n[k] && k < 39; k++) name[k] = (wchar_t)(unsigned char)n[k]; /* ASCII */
    name[k] = 0;
    _snwprintf_s(t1, (size_t)c1, _TRUNCATE, ft, name);
    if (fd && fd[0]) _snwprintf_s(t2, (size_t)c2, _TRUNCATE, fd, held);
    return 1;
}

int lce_clock_text(const lce_counts *c, char *out, int cap)
{
    int n;
    if (!out || cap <= 0) return 0;
    out[0] = 0;
    if (!c) return 0;
    /* U+00B7 als UTF-8 (wie die anderen Widget-Zeilen) */
    if (c->season)
        n = _snprintf_s(out, (size_t)cap, _TRUNCATE, "SEASON %u \xC2\xB7 ROUND %u \xC2\xB7 TURN %u", c->season, c->round, c->turn);
    else
        n = _snprintf_s(out, (size_t)cap, _TRUNCATE, "ROUND %u \xC2\xB7 TURN %u", c->round, c->turn);
    return n < 0 ? (int)strlen(out) : n;
}

int lce_winner_of_code(int code, int host_side, int pts0, int pts1)
{
    int gw;
    if (host_side != 0 && host_side != 1) return -1;
    switch (code) {
    case 1: case 3: gw = 0; break; /* Seite 0 gewinnt / Seite 1 aus */
    case 2: case 4: gw = 1; break; /* Seite 1 gewinnt / Seite 0 aus */
    case 5: return LCE_WIN_DRAW;   /* unentschieden */
    case 6:                        /* W849: Zeitende nach Punkten wie FUN_000F3200 (mehr Punkte Sieg, gleich unentschieden) */
        if (pts0 == pts1) return LCE_WIN_DRAW;
        gw = pts0 > pts1 ? 0 : 1;
        break;
    default: return -1;            /* 7-10 eigener Abgang/Abbruch, 9 Rauswurf/Verbindung, 0 kein Ende: keine Meldung */
    }
    return gw == host_side ? LCE_WIN_SIDE0 : LCE_WIN_SIDE1;
}

int lce_sess_broken(const lce_sess *start, const lce_sess *now)
{
    if (!start || !now) return LCE_SESS_TRANSPORT;
    if (start->mig != now->mig) return LCE_SESS_HOSTMIG;
    if (start->brk != now->brk) return LCE_SESS_BREAK;
    if (start->tun != now->tun || !now->tun) return LCE_SESS_TRANSPORT;
    return LCE_SESS_KEPT;
}

const char *lce_sess_name(int why)
{
    switch (why) {
    case LCE_SESS_KEPT: return "Sitzung durchgehend";
    case LCE_SESS_HOSTMIG: return "Host-Wechsel";
    case LCE_SESS_BREAK: return "Treffpunkt-Verbindung abgerissen";
    default: return "Transport neu bzw. fehlt";
    }
}

int lce_map_of_mission(int mission)
{
    int m;
    if (mission < 1 || mission > 255) return 0; /* Training (0) bzw. unbekannt: "jede Karte" */
    m = (mission - 1) % 3 + 1;                  /* wie FUN_000F3140 (dec, cdq, idiv 3, inc dl) */
    return m >= 1 && m <= 3 ? m : 0;
}

int lce_ext_frames(const uint8_t *b, int n, int want, int *used)
{
    int off = 0, got = 0, f, ty = 0;
    if (used) *used = 0;
    if (!b || n < 0 || want < 1 || want > 2) return -1;
    while (got < want && (f = lce_frame_parse(b + off, n - off, &ty, NULL, NULL, NULL)) != 0) {
        if (f < 0) return -1;
        off += f;
        got++;
        if (ty == LCE_T_ERROR) break; /* Fehlerrahmen beendet den Auftrag sofort */
    }
    if (got < want && !(got > 0 && ty == LCE_T_ERROR)) return 0;
    if (used) *used = off;
    return 1;
}

static void lce_job_clear(lce_job *j)
{
    unsigned g = j->gen;
    memset(j, 0, sizeof *j); /* Rahmen enthalten keine Tickets, nur Zahlen */
    j->gen = g;
    j->st = LCX_IDLE;
}

int lce_job_submit(lce_job *j, const uint8_t *frames, int n, int want)
{
    if (!j || !frames || n <= 0 || n > (int)sizeof j->req || want < 1 || want > 2 || j->st != LCX_IDLE) return 0;
    j->gen++;
    memcpy(j->req, frames, (size_t)n);
    j->len = n;
    j->want = want;
    j->rlen = 0;
    j->st = LCX_QUEUED;
    return 1;
}

int lce_job_poll(lce_job *j, uint8_t *out, int cap, int *len)
{
    int st;
    if (len) *len = 0;
    if (!j) return LCX_IDLE;
    st = j->st;
    if (st == LCX_DONE || st == LCX_OLD || st == LCX_FAIL) {
        if (st == LCX_DONE && out && len && j->rlen <= cap) {
            memcpy(out, j->resp, (size_t)j->rlen);
            *len = j->rlen;
        } else if (st == LCX_DONE) {
            st = LCX_FAIL;
        }
        lce_job_clear(j);
    }
    return st == LCX_QUEUED ? LCX_BUSY : st;
}

void lce_job_cancel(lce_job *j)
{
    if (!j) return;
    lce_job_clear(j);
    j->gen++; /* eine laufende Verbindung gehoert nicht mehr zum Platz (lce_job_live 0) */
}

int lce_job_start(lce_job *j, unsigned *gen)
{
    if (!j || j->st != LCX_QUEUED) return 0;
    j->st = LCX_BUSY;
    if (gen) *gen = j->gen;
    return 1;
}

int lce_job_live(const lce_job *j, unsigned gen)
{
    return j && j->st == LCX_BUSY && j->gen == gen;
}

void lce_job_finish(lce_job *j, unsigned gen, int st, const uint8_t *resp, int n)
{
    if (!lce_job_live(j, gen) || (st != LCX_DONE && st != LCX_OLD && st != LCX_FAIL)) return;
    if (st == LCX_DONE) {
        if (!resp || n <= 0 || n > (int)sizeof j->resp) {
            j->st = LCX_FAIL;
            return;
        }
        memcpy(j->resp, resp, (size_t)n);
        j->rlen = n;
    }
    j->st = st;
}
