/* loc_rule.c - W420 LOC-CLIPDUMP: Match-Regeln des Hosts, reiner Kern. Beschreibung in loc_rule.h.
 *
 * Paket "SBRU" (little endian, Laenge exakt 16):
 *   0 "SBRU"   4 ver = 1   5 Regelsatz (>= 1)   6 Spielerindex (0..9, 0xFF unbekannt)   7 Flags (b0 in der Mission)
 *   8 Kennung (!= 0, zufaellig je Prozess)   12 Host-Einstellung (Regel-Bits)   13 angewandte Regel (nur in der Mission,
 *   sonst 0)   14 u16 0
 * Regelsatz gleich dem eigenen: nur bekannte Bits. Neuerer Regelsatz: unbekannte Bits erlaubt (Aufrufer lehnt ab). */
#include "loc_rule.h"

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

void lru_init(lru_t *r, uint32_t nonce)
{
    memset(r, 0, sizeof *r);
    r->nonce = nonce ? nonce : 0x5EEDu;
}

int lru_build(uint8_t *b, int cap, uint32_t nonce, int pidx, unsigned pref, int in_mission, unsigned applied)
{
    if (!b || cap < LRU_PKT_LEN || !nonce) return 0;
    memset(b, 0, LRU_PKT_LEN);
    memcpy(b, "SBRU", 4);
    b[4] = 1;
    b[5] = LRU_RULESET;
    b[6] = (uint8_t)((pidx >= 0 && pidx < 10) ? pidx : 0xFF);
    b[7] = (uint8_t)(in_mission ? 1 : 0);
    wr32(b + 8, nonce);
    b[12] = (uint8_t)(pref & LRU_KNOWN);
    b[13] = (uint8_t)(in_mission ? (applied & LRU_KNOWN) : 0);
    return LRU_PKT_LEN;
}

int lru_parse(const uint8_t *b, int len, lru_pkt *o)
{
    unsigned known;
    if (!b || len != LRU_PKT_LEN || memcmp(b, "SBRU", 4) != 0 || b[4] != 1) return 0;
    if (b[5] < 1 || (b[6] >= 10 && b[6] != 0xFF) || (b[7] & ~1u) || !rd32(b + 8) || b[14] || b[15]) return 0;
    if (!(b[7] & 1u) && b[13]) return 0; /* angewandte Regel nur in der Mission */
    known = b[5] <= LRU_RULESET ? LRU_KNOWN : 0xFFu; /* neuerer Regelsatz: Bits unbekannt, aber zulaessig */
    if ((b[12] & ~known) || (b[13] & ~known)) return 0;
    if (o) {
        o->ver = b[4];
        o->ruleset = b[5];
        o->pidx = b[6] == 0xFF ? -1 : b[6];
        o->in_mission = b[7] & 1;
        o->nonce = rd32(b + 8);
        o->pref = b[12];
        o->applied = b[13];
    }
    return 1;
}

int lru_fresh(const lru_peer *P, uint32_t now) { return P && P->used && (u32)(now - P->last_ms) <= LRU_FRESH_MS; }

int lru_rx(lru_t *r, uint32_t now, uint32_t ip, const uint8_t *b, int len)
{
    lru_pkt k;
    int i, slot = -1;
    lru_peer *P;
    if (!r) return 0;
    if (!lru_parse(b, len, &k) || !ip) { /* Pass 1: alles pruefen */
        r->rx_bad++;
        return -1;
    }
    if (k.nonce == r->nonce) {
        r->rx_self++;
        return 0;
    }
    for (i = 0; i < LRU_MAXPEER; i++) { /* Bindung: eine Adresse = ein Eintrag; fremde Kennung einer frischen Adresse */
        if (!r->p[i].used) continue;
        if (r->p[i].ip == ip) slot = i;
        else if (r->p[i].nonce == k.nonce && lru_fresh(&r->p[i], now)) {
            r->rx_bad++;
            return -1;
        }
    }
    if (slot < 0) {
        for (i = 0; i < LRU_MAXPEER; i++)
            if (!r->p[i].used || !lru_fresh(&r->p[i], now)) { slot = i; break; }
        if (slot < 0) {
            r->rx_full++;
            return -1;
        }
        memset(&r->p[slot], 0, sizeof r->p[slot]);
    }
    P = &r->p[slot];
    if (!P->used || P->nonce != k.nonce) { /* neu bzw. Neustart des Mitspielers */
        memset(P, 0, sizeof *P);
        P->first_ms = now;
    }
    P->used = 1; /* Pass 2: uebernehmen */
    P->ip = ip;
    P->nonce = k.nonce;
    P->last_ms = now;
    P->ruleset = k.ruleset;
    P->pidx = k.pidx;
    P->in_mission = k.in_mission;
    P->pref = k.pref;
    P->applied = k.applied;
    r->rx_ok++;
    return 1;
}

const lru_peer *lru_find(const lru_t *r, uint32_t ip)
{
    int i;
    if (!r || !ip) return NULL;
    for (i = 0; i < LRU_MAXPEER; i++)
        if (r->p[i].used && r->p[i].ip == ip) return &r->p[i];
    return NULL;
}

unsigned lru_decide(const lru_t *r, int role, uint32_t host_ip, unsigned local_pref, int *src)
{
    const lru_peer *P;
    int s;
    unsigned v;
    if (role == LRU_ROLE_HOST) {
        s = LRU_SRC_HOST_SELF;
        v = local_pref & LRU_KNOWN;
    } else if (role == LRU_ROLE_JOIN) {
        P = lru_find(r, host_ip);
        if (!P) { /* Host ohne Regel-Feld (aelterer Client) = Original */
            s = LRU_SRC_HOST_OLD;
            v = 0;
        } else if (P->ruleset > LRU_RULESET && (P->pref & ~LRU_KNOWN)) {
            s = LRU_SRC_HOST_NEWER; /* unbekannte Regel aktiv: nicht nachbildbar -> ablehnen */
            v = 0;
        } else {
            s = LRU_SRC_HOST;
            v = P->pref & LRU_KNOWN;
        }
    } else {
        s = LRU_SRC_LOCAL;
        v = local_pref & LRU_KNOWN;
    }
    if (src) *src = s;
    return v;
}

int lru_admit(const lru_t *r, uint32_t ip, unsigned host_rule, uint32_t now, uint32_t connected_ms)
{
    if (!(host_rule & LRU_KNOWN)) return 1;  /* Original: auch aeltere Clients spielen gleich */
    if (lru_find(r, ip)) return 1;           /* kennt Regel-Feld, uebernimmt die Regel des Hosts */
    return (u32)(now - connected_ms) < LRU_ADMIT_MS; /* Frist fuer das erste SBRU, danach aelterer Client */
}

int lru_mismatch(const lru_peer *P, unsigned applied, uint32_t now)
{
    return lru_fresh(P, now) && P->in_mission && (P->applied & LRU_KNOWN) != (applied & LRU_KNOWN);
}

const char *lru_src_name(int src)
{
    static const char *const k[LRU_SRC_N] = {"lokal", "host", "host", "host-alt", "host-neuer"};
    return (src >= 0 && src < LRU_SRC_N) ? k[src] : "?";
}

int lru_phase_lobby(lru_phase *p, uint32_t host_mark, uint32_t join_mark, uint32_t left_mark)
{
    if (!p->frozen || (host_mark == p->host_mark && join_mark == p->join_mark && left_mark == p->left_mark)) return 0;
    p->frozen = 0;
    return 1;
}

int lru_phase_mission(lru_phase *p, int mission_ev, uint32_t host_mark, uint32_t join_mark, uint32_t left_mark)
{
    if (p->frozen || !mission_ev) return 0;
    p->frozen = 1;
    p->host_mark = host_mark;
    p->join_mark = join_mark;
    p->left_mark = left_mark;
    return 1;
}

int lru_ls_in_match(int ls)
{
    return ls >= LRU_LS_MATCH_FIRST && ls <= LRU_LS_MATCH_LAST;
}

uint32_t lru_leave_step(lru_leave *t, int ls)
{
    int im;
    if (ls < 0) return t->n; /* nicht lesbar: Stand halten */
    im = lru_ls_in_match(ls);
    if (t->in_match && !im) t->n++;
    t->in_match = im;
    return t->n;
}

int lru_mission_hint(uint32_t ts, uint32_t now, uint32_t since)
{
    if (!ts || (uint32_t)(now - ts) >= 3000u) return 0;
    return !since || (int32_t)(ts - since) > 0;
}

int lru_clamp_lobby(lru_clamp *c, int ls, uint32_t now, uint32_t host_mark, uint32_t join_mark)
{
    uint32_t left0 = c->lv.n, lm = lru_leave_step(&c->lv, ls);
    int why;
    if (lm != left0) c->left_at = now | 1u;
    why = !c->ph.frozen ? 0 : lm != c->ph.left_mark ? LRU_FREE_LEFT : host_mark != c->ph.host_mark ? LRU_FREE_OFFER
                                                                                                     : LRU_FREE_JOIN;
    return lru_phase_lobby(&c->ph, host_mark, join_mark, lm) ? why : 0;
}

int lru_clamp_mission(lru_clamp *c, const uint32_t *hint, int nh, uint32_t now, int offer, uint32_t host_mark,
                      uint32_t join_mark)
{
    int i, ev = 0;
    for (i = 0; i < nh && !ev && !offer; i++) ev = lru_mission_hint(hint[i], now, c->left_at);
    return lru_phase_mission(&c->ph, ev, host_mark, join_mark, c->lv.n);
}

const char *lru_free_name(int why)
{
    switch (why) {
    case LRU_FREE_OFFER: return "Host bietet ein Match an";
    case LRU_FREE_JOIN: return "neue Beitrittsanfrage";
    case LRU_FREE_LEFT: return "Spiel hat das Match verlassen";
    default: return "?";
    }
}

/* ------------------------------------------------------------------ W911 Lobby-Schluessel (SBMK) */
int lmk_key_ok(const uint8_t key[LMK_KEY_LEN])
{
    int i, any = 0;
    if (!key) return 0;
    for (i = 0; i < LMK_KEY_LEN; i++) any |= key[i];
    return any != 0;
}

int lmk_build(uint8_t *b, int cap, const uint8_t key[LMK_KEY_LEN])
{
    if (!b || cap < LMK_PKT_LEN || !lmk_key_ok(key)) return 0;
    memset(b, 0, LMK_PKT_LEN);
    memcpy(b, "SBMK", 4);
    b[4] = 1;
    memcpy(b + 8, key, LMK_KEY_LEN);
    return LMK_PKT_LEN;
}

int lmk_parse(const uint8_t *b, int len, uint8_t key[LMK_KEY_LEN])
{
    if (!b || len != LMK_PKT_LEN || memcmp(b, "SBMK", 4) != 0 || b[4] != 1 || b[5] || b[6] || b[7]) return 0;
    if (!lmk_key_ok(b + 8)) return 0;
    if (key) memcpy(key, b + 8, LMK_KEY_LEN);
    return 1;
}

int lmk_rx(lmk_t *t, uint32_t now, uint32_t ip, const uint8_t *b, int len)
{
    uint8_t k[LMK_KEY_LEN];
    int i, slot = -1;
    if (!t) return -1;
    if (!ip || !lmk_parse(b, len, k)) {
        t->rx_bad++;
        return -1;
    }
    for (i = 0; i < LRU_MAXPEER; i++)
        if (t->p[i].used && t->p[i].ip == ip) { slot = i; break; }
    if (slot < 0)
        for (i = 0; i < LRU_MAXPEER; i++)
            if (!t->p[i].used || (u32)(now - t->p[i].last_ms) > LMK_FRESH_MS) { slot = i; break; }
    if (slot < 0) {
        t->rx_full++;
        return -1;
    }
    t->p[slot].used = 1;
    t->p[slot].ip = ip;
    t->p[slot].last_ms = now;
    memcpy(t->p[slot].key, k, LMK_KEY_LEN);
    t->rx_ok++;
    return 1;
}

void lmk_mission_host(lmk_mission *m, const uint8_t rnd[LMK_KEY_LEN])
{
    if (!m || !rnd) return;
    memcpy(m->key, rnd, LMK_KEY_LEN);
    if (!lmk_key_ok(m->key) || (m->prev_ok && memcmp(m->key, m->prev, LMK_KEY_LEN) == 0)) m->key[0] ^= 1u;
    m->have = 1;
}

int lmk_mission_join(lmk_mission *m, const lmk_t *t, uint32_t now, uint32_t host_ip)
{
    int i;
    if (!m || !t || m->have || !host_ip) return 0;
    for (i = 0; i < LRU_MAXPEER; i++) {
        const lmk_peer *P = &t->p[i];
        if (!P->used || P->ip != host_ip || (u32)(now - P->last_ms) > LMK_FRESH_MS) continue;
        if (m->prev_ok && memcmp(P->key, m->prev, LMK_KEY_LEN) == 0) return 0; /* noch der Schluessel der vorigen Mission */
        memcpy(m->key, P->key, LMK_KEY_LEN);
        m->have = 1;
        return 1;
    }
    return 0;
}

void lmk_mission_end(lmk_mission *m, const lmk_t *t, uint32_t host_ip)
{
    int i;
    if (!m) return;
    if (m->have) {
        memcpy(m->prev, m->key, LMK_KEY_LEN);
        m->prev_ok = 1;
        m->have = 0;
        return;
    }
    /* W920 (Review KANN 1): in dieser Mission nichts uebernommen - den zuletzt gesehenen Schluessel der Host-Adresse als
     * "vorig" merken, sonst rutscht ein verspaetetes SBMK dieser Mission in die naechste. Alter egal: ein noch aelterer
     * Schluessel sperrt nur sich selbst. */
    if (!t || !host_ip) return;
    for (i = 0; i < LRU_MAXPEER; i++) {
        if (!t->p[i].used || t->p[i].ip != host_ip) continue;
        memcpy(m->prev, t->p[i].key, LMK_KEY_LEN);
        m->prev_ok = 1;
        return;
    }
}
