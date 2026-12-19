/* loc_tun_stub.c - W324 LOC-NETPLAY: Platzhalter des UDP-Transports fuer die Community-Fassung.
 *
 * Der eigene Transport (loc_tun.c) spricht mit einem Internet-Treffpunkt (DNS, oeffentliche Relays) und ist
 * vorerst nur in der privaten Fassung (Community: Netz-HLE nur Loopback/LAN, kein DNS - editions/clean_allow.tsv).
 * Mit loc_transport=udp meldet die Community-Fassung das im Log und bleibt beim Original-Transport. */
#include "loc_tun.h"
#include <string.h>

void loctun_cfg_default(loctun_cfg *c)
{
    memset(c, 0, sizeof *c);
}

int loctun_available(void) { return 0; }

loctun *loctun_start(const loctun_cfg *c, struct locnet *n, struct locnetsim *sim, loctun_log_fn log)
{
    (void)c; (void)n; (void)sim;
    if (log) log("LOCTUN: eigener Transport nur in der privaten Fassung - loc_transport=tcp");
    return NULL;
}

void loctun_stop(loctun *t) { (void)t; }
void loctun_bye_all(loctun *t) { (void)t; }
void loctun_bye_crash(loctun *t) { (void)t; } /* W519 */
int loctun_dgram(loctun *t, uint32_t dst_vip, uint16_t src_gp, uint16_t dst_gp, const char *buf, int len)
{
    (void)t; (void)dst_vip; (void)src_gp; (void)dst_gp; (void)buf; (void)len;
    return -1;
}
int loctun_is_peer(loctun *t, uint32_t vip) { (void)t; (void)vip; return 0; }
int loctun_pending(loctun *t, int max_age_ms) { (void)t; (void)max_age_ms; return 0; } /* W548 */
int loctun_peer_stall(loctun *t, uint32_t vip, int *rx_age_ms) /* W519 */
{
    (void)t;
    (void)vip;
    if (rx_age_ms) *rx_age_ms = -1;
    return 0;
}
int loctun_version_state(loctun *t, char *need, int ncap, char *peer, int pcap) /* W420 */
{
    (void)t;
    if (need && ncap > 0) need[0] = 0;
    if (peer && pcap > 0) peer[0] = 0;
    return 0;
}
void loctun_set_app2(loctun *t, uint16_t gp, loctun_app_fn fn) { (void)t; (void)gp; (void)fn; } /* W420 */
int loctun_lan_state(loctun *t, int *peers, int *up) /* W454 */
{
    (void)t;
    if (peers) *peers = 0;
    if (up) *up = 0;
    return 0;
}
void loctun_set_chat(loctun *t, uint16_t gp, loctun_chat_fn fn) { (void)t; (void)gp; (void)fn; } /* W437 */
void loctun_set_snchat(loctun *t, loctun_snchat_fn fn, int want) { (void)t; (void)fn; (void)want; } /* W446 */
int loctun_snchat_state(loctun *t) { (void)t; return 0; } /* W446 */
int loctun_snchat_send(loctun *t, const char *json, int len) { (void)t; (void)json; (void)len; return 0; } /* W446 */
int loctun_my_pilot(loctun *t, char *buf, int cap) /* W437 */
{
    (void)t;
    if (buf && cap > 0) buf[0] = 0;
    return 0;
}
int loctun_my_gamertag(loctun *t, char *buf, int cap) /* W487 */
{
    (void)t;
    if (buf && cap > 0) buf[0] = 0;
    return 0;
}
int loctun_peer_pilot(loctun *t, uint32_t vip, char *buf, int cap) /* W437 */
{
    (void)t; (void)vip;
    if (buf && cap > 0) buf[0] = 0;
    return 0;
}
int loctun_links_up(loctun *t) { (void)t; return 0; }
int loctun_qos_game(int rtt_ms, int online) { (void)online; return rtt_ms; }
int loctun_link_direct(loctun *t, int i, int *direct_ok, int *v6, int *late, int *failed, int *seen)
{
    (void)t; (void)i; (void)direct_ok; (void)v6; (void)late; (void)failed; (void)seen;
    return 0;
}
int loctun_has_v6(loctun *t) { (void)t; return 0; }
int loctun_nat_class(loctun *t) { (void)t; return LOCNAT_UNK; } /* W751 */
int loctun_link_info(loctun *t, int i, int *path, double *srtt_ms, int *red, uint32_t *vip, char *relay, int rlen)
{
    (void)t; (void)i; (void)path; (void)srtt_ms; (void)red; (void)vip; (void)relay; (void)rlen;
    return 0;
}
const loctun_stats *loctun_get_stats(loctun *t)
{
    static loctun_stats z;
    (void)t;
    return &z;
}
uint16_t loctun_port(loctun *t) { (void)t; return 0; }
void loctun_log_stats(loctun *t, int waited_s) { (void)t; (void)waited_s; }
int loctun_lobby_state(loctun *t) { (void)t; return 0; }
int loctun_relink_state(loctun *t) { (void)t; return 0; }
uint32_t loctun_ctl_breaks(loctun *t) { (void)t; return 0u; } /* W836, W904: nie ein Abriss (kein Treffpunkt) */
int loctun_hostmig_poll(loctun *t, loctun_hostmig_ev *ev) { (void)t; (void)ev; return 0; } /* W520 */
int loctun_hostmig_rules(loctun *t, uint8_t s[8], long hx[5], unsigned *seq) /* W540 */
{
    (void)t;
    (void)s;
    (void)hx;
    if (seq) *seq = 0;
    return 0;
}
uint32_t loctun_hostmig_host_vip(loctun *t) { (void)t; return 0; } /* W540 */
int loctun_hostmig_info(loctun *t, int *mig, int *autoh, int *sugg_me, int *am_host) /* W520 */
{
    (void)t;
    if (mig) *mig = 0;
    if (autoh) *autoh = 0;
    if (sugg_me) *sugg_me = 0;
    if (am_host) *am_host = 0;
    return 0;
}
void loctun_host_gone(loctun *t) { (void)t; } /* W520 */
void loctun_hostmig_sugg_name(loctun *t, char *out, int cap) { (void)t; if (out && cap > 0) out[0] = 0; } /* W520 */
int loctun_hostmig_members(loctun *t) { (void)t; return 0; } /* W520 */
void loctun_handover(loctun *t) { (void)t; } /* W520 */
int loctun_play_mode(loctun *t) { (void)t; return 0; } /* W440 */
int loctun_auth_state(loctun *t) { (void)t; return 0; }
uint32_t loctun_account(loctun *t) { (void)t; return 0; } /* W479 */
void loctun_camp_want(loctun *t, const char *campaign, int force) { (void)t; (void)campaign; (void)force; } /* W491 */
int loctun_camp_ticket(loctun *t, uint8_t *out, int cap, long long *exp, char *err, int errcap) /* W491 */
{
    (void)t; (void)out; (void)cap;
    if (exp) *exp = 0;
    if (err && errcap > 0) strcpy_s(err, (size_t)errcap, "off");
    return -1;
}
int loctun_is_live(const loctun *t) { (void)t; return 0; } /* W514, W904: nie im Xbox-Live-Fluss (kein Transport) */
int loctun_live_send(loctun *t, const char *json, int with_vip) { (void)t; (void)json; (void)with_vip; return 0; } /* W482 */
void loctun_live_mode(loctun *t, int on) { (void)t; (void)on; } /* W501 */
int loctun_live_poll(loctun *t, int id, char *err, int errcap, uint8_t sid[8], uint8_t key[16], loclive_sess *sess,
                     int cap, int *nsess)
{
    (void)t; (void)id; (void)sid; (void)key; (void)sess; (void)cap;
    if (err && errcap > 0) err[0] = 0;
    if (nsess) *nsess = 0;
    return -2;
}
void loctun_xnaddr(loctun *t, uint32_t vip, uint8_t out[36]) { (void)t; (void)vip; memset(out, 0, 36); }
int loctun_qos_target(loctun *t, uint32_t vip, loclive_qos_val *v) /* W485 */
{
    (void)t; (void)vip;
    if (v) { v->src = LOCLIVE_QOS_SRC_NONE; v->rtt_min = v->rtt_med = LOCLIVE_QOS_RTT_DEFAULT; }
    return 0;
}
int loctun_qos_service(loctun *t, loclive_qos_val *v) /* W485 */
{
    return loctun_qos_target(t, 0, v);
}
int loctun_lobby_code(loctun *t, char *buf, int cap)
{
    (void)t;
    if (buf && cap > 0) buf[0] = 0;
    return 0;
}
int loctun_sec_state(loctun *t) { (void)t; return 0; }
int loctun_test_line(loctun *t, uint32_t my_cid, const char *line, char *out, int cap) /* W373 */
{
    (void)t; (void)my_cid; (void)line;
    if (out && cap > 0) out[0] = 0;
    return -1;
}
int loctun_test_resume(loctun *t, int op, uint32_t arg, char *out, int cap) /* W500 */
{
    (void)t; (void)op; (void)arg;
    if (out && cap > 0) out[0] = 0;
    return -1;
}
int loctun_pub_games(loctun *t) { (void)t; return 0; } /* W373 */
int loctun_pub_lookup(loctun *t, const int *lid, int n, int *mode, int *est) /* W443 */
{
    int i;
    (void)t; (void)lid;
    for (i = 0; mode && est && i < n; i++) {
        mode[i] = 0;
        est[i] = -1;
    }
    return 0;
}
void loctun_pub_watch(loctun *t, int on) { (void)t; (void)on; } /* W460 */
int loctun_pub_list(loctun *t, loctun_pub_entry *out, int cap, int *total) /* W460 */
{
    (void)t; (void)out; (void)cap;
    if (total) *total = 0;
    return LOCTUN_PL_OFF;
}
void loctun_menu_watch(loctun *t, int on) { (void)t; (void)on; } /* W541 */
void loctun_camp_side(loctun *t, int side) { (void)t; (void)side; } /* W790 */
void loctun_avail_campaign(loctun *t, const char *campaign) { (void)t; (void)campaign; } /* W790 */
void loctun_avail_watch(loctun *t, int on) { (void)t; (void)on; } /* W790 */
int loctun_live_wait(loctun *t) { (void)t; return 0; } /* W790 */
int loctun_menu_get(loctun *t, struct lmi_info *out, unsigned *camp_age_ms) /* W541: ohne Transport kein steelnet */
{
    (void)t; (void)out; (void)camp_age_ms;
    return -1; /* LMI_OFF */
}
int loctun_peer_hud_get(loctun *t, int i, loctun_peer_hud *o) /* W374 */
{
    (void)t; (void)i; (void)o;
    return 0;
}
int loctun_pairs_get(loctun *t, loctun_pair *o, int cap) /* W788: kein eigener Transport, keine Paar-Info */
{
    (void)t; (void)o; (void)cap;
    return 0;
}

int loctun_diag(loctun *t, char *buf, int cap) /* W353 */
{
    (void)t;
    if (buf && cap > 0) buf[0] = 0;
    return 0;
}
void loctun_set_game_fn(loctun *t, loctun_game_fn fn) { (void)t; (void)fn; } /* W496 */
int loctun_lq_get(loctun *t, loctun_lq *o) /* W707: kein eigener Transport, keine Leitungswerte */
{
    (void)t;
    if (o) {
        memset(o, 0, sizeof *o);
        o->grade = -1;
        o->since_out_ms = -1;
    }
    return 0;
}
int loctun_netrep_test(loctun *t, int op, int a, int b, int c, const char *s, char *out, int cap) /* W496 */
{
    (void)t; (void)op; (void)a; (void)b; (void)c; (void)s;
    if (out && cap > 0) out[0] = 0;
    return -1;
}
int loctun_perfq_test(loctun *t, int op, int a, char *out, int cap) /* W768, W904: ohne Transport kein Bericht */
{
    (void)t; (void)op; (void)a;
    if (out && cap > 0) out[0] = 0;
    return -1;
}
/* W869: ohne Transport kein Halten - die reinen Funktionen geben das Grundverhalten zurueck */
int loctun_start_state(int s) { (void)s; return 0; }
int loctun_open_hold_limit(int hold, int hold_start, int listening, long pub_w2, long pub_age_ms, const char **why)
{
    (void)hold_start; (void)listening; (void)pub_w2; (void)pub_age_ms;
    if (why) *why = "";
    return hold < 0 ? 0 : hold;
}
