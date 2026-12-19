/* loc_campbots.c - W824 KAMP-K31: Bot-Plan vom Kampagnenserver auf die Bot-Liste des Hosts anwenden (loc_campbots.h).
 *
 * Ablauf (Host, Lobby einer Kampagnen-Sitzung mit der Paarung aus dem Spiel - W958; Labor: jede Bot-Sitzung mit
 * loc_camp_bots = "<Seite des Hosts><Gegenseite>", z. B. "12" = HSD gegen PRF):
 *  1. Lobby-Stand (Menschen je Seite mit gewaehltem VT, loc_bot_lobby_vts) + Bot-Plaetze je Seite aus der eigenen Liste
 *     -> bot_plan_req. Aendert sich der Stand, wird neu gefragt, sobald er 1 s ruhig ist (alle Menschen haben gewaehlt).
 *  2. Anfrage ueber den Erweiterungskanal der Kampagnen-Bruecke (loccamp_ext_submit). Antwort -> Plan streng pruefen
 *     (lce_plan_parse) -> Liste (lce_apply) -> loc_rule_bots_set_local: der Host verteilt sie wie jede Liste per SBBT, die
 *     Mitspieler uebernehmen sie vor dem Start (Lockstep: alle rechnen mit derselben Liste, Gegenprobe in der Mission).
 *  3. Keine Antwort in 3 s, Fehlerrahmen, alter Server (Status 3) oder kein Kampagnenkanal (Bruecke nicht bereit):
 *     Rueckfall "Veteran, Gen 1 der Seite" (lce_fallback), Kennzeichen fuer das Ergebnis (K32).
 *  W863: Die Anfrage geht in Rahmen-Version 2 (LCE_PLAN_VER); die Antwort traegt je Seite die Fraktion (streng =
 *     angefragte), die lce_apply in die Liste schreibt (Bots der Seite zeigen sie, loc_bot.c). Entscheidungen in der
 *     reinen Auswertung lce_psm_resp (Selbsttest). W938: der v1-Rueckfall fuer Server vor W852 ist entfernt.
 * Die Bot-KI bleibt unberuehrt: geaendert werden nur Eintraege der Liste (Einzel-VT, Stufe + Feinstaerke).
 *
 * Zug: die Anfrage traegt den aktuellen Zug des Kampagnenservers (side_counts, Cache hier, alle 60 s bzw. bei Bedarf
 * vor der Anfrage - innerhalb derselben 3 s). Ohne bekannten Zug: Rueckfall.
 * Karte: wie das Spiel sie in AddUserPoint meldet (Missionsnummer der Lobby, loc_bot_lobby_mission -> lce_map_of_mission,
 * 1..3; Training/unbekannt 0 = jede); eine andere Mission in der Lobby ist ein neuer Stand (neue Anfrage).
 * N5: Planlisten nur ueber loc_rule_bots_set_plan (abgelehnt, sobald das Spiel die Liste fuer den Start genommen hat).
 * Gemeldet wird nur, wenn die Mission wirklich mit der Liste des Plans laeuft (Vergleich mit der angewandten Liste).
 * K32 (Gefechtsende, nur Host): loc_campbots_mission_start merkt sich den angewandten Plan fuer genau diese Mission;
 * loc_campbots_result_tick holt den Schnappschuss vom Missionsende (loc_bot_end_take) und meldet bot_result. Abbruch,
 * eigener Abgang, Rauswurf/Verbindung (Code 7-10, lce_winner_of_code -1), Battle Royal oder kein Plan: keine Meldung. */
#include "loc_campbots.h"
#include "loc_campext.h"
#include "loc_camp_bridge.h"
#include "loc_bot.h"
#include "loc_rulenet.h"
#include "hcfg.h"
#include "hlog.h"

#include <windows.h>
#include <string.h>

#define LCB_STABLE_MS 1000u
#define LCB_COUNTS_EVERY_MS 60000u  /* side_counts im Hintergrund (Zug, K33-Anzeige); Server-Rate 0,2/s */
#define LCB_TURN_FRESH_MS 600000u   /* so alt darf der Zug fuer eine Anfrage sein (Zug dauert Tage, Server erlaubt 1 Nachlauf) */
#define LCB_RESULT_WAIT_MS 10000u
#define LCB_KEY_WAIT_MS 10000u /* W911: so lange auf die Bestaetigung warten */

enum { LCB_IDLE = 0, LCB_STABLE, LCB_TURN, LCB_ASKED, LCB_SET };

static struct {
    int st;
    lce_psm psm;       /* W863: Id der laufenden Anfrage */
    uint32_t key, t_key, t_req;
    lce_plan_req req;
    lce_plan plan;     /* angewandter Plan (plan_id 0 = Rueckfall) */
    lbr_roster ros;    /* N5: Liste dieses Plans (Vergleich mit der in der Mission angewandten Liste) */
    int have, fallback, mission;
} C;

/* W958: der Host steht in der Lobby einer Sitzung mit Plan-Quelle (Kampagne bzw. Labor-Schalter) - Zug im Hintergrund
 * frisch halten (vorher nur mit loc_camp_bots). Nur Regelkanal-Thread. */
static int s_plan_on;

/* side_counts-Cache (Regelkanal-Thread schreibt, Widget liest unter Sperre) */
static SRWLOCK s_klock = SRWLOCK_INIT;
static struct {
    int have, asked, failed;
    uint32_t t_got, t_try, req_id;
    lce_counts c;
} K;

/* K32: Plan der laufenden Mission und Ergebnis-Versand */
static struct {
    int armed, checked, sending;
    uint64_t plan_id;
    int fallback;
    lce_plan_req req;
    lbr_roster ros; /* N5: Liste des Plans; gemeldet wird nur, wenn die Mission mit genau dieser Liste laeuft */
    uint32_t t_send, req_id;
    lce_sess s0; /* W836 K32: Sitzung des Hosts beim Missionsstart (lce_sess_broken) */
} R;

/* W836 K32: Sitzung des Hosts. s_mig zaehlt Host-Wechsel (loc_campbots_host_changed, Spiel-Thread); Transport und Abrisse
 * traegt der Regelkanal-Thread ein (loc_campbots_session). s_seen = zuletzt im Regelkanal-Thread gesehener Stand. */
static volatile LONG s_mig;
static uintptr_t s_tun;
static uint32_t s_brk;
static lce_sess s_seen;
static int s_seen_ok;

/* W911/W920: Lobby-Schluessel der Mission (nur Regelkanal-Thread). camp = Spielmodus erlaubt einen Kampagnenkanal,
 * t_set = erster Takt mit diesem Schluessel (Frist fuer die Bruecke), rate = letzte Antwort war "rate_limited". */
static struct {
    int pending, busy, tries, rate, camp, waiting;
    int item; /* W924: 0 = Schluessel melden, 1 = item_roll am Missionsende (derselbe Kanalplatz LOCCAMP_EXT_KEY) */
    uint8_t key[LCE_KEY_LEN];
    uint32_t t_set, t_try, req_id, mis;
} M;
/* W920 Nachtrag 1: Zahl der Missionsstarts (loc_campbots_mission_start, Regelkanal-Thread); M.mis = Mission des Schluessels */
static volatile LONG s_key_mis;

/* W924 (K22): Serverentscheid zum Item-Drop der Mission s_item.mis (Regelkanal-Thread schreibt, Spiel-Thread liest in der
 * Abrechnung, loc_items.c). dec: 0 kein Treffer, 1 Treffer mit item. */
static SRWLOCK s_ilock = SRWLOCK_INIT;
static struct {
    int have, dec, item, tier;
    uint32_t mis;
} s_item;

/* W924 Nachtrag 5 (W932 M1): der Item-Wurf wird erst am Missionsende erfragt. Nach angenommenem Schluessel (Kampagne)
 * wartet er hier (nur Regelkanal-Thread); s_item_want = Mission + 1, fuer die noch eine Antwort kommen kann (die
 * Abrechnung wartet dann kurz), s_item_kick = Mission + 1, deren Abrechnung schon laeuft. */
static struct {
    int armed, seen0;
    uint8_t key[LCE_KEY_LEN];
    uint32_t mis;
} s_ik;
static volatile LONG s_item_want, s_item_kick;
#define LCB_MISSION_END 0x3068E0u /* u32 Missionsende gesetzt (FUN_00029C60), wie loc_bot.c */

static void lcb_item_set(uint32_t mis, int item, int tier)
{
    AcquireSRWLockExclusive(&s_ilock);
    s_item.have = 1;
    s_item.mis = mis;
    s_item.dec = item >= 0;
    s_item.item = item;
    s_item.tier = tier;
    ReleaseSRWLockExclusive(&s_ilock);
}

int loc_campbots_item(int *item, int *tier)
{
    int dec = -1;
    AcquireSRWLockShared(&s_ilock);
    if (s_item.have && s_item.mis == (uint32_t)InterlockedCompareExchange(&s_key_mis, 0, 0)) {
        dec = s_item.dec;
        if (item) *item = s_item.item;
        if (tier) *tier = s_item.tier;
    }
    ReleaseSRWLockShared(&s_ilock);
    return dec;
}

static void lcb_key_done(void)
{
    uint32_t id = M.req_id;
    if (M.item) InterlockedCompareExchange(&s_item_want, 0, (LONG)(M.mis + 1u)); /* Wurf entschieden oder aufgegeben */
    SecureZeroMemory(&M, sizeof M);
    M.req_id = id;
}

void loc_campbots_lobby_key(const uint8_t key[LCE_KEY_LEN], int camp)
{
    if (!key) return;
    if (M.busy) loccamp_ext_cancel(LOCCAMP_EXT_KEY);
    lcb_key_done();
    memcpy(M.key, key, LCE_KEY_LEN);
    M.camp = camp;
    M.mis = (uint32_t)s_key_mis;
    M.pending = 1;
}

/* W924 Nachtrag 5: nach angenommenem Schluessel (nur Kampagne) den Item-Wurf fuer das Missionsende vormerken. */
static void lcb_item_arm(void)
{
    if (!M.camp) return;
    memcpy(s_ik.key, M.key, LCE_KEY_LEN);
    s_ik.mis = M.mis;
    s_ik.armed = 1;
    s_ik.seen0 = 0;
    InterlockedExchange(&s_item_want, (LONG)(M.mis + 1u));
}

static void lcb_item_disarm(void)
{
    if (s_ik.armed) InterlockedCompareExchange(&s_item_want, 0, (LONG)(s_ik.mis + 1u));
    SecureZeroMemory(&s_ik, sizeof s_ik);
}

/* Missionsende erkannt (Flag nach 0 gesetzt) oder die Abrechnung wartet: Item-Phase auf dem Kanalplatz starten, sobald
 * er frei ist. Eine vorgemerkte Anfrage einer frueheren Mission verfaellt. */
static void lcb_item_end_tick(void)
{
    uint32_t cur = (uint32_t)InterlockedCompareExchange(&s_key_mis, 0, 0), flag;
    int kick;
    if (!s_ik.armed) return;
    if (s_ik.mis != cur) {
        lcb_item_disarm();
        return;
    }
    if (M.pending || M.busy) return; /* Kanalplatz belegt (Schluessel) */
    flag = *(volatile const uint32_t *)(uintptr_t)LCB_MISSION_END;
    kick = (uint32_t)InterlockedCompareExchange(&s_item_kick, 0, 0) == cur + 1u;
    if (!lce_item_end_go(s_ik.armed, &s_ik.seen0, flag, kick)) return;
    lcb_key_done();
    memcpy(M.key, s_ik.key, LCE_KEY_LEN);
    M.camp = 1;
    M.mis = s_ik.mis;
    M.item = 1;
    M.pending = 1;
    SecureZeroMemory(&s_ik, sizeof s_ik);
    HLOG_I("LOCITEM: Missionsende%s - Item-Wurf wird beim Kampagnenserver erfragt", kick ? " (Abrechnung wartet)" : "");
}

int loc_campbots_item_wait(uint32_t max_ms, int *item, int *tier, uint32_t *waited)
{
    LONG want = (LONG)((uint32_t)InterlockedCompareExchange(&s_key_mis, 0, 0) + 1u);
    uint32_t t0 = GetTickCount(), dt = 0;
    int dec = loc_campbots_item(item, tier);
    if (dec < 0 && InterlockedCompareExchange(&s_item_want, 0, 0) == want) {
        InterlockedExchange(&s_item_kick, want);
        while ((dt = GetTickCount() - t0) < max_ms) {
            Sleep(10);
            dec = loc_campbots_item(item, tier);
            if (dec >= 0 || InterlockedCompareExchange(&s_item_want, 0, 0) != want) break;
        }
        dt = GetTickCount() - t0;
    }
    if (waited) *waited = dt;
    return dec;
}

/* W920 Nachtrag 1: Schluessel einer frueheren Mission nie in einer spaeteren melden (lce_key_stale). */
static void lcb_key_drop_stale(void)
{
    if ((!M.pending && !M.busy) || !lce_key_stale(M.mis, (uint32_t)s_key_mis)) return;
    if (M.busy) loccamp_ext_cancel(LOCCAMP_EXT_KEY);
    if (M.item)
        HLOG_I("LOCITEM: neue Mission begonnen, Item-Wurf der vorigen Mission nicht mehr erfragt - verworfen");
    else
        HLOG_W("LOCKEY: neue Mission begonnen, Lobby-Schluessel der vorigen Mission nicht gemeldet (%s) - verworfen",
               M.busy ? "Meldung lief noch" : "Kampagnenbruecke nicht bereit bzw. Wartezeit");
    lcb_key_done();
}

/* W920 (Review SOLL 1/2): voruebergehende Fehler (rate_limited, unavailable, nicht erreichbar, Zeit) mit Backoff
 * wiederholen, endgueltige (malformed, unknown_type, refused) aufgeben; eine noch nicht bereite Bruecke abwarten (Frist
 * LCE_KEY_BRIDGE_MS), aufgeben nur ohne Kampagnenkanal. Entscheidungen rein in loc_campext.c (lce_key_*). */
static void lcb_key_tick(uint32_t now)
{
    if (!now) now = 1u;
    lcb_key_drop_stale();
    if (M.busy) {
        uint8_t resp[2 * LCE_FRAME_MAX];
        int len = 0, st = loccamp_ext_poll(LOCCAMP_EXT_KEY, resp, sizeof resp, &len);
        if (st == LCX_BUSY || st == LCX_QUEUED) {
            if (now - M.t_try <= LCB_KEY_WAIT_MS) return;
            loccamp_ext_cancel(LOCCAMP_EXT_KEY);
            st = LCX_FAIL;
        }
        M.busy = 0;
        M.rate = 0;
        if (st == LCX_DONE) {
            int t = 0, pl = 0;
            uint32_t id = 0;
            const uint8_t *p = NULL;
            /* Id 0 + Fehler: Ablehnung der ganzen Verbindung (Identitaet, Sperre) - gilt auch fuer diesen Versuch */
            if (lce_frame_parse(resp, len, &t, &id, &p, &pl) > 0 && (id == M.req_id || (t == LCE_T_ERROR && id == 0))) {
                int v = M.item ? lce_item_verdict(t, p, pl) : lce_key_verdict(t, p, pl);
                if (M.item) { /* W924: Antwort auf item_roll */
                    if (v == LCE_KV_DONE) {
                        int it = -1, tier = 0;
                        lce_item_resp_parse(p, pl, &it, &tier);
                        lcb_item_set(M.mis, it, tier);
                        if (it >= 0) HLOG_I("LOCITEM: Kampagnenserver: Item-Drop dieses Gefechts Item %d (Stufe %d) - gilt nur bei Sieg", it, tier);
                        else HLOG_I("LOCITEM: Kampagnenserver: kein Item-Drop in diesem Gefecht (Stufe %d)", tier);
                        lcb_key_done();
                        return;
                    }
                    if (v == LCE_KV_GIVEUP) {
                        HLOG_I("LOCITEM: Item-Wurf abgewiesen (%s) - kein Item-Drop in dieser Mission",
                               lce_error_name(lce_error_parse(p, pl)));
                        lcb_key_done();
                        return;
                    }
                    M.rate = v == LCE_KV_RATE;
                } else if (v == LCE_KV_DONE) {
                    if (lce_ack_parse(p, pl) == 1) HLOG_I("LOCKEY: Lobby-Schluessel angenommen, Server nutzt keine Schluessel");
                    else HLOG_I("LOCKEY: Lobby-Schluessel beim Kampagnenserver gemeldet (Versuch %d)", M.tries);
                    lcb_item_arm(); /* W924 Nachtrag 5: Wurf erst am Missionsende */
                    lcb_key_done();
                    return;
                } else if (v == LCE_KV_GIVEUP) {
                    HLOG_W("LOCKEY: Lobby-Schluessel abgewiesen (%s, endgueltig) - Ergebnis dieser Mission ohne Schluessel",
                           lce_error_name(lce_error_parse(p, pl)));
                    lcb_key_done();
                    return;
                }
                M.rate = v == LCE_KV_RATE;
                if (t == LCE_T_ERROR && M.tries < LCE_KEY_TRIES)
                    HLOG_I("LOCKEY: Server meldet %s (Versuch %d/%d) - neuer Versuch in %u s",
                           lce_error_name(lce_error_parse(p, pl)), M.tries, LCE_KEY_TRIES,
                           (unsigned)(lce_key_delay(M.tries, M.rate) / 1000u));
            }
        } else if (st == LCX_OLD) {
            HLOG_I("LOCKEY: Server ohne Erweiterungskanal - Lobby-Schluessel nicht gemeldet");
            lcb_key_done();
            return;
        }
        /* kaputt, nicht erreichbar, Zeit, voruebergehender Fehler: naechster Versuch */
    }
    if (!M.pending) return;
    if (!M.t_set) M.t_set = now;
    if (M.tries && now - M.t_try < lce_key_delay(M.tries, M.rate)) return;
    if (M.tries >= LCE_KEY_TRIES) {
        if (M.item)
            HLOG_W("LOCITEM: Item-Wurf nach %d Versuchen ohne Antwort - kein Item-Drop in dieser Mission", M.tries);
        else
            HLOG_W("LOCKEY: Lobby-Schluessel nach %d Versuchen nicht gemeldet (Kampagnenkanal) - Ergebnis dieser Mission ohne "
                   "Schluessel", M.tries);
        lcb_key_done();
        return;
    }
    {
        int bs = loccamp_bridge_state(), go = lce_key_bridge(bs, M.camp, now - M.t_set);
        if (go < 0) {
            if (bs != LOCCAMP_ST_OFF && M.camp)
                HLOG_W("LOCKEY: Kampagnenbruecke nach %u s nicht bereit - Lobby-Schluessel nicht gemeldet, Ergebnis dieser "
                       "Mission ohne Schluessel", (unsigned)((now - M.t_set) / 1000u));
            lcb_key_done(); /* sonst: kein Kampagnenkanal (System Link, Free Play, Kampagne aus) - nichts zu melden */
            return;
        }
        if (go == 0) {
            if (!M.waiting) HLOG_I("LOCKEY: Kampagnenbruecke noch nicht bereit - Lobby-Schluessel wartet (hoechstens %u s)",
                                   (unsigned)(LCE_KEY_BRIDGE_MS / 1000u));
            M.waiting = 1;
            return;
        }
    }
    {
        uint8_t pay[LCE_KEY_LEN], fr[LCE_FRAME_MAX];
        int pn = lce_key_build(M.key, pay, sizeof pay), fn;
        fn = pn > 0 ? lce_frame_build(M.item ? LCE_T_ITEM : LCE_T_KEY, ++M.req_id, pay, pn, fr, sizeof fr) : -1;
        SecureZeroMemory(pay, sizeof pay);
        M.tries++;
        M.t_try = now;
        M.rate = 0;
        if (fn > 0 && loccamp_ext_submit(LOCCAMP_EXT_KEY, fr, fn, 1)) M.busy = 1; /* sonst zaehlt der Versuch, Backoff */
        SecureZeroMemory(fr, sizeof fr);
    }
}

static void lcb_sess_now(lce_sess *o)
{
    o->mig = (uint32_t)InterlockedCompareExchange(&s_mig, 0, 0);
    o->brk = s_brk;
    o->tun = s_tun;
}

void loc_campbots_host_changed(void)
{
    InterlockedIncrement(&s_mig);
}

void loc_campbots_session(const void *tun, uint32_t breaks)
{
    s_tun = (uintptr_t)tun;
    s_brk = breaks;
}

static uint32_t lcb_fnv(const void *p, int n)
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t h = 2166136261u;
    int i;
    for (i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h | 1u;
}

/* Seiten aus dem Labor-Schalter: "12" -> 1, 2 (HSD/PRF/RB = 1/2/3, verschieden). 0 = aus/ungueltig. */
static int lcb_sides_lab(int *a, int *b)
{
    const char *s = g_cfg.loc_camp_bots;
    if (!s[0] || !s[1] || s[2]) return 0;
    *a = s[0] - '0';
    *b = s[1] - '0';
    return *a >= LCE_F_HSD && *a <= LCE_F_RB && *b >= LCE_F_HSD && *b <= LCE_F_RB && *a != *b;
}

/* W958 HOTFIX-CAMPBOTS: Paarung aus dem Spiel (Host einer Kampagnen-Sitzung). Sitzungsattribute 1/2 = Fraktion der
 * Spielseite 0/1 (u64, N = [0x361708]), eigener Pilot [0x72702C]: +0x3B eigene, +7 angezeigte Fraktion, +0x24 Spielseite.
 * Nur lesen (SEH); Bewertung rein in lce_pair_from_game (Selbsttest). */
#define LCB_N_PTR 0x361708u
#define LCB_N_ATTR0 0x6850u
#define LCB_N_ATTR1 0x6858u
#define LCB_PILOT_PTR 0x72702Cu
static int lcb_pair_game(int *ally, int *enemy)
{
    uint64_t a0 = 0, a1 = 0;
    int own = -1, shown = -1, side = -1, ok = 0;
    __try {
        uint32_t n = *(volatile const uint32_t *)(uintptr_t)LCB_N_PTR, p = *(volatile const uint32_t *)(uintptr_t)LCB_PILOT_PTR;
        if (n && p) {
            a0 = *(volatile const uint64_t *)(uintptr_t)(n + LCB_N_ATTR0);
            a1 = *(volatile const uint64_t *)(uintptr_t)(n + LCB_N_ATTR1);
            own = *(volatile const uint8_t *)(uintptr_t)(p + 0x3Bu);
            shown = *(volatile const uint8_t *)(uintptr_t)(p + 7u);
            side = *(volatile const uint8_t *)(uintptr_t)(p + 0x24u);
            ok = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
    }
    *ally = *enemy = 0;
    if (!ok) return LCE_PAIR_READ;
    return lce_pair_from_game(a0, a1, own, shown, side, ally, enemy);
}

/* Paarung fuer Plan und Auffuellen (Regelkanal-Thread). Quelle (lce_plan_source): in einer Kampagnen-Sitzung immer das
 * Spiel (Nachtrag 3: loc_camp_bots wird dort ignoriert, Log einmal), sonst der Labor-Schalter loc_camp_bots, sonst keine.
 * Log einmal je Wechsel von Quelle/Ergebnis. */
static struct { int src, why, a, e; } s_pair = {-1, -1, 0, 0};
static int s_lab_ignored;
int loc_campbots_pairing(int camp, int *ally, int *enemy)
{
    int a = 0, e = 0, src = lce_plan_source(g_cfg.loc_camp_bots[0] != 0, camp), why;
    if (camp && g_cfg.loc_camp_bots[0] && !s_lab_ignored) {
        s_lab_ignored = 1;
        HLOG_I("LOCCAMPEXT: loc_camp_bots in der Kampagne ignoriert (Labor-Schalter nur Free Play/System Link) - Paarung aus "
               "dem Spiel");
    }
    if (src == LCE_PSRC_LAB) why = lcb_sides_lab(&a, &e) ? LCE_PAIR_OK : LCE_PAIR_SAME;
    else if (src == LCE_PSRC_GAME) why = lcb_pair_game(&a, &e);
    else why = LCE_PAIR_SIDE;
    if (why != LCE_PAIR_OK) a = e = 0;
    if (src != s_pair.src || why != s_pair.why || a != s_pair.a || e != s_pair.e) {
        static const char *const k_f[4] = {"-", "HSD", "PRF", "RB"};
        s_pair.src = src;
        s_pair.why = why;
        s_pair.a = a;
        s_pair.e = e;
        if (src && why == LCE_PAIR_OK)
            HLOG_I("LOCCAMPEXT: Paarung aus %s: Seite des Hosts %s (%d), Gegenseite %s (%d)",
                   src == 1 ? "loc_camp_bots (Labor-Override)" : "dem Spiel (Sitzungsattribute)", k_f[a], a, k_f[e], e);
        else if (src == 1)
            HLOG_I("LOCCAMPEXT: loc_camp_bots ungueltig (zwei verschiedene Seiten 1-3, z. B. 12) - kein Bot-Plan");
        else if (src == 2)
            HLOG_I("LOCCAMPEXT: keine Paarung aus dem Spiel (%s) - kein Bot-Plan, kein Auffuellen", lce_pair_name(why));
    }
    if (ally) *ally = a;
    if (enemy) *enemy = e;
    return why == LCE_PAIR_OK;
}

/* Grund, warum kein Plan angefragt wird (Log einmal je Wechsel) */
static const char *s_why;
static void lcb_why(const char *why)
{
    if (why == s_why) return;
    s_why = why;
    if (why) HLOG_I("LOCCAMPEXT: kein Bot-Plan angefragt (%s)", why);
}

/* Lobby -> Anfrage. 0 = kein gueltiger Stand (nicht frisch, keine Bots, Regeln verletzt). */
static int lcb_build(lce_plan_req *r, const lbr_roster *ros, uint32_t account, int fa, int fb, int *mission)
{
    int rel[10], vt[10], me = -1, i;
    if (!loc_bot_lobby_vts(rel, vt, &me)) {
        lcb_why("Lobby-Stand fehlt (Lobby-Liste nicht gezeichnet)");
        return 0;
    }
    memset(r, 0, sizeof *r);
    *mission = loc_bot_lobby_mission();
    r->map = (uint8_t)lce_map_of_mission(*mission); /* wie AddUserPoint des Spiels (FUN_000F3140) */
    r->s[0].faction = (uint8_t)fa;
    r->s[1].faction = (uint8_t)fb;
    for (i = 0; i < 10; i++) {
        lce_side_req *q;
        if (rel[i] < 0) continue;
        q = &r->s[rel[i] == LBR_SIDE_ALLY ? 0 : 1];
        if (q->nh >= LCE_SIDE_CAP || vt[i] < 0 || vt[i] >= LCE_VT_TYPES) {
            lcb_why("Mensch ohne gueltigen VT bzw. Seite voll");
            return 0;
        }
        q->h[q->nh].account = i == me ? account : 0u; /* andere Menschen: Konto unbekannt (System Link) */
        q->h[q->nh].vt = (uint16_t)vt[i];
        q->nh++;
    }
    r->s[0].bot_slots = (uint8_t)lbr_count_side(ros, LBR_SIDE_ALLY);
    r->s[1].bot_slots = (uint8_t)lbr_count_side(ros, LBR_SIDE_ENEMY);
    for (i = 0; i < 2; i++) /* wie lbr_assign: mehr Bots als Plaetze bekommen keinen Platz */
        if (r->s[i].nh + r->s[i].bot_slots > LCE_SIDE_CAP) r->s[i].bot_slots = (uint8_t)(LCE_SIDE_CAP - r->s[i].nh);
    if (r->s[0].bot_slots + r->s[1].bot_slots <= 0 || !lce_plan_req_valid(r)) {
        lcb_why("keine Bot-Plaetze bzw. Lobby verletzt die Regeln");
        return 0;
    }
    lcb_why(NULL);
    return 1;
}

static void lcb_set(const lce_plan *pl, int fallback, const char *why)
{
    lbr_roster cur, nr;
    lce_plan fb;
    int how;
    loc_rule_bots_local(&cur);
    /* W958 Nachtrag 3: ein abgelehnter Server-Plan (VT fremder Fraktion, Jaralaccs, sonst ungueltig) geht in den Rueckfall
     * der Anfrage (lce_apply_plan, rein) - das Gefecht bekommt Bots der richtigen Seite und ein Bot-Ergebnis */
    how = lce_apply_plan(pl, &C.req, cur.seed, &nr, fallback ? NULL : &fb);
    if (!how) {
        HLOG_W("LOCCAMPEXT: Plan nicht anwendbar - Bot-Liste bleibt");
        C.st = LCB_SET;
        return;
    }
    if (how == LCE_AP_FALLBACK) {
        HLOG_W("LOCCAMPEXT: Plan %016llX nicht anwendbar (VT fremder Fraktion bzw. ungueltig) - Rueckfall",
               (unsigned long long)pl->plan_id);
        pl = &fb;
        fallback = 1;
        why = "Plan nicht anwendbar";
    }
    /* Bots ohne Platz (Seite voll) bleiben wie in der eigenen Liste aussen vor; der Plan deckt genau die Plaetze */
    if (!loc_rule_bots_set_plan(&nr)) {
        HLOG_W("LOCCAMPEXT: Bot-Liste nicht gesetzt (Mission startet bzw. laeuft, oder kein Host)");
        C.st = LCB_SET;
        return;
    }
    C.plan = *pl;
    C.ros = nr;
    C.have = 1;
    C.fallback = fallback;
    C.st = LCB_SET;
    if (fallback)
        HLOG_I("LOCCAMPEXT: Rueckfall Veteran, Gen 1 der Seite (%s): Seite 0 %u Bots, Seite 1 %u Bots (Karte %u aus Mission %d)",
               why, pl->s[0].n, pl->s[1].n, C.req.map, C.mission);
    else
        HLOG_I("LOCCAMPEXT: Plan %016llX (Tabelle %u) angewandt: Seite 0 %u Bots Staerke %u Fraktion %u, Seite 1 %u Bots "
               "Staerke %u Fraktion %u (0 = keine, Antwort v1)", (unsigned long long)pl->plan_id, pl->table_version,
               pl->s[0].n, pl->s[0].power, pl->s[0].faction, pl->s[1].n, pl->s[1].power, pl->s[1].faction);
}

/* W923 CAMP-ADMIN: Kampagne ohne Bot-Auffuellung (Fehler 6 des Kampagnenservers, Admin-Seite). s_nobots = in dieser Lobby
 * gilt "keine Bots": lrn_fill fuellt nicht auf (loc_campbots_nobots), die Liste bleibt leer; zurueck mit dem Ende der
 * Mission bzw. der Bot-Sitzung (loc_campbots_reset). s_nobots_seen = die letzte Plan-Antwort war "keine Bots": ein
 * spaeterer Rueckfallgrund (Zeit, Kanal, Ratenlimit) setzt dann ebenfalls keine Bots (lce_plan_outcome), bis wieder ein
 * Plan kommt. Beides nur Regelkanal-Thread; s_nobots liest lrn_fill im selben Thread (Interlocked fuer die Anzeige). */
static volatile LONG s_nobots;
static int s_nobots_seen;

int loc_campbots_nobots(void)
{
    return (int)InterlockedCompareExchange(&s_nobots, 0, 0);
}

static void lcb_nobots(const char *why)
{
    lbr_roster cur, nr;
    loc_rule_bots_local(&cur);
    lbr_clear(&nr, cur.seed);
    InterlockedExchange(&s_nobots, 1);
    s_nobots_seen = 1;
    C.have = 0; /* K32: ohne Bots kein Bot-Ergebnis (loc_campbots_mission_start) */
    C.st = LCB_SET;
    if (cur.n > 0 && !loc_rule_bots_set_plan(&nr)) {
        HLOG_W("LOCCAMPEXT: keine Bots (%s) - Liste nicht geleert (Mission startet bzw. laeuft, oder kein Host)", why);
        return;
    }
    HLOG_I("LOCCAMPEXT: Kampagne ohne Bot-Auffuellung (%s) - Gefecht ohne Bots, Liste leer (vorher %d Bots, Karte %u aus "
           "Mission %d)", why, cur.n, C.req.map, C.mission);
}

static void lcb_fallback(const char *why)
{
    lce_plan pl;
    if (lce_plan_outcome(-1, -1, s_nobots_seen) == LCE_OUT_NOBOTS) { /* W923: nach "keine Bots" nie Rueckfall-Bots */
        lcb_nobots(why);
        return;
    }
    lce_fallback(&C.req, &pl);
    lcb_set(&pl, 1, why);
}

/* side_counts holen/abholen. need = jetzt fragen (Zug fehlt fuer eine Plan-Anfrage). */
static void lcb_counts_tick(uint32_t now, int need)
{
    if (K.asked) {
        uint8_t resp[2 * LCE_FRAME_MAX];
        int len = 0, st = loccamp_ext_poll(LOCCAMP_EXT_COUNTS, resp, sizeof resp, &len);
        if (st == LCX_BUSY || st == LCX_QUEUED) return;
        K.asked = 0;
        if (st == LCX_DONE) {
            int t = 0, pl = 0;
            uint32_t id = 0;
            const uint8_t *p = NULL;
            lce_counts c;
            if (lce_frame_parse(resp, len, &t, &id, &p, &pl) > 0 && t == LCE_T_COUNTS_RESP && id == K.req_id &&
                lce_counts_parse(p, pl, &c)) {
                AcquireSRWLockExclusive(&s_klock);
                if (!K.have || c.turn != K.c.turn || c.round != K.c.round)
                    HLOG_I("LOCCAMPEXT: Kampagne Season %u Runde %u Zug %u (Seitenzahlen 15 min HSD %u PRF %u RB %u)", c.season,
                           c.round, c.turn, c.side[0].recent, c.side[1].recent, c.side[2].recent);
                K.c = c;
                K.have = 1;
                K.t_got = now;
                K.failed = 0;
                ReleaseSRWLockExclusive(&s_klock);
                return;
            }
        }
        if (!K.failed)
            HLOG_I("LOCCAMPEXT: Seitenzahlen nicht erhalten (%s)", st == LCX_OLD ? "Server ohne Erweiterungskanal"
                                                                   : st == LCX_DONE ? "Antwort ungueltig bzw. Fehlerrahmen"
                                                                                    : "Kampagnenkanal nicht erreichbar");
        K.failed = 1;
        return;
    }
    if (!need && K.t_try && now - K.t_try < LCB_COUNTS_EVERY_MS) return;
    if (need && K.t_try && now - K.t_try < 1000u) return; /* nicht im Takt der Lobby-Schleife wiederholen */
    {
        uint8_t fr[LCE_FRAME_MAX];
        int fn = lce_frame_build(LCE_T_COUNTS_REQ, ++K.req_id, NULL, 0, fr, sizeof fr);
        K.t_try = now ? now : 1u;
        if (fn > 0 && loccamp_ext_submit(LOCCAMP_EXT_COUNTS, fr, fn, 1)) K.asked = 1;
        else K.failed = 1; /* Bruecke nicht bereit (z. B. System Link ohne Xbox Live): wer den Zug braucht, faellt sofort zurueck */
    }
}

static volatile LONG s_kwant; /* GetTickCount der letzten Abfrage durch die Anzeige (K33) */

/* aktueller Zug, wenn frisch genug; 0 = unbekannt */
static uint16_t lcb_turn(uint32_t now)
{
    return K.have && now - K.t_got < LCB_TURN_FRESH_MS ? K.c.turn : 0u;
}

static void lcb_send_plan(uint32_t now)
{
    uint8_t pay[LCE_MAX_PAYLOAD], fr[LCE_FRAME_MAX];
    int pn, fn;
    C.req.turn = lcb_turn(now);
    pn = lce_plan_req_build(&C.req, pay, sizeof pay);
    C.psm.req_id++;
    fn = pn > 0 ? lce_frame_build_v(LCE_PLAN_VER, LCE_T_PLAN_REQ, C.psm.req_id, pay, pn, fr, sizeof fr) : -1;
    if (fn > 0 && loccamp_ext_submit(LOCCAMP_EXT_PLAN, fr, fn, 1)) {
        C.st = LCB_ASKED;
        HLOG_I("LOCCAMPEXT: Bot-Plan angefragt (Rahmen v%d, Zug %u, Karte %u aus Mission %d; Seite 0 Fraktion %u: %u Menschen "
               "+ %u Bots, Seite 1 Fraktion %u: %u + %u)", LCE_PLAN_VER, C.req.turn, C.req.map, C.mission, C.req.s[0].faction,
               C.req.s[0].nh, C.req.s[0].bot_slots, C.req.s[1].faction, C.req.s[1].nh, C.req.s[1].bot_slots);
    } else {
        lcb_fallback("kein Kampagnenkanal");
    }
}

void loc_campbots_reset(void)
{
    if (C.st == LCB_ASKED) loccamp_ext_cancel(LOCCAMP_EXT_PLAN);
    memset(&C, 0, sizeof C);
    s_why = NULL;
    s_plan_on = 0;
    s_pair.src = -1; /* W958: naechste Lobby meldet ihre Paarung wieder */
    InterlockedExchange(&s_nobots, 0); /* W923: naechstes Gefecht fragt neu (s_nobots_seen bleibt bis zum naechsten Plan) */
}

void loc_campbots_tick(int host, int lobby, int camp, uint32_t account, uint32_t now)
{
    lbr_roster ros;
    lce_plan_req r;
    uint32_t key;
    int mission = -1, fa = 0, fb = 0;
    /* W958: Plan-Quelle = Kampagnen-Sitzung (Paarung aus dem Spiel) oder Labor-Schalter loc_camp_bots (jede Bot-Sitzung) */
    int on = lce_plan_source(g_cfg.loc_camp_bots[0] != 0, camp) != LCE_PSRC_NONE;
    if (R.sending) return; /* K32: Ergebnis der letzten Mission belegt den Platz noch (hoechstens 10 s) */
    s_plan_on = on && host && lobby;
    if (!on || !host || !lobby) {
        if (C.st != LCB_IDLE && (!host || !on)) loc_campbots_reset();
        if (!lobby) InterlockedExchange(&s_nobots, 0); /* W923: ohne Bot-Sitzung kein "keine Bots" der Lobby */
        return;
    }
    if (!loc_campbots_pairing(camp, &fa, &fb)) { /* Grund steht im Log (loc_campbots_pairing, einmal je Wechsel) */
        if (C.st != LCB_IDLE) loc_campbots_reset();
        return;
    }
    loc_rule_bots_local(&ros);
    if (ros.n <= 0 || !lcb_build(&r, &ros, account, fa, fb, &mission)) return; /* Stand unvollstaendig: alten Plan behalten */
    { /* Stand = Lobby-Umriss wie der Plan-Schluessel des Servers (W835: Seiten, Menschen/Plaetze je Seite, Host + sein VT;
       * fremde VTs normalisiert er auf Gen 1) plus Karte. Ein VT-Wechsel eines Mitspielers aendert den Plan nicht und
       * kostet so keine Plan-Anfrage (Server: 1/30 s je Identitaet, Vorrat 3). */
        uint8_t tmp[LCE_MAX_PAYLOAD];
        lce_plan_req k = r;
        int n, s, i;
        for (s = 0; s < 2; s++)
            for (i = 0; i < k.s[s].nh; i++)
                if (!k.s[s].h[i].account) k.s[s].h[i].vt = 0;
        n = lce_plan_req_build(&k, tmp, sizeof tmp);
        key = lcb_fnv(tmp, n > 0 ? n : 0);
    }
    if (key != C.key) {
        if (C.st == LCB_ASKED) loccamp_ext_cancel(LOCCAMP_EXT_PLAN);
        C.key = key;
        C.t_key = now;
        C.req = r;
        C.mission = mission;
        C.st = LCB_STABLE;
        return;
    }
    if (C.st == LCB_STABLE && now - C.t_key >= LCB_STABLE_MS) {
        C.t_req = now; /* ab hier gelten die 3 s (Zug holen + Plan) */
        if (lcb_turn(now)) {
            lcb_send_plan(now);
        } else {
            C.st = LCB_TURN;
            lcb_counts_tick(now, 1);
        }
        return;
    }
    if (C.st == LCB_TURN) {
        if (lcb_turn(now)) lcb_send_plan(now);
        else if (K.failed && !K.asked) lcb_fallback("kein Kampagnenkanal bzw. Zug unbekannt");
        else if (now - C.t_req > LCE_PLAN_WAIT_MS) lcb_fallback("keine Antwort in 3 s (Zug)");
        return;
    }
    if (C.st == LCB_ASKED) {
        uint8_t resp[2 * LCE_FRAME_MAX];
        int len = 0, st = loccamp_ext_poll(LOCCAMP_EXT_PLAN, resp, sizeof resp, &len);
        if (st == LCX_DONE) {
            lce_plan plan;
            int err = -1, a = lce_psm_resp(&C.psm, resp, len, &C.req, &plan, &err);
            if (a == LCE_PR_PLAN) {
                s_nobots_seen = 0; /* W923: die Kampagne plant (wieder) Bots */
                lcb_set(&plan, 0, NULL);
            } else if (lce_plan_outcome(a, err, 0) == LCE_OUT_NOBOTS) { /* W923: Fehler 6, Kampagne ohne Bot-Auffuellung */
                lcb_nobots("Kampagnenserver: keine Bots");
            } else { /* Rueckfall (nach "keine Bots" ebenfalls ohne Bots, lcb_fallback) */
                lcb_fallback(a == LCE_PR_ERROR ? lce_error_name(err) : "Antwort ungueltig");
            }
        } else if (st == LCX_OLD) {
            lcb_fallback("Server ohne Erweiterungskanal");
        } else if (st == LCX_FAIL || st == LCX_IDLE) {
            lcb_fallback("Kampagnenkanal nicht erreichbar");
        } else if (now - C.t_req > LCE_PLAN_WAIT_MS) {
            loccamp_ext_cancel(LOCCAMP_EXT_PLAN);
            lcb_fallback("keine Antwort in 3 s");
        }
    }
}

void loc_campbots_mission_start(void)
{
    if (R.sending) loccamp_ext_cancel(LOCCAMP_EXT_PLAN); /* altes Ergebnis nicht mehr abwarten */
    memset(&R, 0, sizeof R);
    InterlockedIncrement(&s_key_mis); /* W920 Nachtrag 1: ab hier gehoert ein Schluessel zu dieser Mission */
    lcb_key_drop_stale(); /* vor lrn_key_start: Schluessel der vorigen Mission verwerfen */
    if (!C.have || C.st != LCB_SET) return;
    lcb_sess_now(&R.s0);
    if (s_seen_ok && lce_sess_broken(&s_seen, &R.s0) != LCE_SESS_KEPT) { /* W836 K32: Wechsel kurz vor dem Start */
        HLOG_I("LOCCAMPEXT: Mission ohne Bot-Ergebnis (%s kurz vor dem Start) - Wertung bleibt ungepaart",
               lce_sess_name(lce_sess_broken(&s_seen, &R.s0)));
        return;
    }
    R.armed = 1;
    R.plan_id = C.plan.plan_id;
    R.fallback = C.fallback;
    R.req = C.req;
    R.ros = C.ros;
    HLOG_I("LOCCAMPEXT: Mission mit %s %016llX (Zug %u, Karte %u) - Ergebnis folgt am Gefechtsende",
           R.fallback ? "Rueckfall" : "Plan", (unsigned long long)R.plan_id, R.req.turn, R.req.map);
}

static void lcb_result(const loc_bot_end *e, uint32_t now)
{
    lce_result r;
    uint8_t pay[LCE_MAX_PAYLOAD], fr[LCE_FRAME_MAX];
    int w = lce_winner_of_code(e->code, e->host_side, e->pts[0], e->pts[1]), i, pn, fn;
    if (!R.checked) { /* N5: ohne bestaetigte Liste (Mission lief mit anderer Liste bzw. nie gesehen): keine Meldung */
        HLOG_I("LOCCAMPEXT: kein Bot-Ergebnis gemeldet (angewandte Liste der Mission nicht bestaetigt)");
        return;
    }
    if (e->mode == 1 || w < 0) {
        HLOG_I("LOCCAMPEXT: kein Bot-Ergebnis gemeldet (Missionsende Code %d, Modus %d: %s)", e->code, e->mode,
               e->mode == 1 ? "Battle Royal" : "Abbruch bzw. eigener Abgang");
        return;
    }
    memset(&r, 0, sizeof r);
    r.plan_id = R.plan_id;
    r.fallback = R.fallback;
    r.winner = (uint8_t)w;
    r.map = R.req.map;
    r.turn = R.req.turn ? R.req.turn : lcb_turn(now);
    r.faction[0] = R.req.s[0].faction;
    r.faction[1] = R.req.s[1].faction;
    for (i = 0; i < e->n && r.n < LCE_MAX_BOTS; i++) {
        lce_bot_out *o = &r.b[r.n++];
        o->side = (uint8_t)(e->b[i].rel ? 1 : 0);
        o->vt = (uint16_t)e->b[i].vt;
        o->kills = (uint16_t)(e->b[i].kills > LCE_MAX_KILLS ? LCE_MAX_KILLS : e->b[i].kills < 0 ? 0 : e->b[i].kills);
        o->losses = (uint16_t)(e->b[i].deaths > LCE_MAX_LOSSES ? LCE_MAX_LOSSES : e->b[i].deaths < 0 ? 0 : e->b[i].deaths);
        o->bases = 0; /* eroberte Basen je Bot: noch keine Quelle im Spiel (0 = keine) */
    }
    pn = lce_result_build(&r, pay, sizeof pay);
    fn = pn > 0 ? lce_frame_build(LCE_T_RESULT, ++R.req_id, pay, pn, fr, sizeof fr) : -1;
    if (fn <= 0) {
        HLOG_W("LOCCAMPEXT: Bot-Ergebnis nicht baubar (Code %d, %d Bots) - keine Meldung", e->code, e->n);
        return;
    }
    if (!loccamp_ext_submit(LOCCAMP_EXT_PLAN, fr, fn, 1)) {
        HLOG_I("LOCCAMPEXT: Bot-Ergebnis nicht gemeldet (Kampagnenkanal nicht bereit)");
        return;
    }
    R.sending = 1;
    R.t_send = now;
    HLOG_I("LOCCAMPEXT: Bot-Ergebnis gemeldet: %s %016llX, Sieger %s (Code %d, Punkte %d/%d), Zug %u, %u Bots",
           r.fallback ? "Rueckfall" : "Plan", (unsigned long long)r.plan_id,
           w == LCE_WIN_DRAW ? "unentschieden" : w == LCE_WIN_SIDE0 ? "Seite 0 (Host)" : "Seite 1", e->code, e->pts[0],
           e->pts[1], r.turn, r.n);
}

void loc_campbots_bg_tick(int host, uint32_t now)
{
    loc_bot_end e;
    LONG want = s_kwant;
    { /* W836 K32: Host-Wechsel bzw. Abriss/neuer Transport - Plan bzw. Bot-Ergebnis verwerfen (nur der Start-Host mit
       * durchgehender Sitzung meldet; der Server wertet die Mission dann ungepaart, K17) */
        lce_sess cur;
        int why;
        lcb_sess_now(&cur);
        if (R.armed && (why = lce_sess_broken(&R.s0, &cur)) != LCE_SESS_KEPT) {
            R.armed = 0;
            HLOG_I("LOCCAMPEXT: kein Bot-Ergebnis fuer %s %016llX (%s waehrend der Mission) - Wertung bleibt ungepaart",
                   R.fallback ? "Rueckfall" : "Plan", (unsigned long long)R.plan_id, lce_sess_name(why));
        }
        if (s_seen_ok && (why = lce_sess_broken(&s_seen, &cur)) != LCE_SESS_KEPT && !R.armed && C.st != LCB_IDLE &&
            why == LCE_SESS_HOSTMIG) {
            loc_campbots_reset(); /* Lobby: Plan des alten Hosts gilt nicht mehr, der neue Stand fragt neu */
            HLOG_I("LOCCAMPEXT: Bot-Plan verworfen (%s in der Lobby)", lce_sess_name(why));
        }
        s_seen = cur;
        s_seen_ok = 1;
    }
    lcb_item_end_tick(); /* W924 Nachtrag 5: Item-Wurf am Missionsende */
    lcb_key_tick(now);   /* W911: vor dem Bot-Ergebnis (das kehrt waehrend des Wartens frueh zurueck) */
    if (s_plan_on || g_cfg.loc_camp_bots[0] || (want && now - (uint32_t)want < 2u * LCB_COUNTS_EVERY_MS)) lcb_counts_tick(now, 0);
    else if (K.asked) lcb_counts_tick(now, 0); /* laufende Abfrage abholen */
    if (R.armed && !R.checked) { /* N5: laeuft die Mission mit der Liste des Plans? (Wettlauf Liste gegen Start) */
        lbr_roster ap;
        if (loc_rule_bots_applied_get(&ap)) {
            R.checked = 1;
            if (!lbr_equal(&ap, &R.ros)) {
                R.armed = 0;
                HLOG_W("LOCCAMPEXT: Mission laeuft nicht mit der Liste von %s %016llX (Pruefsumme %08X statt %08X) - kein "
                       "Bot-Ergebnis", R.fallback ? "Rueckfall" : "Plan", (unsigned long long)R.plan_id, lbr_hash(&ap),
                       lbr_hash(&R.ros));
            } else {
                HLOG_I("LOCCAMPEXT: Mission laeuft mit der Liste von %s %016llX (Pruefsumme %08X)",
                       R.fallback ? "Rueckfall" : "Plan", (unsigned long long)R.plan_id, lbr_hash(&ap));
            }
        }
    }
    if (loc_bot_end_take(&e)) {
        if (host && R.armed) lcb_result(&e, now);
        else if (R.armed) HLOG_I("LOCCAMPEXT: kein Bot-Ergebnis (nicht Host)");
        R.armed = 0;
    }
    if (R.sending) {
        uint8_t resp[2 * LCE_FRAME_MAX];
        int len = 0, st = loccamp_ext_poll(LOCCAMP_EXT_PLAN, resp, sizeof resp, &len);
        if (st == LCX_BUSY || st == LCX_QUEUED) {
            if (now - R.t_send > LCB_RESULT_WAIT_MS) {
                loccamp_ext_cancel(LOCCAMP_EXT_PLAN);
                R.sending = 0;
                HLOG_I("LOCCAMPEXT: Bot-Ergebnis ohne Bestaetigung in 10 s");
            }
            return;
        }
        R.sending = 0;
        if (st == LCX_DONE) {
            int t = 0, pl = 0, a = -1;
            uint32_t id = 0;
            const uint8_t *p = NULL;
            if (lce_frame_parse(resp, len, &t, &id, &p, &pl) > 0 && id == R.req_id) {
                if (t == LCE_T_RESULT_ACK) a = lce_ack_parse(p, pl);
                if (t == LCE_T_ERROR) {
                    HLOG_I("LOCCAMPEXT: Bot-Ergebnis abgewiesen (%s)", lce_error_name(lce_error_parse(p, pl)));
                    return;
                }
            }
            HLOG_I("LOCCAMPEXT: Bot-Ergebnis %s", a == 0 ? "gespeichert" : a == 1 ? "angenommen, nicht gewertet" : "- Antwort ungueltig");
        } else {
            HLOG_I("LOCCAMPEXT: Bot-Ergebnis nicht bestaetigt (%s)", st == LCX_OLD ? "Server ohne Erweiterungskanal" : "Kanal");
        }
    }
}
