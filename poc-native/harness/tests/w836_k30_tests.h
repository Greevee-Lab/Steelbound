/* w836_k30_tests.h - W836 KAMP-K30: Bots in Xbox-Live-/Kampagnen-Sitzungen (Lockstep), Menschen ersetzen Bots.
 * Teil von loc_net_selftest.c (CHECK, w736_sim, lbr_*, lru_*, hm_decide_live). Reine Bausteine aus loc_botroster.c und
 * ein Modell des Regelkanal-Threads (loc_rulenet.c lrn_thread + lrn_fill) fuer Host und Beitretenden. */
#include "loc_botload.h" /* lbl_order_vt: spielbare VT-Typen (Plan-Eintraege) */

/* ---------- Sitzungen und Mindestgroesse ---------- */
static void w836_session_tests(void)
{
    int ok = 1, m, l;
    CHECK(lbr_session_ok(LBR_MODE_SYSLINK, 0) && lbr_session_ok(LBR_MODE_SYSLINK, 1), "W836: System Link immer Bot-Sitzung");
    CHECK(lbr_session_ok(LBR_MODE_CAMPAIGN, 1) && lbr_session_ok(LBR_MODE_LIVEFREE, 1),
          "W836: Kampagne und Live Free Mission im Xbox-Live-Fluss sind Bot-Sitzungen");
    CHECK(!lbr_session_ok(LBR_MODE_CAMPAIGN, 0) && !lbr_session_ok(LBR_MODE_LIVEFREE, 0),
          "W836: Byte 0/1 ohne Live-Fluss (Titel-/Offline-Menue) keine Bot-Sitzung");
    for (m = -3; m < 300; m++)
        for (l = 0; l < 2; l++)
            if (m != 0 && m != 1 && m != 2 && lbr_session_ok(m, l)) ok = 0;
    CHECK(ok && !lbr_session_ok(0xFF, 1), "W836: unbekannte/nicht lesbare Modi (0xFF) nie Bot-Sitzung");
    CHECK(lbr_fill_min(-1, LBR_MODE_CAMPAIGN, 1) == 3 && LBR_CAMP_MIN_SIDE == 3, "W836: Kampagne fuellt auf 3 je Seite auf (Konzept 2)");
    CHECK(lbr_fill_min(-1, LBR_MODE_LIVEFREE, 1) == 0 && lbr_fill_min(-1, LBR_MODE_SYSLINK, 0) == 0,
          "W836: Live Free Mission/System Link ohne Auffuellen (Host waehlt im Overlay)");
    CHECK(lbr_fill_min(-1, LBR_MODE_CAMPAIGN, 0) == 0 && lbr_fill_min(3, LBR_MODE_CAMPAIGN, 0) == 0,
          "W836: ohne Bot-Sitzung nie auffuellen (auch Labor)");
    CHECK(lbr_fill_min(0, LBR_MODE_CAMPAIGN, 1) == 0, "W836: loc_bots_fill=0 schaltet die Kampagne ab");
    CHECK(lbr_fill_min(5, LBR_MODE_LIVEFREE, 1) == 5 && lbr_fill_min(1, LBR_MODE_SYSLINK, 0) == 1,
          "W836: Labor loc_bots_fill 1..5 in jeder Bot-Sitzung");
    CHECK(lbr_fill_min(6, LBR_MODE_CAMPAIGN, 1) == 0 && lbr_fill_min(-2, LBR_MODE_CAMPAIGN, 1) == 0 &&
              lbr_fill_min(1000, LBR_MODE_SYSLINK, 0) == 0,
          "W836: ungueltige Werte -> aus");
    CHECK(lbr_fill_target(1, 0, 3) == 3 && lbr_fill_target(2, 1, 3) == 3 && lbr_fill_target(4, 1, 3) == 4 &&
              lbr_fill_target(1, 5, 3) == 5 && lbr_fill_target(5, 5, 3) == 5 && lbr_fill_target(1, 0, 1) == 1,
          "W836: Ziel je Seite = max(Mindestzahl, Menschen der staerkeren Seite)");
    CHECK(lbr_fill_target(1, 0, 0) == -1 && lbr_fill_target(1, 0, 6) == -1 && lbr_fill_target(-1, 0, 3) == -1 &&
              lbr_fill_target(11, 0, 3) == -1 && lbr_fill_target(0, 11, 3) == -1,
          "W836: Ziel - ungueltige Eingaben abgewiesen");
}

static int w836_all_fallback(const lbr_roster *r)
{
    int i;
    for (i = 0; i < r->n; i++)
        if (r->b[i].vt != LBR_VT_GEN1 || r->b[i].skill != LBR_SK_VETERAN || r->b[i].fine) return 0;
    return 1;
}

/* VTs je Seite beim Missionsstart (Menschen occ + Bots mit Platz, lbr_assign relativ zum Host) */
static void w836_seats(const lbr_roster *r, const int occ[10], int *s0, int *s1)
{
    int sl[LBR_MAX], sd[LBR_MAX], i;
    *s0 = *s1 = 0;
    for (i = 0; i < 10; i++)
        if (occ[i] >= 0) (occ[i] & 1) ? (*s1)++ : (*s0)++;
    lbr_assign(r, occ, lbr_host_side(occ, 0), 0, sl, sd);
    for (i = 0; i < r->n; i++)
        if (sl[i] >= 0) sd[i] ? (*s1)++ : (*s0)++;
}

static void w836_fill_tests(void)
{
    lbr_roster r, r2, plan;
    int occ[10], i, s0, s1, ok, ch;
    for (i = 0; i < 10; i++) occ[i] = -1;
    /* 1 Mensch + 5 Bots */
    lbr_clear(&r, 0x836u);
    ch = lbr_camp_fill(&r, 1, 0, 3);
    CHECK(ch == 5 && r.n == 5 && lbr_count_side(&r, LBR_SIDE_ALLY) == 2 && lbr_count_side(&r, LBR_SIDE_ENEMY) == 3 &&
              w836_all_fallback(&r) && r.seed == 0x836u,
          "W836: 1 Mensch -> 2 verbuendete + 3 gegnerische Bots (Veteran, Gen 1), Seed bleibt");
    occ[0] = 0;
    w836_seats(&r, occ, &s0, &s1);
    CHECK(s0 == 3 && s1 == 3, "W836: 1 Mensch + 5 Bots = 3 gegen 3 beim Missionsstart");
    r2 = r;
    CHECK(lbr_camp_fill(&r, 1, 0, 3) == 0 && lbr_equal(&r, &r2), "W836: Auffuellen ist idempotent (gleicher Stand -> keine Aenderung)");
    /* Beitritt auf der Gegenseite ersetzt den letzten gegnerischen Bot */
    ch = lbr_camp_fill(&r, 1, 1, 3);
    CHECK(ch == 1 && lbr_count_side(&r, LBR_SIDE_ALLY) == 2 && lbr_count_side(&r, LBR_SIDE_ENEMY) == 2,
          "W836: Mensch tritt der Gegenseite bei -> ein gegnerischer Bot weniger, Verbuendete unveraendert");
    occ[1] = 1;
    w836_seats(&r, occ, &s0, &s1);
    CHECK(s0 == 3 && s1 == 3, "W836: 1 + 2 Bots gegen 1 + 2 Bots");
    /* zweiter Mensch auf der Seite des Hosts: "2 Menschen gegen 1 + Bots" */
    ch = lbr_camp_fill(&r, 2, 1, 3);
    occ[2] = 0;
    w836_seats(&r, occ, &s0, &s1);
    CHECK(ch == 1 && lbr_count_side(&r, LBR_SIDE_ALLY) == 1 && lbr_count_side(&r, LBR_SIDE_ENEMY) == 2 && s0 == 3 && s1 == 3,
          "W836: 2 Menschen + 1 Bot gegen 1 Mensch + 2 Bots");
    /* Abgang vor dem Start: der Bot kommt zurueck */
    ch = lbr_camp_fill(&r, 2, 0, 3);
    CHECK(ch == 1 && lbr_count_side(&r, LBR_SIDE_ENEMY) == 3 && lbr_count_side(&r, LBR_SIDE_ALLY) == 1,
          "W836: Mensch verlaesst die Lobby vor dem Start -> Bot seiner Seite kehrt zurueck");
    /* groessere Seite bestimmt die Groesse: 4 gegen 1 -> 4 gegen 4 */
    lbr_clear(&r, 1u);
    lbr_camp_fill(&r, 4, 1, 3);
    CHECK(lbr_count_side(&r, LBR_SIDE_ALLY) == 0 && lbr_count_side(&r, LBR_SIDE_ENEMY) == 3, "W836: 4 Menschen gegen 1 -> 4 gegen 4");
    lbr_camp_fill(&r, 5, 5, 3);
    CHECK(r.n == 0, "W836: 5 gegen 5 Menschen -> keine Bots");
    /* ein angewandter Bot-Plan (K31: Einzel-VT + Feinstaerke) bleibt bis auf den ersetzten Bot stehen */
    lbr_clear(&plan, 9u);
    ok = lbr_add_single(&plan, LBR_SIDE_ALLY, lbl_order_vt(0), 0, 1) && lbr_add_single(&plan, LBR_SIDE_ALLY, lbl_order_vt(1), 0, 2) &&
         lbr_add_single(&plan, LBR_SIDE_ENEMY, lbl_order_vt(2), 0, 1) && lbr_add_single(&plan, LBR_SIDE_ENEMY, lbl_order_vt(3), 0, 0) &&
         lbr_add_single(&plan, LBR_SIDE_ENEMY, lbl_order_vt(4), 0, 2);
    plan.b[2].fine = 37;
    r = plan;
    ch = lbr_camp_fill(&r, 1, 0, 3);
    ok &= plan.n == 5 && ch == 0 && lbr_equal(&r, &plan);
    ch = lbr_camp_fill(&r, 1, 1, 3);
    ok &= ch == 1 && r.n == 4 && r.b[0].vtype == lbl_order_vt(0) && r.b[1].vtype == lbl_order_vt(1) &&
          r.b[2].vtype == lbl_order_vt(2) && r.b[2].fine == 37 && r.b[3].vtype == lbl_order_vt(3);
    CHECK(ok, "W836: Plan-Eintraege (Einzel-VT, Feinstaerke) bleiben, Beitritt nimmt den letzten Bot der Seite heraus");
    /* ungueltig: Liste unveraendert */
    r2 = r;
    ok = lbr_camp_fill(&r, -1, 0, 3) == -1 && lbr_camp_fill(&r, 1, 0, 0) == -1 && lbr_camp_fill(NULL, 1, 0, 3) == -1;
    ok &= lbr_equal(&r, &r2);
    r2.n = LBR_MAX + 3;
    ok &= lbr_camp_fill(&r2, 1, 0, 3) == -1 && r2.n == LBR_MAX + 3;
    CHECK(ok, "W836: ungueltige Eingaben/Liste -> -1, nichts geaendert");
    /* Fuzz: beliebige Listen und Lobby-Staende - Ergebnis immer gueltig, je Seite <= 5 VTs, Ziel exakt erreicht */
    {
        uint32_t x = 0x836836u;
        int k, bad = 0;
        for (k = 0; k < 20000; k++) {
            int ha, he, fm, n, t, j;
            x = x * 1103515245u + 12345u;
            ha = (int)(x >> 8) % 7 - 1;
            he = (int)(x >> 13) % 7 - 1;
            fm = (int)(x >> 18) % 7 - 1;
            n = (int)(x >> 23) % (LBR_MAX + 1);
            lbr_clear(&r, x);
            for (j = 0; j < n; j++) {
                x = x * 1103515245u + 12345u;
                if ((x >> 20) & 1) lbr_add_single(&r, (int)(x >> 9) & 1, 1 + (int)(x >> 11) % 30, 0, (int)(x >> 17) % 4);
                else lbr_add(&r, (int)(x >> 9) & 1, (int)(x >> 11) % 4, (int)(x >> 17) % 4);
            }
            r2 = r;
            ch = lbr_camp_fill(&r, ha, he, fm);
            t = lbr_fill_target(ha, he, fm);
            if (t < 0) {
                if (ch != -1 || !lbr_equal(&r, &r2)) bad++;
                continue;
            }
            if (ch < 0 || !lbr_valid(&r)) { bad++; continue; }
            if (ha <= t && he <= t && ha + he > 0 &&
                (lbr_count_side(&r, LBR_SIDE_ALLY) + ha != t || lbr_count_side(&r, LBR_SIDE_ENEMY) + he != t))
                bad++;
            if (lbr_camp_fill(&r, ha, he, fm) != 0) bad++; /* idempotent */
        }
        CHECKF(bad == 0, "W836: Fuzz Auffuellen 20000 Faelle - %d Abweichungen (gueltig, Ziel exakt, idempotent)", bad);
    }
}

/* ---------- Modell zweier Clients: Lobby, Beitritt, Mission, Host-Wechsel (Xbox Live) ---------- */
typedef struct {
    w736_sim s;
    lbr_t t;
    int fm, on, ha, he; /* Mindestzahl (Host, Kampagne), Auffuellen begonnen, Menschen je Seite (Lobby-Stand) */
} w836_cli;

static void w836_tick(w836_cli *c, int ls, uint32_t now, uint32_t hint)
{
    w736_sim *s = &c->s;
    uint32_t h[3];
    int src;
    h[0] = hint;
    h[1] = h[2] = 0;
    if (ls == 0x22 || ls == 0x23) s->t_host = now | 1u;
    s->freed = lru_clamp_lobby(&s->c, ls, now, s->t_host, s->jmark);
    if (!s->c.ph.frozen) { /* wie lrn_thread: Rolle, Auffuellen (nur Host), Liste */
        s->role = (s->t_host && (!s->jmark || (int32_t)(s->t_host - s->jmark) > 0)) ? LBR_ROLE_HOST
                  : s->jmark ? LBR_ROLE_JOIN : LBR_ROLE_OFFLINE;
        if (s->freed) c->on = 0;
        if (c->fm > 0 && s->role == LBR_ROLE_HOST) {
            lbr_roster r = s->local;
            if (!c->on) lbr_clear(&r, r.seed);
            if (lbr_camp_fill(&r, c->ha, c->he, c->fm) >= 0) s->local = r;
            c->on = 1;
        } else {
            c->on = 0;
        }
        lbr_decide_mode(&c->t, s->role, s->role == LBR_ROLE_JOIN ? s->host_ip : 0u, &s->local,
                        lbr_session_ok(LBR_MODE_CAMPAIGN, 1), &s->eff, &src);
    }
    s->frozen_n += lru_clamp_mission(&s->c, h, 3, now, ls == 0x22 || ls == 0x23, s->t_host, s->jmark);
}

/* ein 200-ms-Takt beider Clients mit SBBT-Austausch (Host -> Beitretender) */
static void w836_step(w836_cli *H, int lsH, w836_cli *J, int lsJ, uint32_t *now, uint32_t *hint, int in_mission)
{
    uint8_t b[LBR_PKT_MAXLEN];
    int len;
    if (in_mission) *hint = *now;
    w836_tick(H, lsH, *now, *hint);
    len = lbr_build(b, sizeof b, H->t.nonce, LBR_FL_READY | (in_mission ? LBR_FL_MISSION : 0u), &H->s.eff);
    if (len > 0) lbr_rx(&J->t, *now, J->s.host_ip, b, len);
    w836_tick(J, lsJ, *now, *hint);
    *now += 200u;
}

static void w836_model_tests(void)
{
    w836_cli H, J;
    uint32_t now = 500000u, hint = 0;
    lbr_roster lobby_list, J_new;
    int k, ok, occ[10], s0, s1;
    const char *d = NULL;
    memset(&H, 0, sizeof H);
    memset(&J, 0, sizeof J);
    lbr_init(&H.t, 0x1111u);
    lbr_init(&J.t, 0x2222u);
    lbr_parse_text("e3r,e3r,a2r", &H.s.local, 4242u); /* Liste aus System Link/Overlay - gehoert nicht in die Kampagne */
    lbr_clear(&J.s.local, 777u);
    H.fm = J.fm = 3;
    H.ha = 1; /* Host allein in seiner Kampagnen-Lobby */
    J.s.host_ip = 0x0A000001u;
    for (k = 0; k < 15; k++) w836_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    ok = H.s.role == LBR_ROLE_HOST && H.s.eff.n == 5 && lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 2 &&
         lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 3 && w836_all_fallback(&H.s.eff) && H.s.eff.seed == 4242u;
    CHECK(ok, "W836: Host oeffnet die Kampagnen-Lobby -> Liste beginnt neu: 1 Mensch + 5 Bots (Veteran, Gen 1), Seed bleibt");
    /* Beitritt auf der Gegenseite (Lobby noch nicht gestartet) */
    J.s.jmark = now;
    H.he = 1;
    J.ha = 1;
    J.he = 1; /* Lobby-Stand des Beitretenden (relativ zum Host); der Beitretende fuellt nie selbst auf */
    for (k = 0; k < 15; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok = J.s.role == LBR_ROLE_JOIN && lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 2 && lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 2;
    ok &= lbr_equal(&J.s.eff, &H.s.eff) && lbr_hash(&J.s.eff) == lbr_hash(&H.s.eff) && J.s.local.n == 0;
    CHECK(ok, "W836: Beitritt ersetzt einen Bot der Gegenseite; Beitretender uebernimmt die Liste des Hosts (gleiche Pruefsumme), "
              "eigene Liste bleibt leer");
    for (k = 0; k < 10; k++) occ[k] = -1;
    occ[0] = 0;
    occ[1] = 1;
    w836_seats(&J.s.eff, occ, &s0, &s1);
    CHECK(s0 == 3 && s1 == 3, "W836: beim Start 3 gegen 3 (je 1 Mensch + 2 Bots), auf beiden Clients dieselbe Belegung");
    lobby_list = H.s.eff;
    /* BEGIN, VT-Wahl, Mission: Liste eingefroren; ein Abgang in der Mission aendert nichts mehr */
    for (k = 0; k < 5; k++) w836_step(&H, 0x32, &J, 0x32, &now, &hint, 0);
    for (k = 0; k < 10; k++) w836_step(&H, 0x2F, &J, 0x2F, &now, &hint, 0);
    for (k = 0; k < 10; k++) w836_step(&H, 0x4C, &J, 0x4C, &now, &hint, 1);
    H.he = 0;
    J.he = 0;
    for (k = 0; k < 50; k++) w836_step(&H, 0x4E, &J, 0x4E, &now, &hint, 1);
    CHECK(H.s.c.ph.frozen && J.s.c.ph.frozen && lbr_equal(&H.s.eff, &lobby_list) && lbr_equal(&J.s.eff, &lobby_list),
          "W836: nach dem Start keine neue Mechanik - Abgang in der Mission aendert die Liste nicht (beide gleich)");
    /* Host-Wechsel im laufenden Live-Match (W655): Mission laeuft weiter, nichts wird uebertragen, Liste bleibt fest */
    CHECK(hm_decide_live(0x4E, 1, 0, &d) == HM_ACT_HINT_AFTER && hm_decide_live(0x4E, 0, 1, &d) == HM_ACT_NONE,
          "W836: Live-Host-Wechsel im Match - kein Neuaufbau (W655), Hinweis erst danach");
    for (k = 0; k < 50; k++) { /* der bisherige Host ist weg: nur noch der Beitretende rechnet */
        hint = now;
        w836_tick(&J, 0x4E, now, hint);
        now += 200u;
    }
    CHECK(J.s.c.ph.frozen && lbr_equal(&J.s.eff, &lobby_list),
          "W836: Host weg - der Beitretende rechnet die Bots mit der beim Start angewandten Liste weiter (deterministisch)");
    /* nach dem Match: der neue Host erstellt das naechste Match ueber Xbox Live - eigene Kampagnen-Liste, nicht die alte */
    for (k = 0; k < 15; k++) {
        w836_tick(&J, 0x50, now, hint);
        now += 200u;
    }
    w836_tick(&J, 0x00, now, now - 4000u);
    now += 200u;
    J.ha = 1;
    J.he = 0;
    for (k = 0; k < 15; k++) {
        w836_tick(&J, 0x22, now, now - 4000u);
        now += 200u;
    }
    J_new = J.s.eff;
    ok = J.s.role == LBR_ROLE_HOST && !J.s.c.ph.frozen && J_new.n == 5 && lbr_count_side(&J_new, LBR_SIDE_ENEMY) == 3 &&
         w836_all_fallback(&J_new) && J_new.seed == 777u && !lbr_equal(&J_new, &lobby_list);
    CHECK(ok, "W836: neuer Host - naechste Lobby beginnt mit eigener Kampagnen-Liste (eigener Seed), nichts vom alten Host");
}

/* W836 KAMP-K32: Bot-Ergebnis nur vom Start-Host mit durchgehender Sitzung (lce_sess_broken). Modell des Ablaufs in
 * loc_campbots: Stand beim Missionsstart s0, Pruefung bei jedem Takt gegen den aktuellen Stand. */
static void w836_sess_tests(void)
{
    lce_sess s0 = {3u, 7u, (uintptr_t)0x1000u}, c;
    int ok = 1, i;
    c = s0;
    CHECK(lce_sess_broken(&s0, &c) == LCE_SESS_KEPT, "W836 K32: Sitzung unveraendert -> Ergebnis erlaubt");
    c.mig++;
    CHECK(lce_sess_broken(&s0, &c) == LCE_SESS_HOSTMIG, "W836 K32: Host-Wechsel in der Mission -> kein Ergebnis");
    c = s0;
    c.brk++;
    CHECK(lce_sess_broken(&s0, &c) == LCE_SESS_BREAK, "W836 K32: Abriss der Treffpunkt-Verbindung (auch mit Fortsetzung) -> kein Ergebnis");
    c = s0;
    c.tun = (uintptr_t)0x2000u;
    CHECK(lce_sess_broken(&s0, &c) == LCE_SESS_TRANSPORT, "W836 K32: neuer Transport -> kein Ergebnis");
    c = s0;
    c.tun = 0;
    CHECK(lce_sess_broken(&s0, &c) == LCE_SESS_TRANSPORT && lce_sess_broken(NULL, &c) == LCE_SESS_TRANSPORT &&
              lce_sess_broken(&s0, NULL) == LCE_SESS_TRANSPORT,
          "W836 K32: ohne Transport bzw. ohne Stand -> kein Ergebnis");
    c = s0;
    c.mig++;
    c.brk++;
    CHECK(lce_sess_broken(&s0, &c) == LCE_SESS_HOSTMIG, "W836 K32: Host-Wechsel vor Abriss (erster Grund)");
    /* Zaehlerueberlauf: Ungleichheit, nicht Groesser - auch 0xFFFFFFFF -> 0 ist ein Wechsel */
    s0.mig = 0xFFFFFFFFu;
    c = s0;
    c.mig++;
    CHECK(lce_sess_broken(&s0, &c) == LCE_SESS_HOSTMIG, "W836 K32: Ueberlauf des Zaehlers ist ein Wechsel");
    /* Ablauf: Wechsel zu einem beliebigen Takt der Mission -> ab dort nie mehr erlaubt (kein Zurueckfallen) */
    for (i = 0; i < 64 && ok; i++) {
        lce_sess st = {1u, 1u, (uintptr_t)0x10u}, cur = st;
        int t, armed = 1;
        for (t = 0; t < 64; t++) {
            if (t == i) cur.brk++;
            if (t == i + 5) cur.brk--; /* selbst ein (unmoeglicher) Ruecksprung macht nichts wieder gut */
            if (armed && lce_sess_broken(&st, &cur) != LCE_SESS_KEPT) armed = 0;
        }
        ok = !armed;
    }
    CHECK(ok, "W836 K32: einmal verworfen bleibt verworfen (Modell bg_tick)");
    CHECK(strcmp(lce_sess_name(LCE_SESS_HOSTMIG), "Host-Wechsel") == 0 && lce_sess_name(99) != NULL, "W836 K32: Namen");
}

static void w836_k30_tests(void)
{
    w836_session_tests();
    w836_fill_tests();
    w836_model_tests();
    w836_sess_tests();
}
