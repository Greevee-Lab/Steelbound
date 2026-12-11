/* loc_netpanel.c - W447 LOC-NET-AUTO (GitHub #82): Netz-Panel in der LoC-Lobby (Beschreibung in loc_netpanel.h).
 * Zeichnung wie W443 (loc_lobbylist.c): GDI-Text in eine kleine Textur, ein Quad nach Clip/Video/F11-Bild, Bereich
 * gesichert. Keine Eingriffe ins Spiel, keine Eingaben. */
#include "render_int.h"
#include "sb_overlay.h"
#include "overlay_style.h" /* W461 OVERLAY-CORE */
#include "sb_nethud.h"
#include "sb_lang.h"
#include "loc_solo.h" /* W555 */
#include "loc_net.h"
#include "loc_assist.h"
#include "loc_rollback.h"
#include "loc_rbn.h"
#include "loc_netpanel.h"
#include "loc_rulenet.h" /* W453: Host-Regel */
#include "loc_chat.h"    /* W474: LCH_SES_* */
#include "loc_botui.h"   /* W668: Bot-Liste */
#include "loc_botload.h" /* W705 */
#include "loc_menuinfo.h"   /* W790: Kampagnenpiloten */
#include "loc_lobbywidget.h" /* W790: loc_lobbywidget_avail */
#include "hlog.h"
#include "loc_netpilots.h" /* W788 NET-PANEL-PILOTS */
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef uint32_t u32;

#define NP_ROWS 13  /* W790: + 2 Zeilen Kampagnenpiloten. W788: + schwaechste Verbindung. W668: + 2 Bot-Zeilen (Gegner/Verbuendete). W520: + Host-Wechsel, Vorschlag. W453: Netzmodus, Verzoegerung, schlechtester Ping, (W494 Hinweis weite Lobby), Modus/Sichtbarkeit, Host-Regel */
#define NP_COLS 96
#define NP_PING_OK 80   /* gruen bis hier: Grenze von Auto -> Direkt (loc_rbn.c direct_rtt, W447) */
#define NP_PING_MID 150 /* gelb bis hier, darueber rot (wie W447: > 150 ms auffaellig) */
#define NP_PING_FAR 250 /* W494 LOC-FARPING: ab hier Hinweis "Match wirkt verzoegert" (adaptive Verzoegerung > 3 Ticks) */

/* ------------------------------------------------------------------ Schnappschuss (Spiel-Thread -> Render-Thread) */
typedef struct np_snap {
    int show;                 /* Lobby mit Mitspieler (bzw. TEST 2) */
    int nrow;
    wchar_t row[NP_ROWS][NP_COLS];
    unsigned col[NP_ROWS];
    u32 t, gen;
} np_snap;

static SRWLOCK s_lock = SRWLOCK_INIT;
static np_snap s_snap;
static volatile LONG s_shot_req, s_shot_n;
static int s_log[8]; /* letzter geloggter Stand (nur Zahlen, ohne Ping) */

static void np_lw(const char *key, wchar_t *o, int cap)
{
    if (sb_lang_w(key, o, cap) != 0) o[0] = 0;
}

static unsigned np_ping_col(int p)
{
    return p < 0 ? OVS_RGB_DIM : p <= NP_PING_OK ? OVS_RGB_OK : p <= NP_PING_MID ? OVS_RGB_MID : OVS_RGB_BAD;
}

/* W474: Pilotname fuer die Anzeige. Gaeste wie Suchliste/Widget als "~Name"; ein vom Dienst auf 16 Zeichen gekuerzter
 * Name (Guest-Praefix + Name, accounts.py guest_name) bekommt ein "..." statt hart abgeschnitten zu wirken. */
static void np_name(const char *pilot, wchar_t *o, int cap)
{
    wchar_t w[40];
    const char *p = pilot;
    int cut = 0;
    o[0] = 0;
    if (!p || !p[0]) return;
    if (strncmp(p, "Guest-", 6) == 0 && p[6]) {
        cut = strlen(p) >= 16u;
        p += 6;
        w[0] = L'~';
        if (!MultiByteToWideChar(CP_UTF8, 0, p, -1, w + 1, 38)) w[1] = 0;
    } else if (!MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 39)) {
        w[0] = 0;
    }
    w[39] = 0;
    _snwprintf_s(o, (size_t)cap, _TRUNCATE, cut ? L"%s\x2026" : L"%s", w);
}

void loc_netpanel_name(const char *pilot, wchar_t *o, int cap) /* W726: gleiche Namensform im Netz-Hinweis */
{
    np_name(pilot, o, cap);
}

/* Sichtbarkeit der Lobby aus der Startkonfiguration (gleiche Felder wie der Transport, loc_net.c W324/W334/W373):
 * 0 = System Link (kein Treffpunkt), 1 = privat mit Raumcode, 2 = oeffentlich. */
static int np_vis(int tun)
{
    if (!tun || !g_cfg.loc_lobby[0]) return 0;
    if (g_cfg.loc_lobby_code[0]) return 1; /* Code geht immer privat */
    return strcmp(g_cfg.loc_lobby_vis, "public") == 0 ? 2 : 1;
}

/* W668 BOT-NEXT: Bots belegen sichtbar Plaetze - je Seite eine Zeile "[BOT] Gegner (3): Vet G2, Ass Zuf, ..." aus der
 * Liste des Matches (Host: eigene, Beitretende: die des Hosts). Rufnamen und Platz vergibt das Spiel erst beim Start. */
/* W790 CAMP-AVAILABLE (#209): Kampagnenpiloten beim Hosten/Warten - frei je Seite bzw. "niemand frei", darunter (nur
 * wenn > 0) in Lobbys wartende und kaempfende Piloten. Nur Zahlen, der eigene Pilot zaehlt nie (Dienst). */
static void np_avail_rows(np_snap *n, const lmi_info *av)
{
    wchar_t fmt[NP_COLS], sd[NP_COLS];
    int fr = lmi_avail_show(av), lob = av->avail.n[LMI_AV_LOBBY][0], bat = av->avail.n[LMI_AV_BATTLE][0];
    if (fr == LMI_AVS_NONE || n->nrow >= NP_ROWS) return;
    if (fr > 0) {
        lmi_avail_sides(av, LMI_AV_FREE, sd, NP_COLS);
        np_lw(sd[0] ? "ovl.av_now" : "ovl.av_now_n", fmt, NP_COLS);
        _snwprintf_s(n->row[n->nrow], NP_COLS, _TRUNCATE, fmt, fr, sd);
        n->col[n->nrow++] = OVS_RGB_OK;
    } else {
        np_lw("ovl.av_none", n->row[n->nrow], NP_COLS);
        n->col[n->nrow++] = OVS_RGB_MID;
    }
    if ((lob > 0 || bat > 0) && n->nrow < NP_ROWS) {
        np_lw("ovl.av_more", fmt, NP_COLS);
        _snwprintf_s(n->row[n->nrow], NP_COLS, _TRUNCATE, fmt, lob, bat);
        n->col[n->nrow++] = OVS_RGB_DIM;
    }
}

static void np_bot_rows(np_snap *n)
{
    lbr_roster r;
    int src = 0, side, flip = 0, br = 0, guest;
    loc_botui_get(&r, &src);
    if (r.n <= 0) return;
    guest = src == LBR_SRC_HOST; /* W689: Liste des Hosts - Gaeste sehen sie aus eigener Sicht, mit Hinweis "vom Host" */
    if (!loc_rule_bots_view(&flip, &br)) flip = 0;
    for (side = 0; side < 2 && n->nrow < NP_ROWS; side++) {
        wchar_t lst[NP_COLS], sk[8], vt[24], fmt[NP_COLS];
        int i, cnt = 0, o = 0;
        static const char *const ksk[3] = { "ovl.np_bsk0", "ovl.np_bsk1", "ovl.np_bsk2" };
        static const char *const kvt[4] = { "ovl.np_bvt0", "ovl.np_bvt1", "ovl.np_bvt2", "ovl.np_bvt3" };
        lst[0] = 0;
        for (i = 0; i < r.n; i++) {
            if (loc_rule_bots_view_side(r.b[i].side, flip, br) != (side ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY)) continue;
            np_lw(ksk[r.b[i].skill < 3 ? r.b[i].skill : 1], sk, 8);
            if (r.b[i].vt == LBR_VT_SINGLE) /* W705: Einzel-VT mit Namen (Gaeste sehen dieselbe Wahl) */
                _snwprintf_s(vt, 24, _TRUNCATE, L"%hs", lbl_vt_name(r.b[i].vtype));
            else
                np_lw(kvt[r.b[i].vt < 4 ? r.b[i].vt : 0], vt, 24);
            if (o >= 0 && o < NP_COLS - 1) {
                int w = _snwprintf_s(lst + o, (size_t)(NP_COLS - o), _TRUNCATE, L"%ls%ls %ls", cnt ? L", " : L"", sk, vt);
                o = w < 0 ? NP_COLS : o + w;
            }
            cnt++;
        }
        if (!cnt) continue;
        np_lw(side ? (guest ? "ovl.np_bots_a_g" : "ovl.np_bots_a") : (guest ? "ovl.np_bots_e_g" : "ovl.np_bots_e"), fmt,
              NP_COLS);
        _snwprintf_s(n->row[n->nrow], NP_COLS, _TRUNCATE, fmt, cnt, lst);
        n->col[n->nrow++] = side ? OVS_RGB_INFO : OVS_RGB_MID;
    }
}

/* W788 NET-PANEL-PILOTS (#222): eine Zeile "Schwaechste Verbindung: <Pilot> - <Weg>, <Einstufung>", nur wenn eine eigene
 * Verbindung auffaellt (Relay, instabil/schlecht oder getrennt) - der Host sieht es vor dem Start, ohne das Panel zu
 * ueberladen; die ganze Tabelle steht im F3-Panel. Farbe nach Einstufung (gut gruen, instabil gelb, schlecht rot). */
static void np_weak_row(np_snap *n)
{
    lnp_in in;
    lnp_out o;
    char names[LNP_MAXP][24], relays[LNP_MAXP][24];
    wchar_t nm[NP_COLS], rt[32], gr[24], fmt[NP_COLS];
    const lnp_peer *p;
    int g;
    if (n->nrow >= NP_ROWS) return;
    memset(names, 0, sizeof names);
    memset(relays, 0, sizeof relays);
    static lnp_hold s_hold; /* Beruhigung (Spiel-Thread) */
    if (!loc_net_pilots_read(&in, names, relays, LNP_MAXP) || in.npeer <= 0) return;
    lnp_build_ex(&in, &s_hold, GetTickCount(), &o);
    if (o.worst < 0) return;
    p = &in.p[o.worst];
    g = p->up ? o.row[o.worst].grade : LNP_G_NONE; /* beruhigte Einstufung (Zeile i = Pilot i) */
    if (p->up && p->l.path != 2 && g < LNP_G_UNST) return;
    np_name(names[o.worst], nm, NP_COLS);
    if (!nm[0]) _snwprintf_s(nm, NP_COLS, _TRUNCATE, L"P%d", o.worst + 1);
    if (!p->up) np_lw("ovl.nh_pl_down", rt, 32);
    else if (p->l.path == 2) np_lw("ovl.nh_pl_relay", rt, 32);
    else np_lw(p->l.why == LNP_W_LAN ? "ovl.nh_pl_lan" : "ovl.nh_pl_direct", rt, 32);
    np_lw(g == LNP_G_POOR ? "ovl.nh_pl_poor" : g == LNP_G_UNST ? "ovl.nh_pl_unst" : g == LNP_G_GOOD ? "ovl.nh_pl_good" : "", gr, 24);
    if (!gr[0]) wcscpy_s(gr, 24, L"-");
    np_lw("ovl.np_weak", fmt, NP_COLS);
    _snwprintf_s(n->row[n->nrow], NP_COLS, _TRUNCATE, fmt, nm, rt, gr);
    n->col[n->nrow++] = !p->up || g == LNP_G_POOR ? OVS_RGB_BAD : g == LNP_G_UNST ? OVS_RGB_MID : OVS_RGB_OK;
}

static void loc_netpanel_frame_w564(unsigned f);
void loc_netpanel_frame(unsigned f)
{
    const ovs_theme_t *sc = ovs_theme_scope(OVS_SKIN_STEELBOUND); /* W564: Netzpanel bleibt immer wie bisher (Nutzer 28.11.) */
    loc_netpanel_frame_w564(f);
    ovs_theme_unscope(sc);
}
static void loc_netpanel_frame_w564(unsigned f)
{
    np_snap n;
    loc_rb_lobby lb;
    loc_net_hud nh;
    int have_rb, have_net, live, lsrc = 0, lm, k, ping = -1, vis, r_on = 0, r_src = 0, r_mis = 0, have_rule;
    wchar_t a[NP_COLS], b[NP_COLS], fmt[NP_COLS], nm[NP_COLS];
    u32 now;
    if (!g_cfg.loc_net_panel || !g_sba_loc || (f % 30u) != 0u) return; /* 2x/s bei 60 Bildern */
    memset(&n, 0, sizeof n);
    memset(&lb, 0, sizeof lb);
    memset(&nh, 0, sizeof nh);
    nm[0] = 0;
    now = GetTickCount();
    have_rb = loc_rb_lobby_read(&lb);
    have_net = loc_net_hud_read(&nh);
    /* W474 CHATTABS: zentraler Lobby-Zustand (gemeinsam mit dem Chat-Reiter "Lobby"): nur in der Lobby, nicht im Match,
     * nicht nach dem Verlassen (frueher Sitzung/Transport -> Panel blieb im Hauptmenue stehen) */
    live = loc_net_lobby_state();
    n.show = live == LCH_SES_LOBBY || loc_solo_lobby_hint(); /* W555: allein ohne Spielstroeme */
    if (g_cfg.loc_net_panel_test == 2) n.show = 1; /* TEST: Lage ohne Mitspieler pruefen */
    lm = loc_net_assist_mode(&lsrc);
    vis = np_vis(have_net && nh.tun);
    have_rule = loc_rule_hud(&r_on, &r_src, &r_mis);
    if (n.show && loc_solo_lobby_hint()) {
        /* W555 SOLO-MODE: allein in der System-Link-Lobby mit loc_solo_start - kein Netzmodus/Ping/Warten */
        np_lw("ovl.np_title", fmt, NP_COLS);
        np_lw("ovl.np_solo", a, NP_COLS);
        _snwprintf_s(n.row[n.nrow], NP_COLS, _TRUNCATE, fmt, a);
        n.col[n.nrow++] = OVS_RGB_OK;
        np_lw("ovl.np_solo_hint", n.row[n.nrow], NP_COLS);
        n.col[n.nrow++] = OVS_RGB_TEXT;
        np_lw("ovl.np_solo_end", n.row[n.nrow], NP_COLS);
        n.col[n.nrow++] = OVS_RGB_DIM;
    } else if (n.show) {
        /* Zeile 1: Netzmodus und Profil */
        const char *pk = loc_rb_off() ? "ovl.np_rboff" /* W729 */ : lb.net_mode == 2 ? "ovl.np_ls" : lb.net_mode == 1 ? "ovl.np_rb" :
                         lb.prof == RBN_PROF_AUTO_LS ? "ovl.np_auto_ls" : /* W562 */
                         lb.prof == RBN_PROF_DIRECT ? "ovl.np_auto_direct" : lb.prof == RBN_PROF_ROLLBACK ? "ovl.np_auto_rb" :
                         lb.npeer > 0 ? "ovl.np_auto_fixed" : "ovl.np_auto_wait";
        np_lw("ovl.np_title", fmt, NP_COLS);
        np_lw(pk, a, NP_COLS);
        _snwprintf_s(n.row[n.nrow], NP_COLS, _TRUNCATE, fmt, a);
        n.col[n.nrow++] = loc_rb_off() ? OVS_RGB_OK : lb.net_mode == 0 && (lb.prof == RBN_PROF_DIRECT || lb.prof == RBN_PROF_AUTO_LS) ? OVS_RGB_OK : OVS_RGB_MID;
        /* Zeile 2: Verzoegerung (Start -> Ziel) bzw. Lockstep */
        if (lb.net_mode != 2 && lb.d_start > 0 && !loc_rb_off()) { /* W729: ohne Rollback keine R2-Verzoegerung */
            if (lb.d_target > 0 && lb.d_target != lb.d_start) {
                np_lw("ovl.np_delay2", fmt, NP_COLS);
                _snwprintf_s(n.row[n.nrow], NP_COLS, _TRUNCATE, fmt, lb.d_start, lb.d_target, lb.d_start * 50,
                             lb.d_target * 50);
            } else {
                np_lw(lb.d_start == 1 ? "ovl.np_delay1" : "ovl.np_delay", fmt, NP_COLS);
                _snwprintf_s(n.row[n.nrow], NP_COLS, _TRUNCATE, fmt, lb.d_start, lb.d_start * 50);
            }
            n.col[n.nrow++] = OVS_RGB_TEXT;
        } else if (lb.net_mode == 2 || lb.prof == RBN_PROF_AUTO_LS || loc_rb_off()) { /* W562: Auto -> Lockstep wie Lockstep */
            np_lw("ovl.np_ls_delay", n.row[n.nrow], NP_COLS);
            n.col[n.nrow++] = OVS_RGB_TEXT;
        }
        /* Zeile 3: schlechtester Ping der Lobby - Transport (mit Pilotname) bzw. Eingabeschicht */
        if (have_net && nh.npeer > 0) {
            for (k = 0; k < nh.npeer; k++) {
                int p = (int)(nh.peer[k].ping + 0.5);
                if (!nh.peer[k].up || p <= 0 || p <= ping) continue;
                ping = p;
                np_name(nh.peer[k].name, nm, NP_COLS);
            }
        }
        if (ping < 0 && have_rb) {
            for (k = 0; k < lb.npeer; k++)
                if (lb.peer[k].rtt > ping) ping = lb.peer[k].rtt;
            nm[0] = 0;
        }
        if (ping > 0) {
            np_lw(nm[0] ? "ovl.np_ping" : "ovl.np_ping_n", fmt, NP_COLS);
            _snwprintf_s(n.row[n.nrow], NP_COLS, _TRUNCATE, fmt, ping, nm);
        } else {
            ping = -1;
            np_lw("ovl.np_ping_unk", n.row[n.nrow], NP_COLS);
        }
        n.col[n.nrow++] = np_ping_col(ping);
        if (ping > NP_PING_FAR) { /* W494: weite Lobby (z. B. AU-EU) - Spiel bleibt verbunden, reagiert aber spuerbar traeger */
            np_lw("ovl.np_far", n.row[n.nrow], NP_COLS);
            n.col[n.nrow++] = OVS_RGB_BAD;
        }
        np_weak_row(&n); /* W788: auffaelligste Verbindung (Relay, instabil/schlecht, getrennt) - Einzelheiten im F3-Panel */
        /* Zeile 4: Sim/Arcade (W440) und Sichtbarkeit der Lobby */
        np_lw(lm == LAS_ARCADE ? "ovl.nh_lm_arcade" : "ovl.nh_lm_sim", a, NP_COLS);
        np_lw(vis == 2 ? "ovl.np_vis_pub" : vis == 1 ? "ovl.np_vis_code" : "ovl.np_vis_lan", b, NP_COLS);
        np_lw("ovl.np_lobby", fmt, NP_COLS);
        _snwprintf_s(n.row[n.nrow], NP_COLS, _TRUNCATE, fmt, a, b);
        n.col[n.nrow++] = lm == LAS_ARCADE ? OVS_RGB_BAD : OVS_RGB_INFO;
        { /* W520 HOSTMIG: Host-Wechsel der Lobby (Experimental) und vorgeschlagener Host (stabilste Verbindung) */
            int mig = 0, autoh = 0, sme = 0, amh = 0;
            if (vis && loc_net_hostmig_info(&mig, &autoh, &sme, &amh)) {
                np_lw(!mig ? "ovl.np_hm_off" : autoh ? "ovl.np_hm_auto" : "ovl.np_hm_on", n.row[n.nrow], NP_COLS);
                n.col[n.nrow++] = mig ? OVS_RGB_INFO : OVS_RGB_DIM;
                if (!g_cfg.loc_hostmig_rebuild) {
                    /* W523 (0.6.3): kein Vorschlag (gehoerte zu Auto-Host/Menue-Neuaufbau; nur TEST/0.7.0) */
                } else if (mig && amh && !sme) {
                    char sn[24];
                    wchar_t w[NP_COLS];
                    loc_net_hostmig_sugg_name(sn, sizeof sn);
                    if (sn[0]) {
                        np_name(sn, w, NP_COLS);
                        np_lw("ovl.np_hm_sugg", fmt, NP_COLS);
                        _snwprintf_s(n.row[n.nrow], NP_COLS, _TRUNCATE, fmt, w);
                        n.col[n.nrow++] = OVS_RGB_DIM;
                    }
                } else if (mig && sme && !amh) {
                    np_lw("ovl.np_hm_sugg_me", n.row[n.nrow], NP_COLS);
                    n.col[n.nrow++] = OVS_RGB_DIM;
                }
            }
        }
        /* Zeile 5: Host-Regel (W420) */
        if (have_rule) {
            np_lw(r_on ? "ovl.np_rule_on" : "ovl.np_rule_off", n.row[n.nrow], NP_COLS);
            n.col[n.nrow++] = OVS_RGB_DIM;
        }
    }
    { /* W790 CAMP-AVAILABLE: Kampagnenpiloten beim Hosten/Warten in einer Kampagnen-Match-Lobby (auch allein) */
        lmi_info av;
        if (loc_lobbywidget_avail(&av) > 0) {
            if (!n.show) { /* allein in der eigenen Lobby (noch kein Spielstrom): nur Kopf + Kampagnenzeilen */
                n.show = 1;
                np_lw("ovl.av_title", n.row[n.nrow], NP_COLS);
                n.col[n.nrow++] = OVS_RGB_INFO;
            }
            np_avail_rows(&n, &av);
        }
    }
    if (n.show && loc_botui_avail()) np_bot_rows(&n); /* W668: Bot-Liste des Hosts (auch Solo-Lobby) */
    { /* Log nur bei Aenderung, nur Zahlen (ohne Ping, der schwankt) */
        int cur[8] = { n.show, lb.net_mode, lb.prof, lb.d_start, lb.d_target, lm, vis, have_rule ? r_on : -1 };
        if (memcmp(cur, s_log, sizeof cur) != 0) {
            memcpy(s_log, cur, sizeof cur);
            HLOG_I("LOCNETPANEL: show=%d mode=%d prof=%d d=%d/%d ping=%d lm=%d vis=%d rule=%d rows=%d f=%u", cur[0], cur[1],
                   cur[2], cur[3], cur[4], ping, cur[5], cur[6], cur[7], n.nrow, f);
        }
    }
    AcquireSRWLockExclusive(&s_lock);
    n.gen = s_snap.gen;
    n.t = s_snap.t;
    if (memcmp(&n, &s_snap, sizeof n) != 0) n.gen++; /* nur neuer Inhalt zaehlt */
    n.t = now;
    s_snap = n;
    ReleaseSRWLockExclusive(&s_lock);
}

/* ------------------------------------------------------------------ Anzeige (Render-Thread) */
static ovs_canvas_t s_cv;    /* W461: GDI-Flaeche, Schriften und Textur aus overlay_style */
static ovs_font_t s_fn[2];
static ovs_tex_t s_tx;
static unsigned *s_pm;
static unsigned s_w, s_h, s_pmcap;
static sb_ovl_save_t s_save;
static u32 s_drawn_gen, s_drawn_box, s_shot_t;
static int s_tex_dirty, s_have;
static unsigned s_ox, s_oy;

int loc_netpanel_visible(void)
{
    int a;
    u32 t;
    if (!g_cfg.loc_net_panel || !g_sba_loc || g_cfg.vr_enable || sb_ovl_open()) return 0; /* W474: F3 blendet nicht aus */
    AcquireSRWLockShared(&s_lock);
    a = s_snap.show && s_snap.nrow > 0;
    t = s_snap.t;
    ReleaseSRWLockShared(&s_lock);
    return a && (u32)(GetTickCount() - t) < 2000u; /* Spiel-Thread steht: nicht stehen lassen */
}

#define np_px ovs_px

/* Inhalt (s_w x s_h, vormultipliziertes BGRA) im gemeinsamen LoC-Panel-Look (W467, overlay_style ovs_lp_*): Zeile 0 =
 * Kopfzeile (Netzmodus), darunter die Zeilen; Breite OVS_LP_W_MIN..OVS_LP_W_MAX nach Text. f = Boxhoehe / 480. 1 = ok. */
static int np_render(const np_snap *sn, float fy)
{
    unsigned w, h, tx;
    int i;
    HFONT fn[2], fold;
    HDC dc;
    SIZE sz;
    if (sn->nrow <= 0) return 0;
    dc = ovs_canvas_dc(&s_cv);
    if (!dc) return 0;
    fn[0] = ovs_font_get(&s_fn[0], OVS_FACE_COND, FW_SEMIBOLD, np_px(fy, OVS_LP_FS_HEAD));
    fn[1] = ovs_font_get(&s_fn[1], OVS_FACE_COND, FW_NORMAL, np_px(fy, OVS_LP_FS_ROW));
    if (!fn[0] || !fn[1]) return 0;
    tx = (unsigned)np_px(fy, OVS_LP_PAD + OVS_LP_INSET);
    /* Breite nach dem laengsten Text */
    fold = (HFONT)SelectObject(dc, fn[0]);
    w = (unsigned)np_px(fy, OVS_LP_W_MIN);
    for (i = 0; i < sn->nrow; i++) {
        SelectObject(dc, fn[i == 0 ? 0 : 1]);
        if (GetTextExtentPoint32W(dc, sn->row[i], (int)wcslen(sn->row[i]), &sz) &&
            (unsigned)sz.cx + tx + (unsigned)np_px(fy, OVS_LP_PAD) > w)
            w = (unsigned)sz.cx + tx + (unsigned)np_px(fy, OVS_LP_PAD);
    }
    if (w > (unsigned)np_px(fy, OVS_LP_W_MAX)) w = (unsigned)np_px(fy, OVS_LP_W_MAX); /* W453: lange Pilotnamen kuerzt DT_END_ELLIPSIS */
    h = ovs_lp_height(fy, 1, sn->nrow);
    SelectObject(dc, fold);
    if (w < 8u || h < 8u) return 0;
    if (!ovs_canvas_size(&s_cv, w, h) || !ovs_buf(&s_pm, &s_pmcap, w * h)) return 0;
    memset(s_cv.bits, 0, (size_t)w * h * 4u);
    fold = (HFONT)SelectObject(dc, fn[0]);
    SetTextColor(dc, RGB(255, 255, 255)); /* weisse Abdeckung, Farbe je Zeile in ovs_lp_finish */
    for (i = 0; i < sn->nrow; i++) {
        RECT r;
        int bot;
        r.left = (LONG)tx;
        r.right = (LONG)(w - (unsigned)np_px(fy, OVS_LP_PAD));
        r.top = (LONG)ovs_lp_row_top(fy, 1, i, &bot);
        r.bottom = (LONG)bot;
        SelectObject(dc, fn[i == 0 ? 0 : 1]);
        DrawTextW(dc, sn->row[i], -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    GdiFlush();
    SelectObject(dc, fold);
    ovs_lp_finish(s_pm, s_cv.bits, w, h, fy, 1, sn->col, sn->nrow);
    s_w = w;
    s_h = h;
    s_tex_dirty = 1;
    return 1;
}

static int np_upload(void)
{
    int r = ovs_tex_ensure(&s_tx, s_w, s_h);
    if (!r) return 0;
    if (r == 2) s_tex_dirty = 1;
    if (!s_tex_dirty) return 1;
    if (!ovs_tex_write(&s_tx, s_pm)) return 0;
    s_tex_dirty = 0;
    return 1;
}

/* W453 LOC-LOBBY-INFO: Lage unten rechts in der Ecke des Bildschirms (Backbuffer, nicht Spielbox), Rand OVS_MARGIN im
 * SB-UI-Faktor wie die anderen Eck-Overlays; ovs_layout_place stapelt nach oben weg, falls dort schon etwas angemeldet ist
 * (z. B. Wasserzeichen). Chat unten links (W452), Netz-HUD/F2 oben - nichts ueberlappt. */
#define NP_GAP OVS_LP_GAP

static void loc_netpanel_draw_w564(ID3D11RenderTargetView *rtv, int save);
void loc_netpanel_draw(ID3D11RenderTargetView *rtv, int save)
{
    const ovs_theme_t *sc = ovs_theme_scope(OVS_SKIN_STEELBOUND); /* W564: Netzpanel bleibt immer wie bisher (Nutzer 28.11.) */
    loc_netpanel_draw_w564(rtv, save);
    ovs_theme_unscope(sc);
}
static void loc_netpanel_draw_w564(ID3D11RenderTargetView *rtv, int save)
{
    unsigned bx, by, bw, bh;
    float fy, fu;
    np_snap sn;
    u32 box;
    if (!loc_netpanel_visible() || !rtv || !g_dev || !g_ctx || !g_bb_w || !g_bb_h) return;
    ovs_loc_box(&bx, &by, &bw, &bh);
    if (bw < 64u || bh < 48u) return;
    fy = (float)bh / 480.0f;
    box = (u32)bw * 7919u + (u32)bh * 31u + (u32)bx * 3u + (u32)by;
    AcquireSRWLockShared(&s_lock);
    sn = s_snap;
    ReleaseSRWLockShared(&s_lock);
    if (sn.gen != s_drawn_gen || box != s_drawn_box || !s_pm) {
        s_have = np_render(&sn, fy);
        s_drawn_gen = sn.gen;
        s_drawn_box = box;
    }
    if (s_have && g_cfg.loc_net_panel_test && s_shot_n < 6 && (!s_shot_t || GetTickCount() - s_shot_t > 10000u)) {
        s_shot_t = GetTickCount() | 1u; /* TEST: hoechstens 6 Bilder, alle 10 s solange sichtbar */
        InterlockedExchange(&s_shot_req, 1);
    }
    if (!s_have || !np_upload()) return;
    fu = ovs_scale_ui(bh);
    if (!ovs_layout_place(OVS_SLOT_LOBBYINFO, OVS_BOTTOM_RIGHT, s_w, s_h, (unsigned)ovs_px(fu, OVS_MARGIN),
                          (unsigned)ovs_px(fu, NP_GAP), &s_ox, &s_oy))
        return; /* passt nicht (Fenster zu klein) */
    if (s_ox + s_w > g_bb_w || s_oy + s_h > g_bb_h) return;
    if (save) sb_ovl_save_take(&s_save, rtv, s_ox, s_oy, s_w, s_h);
    sb_ovl_quad(rtv, s_tx.srv, s_ox, s_oy, s_w, s_h);
}

void loc_netpanel_restore(void)
{
    if (!s_save.saved) return;
    sb_ctx_enter();
    sb_ovl_save_put(&s_save);
    sb_ctx_leave();
}

int loc_netpanel_shot_due(char *name, unsigned cap)
{
    if (!s_shot_req || !name || cap < 16u) return 0;
    InterlockedExchange(&s_shot_req, 0);
    _snprintf_s(name, cap, _TRUNCATE, "w447_netpanel_%02ld", InterlockedIncrement(&s_shot_n));
    return 1;
}
