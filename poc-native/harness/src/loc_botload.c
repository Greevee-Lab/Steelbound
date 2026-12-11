/* loc_botload.c - W705 BOT-VTPICK: VT-Tabelle und Waffen-Presets der LoC-Bots, reiner Kern. Beschreibung in
 * loc_botload.h; Herleitung der Presets in docs/loc/LOC_BOT.md §13. */
#include "loc_botload.h"

#include <stdio.h>
#include <string.h>

#define N LBL_NONE
#define P(k, m0, m1, m2, s0, s1, s2) { (uint8_t)(k), { (m0), (m1), (m2) }, { (s0), (s1), (s2) } }

typedef struct {
    const char *name;
    uint8_t gen, price, cap, np;
    uint8_t am[10];   /* erlaubte Hauptwaffen, Ende N */
    uint8_t as[11];   /* erlaubte Nebenwaffen, Ende N */
    lbl_preset p[LBL_MAXP];
} vtrec;

/* Typ 4 ("Dammy") ohne Rollenliste: name NULL. Preset 0 = Ausgangspunkt Hangar-Standard des Spiels (ohne Markierer/
 * Sensor/Nahkampf-Energiewaffen, die die Bot-KI nicht nutzt), weitere nach Archetyp. W803: Presets nennen nur frei
 * waehlbare Waffen; feste Waffen (VT 11/12/16/17/23/24/25/28/29) setzt lbl_rule_apply aus den Spieltabellen dazu, die
 * Wunschwaffen rutschen in die freien Slots (Presets so gekuerzt, dass jede Wunschwaffe Platz hat, Selbsttest S68). */
static const vtrec k_vt[LBL_NTYPES] = {
    /* 0 */ { "Vitzh", 1, 10, 10, 2, { 0, 13, 14, 15, 16, N }, { 3, 17, N },
              { P(LBL_P_STD, 0, 15, N, 3, N, N), P(LBL_P_CLOSE, 14, 0, N, 3, 17, N) } },
    /* 1 */ { "m-Vitzh", 1, 10, 10, 2, { 0, 13, 14, 15, 16, N }, { 3, 17, N },
              { P(LBL_P_STD, 0, 15, N, 3, N, N), P(LBL_P_CLOSE, 14, 0, N, 3, 17, N) } },
    /* 2 */ { "Vortex", 1, 10, 14, 2, { 13, 17, 18, N }, { 3, 7, N },
              { P(LBL_P_ARTY, 18, 13, N, 7, 3, N), P(LBL_P_CLOSE, 18, 13, N, 3, N, N) } },
    /* 3 */ { "Juggernaut", 3, 90, 38, 3, { 7, 8, 9, 20, N }, { 0, 1, 2, 5, 6, 21, 26, N },
              { P(LBL_P_STD, 9, 20, N, 6, 2, 21), P(LBL_P_RAIL, 9, 8, N, 26, 6, N), P(LBL_P_CLOSE, 8, 20, N, 1, 2, 6) } },
    /* 4 */ { NULL, 1, 15, 0, 0, { N }, { N }, { P(0, N, N, N, N, N, N) } },
    /* 5 */ { "Falchion", 1, 20, 10, 2, { 0, 1, 13, 14, N }, { 0, 3, N },
              { P(LBL_P_STD, 1, 14, N, 0, 3, N), P(LBL_P_LONG, 0, 13, N, 0, 3, N) } },
    /* 6 */ { "Blade", 2, 35, 12, 2, { 0, 1, 2, 13, 14, N }, { 0, 1, 2, 3, N },
              { P(LBL_P_STD, 2, 13, N, 2, 3, N), P(LBL_P_CLOSE, 1, 14, N, 1, 3, N) } },
    /* 7 */ { "Decider", 1, 20, 14, 2, { 3, 4, 13, 14, N }, { 3, 12, N },
              { P(LBL_P_STD, 3, 14, N, 3, N, N), P(LBL_P_LONG, 3, 4, N, 3, N, N) } },
    /* 8 */ { "Scare face", 1, 20, 15, 2, { 3, 6, 15, 16, N }, { 4, 17, 18, N },
              { P(LBL_P_SNIPER, 6, 3, N, 4, 17, N), P(LBL_P_CLOSE, 3, 15, N, 4, 18, N) } },
    /* 9 */ { "Scare face A1", 1, 20, 12, 2, { 3, 6, 15, 16, 22, N }, { 4, 17, 18, N },
              { P(LBL_P_STD, 3, 15, N, 4, 18, N), P(LBL_P_SNIPER, 6, 15, N, 4, 17, N) } },
    /* 10 */ { "Prominence M1", 2, 40, 22, 3, { 3, 4, 5, 7, 19, N }, { 3, 4, 12, 13, N },
               { P(LBL_P_STD, 7, 19, N, 4, 3, N), P(LBL_P_CLOSE, 5, 19, N, 4, 3, N), P(LBL_P_LONG, 7, 3, N, 4, N, N) } },
    /* 11 */ { "Prominence M2", 2, 60, 8, 2, { 3, 5, 7, 19, N }, { 3, 4, 24, 25, N },
               { P(LBL_P_RAIL, 3, N, N, 3, N, N), P(LBL_P_MISSILE, 19, N, N, 4, N, N) } }, /* W803: Rail-G/MM fest in N1/N2 */
    /* 12 */ { "Prominence M3", 2, 65, 12, 2, { 5, 7, 8, 9, 19, N }, { 3, 4, 12, 13, 24, 25, 28, 31, N },
               { P(LBL_P_RAIL, 7, N, N, 4, N, N), P(LBL_P_MISSILE, 5, 19, N, N, N, N) } }, /* W803: Rail-G/MM fest in N1/N2 */
    /* 13 */ { "Scare face II", 2, 40, 20, 2, { 3, 6, 7, 11, 20, N }, { 5, 17, 18, N },
               { P(LBL_P_SNIPER, 11, 7, N, 5, 18, N), P(LBL_P_CLOSE, 7, 20, N, 5, 18, N) } },
    /* 14 */ { "Rapier", 2, 45, 15, 2, { 0, 1, 2, 13, 14, N }, { 0, 1, 2, 14, 23, N },
               { P(LBL_P_STD, 2, 14, N, 2, 1, N), P(LBL_P_CLOSE, 1, 14, N, 1, 0, N) } },
    /* 15 */ { "Quasar", 3, 85, 32, 3, { 7, 8, 9, 19, N }, { 0, 1, 2, 3, 4, 12, 13, 26, N },
               { P(LBL_P_STD, 9, 19, N, 4, 2, 1), P(LBL_P_RAIL, 8, 19, N, 26, 4, N), P(LBL_P_CLOSE, 8, 7, N, 1, 2, 4) } },
    /* 16 */ { "Jaralaccs C", 2, 50, 16, 2, { 3, 13, 14, 19, 22, N }, { 9, 15, 19, 22, 2, 18, N },
               { P(LBL_P_STD, 3, 14, N, 19, 9, N), P(LBL_P_MISSILE, 19, 14, N, 2, 18, N) } }, /* W803: Cut-B fest in N2 */
    /* 17 */ { "Jaralaccs NS-R", 2, 60, 22, 3, { 3, 7, 9, 10, 13, 14, 17, 18, 19, N }, { 0, 1, 2, 9, 15, 19, 22, 31, N },
               { P(LBL_P_STD, 9, 19, N, 2, 1, N), P(LBL_P_MISSILE, 10, 19, N, 31, N, N), P(LBL_P_CLOSE, 7, 14, N, 1, 0, N) } },
    /* 18 */ { "Jaralaccs N", 2, 45, 22, 2, { 3, 7, 10, 13, 14, 17, 18, 19, 22, N }, { 0, 1, 2, 9, 19, 28, N },
               { P(LBL_P_STD, 7, 19, N, 1, 2, N), P(LBL_P_ARTY, 7, 14, N, 28, 1, N) } },
    /* 19 */ { "Regal dress N", 3, 70, 24, 2, { 6, 7, 9, 10, 11, 20, N }, { 5, 6, 17, 18, 31, N },
               { P(LBL_P_SNIPER, 11, 9, N, 6, 18, N), P(LBL_P_MISSILE, 9, 20, N, 6, 31, N) } },
    /* 20 */ { "Regal dress A", 3, 70, 24, 2, { 13, 14, 17, 18, N }, { 5, 6, 8, 11, 17, 18, 21, 31, N },
               { P(LBL_P_ARTY, 18, 14, N, 8, 6, 17), P(LBL_P_MISSILE, 18, 14, N, 11, 31, 5) } },
    /* 21 */ { "Behemoth", 2, 65, 26, 2, { 10, 17, 18, N }, { 8, 11, 21, 27, 6, N },
               { P(LBL_P_ARTY, 18, 10, N, 8, 6, N), P(LBL_P_MISSILE, 18, 10, N, 11, 6, N) } },
    /* 22 */ { "Maelstrom", 2, 40, 19, 2, { 13, 14, 17, 18, N }, { 8, 3, 7, 10, N },
               { P(LBL_P_ARTY, 18, 14, N, 8, 3, N), P(LBL_P_MISSILE, 18, 14, N, 10, 7, N) } },
    /* 23 */ { "Sheepdog", 2, 45, 8, 1, { 13, 14, 15, 16, 21, 22, N }, { 3, 17, 18, N },
               { P(LBL_P_STD, 14, 15, N, 3, 17, N) } },
    /* 24 */ { "Garpike", 2, 55, 15, 2, { 1, 2, 13, 14, N }, { 5, 6, 9, 16, 19, 22, N },
               { P(LBL_P_STD, 2, 14, N, 19, 9, N), P(LBL_P_CLOSE, 1, 14, N, 6, 19, N) } }, /* W803: Bang-N fest in N2 */
    /* 25 */ { "Siegeszug", 2, 60, 20, 3, { 5, 7, 8, 9, 13, 14, 20, N }, { 6, 30, 31, N },
               { P(LBL_P_STD, 7, 20, N, 6, N, N), P(LBL_P_LONG, 9, N, N, 31, 6, N), P(LBL_P_CLOSE, 8, 14, N, 6, N, N) } },
    /* 26 */ { "Colt Executive", 1, 16, 13, 2, { 0, 3, 13, 14, 15, 16, 22, N }, { 0, 3, 4, 17, 18, N },
               { P(LBL_P_STD, 3, 14, N, 0, 4, N), P(LBL_P_CLOSE, 14, 0, N, 4, 18, N) } },
    /* 27 */ { "Colt", 1, 14, 12, 1, { 0, 13, 14, 15, 16, 22, N }, { 0, 3, 17, N },
               { P(LBL_P_STD, 0, 14, N, 3, 0, N) } },
    /* 28 */ { "Jaralaccs Macabre", 2, 70, 26, 3, { 3, 7, 9, 10, 13, 14, 17, 18, 19, N },
               { 0, 1, 2, 9, 19, 22, 23, 26, 31, 32, N },
               { P(LBL_P_STD, 9, 19, N, 2, 1, N), P(LBL_P_RAIL, 9, N, N, 26, 0, N), P(LBL_P_MISSILE, 10, 19, N, 31, 1, N) } },
    /* 29 */ { "Earth Shaker", 3, 100, 34, 2, { 7, 8, 9, 10, 22, N }, { 0, 1, 2, 3, 21, 26, 29, 31, N },
               { P(LBL_P_RAIL, 9, N, N, 26, 21, N), P(LBL_P_MISSILE, 9, 10, N, 31, 1, N) } }, /* W803: Gauss fest in N3 */
    /* 30 */ { "Yellow Jacket", 2, 30, 16, 2, { 3, 4, 7, 13, 14, 15, 16, 22, N }, { 3, 17, 18, N },
               { P(LBL_P_STD, 7, 14, N, 3, 18, N), P(LBL_P_LONG, 7, 3, N, 3, N, N) } },
    /* 31 */ { "Decider Volcanic", 1, 15, 12, 2, { 0, 13, 14, N }, { 3, 28, N },
               { P(LBL_P_ARTY, 0, 13, N, 28, 3, N), P(LBL_P_CLOSE, 14, 0, N, 3, N, N) } },
};

/* nach Generation, darin nach Conquest-Preis (dann Typ) */
static const uint8_t k_order[LBL_NPLAY] = { 0, 1, 2, 27, 31, 26, 5, 7, 8, 9,                          /* Gen 1 */
                                            30, 6, 10, 13, 22, 14, 18, 23, 16, 24, 11, 17, 25, 12, 21, 28, /* Gen 2 */
                                            19, 20, 15, 3, 29 };                                       /* Gen 3 */

static const char *const k_main_name[LBL_NMAIN] = { "270-ri", "200-ar", "270-ar", "315-sb", "315-tr", "315-rf", "320-sr",
                                                    "355-sb", "355-rf", "430-sb", "HVM-la", "370-sr", "M-12",   "120-MG",
                                                    "140-MG", "4A-rec", "77-rec", "Mk21-R", "Mk34-R", "As-mis", "Pz-mis",
                                                    "PPNG-S", "MKR-la" };
static const char *const k_sub_name[LBL_NSUB] = { "DP-mis", "TP-mis", "DL-GM",  "67-CG",  "80-CG",  "100-CG", "135-MG",
                                                  "370-Hw", "550-Hw", "NPM",    "8-MLR",  "12-MLR", "205-PT", "22b-PT",
                                                  "Stun-R", "Cut-B",  "Bang-N", "GND",    "T-GND",  "FMTHR",  "- - -",
                                                  "AVTDV",  "AVTM",   "AVTGM",  "Rail-G", "MM",     "Rail-G", "660-Hw",
                                                  "305-Hw", "Gauss",  "Shld-B", "SL-GM",  "Shld-B" };
static const uint8_t k_main_w[LBL_NMAIN] = { 3, 3, 5, 5, 7, 7, 6, 8, 10, 10, 10, 6, 6, 2, 3, 2, 2, 4, 4, 5, 5, 0, 2 };
static const uint8_t k_sub_w[LBL_NSUB] = { 2, 3, 3, 2, 2, 2, 3, 6, 8, 2, 6, 8, 1, 2, 1, 0, 0,
                                           1, 2, 2, 0, 8, 2, 5, 0, 0, 14, 10, 5, 0, 0, 5, 0 };

int lbl_playable(int vt) { return vt >= 0 && vt < LBL_NTYPES && k_vt[vt].name != NULL; }
const char *lbl_vt_name(int vt) { return lbl_playable(vt) ? k_vt[vt].name : ""; }
int lbl_vt_gen(int vt) { return lbl_playable(vt) ? k_vt[vt].gen : 0; }
int lbl_vt_price(int vt) { return lbl_playable(vt) ? k_vt[vt].price : 0; }
int lbl_vt_cap(int vt) { return lbl_playable(vt) ? k_vt[vt].cap : 0; }
int lbl_npresets(int vt) { return lbl_playable(vt) ? k_vt[vt].np : 0; }

const lbl_preset *lbl_preset_get(int vt, int p)
{
    if (!lbl_playable(vt) || p < 0 || p >= k_vt[vt].np) return NULL;
    return &k_vt[vt].p[p];
}

int lbl_pick_auto(int vt, uint32_t seed)
{
    uint32_t h = 2166136261u;
    int np = lbl_npresets(vt), i;
    if (np <= 1) return 0;
    for (i = 0; i < 4; i++) h = (h ^ ((seed >> (8 * i)) & 0xFFu)) * 16777619u;
    h = (h ^ (uint32_t)vt ^ 0x705u) * 16777619u;
    return (int)((h >> 7) % (uint32_t)np);
}

int lbl_order_vt(int i) { return (i >= 0 && i < LBL_NPLAY) ? k_order[i] : -1; }

int lbl_order_index(int vt)
{
    int i;
    for (i = 0; i < LBL_NPLAY; i++)
        if (k_order[i] == vt) return i;
    return -1;
}

int lbl_allowed(int vt, int blk, int id)
{
    const uint8_t *l;
    int i, n;
    if (!lbl_playable(vt) || id < 0 || id >= (blk ? LBL_NSUB : LBL_NMAIN)) return 0;
    l = blk ? k_vt[vt].as : k_vt[vt].am;
    n = blk ? (int)sizeof k_vt[0].as : (int)sizeof k_vt[0].am;
    for (i = 0; i < n && l[i] != N; i++)
        if (l[i] == id) return 1;
    return 0;
}

const char *lbl_weapon_name(int blk, int id)
{
    if (blk == 0) return (id >= 0 && id < LBL_NMAIN) ? k_main_name[id] : "";
    return (id >= 0 && id < LBL_NSUB) ? k_sub_name[id] : "";
}

int lbl_weapon_weight(int blk, int id)
{
    if (blk == 0) return (id >= 0 && id < LBL_NMAIN) ? k_main_w[id] : 0;
    return (id >= 0 && id < LBL_NSUB) ? k_sub_w[id] : 0;
}

/* ================= W803: Ausruestungsregel des Spiels ================= */

static lbl_rule_fn s_rule_src;

void lbl_set_rule_source(lbl_rule_fn fn) { s_rule_src = fn; }

static int rule_pick(const lbl_rule *r, int blk, int id)
{
    return id >= 0 && id < r->n[blk] && id < 64 && r->pick[blk][id];
}

static int rule_weight(const lbl_rule *r, const uint8_t w[6])
{
    int s, sum = 0;
    for (s = 0; s < 6; s++)
        if (w[s] != N && w[s] < 64) sum += r->weight[s / 3][w[s]];
    return sum;
}

int lbl_rule_nfixed(const lbl_rule *r)
{
    int s, n = 0;
    for (s = 0; r && s < 6; s++) n += r->fixed[s] != N;
    return n;
}

int lbl_rule_check(const lbl_rule *r, const uint8_t w[6], char *why, int cap)
{
    char dummy[4];
    int s, j, sum;
    if (!why || cap < 1) { why = dummy; cap = (int)sizeof dummy; }
    why[0] = 0;
    if (!r || !w) { _snprintf_s(why, (size_t)cap, _TRUNCATE, "keine Regel"); return 0; }
    for (s = 0; s < 6; s++) {
        int blk = s / 3;
        if (r->fixed[s] != N) {
            if (w[s] != r->fixed[s]) {
                _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %d fest %u, hat %u", s, r->fixed[s], w[s]);
                return 0;
            }
        } else if (w[s] != N && !rule_pick(r, blk, w[s])) {
            _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %d Waffe %u nicht waehlbar", s, w[s]);
            return 0;
        }
        if (w[s] != N && w[s] >= r->n[blk]) {
            _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %d Waffe %u ausserhalb der Tabelle", s, w[s]);
            return 0;
        }
        for (j = blk * 3; j < s; j++)
            if (w[s] != N && w[j] == w[s]) {
                _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %d doppelt", s);
                return 0;
            }
    }
    if (w[0] == N || w[3] == N) {
        _snprintf_s(why, (size_t)cap, _TRUNCATE, "%s 1 leer", w[0] == N ? "Hauptslot" : "Nebenslot");
        return 0;
    }
    sum = rule_weight(r, w);
    if (sum > r->cap) {
        _snprintf_s(why, (size_t)cap, _TRUNCATE, "Gewicht %d > STD %d", sum, r->cap);
        return 0;
    }
    return 1;
}

int lbl_rule_apply(const lbl_rule *r, const uint8_t want_main[3], const uint8_t want_sub[3], uint8_t out[6], int *dropped)
{
    static const int k_drop[4] = { 5, 4, 2, 1 }; /* bei Uebergewicht zuerst geleert (Slot 1 je Block nie) */
    int s, blk, k, j, nwant = 0, placed = 0;
    if (dropped) *dropped = 0;
    if (!out) return 0;
    for (s = 0; s < 6; s++) out[s] = r ? r->fixed[s] : N;
    if (!r) return 0;
    for (blk = 0; blk < 2; blk++) {
        const uint8_t *want = blk ? want_sub : want_main;
        for (k = 0; want && k < 3; k++) {
            int id = want[k], free = -1, dup = 0;
            if (id == N) continue;
            nwant++;
            if (!rule_pick(r, blk, id)) continue;
            for (j = blk * 3; j < blk * 3 + 3; j++) {
                if (out[j] == id) dup = 1;
                if (free < 0 && out[j] == N && r->fixed[j] == N) free = j;
            }
            if (dup || free < 0) continue;
            out[free] = (uint8_t)id;
        }
    }
    for (k = 0; k < 4 && rule_weight(r, out) > r->cap; k++)
        if (r->fixed[k_drop[k]] == N) out[k_drop[k]] = N;
    for (s = 0; s < 6; s++)
        if (out[s] != N && r->fixed[s] == N) placed++;
    if (dropped) *dropped = nwant - placed;
    return lbl_rule_check(r, out, NULL, 0);
}

int lbl_rule_basic(const lbl_rule *r, uint8_t out[6])
{
    uint8_t want[2][3];
    int blk, id;
    memset(want, N, sizeof want);
    for (blk = 0; r && blk < 2; blk++)
        for (id = 0; id < r->n[blk] && id < 64; id++)
            if (r->pick[blk][id] && (want[blk][0] == N || r->weight[blk][id] < r->weight[blk][want[blk][0]])) want[blk][0] = (uint8_t)id;
    return lbl_rule_apply(r, want[0], want[1], out, NULL);
}

int lbl_preset_apply(int vt, int p, const lbl_rule *r, uint8_t out[6], int *dropped)
{
    const lbl_preset *ps = lbl_preset_get(vt, p);
    if (!ps) {
        if (out) memset(out, N, 6);
        if (dropped) *dropped = 0;
        return 0;
    }
    return lbl_rule_apply(r, ps->main, ps->sub, out, dropped);
}

int lbl_ids_to_slots(const uint8_t w[6], int n_main, int n_sub, uint16_t out[6], uint16_t none)
{
    uint16_t t[6];
    int s;
    if (out)
        for (s = 0; s < 6; s++) out[s] = none;
    if (!w || !out || n_main < 0 || n_sub < 0 || n_main + n_sub > 64) return 0;
    for (s = 0; s < 6; s++) {
        if (w[s] == N) { t[s] = none; continue; }
        if (s < 3 ? w[s] >= n_main : w[s] >= n_sub) return 0;
        t[s] = (uint16_t)(s < 3 ? w[s] : n_main + w[s]);
    }
    memcpy(out, t, sizeof t);
    return 1;
}

const char *lbl_preset_key(int kind)
{
    static const char *const k[LBL_P_N] = { "ovl.bt_ld_std",    "ovl.bt_ld_close",   "ovl.bt_ld_long", "ovl.bt_ld_sniper",
                                            "ovl.bt_ld_arty",   "ovl.bt_ld_missile", "ovl.bt_ld_rail" };
    return k[kind >= 0 && kind < LBL_P_N ? kind : 0];
}

int lbl_preset_text(int vt, int p, char *out, int cap)
{
    const lbl_preset *ps = lbl_preset_get(vt, p);
    lbl_rule r;
    uint8_t ws[6];
    int k = 0, blk, i;
    if (!out || cap < 1) return 0;
    out[0] = 0;
    if (!ps) return 0;
    memcpy(ws, ps->main, 3);
    memcpy(ws + 3, ps->sub, 3);
    if (s_rule_src && s_rule_src(vt, &r)) lbl_rule_apply(&r, ps->main, ps->sub, ws, NULL); /* W803: wie der Bot ihn bekommt */
    for (blk = 0; blk < 2; blk++) {
        const uint8_t *w = ws + 3 * blk;
        int first = 1;
        if (blk) k += _snprintf_s(out + k, (size_t)(cap - k), _TRUNCATE, " / ");
        for (i = 0; i < 3 && k >= 0 && k < cap - 1; i++) {
            if (w[i] == N) continue;
            k += _snprintf_s(out + k, (size_t)(cap - k), _TRUNCATE, "%s%s", first ? "" : ", ", lbl_weapon_name(blk, w[i]));
            first = 0;
        }
        if (k < 0) { /* abgeschnitten */
            out[cap - 1] = 0;
            return cap - 1;
        }
    }
    return k;
}

int lbl_check(char *err, int cap)
{
    int vt, p, blk, i, j, seen[LBL_NTYPES];
    char dummy[4];
    if (!err || cap < 1) { err = dummy; cap = (int)sizeof dummy; }
    err[0] = 0;
    memset(seen, 0, sizeof seen);
    for (i = 0; i < LBL_NPLAY; i++) {
        vt = k_order[i];
        if (!lbl_playable(vt) || seen[vt]++) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Reihenfolge: Typ %d doppelt/nicht spielbar", vt);
            return 0;
        }
        if (i > 0 && lbl_vt_gen(k_order[i - 1]) > lbl_vt_gen(vt)) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Reihenfolge: Typ %d nicht nach Generation", vt);
            return 0;
        }
    }
    for (vt = 0; vt < LBL_NTYPES; vt++) {
        if (!lbl_playable(vt)) {
            if (vt != 4) { _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d fehlt", vt); return 0; }
            continue;
        }
        if (k_vt[vt].np < 1 || k_vt[vt].np > LBL_MAXP || k_vt[vt].gen < 1 || k_vt[vt].gen > 3) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d: Presets/Generation", vt);
            return 0;
        }
        for (p = 0; p < k_vt[vt].np; p++) {
            const lbl_preset *ps = &k_vt[vt].p[p];
            int wsum = 0;
            if (ps->kind >= LBL_P_N || ps->main[0] == N) { /* W803: Nebenslot 1 kann fest sein (Prominence M2/M3) */
                _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d Preset %d: Art/ohne Hauptwaffe", vt, p);
                return 0;
            }
            for (blk = 0; blk < 2; blk++) {
                const uint8_t *w = blk ? ps->sub : ps->main;
                for (i = 0; i < 3; i++) {
                    if (w[i] == N) {
                        for (j = i + 1; j < 3; j++)
                            if (w[j] != N) { _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d Preset %d: Luecke", vt, p); return 0; }
                        break;
                    }
                    if (!lbl_allowed(vt, blk, w[i])) {
                        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d Preset %d: %s nicht erlaubt", vt, p,
                                    lbl_weapon_name(blk, w[i]));
                        return 0;
                    }
                    for (j = 0; j < i; j++)
                        if (w[j] == w[i]) { _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d Preset %d: doppelt", vt, p); return 0; }
                    wsum += lbl_weapon_weight(blk, w[i]);
                }
            }
            if (wsum > k_vt[vt].cap) {
                _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d Preset %d: Gewicht %d > STD %d", vt, p, wsum, k_vt[vt].cap);
                return 0;
            }
            for (j = 0; j < p; j++)
                if (!memcmp(&k_vt[vt].p[j], ps, sizeof *ps)) {
                    _snprintf_s(err, (size_t)cap, _TRUNCATE, "Typ %d Preset %d gleich Preset %d", vt, p, j);
                    return 0;
                }
        }
    }
    return 1;
}
