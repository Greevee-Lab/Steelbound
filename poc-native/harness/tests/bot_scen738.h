/* bot_scen738.h - W738 BOT-SKILL-LADDER: S64 Staerkeregler (bot_profile_power) und seine Uebertragung in der Bot-Liste (SBBT v3).
 * Kampagne (KONZEPT_KAMPAGNE §2.1): Bots fuellen freie Plaetze, ihre Staerke wird je Gefecht fein eingestellt. Die Skala 0..300 trifft an
 * den Stufenpunkten 0/100/200/300 byte-gleich die eingebauten Profile; dazwischen linear je Zahlenfeld, Stufenmerkmale ab der Intervallmitte. */

/* W738 Chaff je Stufe (Nachtrag 8.12.: Veteran und Godlike chaffen sehr gut, Ass stark, Rekrut spaet/unsicher): N Lenkraketen von vorn auf den
 * stehenden Bot (wie S53, je Rakete eigene Kennung und eigener Seed), gezaehlt wird, gegen wie viele er Chaff wirft und wie viele Seitenschritte
 * er beginnt. Der Wurf haengt nicht mehr am Seitenschritt (eigene Reaktion/Entscheidung chaff_reaction_s/chaff_prob). */
static void s64_chaff_count(bot_map *m, const bot_profile *prof, int n, int *thrown, int *dodged)
{
    static bot_state st;
    static bot_world w;
    bot_cmd out;
    int k, t;
    *thrown = *dodged = 0;
    for (k = 0; k < n; k++) {
        int dodge = 0;
        bot_init(&st, m, 0, 0, prof, ST_MEDIUM, 6400u + (uint32_t)k);
        memset(&w, 0, sizeof w);
        w.valid = BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_VTS | BOT_W_PROJ | BOT_W_OWN_CHAFF;
        w.time_left = 300.0;
        w.own.hp = w.own.hp_max = 3200.0;
        w.own.energy = w.own.energy_max = 100.0;
        w.own.chaff = 5;
        w.own.lock_target = -1;
        w.own.last_attacker = -1;
        for (t = 0; t < BOT_WSLOTS; t++) w.own.slot[t].weapon = BOT_NONE;
        w.vt[0].present = w.vt[0].alive = 1;
        w.vt[0].type = ST_MEDIUM;
        w.vt[5].present = w.vt[5].alive = 1;
        w.vt[5].side = 1;
        w.vt[5].type = ST_HEAVY;
        w.vt[5].pos.z = 1200.0;
        for (t = 0; t < 90; t++) {
            double z = 330.0 - 210.0 * t * BOT_TICK_S;
            w.n_proj = z > 5.0 ? 1 : 0;
            w.proj[0].id = 64000u + (uint32_t)k;
            w.proj[0].pos.y = 0.5 * m->vm.target_height;
            w.proj[0].pos.z = z;
            w.proj[0].vel.z = -210.0;
            w.proj[0].age = 1.0 + t * BOT_TICK_S;
            w.proj[0].owner = 5;
            w.proj[0].target = 0;
            w.proj[0].guided = 1;
            w.proj[0].weapon = SW_MISSILE;
            bot_think(&st, &w, m, t, &out);
            if (st.evade_until > t) dodge = 1;
        }
        *thrown += st.ctr.chaff_proj > 0;
        *dodged += dodge;
    }
}

static void s64_chaff_ladder(void)
{
    enum { N = 60 };
    bot_map *m = new_map();
    bot_profile vet_nodge, p;
    int lvl, th[4], dg[4], th_nd, dg_nd, mono = 1, pw;
    bot_mission_init(m, 64);
    for (lvl = 0; lvl < 4; lvl++) s64_chaff_count(m, P(lvl), N, &th[lvl], &dg[lvl]);
    vet_nodge = *P(BOT_PROFILE_VETERAN);
    vet_nodge.evade_prob = 0.0; /* weicht nie aus - der Wurf haengt nicht am Seitenschritt */
    s64_chaff_count(m, &vet_nodge, N, &th_nd, &dg_nd);
    printf("  S64 Chaff je Stufe (%d Lenkraketen): Wurf Rekrut %d, Veteran %d, Ass %d, Godlike %d; Seitenschritt %d/%d/%d/%d; Veteran ohne Ausweichen "
           "Wurf %d, Schritt %d\n", N, th[0], th[1], th[2], th[3], dg[0], dg[1], dg[2], dg[3], th_nd, dg_nd);
    CHECK(th[1] >= N * 85 / 100 && th[2] >= N * 85 / 100 && th[3] == N, "S64 Chaff sehr gut ab Veteran: Veteran %d, Ass %d, Godlike %d von %d", th[1], th[2],
          th[3], N);
    CHECK(th[0] <= N * 55 / 100 && th[0] < th[1] && th[1] <= th[2] + 2 && th[2] <= th[3], "S64 Chaff-Leiter Rekrut %d < Veteran %d <= Ass %d <= Godlike %d",
          th[0], th[1], th[2], th[3]);
    CHECK(dg_nd == 0 && th_nd >= N * 85 / 100, "S64 Chaff unabhaengig vom Seitenschritt: Veteran ohne Ausweichen Wurf %d, Schritt %d", th_nd, dg_nd);
    /* Regler: Chaff-Werte monoton ueber die ganze Skala (Reaktion faellt, Wahrscheinlichkeit steigt) */
    for (pw = 0; pw < BOT_POWER_MAX; pw += 5) {
        bot_profile_power(pw, &p);
        bot_profile_power(pw + 5, &vet_nodge);
        if (vet_nodge.chaff_reaction_s > p.chaff_reaction_s + 1e-12 || vet_nodge.chaff_prob < p.chaff_prob - 1e-12) mono = 0;
    }
    CHECK(mono, "S64 Chaff-Werte ueber die Skala monoton");
    free(m);
}

static void s64_power(void)
{
    const bot_profile_field *pf;
    int nf = bot_profile_fields(&pf), lvl, i, f, bad_pt = 0, bad_mono = 0, bad_thr = 0, bad_cov = 0;
    bot_profile p, q;

    /* A. Stufenpunkte: genau das eingebaute Profil (alle Bytes, damit auch bot_version) */
    for (lvl = 0; lvl <= BOT_PROFILE_GODLIKE; lvl++) {
        bot_profile_power(bot_power_of_level(lvl), &p);
        if (memcmp(&p, bot_profile_builtin(lvl), sizeof p) != 0 || bot_version(&p) != bot_version(bot_profile_builtin(lvl))) bad_pt |= 1 << lvl;
    }
    CHECK(!bad_pt, "S64 Stufenpunkte byte-gleich mit den Profilen (Maske %X)", bad_pt);
    bot_profile_power(-7, &p);
    bot_profile_power(BOT_POWER_MAX + 50, &q);
    CHECK(memcmp(&p, P(0), sizeof p) == 0 && memcmp(&q, P(BOT_PROFILE_GODLIKE), sizeof q) == 0, "S64 Klemmen unter 0 / ueber %d", BOT_POWER_MAX);

    /* B. Abdeckung: jedes Profilfeld steht in der Tabelle (sonst bliebe es zwischen den Stufen auf der unteren Stufe haengen). Das Layout wird aus
     * der Tabelle (Reihenfolge wie im Block, natuerliche Ausrichtung) nachgerechnet: jedes Feld liegt dort, wo es nach seinem Vorgaenger liegen
     * muss, und die Groesse stimmt - ein fehlendes Feld verschiebt die folgenden oder die Groesse. */
    {
        size_t off = sizeof p.name, sz;
        for (i = 0; i < nf; i++) {
            sz = pf[i].kind == BOT_PF_DOUBLE ? sizeof(double) : pf[i].kind == BOT_PF_INT ? sizeof(int) : sizeof(uint32_t);
            off = (off + sz - 1) / sz * sz;
            if ((size_t)pf[i].offset != off) bad_cov |= 1;
            off += sz;
        }
        off = (off + sizeof(double) - 1) / sizeof(double) * sizeof(double);
        if (off != sizeof(bot_profile)) bad_cov |= 2;
    }
    CHECK(offsetof(bot_profile, name) == 0 && !bad_cov, "S64 Feldtabelle deckt das Profil ab (%d Felder, Fehler %d) - neues Feld in PFIELDS nachtragen", nf,
          bad_cov);

    /* C. Zwischenwerte monoton je Feld und Intervall, Endpunkte exakt; Stufenmerkmale wechseln genau bei f = 50 */
    for (lvl = 0; lvl < BOT_PROFILE_GODLIKE; lvl++) {
        const bot_profile *a = P(lvl), *b = P(lvl + 1);
        for (i = 0; i < nf; i++) {
            const char *pa = (const char *)a + pf[i].offset, *pb = (const char *)b + pf[i].offset;
            double prev = 0.0;
            for (f = 0; f <= BOT_POWER_STEP; f++) {
                const char *pv;
                bot_profile_power(lvl * BOT_POWER_STEP + f, &p);
                pv = (const char *)&p + pf[i].offset;
                if (pf[i].kind == BOT_PF_DOUBLE) {
                    double va, vb, v;
                    memcpy(&va, pa, sizeof va);
                    memcpy(&vb, pb, sizeof vb);
                    memcpy(&v, pv, sizeof v);
                    if ((f == 0 && v != va) || (f == BOT_POWER_STEP && v != vb)) bad_mono |= 1;
                    if (v < (va < vb ? va : vb) || v > (va < vb ? vb : va)) bad_mono |= 2;
                    if (f > 0 && ((vb >= va && v < prev) || (vb < va && v > prev))) bad_mono |= 4;
                    prev = v;
                } else {
                    size_t n = pf[i].kind == BOT_PF_INT ? sizeof(int) : sizeof(uint32_t);
                    if (memcmp(pv, 2 * f >= BOT_POWER_STEP ? pb : pa, n) != 0) bad_thr |= 1 << lvl;
                }
            }
        }
    }
    CHECK(!bad_mono, "S64 Zahlenfelder monoton zwischen den Nachbarstufen, Endpunkte exakt (Maske %X)", bad_mono);
    CHECK(!bad_thr, "S64 Stufenmerkmale (Gang, Modell, Bausteine) wechseln an der Intervallmitte (Maske %X)", bad_thr);
    bot_profile_power(150, &p);
    CHECK(strcmp(p.name, "Veteran+50") == 0 && p.max_gear == P(2)->max_gear && p.model == P(2)->model &&
              p.reaction_s == P(1)->reaction_s + (P(2)->reaction_s - P(1)->reaction_s) * 0.5,
          "S64 Staerke 150 = Veteran+50 (Reaktion %.3f s, Gang %d, Modell %d)", p.reaction_s, p.max_gear, p.model);
    bot_profile_power(49, &q);
    CHECK(strcmp(q.name, "Recruit+49") == 0 && q.max_gear == P(0)->max_gear && q.feat == P(0)->feat, "S64 Staerke 49 traegt die Rekrut-Merkmale");

    /* D. Labor-A/B je Feld: nur das gewaehlte Feld wechselt */
    {
        int fr = -1;
        for (i = 0; i < nf; i++) if (strcmp(pf[i].name, "reaction_s") == 0) fr = i;
        p = *P(1);
        bot_profile_copy_field(&p, P(2), fr);
        q = *P(1);
        q.reaction_s = P(2)->reaction_s;
        CHECK(fr >= 0 && memcmp(&p, &q, sizeof p) == 0 && bot_profile_copy_field(&p, P(2), nf) == -1, "S64 A/B: Feld reaction_s aus dem Ass, sonst Veteran");
    }

    /* E. Determinismus mit Zwischenstaerken (Schnappschuss/Rueckspielen wie S7) */
    {
        bot_map *m = new_map();
        sim_world *a, *b, *snap;
        bot_profile pw[4];
        int t;
        uint32_t h1, h2, h3;
        sim_map_hill(m, 0, 0, 60, 300);
        bot_mission_init(m, 64);
        bot_profile_power(150, &pw[0]);
        bot_profile_power(37, &pw[1]);
        bot_profile_power(250, &pw[2]);
        bot_profile_power(283, &pw[3]);
        a = new_world(m, 64, 600);
        b = new_world(m, 64, 600);
        snap = new_world(m, 64, 600);
        for (i = 0; i < 2; i++) {
            sim_world *w = i ? b : a;
            sim_add(w, 0, 0, ST_LIGHT, SIM_CTL_BOT, &pw[0], -600, -300, 0.3);
            sim_add(w, 1, 0, ST_HEAVY, SIM_CTL_BOT, &pw[1], -650, -350, 0.3);
            sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_BOT, &pw[2], 600, 300, -2.8);
            sim_add(w, 6, 1, ST_SCOUT, SIM_CTL_BOT, &pw[3], 650, 350, -2.8);
            sim_loadout(w, 0, SW_MG, SW_CANNON, SW_MISSILE, -1);
            sim_loadout(w, 1, SW_CANNON, -1, SW_SALVO, -1);
            sim_loadout(w, 5, SW_ASSAULT, SW_CANNON, SW_MISSILE, -1);
            sim_loadout(w, 6, SW_MG, -1, -1, -1);
        }
        for (t = 0; t < 1600; t++) sim_step(a);
        for (t = 0; t < 1600; t++) {
            sim_step(b);
            if (t == 799) memcpy(snap, b, sizeof(*b));
        }
        h1 = a->hash;
        h2 = b->hash;
        memcpy(b, snap, sizeof(*b));
        for (t = 800; t < 1600; t++) sim_step(b);
        h3 = b->hash;
        CHECK(h1 == h2 && h1 == h3, "S64 Determinismus Zwischenstaerken: %08X / %08X / Rueckspielen %08X", h1, h2, h3);
        CHECK(strcmp(a->bot[1].prof.name, "Recruit+37") == 0 && a->bot[1].prof.reaction_s == pw[1].reaction_s, "S64 Profil im Zustand (%s)",
              a->bot[1].prof.name);
        free(a); free(b); free(snap); free(m);
    }

    /* F. Uebertragung: Bot-Liste mit Feinstaerke (Text "+NN", SBBT v3), ohne Feinstaerke unveraendert v1/v2 */
    {
        lbr_roster r, r2;
        lbr_pkt k;
        uint8_t pk[LBR_PKT_MAXLEN + 4];
        char txt[LBR_TEXT_MAX];
        int len, ok;
        ok = lbr_parse_text("e1r+50,a2v151+7,e0r,a2r+99", &r, 11u) && r.n == 4 && lbr_power(&r.b[0]) == 150 && lbr_power(&r.b[1]) == 207 &&
             lbr_power(&r.b[2]) == 0 && lbr_power(&r.b[3]) == 299 && r.b[1].vt == LBR_VT_SINGLE && lbr_build_text(&r, txt, (int)sizeof txt) &&
             strcmp(txt, "e1r+50,a2v151+7,e0r,a2r+99") == 0;
        CHECK(ok, "S64 Textform mit Feinstaerke lesen/schreiben (%s)", txt);
        CHECK(!lbr_parse_text("e3r+1", &r2, 1u) && !lbr_parse_text("e1r+100", &r2, 1u) && !lbr_parse_text("e1r+0", &r2, 1u) &&
                  !lbr_parse_text("e1r+", &r2, 1u) && !lbr_parse_text("e1r+5x", &r2, 1u) && !lbr_parse_text("e1+5r", &r2, 1u),
              "S64 ungueltige Feinstaerke abgelehnt (ueber Godlike, 100, 0, leer)");
        len = lbr_build(pk, (int)sizeof pk, 0x1234u, 0, &r);
        ok = len == LBR_PKT_LEN3 && pk[4] == 3 && pk[LBR_PKT_LEN2] == 50 && pk[LBR_PKT_LEN2 + 1] == 7 && pk[LBR_PKT_LEN2 + 3] == 99 &&
             lbr_parse(pk, len, &k) && lbr_equal(&k.r, &r) && lbr_hash(&k.r) == lbr_hash(&r) && lbr_power(&k.r.b[3]) == 299;
        CHECK(ok, "S64 SBBT v3 (%d Byte) mit Feinstaerke hin und zurueck gleich", len);
        /* Pruefsumme haengt an der Feinstaerke; ohne Feinstaerke wie vorher (v1, gleiche Pruefsumme wie S705) */
        r2 = r;
        r2.b[0].fine = 51;
        CHECK(lbr_hash(&r2) != lbr_hash(&r) && !lbr_equal(&r2, &r), "S64 Pruefsumme/Gegenprobe unterscheiden Feinstaerke");
        CHECK(lbr_parse_text("e1r,a23", &r2, 7u) && lbr_hash(&r2) == 0xD4E7006Bu && lbr_build(pk, (int)sizeof pk, 0x1234u, 0, &r2) == LBR_PKT_LEN,
              "S64 ohne Feinstaerke SBBT v1 und Pruefsumme wie vor W738");
        /* v3-Pakete fail closed */
        len = lbr_build(pk, (int)sizeof pk, 0x1234u, 0, &r);
        pk[LBR_PKT_LEN2] = 100;
        ok = !lbr_parse(pk, len, &k);
        pk[LBR_PKT_LEN2] = 50;
        pk[LBR_PKT_LEN2 + 5] = 1; /* ungenutzter Eintrag */
        ok = ok && !lbr_parse(pk, len, &k);
        pk[LBR_PKT_LEN2 + 5] = 0;
        ok = ok && lbr_parse(pk, len, &k) && !lbr_parse(pk, LBR_PKT_LEN2, &k); /* v3-Kennung mit v2-Laenge */
        lbr_parse_text("e3r,e1r+20", &r2, 3u);
        len = lbr_build(pk, (int)sizeof pk, 0x1234u, 0, &r2);
        pk[LBR_PKT_LEN2] = 5; /* Godlike + fein */
        ok = ok && len == LBR_PKT_LEN3 && !lbr_parse(pk, len, &k);
        pk[LBR_PKT_LEN2] = 0;
        pk[LBR_PKT_LEN2 + 1] = 0; /* v3 ohne jede Feinstaerke ist nicht kanonisch */
        ok = ok && !lbr_parse(pk, len, &k);
        CHECK(ok, "S64 SBBT v3 ungueltig: fein 100, ungenutzter Eintrag, falsche Laenge, Godlike+fein, v3 ohne Feinstaerke");
        /* Menue: Stufe wechseln setzt die Feinstaerke zurueck (die Liste bleibt gueltig) */
        lbr_parse_text("e2r+60", &r2, 3u);
        lbr_cycle(&r2.b[0], LBR_F_SKILL, 1);
        CHECK(r2.b[0].skill == LBR_SK_GODLIKE && r2.b[0].fine == 0 && lbr_valid(&r2), "S64 Stufenwahl im Menue = genaue Stufe");
        CHECK(lbr_set_power(&r2.b[0], 300) && r2.b[0].skill == 3 && !r2.b[0].fine && !lbr_set_power(&r2.b[0], 301) && !lbr_set_power(&r2.b[0], -1),
              "S64 lbr_set_power Grenzen");
    }
    printf("  S64 Staerkeregler: %d Felder, Stufen 0/100/200/300 exakt, Zwischenwerte monoton, Merkmale ab Intervallmitte, SBBT v3\n", nf);
    s64_chaff_ladder();
}
