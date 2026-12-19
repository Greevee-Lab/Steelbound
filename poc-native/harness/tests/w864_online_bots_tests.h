/* w864_online_bots_tests.h - W864 LOC-ONLINE-BOTS: Host setzt Bots auch in Xbox-Live-Free-Play-Sessions (steelnet) wie im
 * System Link; Kampagne bleibt automatisch (Auffuellen + Bot-Plan), keine Bedienung von Hand.
 * Teil von loc_net_selftest.c (nach w836_k30_tests.h: CHECK, w736_sim, w836_cli/w836_seats, lbr_*, lru_*, hm_decide_live).
 * Reine Bausteine aus loc_botroster.c/loc_botui.h und ein Modell des Regelkanal-Threads (loc_rulenet.c lrn_thread,
 * lrn_fill, lrn_camp_take/_leave, lrn_bots_set, loc_rule_bots_hostmig) fuer Host und Beitretenden. */
#include "loc_botui.h" /* loc_botui_rule, loc_botui_tag_key_for (rein, static inline) */

/* ---------- Regeln: Sitzungsart, Bedienrecht, Status, Host-Wechsel ---------- */
static void w864_rule_tests(void)
{
    int ok = 1, m, l, core, bn, role, mis, kind, fill, st, want;
    for (m = -3; m < 300; m++)
        for (l = 0; l < 2; l++) {
            kind = lbr_session_kind(m, l);
            if ((kind != LBR_SESS_NONE) != (lbr_session_ok(m, l) != 0)) ok = 0;
        }
    CHECK(ok, "W864: Sitzungsart deckt sich mit lbr_session_ok (keine Sitzung <=> NONE), alle Modi 0..299, live 0/1");
    CHECK(lbr_session_kind(LBR_MODE_SYSLINK, 0) == LBR_SESS_SYSLINK && lbr_session_kind(LBR_MODE_SYSLINK, 1) == LBR_SESS_SYSLINK &&
              lbr_session_kind(LBR_MODE_LIVEFREE, 1) == LBR_SESS_LIVEFREE &&
              lbr_session_kind(LBR_MODE_CAMPAIGN, 1) == LBR_SESS_CAMPAIGN && lbr_session_kind(LBR_MODE_LIVEFREE, 0) == LBR_SESS_NONE &&
              lbr_session_kind(LBR_MODE_CAMPAIGN, 0) == LBR_SESS_NONE && lbr_session_kind(0xFF, 1) == LBR_SESS_NONE,
          "W864: Sitzungsart - System Link, Xbox Live Free Play, Kampagne (nur im Live-Fluss), sonst keine");
    CHECK(lbr_manual_ok(LBR_SESS_SYSLINK, 0) && lbr_manual_ok(LBR_SESS_LIVEFREE, 0) && lbr_manual_ok(LBR_SESS_LIVEFREE, -1),
          "W864: von Hand in System Link und Xbox Live Free Play (ohne Auffuellen)");
    ok = 1;
    for (fill = -3; fill <= 8; fill++) {
        if (lbr_manual_ok(LBR_SESS_CAMPAIGN, fill) || lbr_manual_ok(LBR_SESS_NONE, fill)) ok = 0;
        if (fill > 0 && (lbr_manual_ok(LBR_SESS_SYSLINK, fill) || lbr_manual_ok(LBR_SESS_LIVEFREE, fill))) ok = 0;
    }
    CHECK(ok && !lbr_manual_ok(-1, 0) && !lbr_manual_ok(4, 0) && !lbr_manual_ok(99, 0),
          "W864: Kampagne nie von Hand (jeder loc_bots_fill, auch 0); Labor-Auffuellen = Liste der Regel; fremde Arten nie");
    /* Status: Bearbeiten genau dann, wenn Bot-Kern + Sitzung SL/Free Play + Host/offline + Lobby + kein Auffuellen */
    ok = 1;
    for (core = 0; core < 2; core++)
        for (bn = 0; bn < 2; bn++)
            for (role = 0; role < 3; role++)
                for (mis = 0; mis < 2; mis++)
                    for (kind = 0; kind < 4; kind++)
                        for (fill = -1; fill <= 5; fill++) {
                            st = loc_botui_rule(core, bn, role, mis, kind, fill);
                            want = core && role != LBR_ROLE_JOIN && !mis && kind != LBR_SESS_NONE &&
                                   lbr_manual_ok(kind, fill);
                            if ((st == LBU_EDIT) != want) ok = 0;
                            if (core && kind == LBR_SESS_CAMPAIGN && st == LBU_EDIT) ok = 0;
                            if (!core && st != (bn ? LBU_NOCORE : LBU_NOSYSLINK)) ok = 0;
                        }
    CHECK(ok, "W864: Status-Tabelle (2x2x3x2x4x7) - LBU_EDIT nur Host/offline, Lobby, SL/Free Play ohne Auffuellen; Kampagne nie");
    CHECK(loc_botui_rule(1, 1, LBR_ROLE_HOST, 0, LBR_SESS_LIVEFREE, 0) == LBU_EDIT &&
              loc_botui_rule(1, 1, LBR_ROLE_JOIN, 0, LBR_SESS_LIVEFREE, 0) == LBU_JOIN &&
              loc_botui_rule(1, 1, LBR_ROLE_HOST, 1, LBR_SESS_LIVEFREE, 0) == LBU_MISSION &&
              loc_botui_rule(1, 1, LBR_ROLE_HOST, 0, LBR_SESS_CAMPAIGN, 3) == LBU_CAMP &&
              loc_botui_rule(1, 1, LBR_ROLE_HOST, 0, LBR_SESS_CAMPAIGN, 0) == LBU_CAMP &&
              loc_botui_rule(0, 1, LBR_ROLE_HOST, 0, LBR_SESS_LIVEFREE, 0) == LBU_NOCORE &&
              loc_botui_rule(1, 0, LBR_ROLE_HOST, 0, LBR_SESS_NONE, 0) == LBU_NOSYSLINK,
          "W864: Status Free Play Host/Beitretender/Mission, Kampagne (mit und ohne Auffuellen), ohne Bot-Kern, ohne Sitzung");
    CHECK(!strcmp(loc_botui_tag_key_for(LBR_SESS_SYSLINK), "ovl.bt_tag") &&
              !strcmp(loc_botui_tag_key_for(LBR_SESS_LIVEFREE), "ovl.bt_tag_live") &&
              !strcmp(loc_botui_tag_key_for(LBR_SESS_CAMPAIGN), "ovl.bt_tag_camp") &&
              !strcmp(loc_botui_tag_key_for(LBR_SESS_NONE), "ovl.bt_tag") && !strcmp(loc_botui_tag_key_for(77), "ovl.bt_tag"),
          "W864: Kopf des Bot-Panels nach Sitzungsart (SYSTEM LINK / XBOX LIVE / CAMPAIGN)");
    CHECK(lbr_hostmig_take(0, LBR_SESS_SYSLINK) && lbr_hostmig_take(0, LBR_SESS_NONE) && lbr_hostmig_take(1, LBR_SESS_LIVEFREE) &&
              !lbr_hostmig_take(1, LBR_SESS_CAMPAIGN) && !lbr_hostmig_take(1, LBR_SESS_NONE),
          "W864: Host-Wechsel - System Link wie bisher, Xbox Live nur Free Play uebernimmt die Liste, Kampagne nie");
    CHECK(!strcmp(lbr_kind_name(LBR_SESS_LIVEFREE), "live-free-play") && !strcmp(lbr_kind_name(-1), "?") &&
              !strcmp(lbr_kind_name(4), "?"),
          "W864: Logname der Sitzungsart (Grenzen)");
}

/* ---------- Modell: Regelkanal-Thread mit Sitzungsart ---------- */
typedef struct {
    w836_cli c;
    int mode, live, cfg_fill;     /* Spielmodus-Byte, Live-Fluss, [game] loc_bots_fill */
    lbr_roster free_list;         /* lrn_camp_take: eigene Liste beiseite */
    int campown;
    int edits_ok, edits_no;
} w864_cli;

static int w864_kind(const w864_cli *x) { return lbr_session_kind(x->mode, x->live); }

/* wie lrn_thread ausserhalb der Mission: Rolle, Auffuellen bzw. Kampagne ohne Auffuellen, Rueckgabe der eigenen Liste,
 * Liste des Matches (lbr_decide_mode) */
static void w864_tick(w864_cli *x, int ls, uint32_t now, uint32_t hint)
{
    w736_sim *s = &x->c.s;
    uint32_t h[3];
    int src, kind = w864_kind(x), camp = kind == LBR_SESS_CAMPAIGN, fm;
    h[0] = hint;
    h[1] = h[2] = 0;
    fm = lbr_fill_min(x->cfg_fill, x->mode, x->live);
    x->c.fm = fm;
    if (ls == 0x22 || ls == 0x23) s->t_host = now | 1u;
    s->freed = lru_clamp_lobby(&s->c, ls, now, s->t_host, s->jmark);
    if (!s->c.ph.frozen) {
        s->role = (s->t_host && (!s->jmark || (int32_t)(s->t_host - s->jmark) > 0)) ? LBR_ROLE_HOST
                  : s->jmark ? LBR_ROLE_JOIN : LBR_ROLE_OFFLINE;
        if (s->freed) x->c.on = 0;
        if ((fm > 0 || camp) && s->role == LBR_ROLE_HOST) {
            if (fm <= 0) { /* lrn_fill: Kampagne ohne Auffuellen - Liste beginnt leer */
                if (!x->c.on && camp) {
                    if (!x->campown) { x->free_list = s->local; x->campown = 1; }
                    lbr_clear(&s->local, s->local.seed);
                    x->c.on = 1;
                }
            } else {
                lbr_roster r = s->local;
                if (!x->c.on) lbr_clear(&r, r.seed);
                if (lbr_camp_fill(&r, x->c.ha, x->c.he, fm) >= 0) {
                    if (camp && !x->c.on && !x->campown) { x->free_list = s->local; x->campown = 1; }
                    s->local = r;
                }
                x->c.on = 1;
            }
        } else {
            x->c.on = 0;
        }
        if ((kind == LBR_SESS_SYSLINK || kind == LBR_SESS_LIVEFREE) && x->campown) { /* lrn_camp_leave */
            s->local = x->free_list;
            x->campown = 0;
        }
        lbr_decide_mode(&x->c.t, s->role, s->role == LBR_ROLE_JOIN ? s->host_ip : 0u, &s->local, kind != LBR_SESS_NONE,
                        &s->eff, &src);
    }
    s->frozen_n += lru_clamp_mission(&s->c, h, 3, now, ls == 0x22 || ls == 0x23, s->t_host, s->jmark);
}

static void w864_step(w864_cli *H, int lsH, w864_cli *J, int lsJ, uint32_t *now, uint32_t *hint, int in_mission)
{
    uint8_t b[LBR_PKT_MAXLEN];
    int len;
    if (in_mission) *hint = *now;
    w864_tick(H, lsH, *now, *hint);
    len = lbr_build(b, sizeof b, H->c.t.nonce, LBR_FL_READY | (in_mission ? LBR_FL_MISSION : 0u), &H->c.s.eff);
    if (len > 0) lbr_rx(&J->c.t, *now, J->c.s.host_ip, b, len);
    w864_tick(J, lsJ, *now, *hint);
    *now += 200u;
}

/* Overlay/Lobby-Zeile: loc_botui_set (Status LBU_EDIT) -> lrn_bots_set(plan 0) (nie Kampagne, nie Mission, nie Beitretender) */
static int w864_edit(w864_cli *x, const char *txt)
{
    lbr_roster r;
    w736_sim *s = &x->c.s;
    int kind = w864_kind(x);
    int st = loc_botui_rule(1, kind != LBR_SESS_NONE, s->role, s->c.ph.frozen, kind, x->c.fm);
    if (!lbr_parse_text(txt, &r, s->local.seed)) return 0;
    if (st != LBU_EDIT || s->c.ph.frozen || s->role == LBR_ROLE_JOIN || kind == LBR_SESS_CAMPAIGN) {
        x->edits_no++;
        return 0;
    }
    s->local = r;
    x->edits_ok++;
    return 1;
}

/* Bot-Plan des Servers (loc_rule_bots_set_plan): nur Host, nur Lobby, auch in der Kampagne */
static int w864_plan(w864_cli *x, const char *txt)
{
    lbr_roster r;
    w736_sim *s = &x->c.s;
    if (!lbr_parse_text(txt, &r, s->local.seed) || s->c.ph.frozen || s->role == LBR_ROLE_JOIN) return 0;
    s->local = r;
    return 1;
}

/* loc_rule_bots_hostmig(me_new = 1, live) */
static int w864_hostmig(w864_cli *x, int live)
{
    w736_sim *s = &x->c.s;
    if (!lbr_hostmig_take(live, w864_kind(x))) return 0;
    if (s->role != LBR_ROLE_JOIN) return 0;
    s->local = s->eff;
    return 1;
}

static void w864_init(w864_cli *x, int mode, int live, int cfg_fill, uint32_t nonce, uint32_t seed)
{
    memset(x, 0, sizeof *x);
    lbr_init(&x->c.t, nonce);
    lbr_clear(&x->c.s.local, seed);
    x->mode = mode;
    x->live = live;
    x->cfg_fill = cfg_fill;
}

static void w864_model_tests(void)
{
    w864_cli H, J;
    uint32_t now = 700000u, hint = 0;
    lbr_roster lobby_list, sl_list;
    int k, ok, occ[10], s0, s1, t0, t1;
    /* 1. Online Free Play: Host allein stellt Bots von Hand (Overlay) - wie System Link */
    w864_init(&H, LBR_MODE_LIVEFREE, 1, -1, 0x1111u, 8640u);
    w864_init(&J, LBR_MODE_LIVEFREE, 1, -1, 0x2222u, 999u);
    J.c.s.host_ip = 0x0A000001u;
    H.c.ha = 1;
    for (k = 0; k < 5; k++) w864_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    ok = H.c.s.role == LBR_ROLE_HOST && H.c.s.eff.n == 0 && H.c.fm == 0;
    CHECK(ok, "W864: Free Play - Host-Lobby ohne Auffuellen beginnt mit der eigenen (leeren) Liste");
    ok = w864_edit(&H, "e2r,e1v151,e3r,a1r");
    for (k = 0; k < 3; k++) w864_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    ok &= H.c.s.eff.n == 4 && lbr_count_side(&H.c.s.eff, LBR_SIDE_ENEMY) == 3 && lbr_count_side(&H.c.s.eff, LBR_SIDE_ALLY) == 1 &&
          H.c.s.eff.seed == 8640u;
    CHECK(ok, "W864: Free Play - Host fuegt Bots hinzu (Stufen, Einzel-VT 15/Preset 1, Seite) wie im System Link");
    ok = w864_edit(&H, "e2r,e3r,a1r"); /* einen entfernen */
    for (k = 0; k < 3; k++) w864_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    CHECK(ok && H.c.s.eff.n == 3, "W864: Free Play - Host entfernt einen Bot");
    /* 2. Beitritt per Quick Match: Beitretender uebernimmt die Liste des Hosts, kann nichts aendern */
    J.c.s.jmark = now;
    H.c.ha = 2;
    for (k = 0; k < 10; k++) w864_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok = J.c.s.role == LBR_ROLE_JOIN && lbr_equal(&J.c.s.eff, &H.c.s.eff) && lbr_hash(&J.c.s.eff) == lbr_hash(&H.c.s.eff) &&
         J.c.s.local.n == 0;
    CHECK(ok, "W864: Free Play - Beitretender uebernimmt die Host-Liste (gleiche Pruefsumme), eigene Liste bleibt leer");
    CHECK(!w864_edit(&J, "e3r,e3r,e3r,e3r,e3r") && lbr_equal(&J.c.s.eff, &H.c.s.eff),
          "W864: Free Play - Beitretender kann die Liste nicht aendern (LBU_JOIN)");
    ok = w864_edit(&H, "e2r,e3r,a1r,a0r");
    for (k = 0; k < 3; k++) w864_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    CHECK(ok && J.c.s.eff.n == 4 && lbr_equal(&J.c.s.eff, &H.c.s.eff),
          "W864: Free Play - Aenderung des Hosts in der Lobby erreicht den Beitretenden (SBBT)");
    /* gleiche Grenzen wie System Link: Belegung beim Start ist dieselbe Funktion (lbr_assign) */
    for (k = 0; k < 10; k++) occ[k] = -1;
    occ[0] = 0;
    occ[2] = 0; /* zwei Menschen auf der Seite des Hosts */
    w836_seats(&H.c.s.eff, occ, &s0, &s1);
    sl_list = H.c.s.eff;
    w836_seats(&sl_list, occ, &t0, &t1);
    CHECK(s0 == t0 && s1 == t1 && s0 == 4 && s1 == 2, "W864: Free Play - 2 Menschen + 4 Bots: Belegung wie System Link (4 gegen 2)");
    lbr_parse_text("e3r,e3r,e3r,e3r,e3r,a3r,a3r,a3r,a3r", &sl_list, 1u);
    w836_seats(&sl_list, occ, &s0, &s1);
    CHECK(s0 <= 5 && s1 <= 5, "W864: Free Play - hoechstens 5 VTs je Seite (Menschen zaehlen mit), wie System Link");
    /* 3. Mission: eingefroren, keine Aenderung */
    lobby_list = H.c.s.eff;
    for (k = 0; k < 5; k++) w864_step(&H, 0x32, &J, 0x32, &now, &hint, 0);
    for (k = 0; k < 10; k++) w864_step(&H, 0x4C, &J, 0x4C, &now, &hint, 1);
    CHECK(!w864_edit(&H, "e1r") && H.c.s.c.ph.frozen && lbr_equal(&H.c.s.eff, &lobby_list) && lbr_equal(&J.c.s.eff, &lobby_list),
          "W864: Free Play - in der Mission keine Aenderung (LBU_MISSION), beide Listen gleich");
    /* 4. Host-Wechsel im Live-Match: Mission laeuft weiter; der neue Host uebernimmt die Liste fuer das naechste Match */
    ok = w864_hostmig(&J, 1);
    for (k = 0; k < 30; k++) {
        hint = now;
        w864_tick(&J, 0x4E, now, hint);
        now += 200u;
    }
    for (k = 0; k < 15; k++) {
        w864_tick(&J, 0x50, now, hint);
        now += 200u;
    }
    w864_tick(&J, 0x00, now, now - 4000u);
    now += 200u;
    J.c.ha = 1;
    for (k = 0; k < 15; k++) {
        w864_tick(&J, 0x22, now, now - 4000u);
        now += 200u;
    }
    CHECK(ok && J.c.s.role == LBR_ROLE_HOST && lbr_equal(&J.c.s.eff, &lobby_list) && lbr_hash(&J.c.s.eff) == lbr_hash(&lobby_list),
          "W864: Free Play - Host-Wechsel: neuer Host erstellt das naechste Match mit derselben Liste (Seed, Pruefsumme)");
    ok = w864_edit(&J, "e1r");
    w864_tick(&J, 0x22, now, now - 4000u);
    CHECK(ok && J.c.s.eff.n == 1, "W864: Free Play - neuer Host kann die uebernommene Liste bearbeiten");
}

/* ---------- Kampagne: automatisch, keine Bedienung von Hand, kein Weg am Server-Plan vorbei ---------- */
static void w864_camp_tests(void)
{
    w864_cli H, J;
    uint32_t now = 900000u, hint = 0, rng = 0x864u;
    lbr_roster own, before;
    int k, ok, it, bad = 0, fills;
    /* a) Standard (Auffuellen auf 3): die eigene Free-Play-Liste kommt nicht hinein, von Hand abgelehnt */
    w864_init(&H, LBR_MODE_CAMPAIGN, 1, -1, 0x3333u, 4242u);
    w864_init(&J, LBR_MODE_CAMPAIGN, 1, -1, 0x4444u, 31u);
    lbr_parse_text("e3r,e3r,e3r,e3r,a3r", &H.c.s.local, 4242u); /* Liste aus Free Play/System Link bzw. user.cfg */
    own = H.c.s.local;
    J.c.s.host_ip = 0x0A000001u;
    H.c.ha = 1;
    for (k = 0; k < 10; k++) w864_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    ok = H.c.s.eff.n == 5 && w836_all_fallback(&H.c.s.eff) && !w864_edit(&H, "e3r,e3r,e3r,e3r,e3r");
    for (k = 0; k < 3; k++) w864_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    ok &= w836_all_fallback(&H.c.s.eff) && H.edits_no == 1 && H.edits_ok == 0;
    CHECK(ok, "W864: Kampagne - auf 3 gegen 3 aufgefuellt (Rueckfall), Bedienung von Hand abgelehnt (LBU_CAMP)");
    CHECK(w864_plan(&H, "e1r+40,e1r,e2r,a1r,a1r"), "W864: Kampagne - Bot-Plan des Servers wird angenommen");
    for (k = 0; k < 3; k++) w864_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    J.c.s.jmark = now;
    for (k = 0; k < 10; k++) w864_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    CHECK(lbr_equal(&J.c.s.eff, &H.c.s.eff) && H.c.s.eff.b[0].fine == 40 && !w864_edit(&J, "e1r"),
          "W864: Kampagne - Beitretender sieht den Plan des Hosts, kann nichts aendern");
    /* b) loc_bots_fill=0 (kein Auffuellen): trotzdem keine eigene Liste (frueher LBU_EDIT + user.cfg-Liste) */
    w864_init(&H, LBR_MODE_CAMPAIGN, 1, 0, 0x5555u, 77u);
    lbr_parse_text("e3r,e3r,e3r", &H.c.s.local, 77u);
    H.c.ha = 1;
    for (k = 0; k < 10; k++) w864_tick(&H, 0x22, now += 200u, 0);
    ok = H.c.fm == 0 && H.c.s.eff.n == 0 && H.campown && !w864_edit(&H, "e3r,e3r,e3r");
    for (k = 0; k < 5; k++) w864_tick(&H, 0x22, now += 200u, 0);
    CHECK(ok && H.c.s.eff.n == 0, "W864: Kampagne mit loc_bots_fill=0 - Liste beginnt leer, eigene/user.cfg-Liste kommt nicht hinein, "
                                  "von Hand abgelehnt");
    CHECK(w864_plan(&H, "e1r,a1r") && (w864_tick(&H, 0x22, now += 200u, 0), H.c.s.eff.n == 2),
          "W864: Kampagne mit loc_bots_fill=0 - nur der Bot-Plan stellt Bots");
    /* c) danach Free Play: die eigene Liste ist zurueck */
    H.mode = LBR_MODE_LIVEFREE;
    for (k = 0; k < 5; k++) w864_tick(&H, 0x22, now += 200u, 0);
    CHECK(!H.campown && H.c.s.eff.n == 3 && lbr_count_side(&H.c.s.eff, LBR_SIDE_ENEMY) == 3,
          "W864: nach der Kampagne in Free Play - eigene Liste zurueck (Kampagnen-Liste weg)");
    /* d) Host-Wechsel in der Kampagne: der neue Host uebernimmt nichts */
    w864_init(&J, LBR_MODE_CAMPAIGN, 1, -1, 0x6666u, 5u);
    J.c.s.role = LBR_ROLE_JOIN;
    J.c.s.eff = own;
    CHECK(!w864_hostmig(&J, 1) && J.c.s.local.n == 0, "W864: Kampagne - Host-Wechsel uebernimmt keine Liste (neue Lobby = Kampagne)");
    /* e) Zufall: in der Kampagne erreichen 2000 Bedienversuche nie die Liste; sie bleibt die der Regel bzw. des Plans */
    w864_init(&H, LBR_MODE_CAMPAIGN, 1, -1, 0x7777u, 3u);
    H.c.ha = 1;
    fills = 0;
    for (it = 0; it < 2000; it++) {
        char txt[48];
        int n, i;
        rng = rng * 1103515245u + 12345u;
        H.cfg_fill = (int)((rng >> 16) % 7u) - 1; /* -1..5 */
        n = 1 + (int)((rng >> 8) % 5u);
        for (i = 0; i < n; i++) {
            txt[i * 4] = (rng >> (i + 3)) & 1u ? 'e' : 'a';
            txt[i * 4 + 1] = (char)('0' + ((rng >> (i * 2 + 5)) & 3u));
            txt[i * 4 + 2] = 'r';
            txt[i * 4 + 3] = ',';
        }
        txt[n * 4 - 1] = 0;
        w864_tick(&H, 0x22, now += 200u, 0);
        before = H.c.s.local;
        if (w864_edit(&H, txt) || !lbr_equal(&before, &H.c.s.local)) bad++;
        fills += H.c.fm > 0;
    }
    CHECK(bad == 0 && H.edits_ok == 0 && H.edits_no == 2000 && fills > 0,
          "W864: Kampagne - Zufall 2000 Bedienversuche (loc_bots_fill -1..5): keiner aendert die Liste");
}

static void w864_tests(void)
{
    w864_rule_tests();
    w864_model_tests();
    w864_camp_tests();
}
