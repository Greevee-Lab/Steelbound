/* loc_botroster.c - W668 BOT-NEXT: Bot-Liste des Hosts, reiner Kern. Beschreibung in loc_botroster.h.
 *
 * Paket "SBBT" (little endian, Laenge exakt 28):
 *   0 "SBBT"   4 ver = 1   5 Anzahl (0..9)   6 Flags (b0 in der Mission)   7 0   8 Kennung (!= 0, zufaellig je Prozess)
 *   12 Seed (u32)   16..24 je Bot ein Byte (b0 Seite, b1-2 VT-Wahl, b3-4 Staerke 0..2, b5-7 0; ungenutzte Eintraege 0)
 *   25..27 0
 * W705 v2 (Laenge exakt 37, nur wenn ein Eintrag einen Einzel-VT hat; sonst weiter v1 - aeltere Clients verstehen
 * Listen ohne Einzel-VT unveraendert): ver = 2, Eintrag b5 = Einzel-VT (dann VT-Wahl-Bits 0), b6-7 0;
 *   28..36 je Bot ein Byte: Einzel-VT b0-4 Typ (spielbar), b5-6 Preset (< Presets des Typs), b7 0; sonst und ungenutzt 0.
 * W738 v3 (Laenge exakt 46, nur wenn ein Eintrag eine Feinstaerke != 0 hat; sonst v1/v2 wie bisher - aeltere Clients verwerfen v3,
 * haben dann keine Liste des Hosts und werden ueber die Gegenprobe in der Mission getrennt): ver = 3, Bytes 0..36 wie v2,
 *   37..45 je Bot ein Byte Feinstaerke 0..99 (Staerke = Stufe x 100 + fein, Godlike nur 0); ungenutzt 0.
 * W863 (alle Versionen): Byte 25 = Fraktion je Seite (nur Kampagnen-Plan v2): b0-1 Seite des Hosts, b2-3 Gegenseite
 *   (1 HSD, 2 PRF, 3 RB), b4 Labor-Kennung (DIAG loc_bots_fac_lab: gilt auch in Live Free Mission; nur mit Fraktion),
 *   b5-7 0; beide 0 (ohne Fraktion, wie vor W863) oder beide gesetzt und verschieden, nur mit
 *   Bots. Aeltere Clients verlangen hier 0 und verwerfen das Paket (wie v3: keine Liste des Hosts, Gegenprobe trennt). */
#include "loc_botroster.h"
#include "loc_botload.h"

#include <stdio.h>
#include <string.h>

typedef uint32_t u32;

static void wr32(uint8_t *p, u32 v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static u32 rd32(const uint8_t *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

static int bot_ok(const lbr_bot *b)
{
    if (b->side > 1 || b->vt >= LBR_VT_N || b->skill >= LBR_SK_N) return 0;
    if (b->fine > LBR_FINE_MAX || (b->fine && b->skill == LBR_SK_N - 1)) return 0; /* W738: ueber Godlike gibt es nichts */
    if (b->vt == LBR_VT_SINGLE) return lbl_playable(b->vtype) && b->preset < lbl_npresets(b->vtype);
    return b->vtype == 0 && b->preset == 0;
}
/* Eintragsbyte (v1-kompatibel: ohne Einzel-VT gleich wie vor W705, daher gleiche Pruefsumme) und Zusatzbyte (v2) */
static uint8_t bot_byte(const lbr_bot *b)
{
    if (b->vt == LBR_VT_SINGLE) return (uint8_t)((b->side & 1u) | ((b->skill & 3u) << 3) | 0x20u);
    return (uint8_t)((b->side & 1u) | ((b->vt & 3u) << 1) | ((b->skill & 3u) << 3));
}
static uint8_t bot_ext(const lbr_bot *b)
{
    return b->vt == LBR_VT_SINGLE ? (uint8_t)((b->vtype & 0x1Fu) | ((b->preset & 3u) << 5)) : 0u;
}
static int has_single(const lbr_roster *r)
{
    int i;
    for (i = 0; i < r->n; i++)
        if (r->b[i].vt == LBR_VT_SINGLE) return 1;
    return 0;
}
/* W863: Fraktionspaar gueltig? beide 0 oder beide 1..LBR_FAC_MAX und verschieden */
#define LBR_FAC_LAB_BIT 0x10u /* W863: Byte 25 b4 = Labor-Kennung (Live Free Mission), nur mit Fraktion */
static int fac_ok(unsigned ally, unsigned enemy)
{
    if (!ally && !enemy) return 1;
    return ally >= 1 && ally <= LBR_FAC_MAX && enemy >= 1 && enemy <= LBR_FAC_MAX && ally != enemy;
}
static uint8_t fac_byte(const lbr_roster *r)
{
    if (r->n <= 0 || !r->fac[LBR_SIDE_ALLY]) return 0u;
    return (uint8_t)(r->fac[LBR_SIDE_ALLY] | (r->fac[LBR_SIDE_ENEMY] << 2) | (r->fac_lab ? LBR_FAC_LAB_BIT : 0u));
}
static int has_fine(const lbr_roster *r)
{
    int i;
    for (i = 0; i < r->n; i++)
        if (r->b[i].fine) return 1;
    return 0;
}

int lbr_power(const lbr_bot *b) { return b ? b->skill * 100 + b->fine : 0; }

int lbr_set_power(lbr_bot *b, int power)
{
    if (!b || power < 0 || power > (LBR_SK_N - 1) * 100) return 0;
    b->skill = (uint8_t)(power / 100);
    b->fine = (uint8_t)(power % 100);
    return 1;
}

void lbr_clear(lbr_roster *r, uint32_t seed)
{
    memset(r, 0, sizeof *r);
    r->seed = seed;
}

int lbr_add(lbr_roster *r, int side, int vt, int skill)
{
    lbr_bot b;
    if (!r || r->n < 0 || r->n >= LBR_MAX) return 0;
    b.side = (uint8_t)side;
    b.vt = (uint8_t)vt;
    b.skill = (uint8_t)skill;
    b.vtype = b.preset = b.fine = 0;
    if (side < 0 || vt < 0 || skill < 0 || vt == LBR_VT_SINGLE || !bot_ok(&b)) return 0;
    r->b[r->n++] = b;
    return 1;
}

int lbr_add_single(lbr_roster *r, int side, int vtype, int preset, int skill)
{
    lbr_bot b;
    if (!r || r->n < 0 || r->n >= LBR_MAX || side < 0 || vtype < 0 || preset < 0 || skill < 0 || side > 1 || vtype > 255 ||
        preset > 255 || skill > 255)
        return 0;
    b.side = (uint8_t)side;
    b.vt = LBR_VT_SINGLE;
    b.skill = (uint8_t)skill;
    b.vtype = (uint8_t)vtype;
    b.preset = (uint8_t)preset;
    b.fine = 0;
    if (!bot_ok(&b)) return 0;
    r->b[r->n++] = b;
    return 1;
}

int lbr_remove(lbr_roster *r, int i)
{
    if (!r || i < 0 || i >= r->n) return 0;
    memmove(&r->b[i], &r->b[i + 1], (size_t)(r->n - i - 1) * sizeof r->b[0]);
    r->n--;
    memset(&r->b[r->n], 0, sizeof r->b[0]);
    return 1;
}

int lbr_set_factions(lbr_roster *r, int ally, int enemy)
{
    if (!r || ally < 0 || enemy < 0 || !fac_ok((unsigned)ally, (unsigned)enemy)) return 0;
    r->fac[LBR_SIDE_ALLY] = (uint8_t)ally;
    r->fac[LBR_SIDE_ENEMY] = (uint8_t)enemy;
    r->fac_lab = 0;
    return 1;
}

int lbr_set_factions_lab(lbr_roster *r, int ally, int enemy)
{
    if (ally <= 0 || !lbr_set_factions(r, ally, enemy)) return 0;
    r->fac_lab = 1;
    return 1;
}

int lbr_game_faction(const lbr_roster *r, int side, int sess)
{
    if (!r || side < 0 || side > 1 || !fac_ok(r->fac[LBR_SIDE_ALLY], r->fac[LBR_SIDE_ENEMY]) || !r->fac[side]) return -1;
    if (sess != LBR_FS_CAMPAIGN && !(sess == LBR_FS_LIVEFREE && r->fac_lab)) return -1;
    return r->fac[side] - 1; /* Spiel intern 0 HSD, 1 PRF, 2 RB (FUN_0011FC60 rechnet +1 fuer den Server) */
}

int lbr_vt_faction(int vt)
{
    /* Index = VT-Typ 0..31 (H HSD, P PRF, R RB, - keiner), Quelle: Shop-Katalog sbcampaign base_0100_data.sql (W958) */
    static const char k[] = "HHHH-PPPHHPPPHPP---HHHHRHRRR-RRP";
    if (vt < 0 || vt >= (int)(sizeof k - 1)) return 0;
    return k[vt] == 'H' ? 1 : k[vt] == 'P' ? 2 : k[vt] == 'R' ? 3 : 0;
}

int lbr_valid(const lbr_roster *r)
{
    int i;
    if (!r || r->n < 0 || r->n > LBR_MAX || !fac_ok(r->fac[0], r->fac[1]) || r->fac_lab > 1 || (r->fac_lab && !r->fac[0]))
        return 0;
    for (i = 0; i < r->n; i++)
        if (!bot_ok(&r->b[i])) return 0;
    return 1;
}

uint32_t lbr_hash(const lbr_roster *r)
{
    u32 h = 2166136261u;
    int i;
    uint8_t v[4];
    if (!r || r->n <= 0) return 0;
    h = (h ^ (u32)r->n) * 16777619u;
    wr32(v, r->seed);
    for (i = 0; i < 4; i++) h = (h ^ v[i]) * 16777619u;
    for (i = 0; i < r->n && i < LBR_MAX; i++) {
        h = (h ^ bot_byte(&r->b[i])) * 16777619u;
        if (r->b[i].vt == LBR_VT_SINGLE) h = (h ^ bot_ext(&r->b[i])) * 16777619u; /* W705 */
        if (r->b[i].fine) h = (h ^ (0x80u | r->b[i].fine)) * 16777619u;           /* W738: ohne Feinstaerke wie vorher */
    }
    if (fac_byte(r)) h = (h ^ (0x100u | fac_byte(r))) * 16777619u; /* W863: ohne Fraktion wie vorher */
    return h ? h : 1u;
}

int lbr_equal(const lbr_roster *a, const lbr_roster *b)
{
    int i;
    if (a->n != b->n) return 0;
    if (a->n == 0) return 1; /* ohne Bots spielt der Seed keine Rolle */
    if (a->seed != b->seed || fac_byte(a) != fac_byte(b)) return 0; /* W863 */
    for (i = 0; i < a->n; i++)
        if (bot_byte(&a->b[i]) != bot_byte(&b->b[i]) || bot_ext(&a->b[i]) != bot_ext(&b->b[i]) || a->b[i].fine != b->b[i].fine)
            return 0;
    return 1;
}

int lbr_host_side(const int occ[10], int own) { return occ && occ[0] >= 0 ? (occ[0] & 1) : own; }

int lbr_assign(const lbr_roster *r, const int occ[10], int pside, int br, int out_slot[LBR_MAX], int out_side[LBR_MAX])
{
    int per_side[2] = {0, 0}, i, e, n = 0, slot = 0;
    pside &= 1;
    for (i = 0; i < 10; i++)
        if (occ[i] >= 0) per_side[occ[i] & 1]++;
    for (e = 0; e < LBR_MAX; e++) {
        out_slot[e] = -1;
        out_side[e] = -1;
    }
    if (!r || r->n <= 0 || r->n > LBR_MAX) return 0;
    for (e = 0; e < r->n; e++) {
        int side = br ? ((n & 1) ? pside : 1 - pside) : (r->b[e].side == LBR_SIDE_ENEMY ? 1 - pside : pside);
        if (!br && per_side[side] >= LBR_SIDE_CAP) continue; /* Seite voll */
        while (slot < 10 && occ[slot] >= 0) slot++;        /* Mensch */
        if (slot >= 10) break;
        out_slot[e] = slot++;
        out_side[e] = side;
        per_side[side]++;
        n++;
    }
    return n;
}

int lbr_count_side(const lbr_roster *r, int side)
{
    int i, c = 0;
    for (i = 0; r && i < r->n; i++) c += r->b[i].side == side;
    return c;
}

/* ---------------------------------------------------------------- W836 KAMP-K30: Bot-Sitzungen, Auffuellen (rein) */
int lbr_session_ok(int mode_byte, int live)
{
    if (mode_byte == LBR_MODE_SYSLINK) return 1;
    return live && (mode_byte == LBR_MODE_CAMPAIGN || mode_byte == LBR_MODE_LIVEFREE);
}

int lbr_fac_session(int mode_byte, int live)
{
    if (!live) return LBR_FS_OFF;
    return mode_byte == LBR_MODE_CAMPAIGN ? LBR_FS_CAMPAIGN : mode_byte == LBR_MODE_LIVEFREE ? LBR_FS_LIVEFREE : LBR_FS_OFF;
}

int lbr_fac_text(const char *s, int *ally, int *enemy)
{
    int a, e;
    if (!s || !s[0] || !s[1] || s[2]) return 0;
    a = s[0] - '0';
    e = s[1] - '0';
    if (a < 1 || a > LBR_FAC_MAX || e < 1 || e > LBR_FAC_MAX || a == e) return 0;
    if (ally) *ally = a;
    if (enemy) *enemy = e;
    return 1;
}

/* W864 LOC-ONLINE-BOTS */
int lbr_session_kind(int mode_byte, int live)
{
    if (!lbr_session_ok(mode_byte, live)) return LBR_SESS_NONE;
    if (mode_byte == LBR_MODE_SYSLINK) return LBR_SESS_SYSLINK;
    return mode_byte == LBR_MODE_LIVEFREE ? LBR_SESS_LIVEFREE : LBR_SESS_CAMPAIGN;
}

int lbr_manual_ok(int kind, int fill_min)
{
    return (kind == LBR_SESS_SYSLINK || kind == LBR_SESS_LIVEFREE) && fill_min <= 0;
}

int lbr_hostmig_take(int live, int kind)
{
    return !live || kind == LBR_SESS_LIVEFREE;
}

int lbr_fill_min(int cfg, int mode_byte, int live)
{
    if (!lbr_session_ok(mode_byte, live) || cfg == 0 || cfg < -1 || cfg > LBR_SIDE_CAP) return 0;
    if (cfg > 0) return cfg; /* Labor: in jeder Bot-Sitzung */
    return mode_byte == LBR_MODE_CAMPAIGN ? LBR_CAMP_MIN_SIDE : 0;
}

int lbr_fill_target(int hum_ally, int hum_enemy, int min_side)
{
    int t = min_side;
    if (min_side < 1 || min_side > LBR_SIDE_CAP || hum_ally < 0 || hum_enemy < 0 || hum_ally > 10 || hum_enemy > 10) return -1;
    if (hum_ally > t) t = hum_ally;
    if (hum_enemy > t) t = hum_enemy;
    return t > LBR_SIDE_CAP ? LBR_SIDE_CAP : t;
}

int lbr_camp_fill(lbr_roster *r, int hum_ally, int hum_enemy, int min_side)
{
    int t = lbr_fill_target(hum_ally, hum_enemy, min_side), s, changes = 0;
    if (!r || t < 0 || !lbr_valid(r)) return -1;
    for (s = 0; s < 2; s++) {
        int side = s ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY, hum = s ? hum_ally : hum_enemy;
        int want = t - hum, i;
        if (want < 0) want = 0;
        /* zu viele: die letzten Bots dieser Seite gehen (ein beitretender Mensch ersetzt einen Bot seiner Seite) */
        for (i = r->n - 1; i >= 0 && lbr_count_side(r, side) > want; i--)
            if (r->b[i].side == side && lbr_remove(r, i)) changes++;
    }
    for (s = 0; s < 2; s++) {
        int side = s ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY, hum = s ? hum_ally : hum_enemy;
        int want = t - hum;
        /* zu wenige: Rueckfall "Veteran, Gen 1" anhaengen (der Bot-Plan K31 ersetzt die Eintraege danach) */
        while (lbr_count_side(r, side) < want && lbr_add(r, side, LBR_VT_GEN1, LBR_SK_VETERAN)) changes++;
    }
    return changes;
}

void lbr_from_counts(lbr_roster *r, int enemies, int allies, int skill, uint32_t seed)
{
    int i;
    lbr_clear(r, seed);
    if (skill < 0) skill = 0;
    if (skill > LBR_SK_N - 1) skill = LBR_SK_N - 1;
    for (i = 0; i < enemies; i++) lbr_add(r, LBR_SIDE_ENEMY, LBR_VT_RANDOM, skill);
    for (i = 0; i < allies; i++) lbr_add(r, LBR_SIDE_ALLY, LBR_VT_RANDOM, skill);
}

int lbr_parse_text(const char *s, lbr_roster *r, uint32_t seed)
{
    lbr_roster t;
    lbr_clear(&t, seed);
    if (!s || !r) return 0;
    while (*s == ' ') s++;
    while (*s) {
        int side, sk, vt;
        if (s[0] == 'e' || s[0] == 'E') side = LBR_SIDE_ENEMY;
        else if (s[0] == 'a' || s[0] == 'A') side = LBR_SIDE_ALLY;
        else return 0;
        if (s[1] < '0' || s[1] > '0' + LBR_SK_N - 1) return 0;
        sk = s[1] - '0';
        if (s[2] == 'v' || s[2] == 'V') { /* W705: Einzel-VT "v<NN><p>" */
            if (s[3] < '0' || s[3] > '9' || s[4] < '0' || s[4] > '9' || s[5] < '0' || s[5] > '2') return 0;
            if (!lbr_add_single(&t, side, (s[3] - '0') * 10 + (s[4] - '0'), s[5] - '0', sk)) return 0;
            s += 6;
        } else {
            if (s[2] == 'r' || s[2] == 'R') vt = LBR_VT_RANDOM;
            else if (s[2] >= '1' && s[2] <= '3') vt = s[2] - '0';
            else return 0;
            if (!lbr_add(&t, side, vt, sk)) return 0;
            s += 3;
        }
        if (*s == '+') { /* W738: Feinstaerke "+N" bzw. "+NN" (1..99, ueber Godlike nicht) */
            int fn = 0, nd = 0;
            for (s++; nd < 2 && *s >= '0' && *s <= '9'; s++, nd++) fn = fn * 10 + (*s - '0');
            if (!nd || (*s >= '0' && *s <= '9') || !fn || !lbr_set_power(&t.b[t.n - 1], sk * 100 + fn))
                return 0;
        }
        while (*s == ' ') s++;
        if (*s == ',') {
            s++;
            while (*s == ' ') s++;
            if (!*s) return 0;
        } else if (*s) {
            return 0;
        }
    }
    *r = t;
    return 1;
}

int lbr_build_text(const lbr_roster *r, char *out, int cap)
{
    int i, k = 0, need = 1;
    for (i = 0; r && i < r->n && i < LBR_MAX; i++) /* W738: Laenge vorab (Eintrag 3 bzw. 6 Zeichen, "+NN", Komma) */
        need += (i ? 1 : 0) + (r->b[i].vt == LBR_VT_SINGLE ? 6 : 3) + (r->b[i].fine ? (r->b[i].fine >= 10 ? 3 : 2) : 0);
    if (!out || cap < 1 || !lbr_valid(r) || cap < need) {
        if (out && cap > 0) out[0] = 0;
        return 0;
    }
    for (i = 0; i < r->n; i++) {
        if (i) out[k++] = ',';
        out[k++] = r->b[i].side == LBR_SIDE_ALLY ? 'a' : 'e';
        out[k++] = (char)('0' + r->b[i].skill);
        if (r->b[i].vt == LBR_VT_SINGLE) { /* W705 */
            out[k++] = 'v';
            out[k++] = (char)('0' + r->b[i].vtype / 10);
            out[k++] = (char)('0' + r->b[i].vtype % 10);
            out[k++] = (char)('0' + r->b[i].preset);
        } else {
            out[k++] = r->b[i].vt == LBR_VT_RANDOM ? 'r' : (char)('0' + r->b[i].vt);
        }
        if (r->b[i].fine) { /* W738 */
            out[k++] = '+';
            if (r->b[i].fine >= 10) out[k++] = (char)('0' + r->b[i].fine / 10);
            out[k++] = (char)('0' + r->b[i].fine % 10);
        }
    }
    out[k] = 0;
    return 1;
}

void lbr_init(lbr_t *t, uint32_t nonce)
{
    memset(t, 0, sizeof *t);
    t->nonce = nonce ? nonce : 0xB07u;
}

int lbr_build(uint8_t *b, int cap, uint32_t nonce, unsigned flags, const lbr_roster *r)
{
    int i, v2, v3, len;
    if (!b || !nonce || !lbr_valid(r)) return 0;
    v3 = has_fine(r);             /* W738: v3 nur mit Feinstaerke */
    v2 = v3 || has_single(r);     /* W705: v2 nur mit Einzel-VT */
    len = v3 ? LBR_PKT_LEN3 : v2 ? LBR_PKT_LEN2 : LBR_PKT_LEN;
    if (cap < len) return 0;
    memset(b, 0, len);
    memcpy(b, "SBBT", 4);
    b[4] = (uint8_t)(v3 ? 3 : v2 ? 2 : 1);
    b[5] = (uint8_t)r->n;
    b[6] = (uint8_t)(flags & (LBR_FL_MISSION | LBR_FL_READY));
    wr32(b + 8, nonce);
    wr32(b + 12, r->n ? r->seed : 0u);
    b[25] = fac_byte(r); /* W863 */
    for (i = 0; i < r->n; i++) {
        b[16 + i] = bot_byte(&r->b[i]);
        if (v2) b[LBR_PKT_LEN + i] = bot_ext(&r->b[i]);
        if (v3) b[LBR_PKT_LEN2 + i] = r->b[i].fine;
    }
    return len;
}

int lbr_parse(const uint8_t *b, int len, lbr_pkt *o)
{
    int i, n, v2, v3 = 0;
    lbr_pkt k;
    if (!b || memcmp(b, "SBBT", 4) != 0) return 0;
    if (len == LBR_PKT_LEN && b[4] == 1) v2 = 0;
    else if (len == LBR_PKT_LEN2 && b[4] == 2) v2 = 1; /* W705 */
    else if (len == LBR_PKT_LEN3 && b[4] == 3) v2 = v3 = 1; /* W738 */
    else return 0;
    n = b[5];
    if (n > LBR_MAX || (b[6] & ~(LBR_FL_MISSION | LBR_FL_READY)) || b[7] || !rd32(b + 8) || b[26] || b[27]) return 0;
    if (!n && rd32(b + 12)) return 0; /* ohne Bots kein Seed */
    /* W863: Fraktion je Seite - nur mit Bots, Bits 5-7 0, Paar gueltig (beide 0 oder beide 1..3 und verschieden),
     * Labor-Kennung b4 nur mit Fraktion */
    if ((b[25] & 0xE0u) || (!n && b[25]) || !fac_ok(b[25] & 3u, (b[25] >> 2) & 3u) || ((b[25] & LBR_FAC_LAB_BIT) && !(b[25] & 3u)))
        return 0;
    memset(&k, 0, sizeof k);
    k.r.fac[LBR_SIDE_ALLY] = (uint8_t)(b[25] & 3u);
    k.r.fac[LBR_SIDE_ENEMY] = (uint8_t)((b[25] >> 2) & 3u);
    k.r.fac_lab = (uint8_t)((b[25] & LBR_FAC_LAB_BIT) ? 1u : 0u);
    for (i = 0; i < LBR_MAX; i++) {
        uint8_t v = b[16 + i], e = v2 ? b[LBR_PKT_LEN + i] : 0u, fn = v3 ? b[LBR_PKT_LEN2 + i] : 0u;
        if (i >= n) {
            if (v || e || fn) return 0; /* ungenutzte Eintraege 0 */
            continue;
        }
        k.r.b[i].fine = fn; /* W738: geprueft in bot_ok (<= 99, Godlike 0) */
        if (v & (v2 ? 0xC0u : 0xE0u)) return 0;
        k.r.b[i].side = (uint8_t)(v & 1u);
        k.r.b[i].vt = (uint8_t)((v >> 1) & 3u);
        k.r.b[i].skill = (uint8_t)((v >> 3) & 3u);
        if (v & 0x20u) { /* W705: Einzel-VT - VT-Wahl-Bits 0, Typ/Preset aus dem Zusatzbyte */
            if (k.r.b[i].vt != 0 || (e & 0x80u)) return 0;
            k.r.b[i].vt = LBR_VT_SINGLE;
            k.r.b[i].vtype = (uint8_t)(e & 0x1Fu);
            k.r.b[i].preset = (uint8_t)((e >> 5) & 3u);
        } else if (e) {
            return 0; /* Zusatzbyte nur fuer Einzel-VT */
        }
        if (!bot_ok(&k.r.b[i])) return 0; /* Staerke 3, Typ nicht spielbar, Preset ausserhalb ungueltig */
    }
    k.r.n = n;
    if (v3 && !has_fine(&k.r)) return 0; /* W738: v3 nur mit Feinstaerke (kanonische Form, wie lbr_build) */
    k.r.seed = rd32(b + 12);
    k.in_mission = (b[6] & LBR_FL_MISSION) ? 1 : 0;
    k.ready = (b[6] & LBR_FL_READY) ? 1 : 0;
    k.nonce = rd32(b + 8);
    if (o) *o = k;
    return 1;
}

int lbr_fresh(const lbr_peer *P, uint32_t now) { return P && P->used && (u32)(now - P->last_ms) <= LBR_FRESH_MS; }

int lbr_rx(lbr_t *t, uint32_t now, uint32_t ip, const uint8_t *b, int len)
{
    lbr_pkt k;
    int i, slot = -1;
    lbr_peer *P;
    if (!t) return 0;
    if (!lbr_parse(b, len, &k) || !ip) { /* Pass 1: alles pruefen */
        t->rx_bad++;
        return -1;
    }
    if (k.nonce == t->nonce) {
        t->rx_self++;
        return 0;
    }
    for (i = 0; i < LBR_MAXPEER; i++) { /* Bindung: eine Adresse = ein Eintrag; fremde Kennung einer frischen Adresse */
        if (!t->p[i].used) continue;
        if (t->p[i].ip == ip) slot = i;
        else if (t->p[i].nonce == k.nonce && lbr_fresh(&t->p[i], now)) {
            t->rx_bad++;
            return -1;
        }
    }
    if (slot < 0) {
        for (i = 0; i < LBR_MAXPEER; i++)
            if (!t->p[i].used || !lbr_fresh(&t->p[i], now)) { slot = i; break; }
        if (slot < 0) {
            t->rx_full++;
            return -1;
        }
        memset(&t->p[slot], 0, sizeof t->p[slot]);
    }
    P = &t->p[slot];
    if (!P->used || P->nonce != k.nonce) { /* neu bzw. Neustart des Mitspielers */
        memset(P, 0, sizeof *P);
        P->first_ms = now;
    }
    P->used = 1; /* Pass 2: uebernehmen */
    P->ip = ip;
    P->nonce = k.nonce;
    P->last_ms = now;
    P->in_mission = k.in_mission;
    P->ready = k.ready;
    if (k.in_mission) P->mis_seen = 1;
    P->r = k.r;
    t->rx_ok++;
    return 1;
}

const lbr_peer *lbr_find(const lbr_t *t, uint32_t ip)
{
    int i;
    if (!t || !ip) return NULL;
    for (i = 0; i < LBR_MAXPEER; i++)
        if (t->p[i].used && t->p[i].ip == ip) return &t->p[i];
    return NULL;
}

void lbr_decide(const lbr_t *t, int role, uint32_t host_ip, const lbr_roster *local, lbr_roster *out, int *src)
{
    int s;
    if (role == LBR_ROLE_JOIN) {
        const lbr_peer *P = lbr_find(t, host_ip);
        if (P) {
            *out = P->r;
            s = LBR_SRC_HOST;
        } else { /* Host ohne Bot-Kern (bzw. noch kein SBBT): keine Bots */
            lbr_clear(out, 0);
            s = LBR_SRC_HOST_NONE;
        }
    } else {
        if (local && lbr_valid(local)) *out = *local;
        else lbr_clear(out, 0);
        s = role == LBR_ROLE_HOST ? LBR_SRC_HOST_SELF : LBR_SRC_LOCAL;
    }
    if (src) *src = s;
}

int lbr_admit(const lbr_t *t, uint32_t ip, const lbr_roster *host_roster, uint32_t now, uint32_t connected_ms)
{
    const lbr_peer *P;
    if (!host_roster || host_roster->n <= 0) return LBR_ADM_OK; /* ohne Bots spielen auch aeltere Clients gleich */
    P = lbr_find(t, ip);
    if (P) return P->ready ? LBR_ADM_OK : LBR_ADM_NOCORE;  /* kennt die Liste - kann er Bots auch rechnen? */
    return (u32)(now - connected_ms) < LBR_ADMIT_MS ? LBR_ADM_OK : LBR_ADM_OLD; /* Frist fuer das erste SBBT */
}

int lbr_mismatch(const lbr_peer *P, const lbr_roster *applied, uint32_t now)
{
    return lbr_fresh(P, now) && P->in_mission && applied && !lbr_equal(&P->r, applied);
}

void lbr_mission_reset(lbr_t *t)
{
    int i;
    if (!t) return;
    for (i = 0; i < LBR_MAXPEER; i++) t->p[i].mis_seen = t->p[i].in_mission;
}

int lbr_mission_absent(const lbr_peer *P, const lbr_roster *applied, uint32_t now, uint32_t applied_ms)
{
    return lbr_fresh(P, now) && !P->mis_seen && applied && applied->n > 0 && (u32)(now - applied_ms) >= LBR_MISSION_MS;
}

void lbr_decide_mode(const lbr_t *t, int role, uint32_t host_ip, const lbr_roster *local, int session, lbr_roster *out,
                     int *src)
{
    if (session) {
        lbr_decide(t, role, host_ip, local, out, src);
        return;
    }
    lbr_clear(out, 0);
    if (src) *src = LBR_SRC_NOSL;
}

const char *lbr_src_name(int src)
{
    static const char *const k[LBR_SRC_N] = {"lokal", "host", "host", "host-ohne", "keine-bot-sitzung"};
    return (src >= 0 && src < LBR_SRC_N) ? k[src] : "?";
}

const char *lbr_kind_name(int kind) /* W864 */
{
    static const char *const k[4] = {"keine", "system-link", "live-free-play", "kampagne"};
    return (kind >= 0 && kind < 4) ? k[kind] : "?";
}

/* ---------------------------------------------------------------- W668 Bot-Overlay: Bearbeitung (rein) */
void lbr_cycle(lbr_bot *b, int f, int dir)
{
    int d = dir < 0 ? -1 : 1;
    if (!b) return;
    switch (f) {
    case LBR_F_SIDE: b->side = (uint8_t)(b->side == LBR_SIDE_ENEMY ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY); break;
    case LBR_F_VT: /* LBR_VT_RANDOM, GEN1..GEN3; ein Einzel-VT steht hinter Gen 3 */
        b->vt = (uint8_t)(b->vt == LBR_VT_SINGLE ? (d > 0 ? LBR_VT_RANDOM : LBR_VT_GEN3) : (b->vt + 4 + d) % 4);
        b->vtype = b->preset = 0;
        break;
    case LBR_F_SKILL: /* Rekrut, Veteran, Ass, Godlike (W691); W738: Menue waehlt genau die Stufe */
        b->skill = (uint8_t)((b->skill + LBR_SK_N + d) % LBR_SK_N);
        b->fine = 0;
        break;
    case LBR_F_ONE: { /* W705: aus, VT 1..31 (Reihenfolge lbl_order_vt), umlaufend */
        int i = b->vt == LBR_VT_SINGLE ? lbl_order_index(b->vtype) : -1, j;
        if (i < 0 && b->vt >= LBR_VT_GEN1 && b->vt <= LBR_VT_GEN3) { /* Einstieg bei der gewaehlten Generation */
            for (j = 0; j < LBL_NPLAY; j++)
                if (lbl_vt_gen(lbl_order_vt(j)) == b->vt) break;
            if (d > 0) i = j - 1;
            else { while (j < LBL_NPLAY && lbl_vt_gen(lbl_order_vt(j)) == b->vt) j++; i = j; }
        }
        i = ((i + 1 + d) % (LBL_NPLAY + 1) + (LBL_NPLAY + 1)) % (LBL_NPLAY + 1) - 1; /* -1 = aus */
        if (i < 0) {
            b->vt = LBR_VT_RANDOM;
            b->vtype = 0;
        } else {
            b->vt = LBR_VT_SINGLE;
            b->vtype = (uint8_t)lbl_order_vt(i);
        }
        b->preset = 0;
        break;
    }
    case LBR_F_PRESET:
        if (b->vt == LBR_VT_SINGLE && lbl_npresets(b->vtype) > 0)
            b->preset = (uint8_t)((b->preset + lbl_npresets(b->vtype) + d) % lbl_npresets(b->vtype));
        break;
    default: break;
    }
}

int lbr_add_default(lbr_roster *r)
{
    int ne, na, sk = LBR_SK_VETERAN;
    if (!r || r->n >= LBR_MAX) return 0;
    ne = lbr_count_side(r, LBR_SIDE_ENEMY);
    na = lbr_count_side(r, LBR_SIDE_ALLY);
    if (r->n > 0) sk = r->b[r->n - 1].skill;
    return lbr_add(r, ne <= na + 1 ? LBR_SIDE_ENEMY : LBR_SIDE_ALLY, LBR_VT_RANDOM, sk); /* W705: neu = zufaellig */
}

/* W715 BOT-OVERLAY-UX: freie Plaetze, kluges Hinzufuegen, Auffuellen (Regeln wie lbr_assign: je Seite hoechstens
 * LBR_SIDE_CAP VTs inkl. Menschen, Battle Royal alle 10 Plaetze ohne Seiten; hum_ally = Menschen auf der Seite des Hosts,
 * hum_enemy = auf der Gegenseite). */
int lbr_free(const lbr_roster *r, int hum_ally, int hum_enemy, int br, int side)
{
    int f, n = r ? r->n : 0, h = (hum_ally > 0 ? hum_ally : 0) + (hum_enemy > 0 ? hum_enemy : 0);
    if (n >= LBR_MAX) return 0;
    if (br) f = 10 - h - n;
    else if (side == LBR_SIDE_ALLY) f = LBR_SIDE_CAP - hum_ally - lbr_count_side(r, LBR_SIDE_ALLY);
    else f = LBR_SIDE_CAP - hum_enemy - lbr_count_side(r, LBR_SIDE_ENEMY);
    if (f > LBR_MAX - n) f = LBR_MAX - n;
    return f > 0 ? f : 0;
}

int lbr_add_smart(lbr_roster *r, int hum_ally, int hum_enemy, int br, int skill)
{
    int fe, fa, side;
    if (!r || skill < 0 || skill >= LBR_SK_N) return -1;
    fe = lbr_free(r, hum_ally, hum_enemy, br, LBR_SIDE_ENEMY);
    fa = br ? 0 : lbr_free(r, hum_ally, hum_enemy, br, LBR_SIDE_ALLY);
    if (fe <= 0 && fa <= 0) return -1;
    if (br || fa <= 0) side = LBR_SIDE_ENEMY;
    else if (fe <= 0) side = LBR_SIDE_ALLY;
    else /* Seite mit weniger VTs (Menschen + Bots); Gleichstand: Gegner */
        side = hum_ally + lbr_count_side(r, LBR_SIDE_ALLY) < hum_enemy + lbr_count_side(r, LBR_SIDE_ENEMY) ? LBR_SIDE_ALLY
                                                                                                          : LBR_SIDE_ENEMY;
    return lbr_add(r, side, LBR_VT_RANDOM, skill) ? r->n - 1 : -1;
}

int lbr_fill(lbr_roster *r, int hum_ally, int hum_enemy, int br, int skill)
{
    int n0, guard = LBR_MAX;
    if (!r || skill < 0 || skill >= LBR_SK_N) return 0;
    n0 = r->n;
    while (guard-- > 0 && lbr_add_smart(r, hum_ally, hum_enemy, br, skill) >= 0) {}
    return r->n - n0;
}

const char *lbr_side_key(int side) { return side == LBR_SIDE_ALLY ? "ovl.bt_side_a" : "ovl.bt_side_e"; }

const char *lbr_vt_key(int vt)
{
    static const char *const k[LBR_VT_N] = { "ovl.bt_vt_r", "ovl.bt_vt_1", "ovl.bt_vt_2", "ovl.bt_vt_3", "ovl.bt_vt_s" };
    return k[vt >= 0 && vt < LBR_VT_N ? vt : 0];
}

const char *lbr_skill_key(int skill)
{
    static const char *const k[LBR_SK_N] = { "ovl.bt_sk_0", "ovl.bt_sk_1", "ovl.bt_sk_2", "ovl.bt_sk_3" };
    return k[skill >= 0 && skill < LBR_SK_N ? skill : 1];
}

/* ---------------------------------------------------------------- W705: Anzeige VT-Wahl / Bewaffnung */
void lbr_vt_label(const lbr_bot *b, const char *(*lt)(const char *), char *out, int cap)
{
    if (!out || cap < 1) return;
    out[0] = 0;
    if (!b || !lt) return;
    if (b->vt == LBR_VT_SINGLE && lbl_playable(b->vtype)) {
        char g[32];
        _snprintf_s(g, sizeof g, _TRUNCATE, "%s", lt(lbr_vt_key(lbl_vt_gen(b->vtype))));
        _snprintf_s(out, (size_t)cap, _TRUNCATE, "%s (%s)", lbl_vt_name(b->vtype), g);
        return;
    }
    _snprintf_s(out, (size_t)cap, _TRUNCATE, "%s", lt(lbr_vt_key(b->vt)));
}

void lbr_preset_label(const lbr_bot *b, const char *(*lt)(const char *), int with_weapons, char *out, int cap)
{
    const lbl_preset *ps;
    char w[96];
    if (!out || cap < 1) return;
    out[0] = 0;
    if (!b || !lt) return;
    ps = b->vt == LBR_VT_SINGLE ? lbl_preset_get(b->vtype, b->preset) : NULL;
    if (!ps) {
        _snprintf_s(out, (size_t)cap, _TRUNCATE, "%s", lt("ovl.bt_ld_auto"));
        return;
    }
    if (!with_weapons || !lbl_preset_text(b->vtype, b->preset, w, (int)sizeof w)) {
        _snprintf_s(out, (size_t)cap, _TRUNCATE, "%s", lt(lbl_preset_key(ps->kind)));
        return;
    }
    {
        char k[48];
        _snprintf_s(k, sizeof k, _TRUNCATE, "%s", lt(lbl_preset_key(ps->kind)));
        _snprintf_s(out, (size_t)cap, _TRUNCATE, "%s: %s", k, w);
    }
}
