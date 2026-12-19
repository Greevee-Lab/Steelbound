/* launcher_rules_test.inc - Selbsttest Regeln (lrules_selftest).
 * W939 V9: mechanisch aus launcher_rules.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_rules.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

#define printf cli_printf
void lrules_selftest(int *pass, int *fail)
{
    int rule, v, bad = 0;
    char why[200] = "";
    for (rule = LR_FIRST; rule <= LR_LAST; rule++) {
        for (v = 1; v >= 0; v--) {
            launcher_settings_t s;
            lr_env_t e;
            lr_res_t r[LR_N];
            int want_act, want_dis;
            if (v == 0 && kDef[rule].always) {
                continue; /* feste Info: greift immer */
            }
            lcfg_defaults(&s);
            lrules_env_default(&e, &s);
            lrules_fixture(rule, v, &s, &e);
            lrules_eval(&e, r);
            want_act = (SB_EDITION_COMMUNITY && rule == 32) ? 0 : v;
            want_dis = v && kDef[rule].locks;
            if (r[rule].active != want_act || r[rule].disable != want_dis ||
                (want_act && !r[rule].text[0]) ||
                (r[rule].active && lrules_pattern(rule) == 0)) {
                if (!bad) {
                    _snprintf_s(why, sizeof why, _TRUNCATE,
                                "R%d v=%d: active=%d disable=%d text='%.60s'",
                                rule, v, r[rule].active, r[rule].disable,
                                r[rule].text);
                }
                bad++;
            }
        }
    }
    /* Zusatz: R20 hat Zweittext, R21 laesst Ausschalten zu, R11 im Vollbild
     * nach Monitor, R12 verschwindet bei R11 (keine doppelte Begruendung). */
    {
        launcher_settings_t s;
        lr_env_t e;
        lr_res_t r[LR_N];
        lcfg_defaults(&s);
        lrules_env_default(&e, &s);
        strcpy_s(e.fx_pack, sizeof e.fx_pack, "X");
        e.pk_sel_rejected = 1;
        e.pk_sel_enabled = 1;
        s.window_mode = 1;
        s.width = 1600;
        s.height = 1200; /* Fenstermass 4:3, Monitor 16:9 -> Raender da */
        e.mon_w = 1024;
        e.mon_h = 768; /* Monitor 4:3 -> keine Raender */
        lrules_eval(&e, r);
        { /* W173: R14 - Schluessel des Effect Packs zaehlen nicht */
            launcher_settings_t t;
            lr_env_t e2;
            lr_res_t r2[LR_N];
            lcfg_defaults(&t);
            lcfg_gfx_apply(&t, LGP_ORIGINAL);
            t.shx[LSHX_SAT] = 140;
            lrules_env_default(&e2, &t);
            lrules_eval(&e2, r2);
            if (!r2[14].active) { bad++; }
            lcfg_gfx_lock_key(&e2.gfx_lock, "color_sat");
            lrules_eval(&e2, r2);
            if (r2[14].active) { bad++; }
            if (bad && !why[0]) {
                strcpy_s(why, sizeof why, "Zusatz: R14 mit Effect-Pack-Sperre");
            }
        }
        { /* W282 ISSUE6: ungueltiges Abbild -> Ordner-Modus frei (R1 aus) */
            launcher_settings_t t;
            lr_env_t e2;
            lr_res_t r2[LR_N];
            lcfg_defaults(&t);
            strcpy_s(t.game_image, sizeof t.game_image, "C:/falsch.iso");
            lrules_env_default(&e2, &t);
            e2.data_ok = 0;
            strcpy_s(e2.data_err, sizeof e2.data_err, "x");
            lrules_eval(&e2, r2);
            if (r2[1].active || r2[1].disable || !r2[3].active) {
                if (!bad) {
                    _snprintf_s(why, sizeof why, _TRUNCATE,
                                "Zusatz W282: R1 bei ungueltigem Abbild %d/%d, R3 %d",
                                r2[1].active, r2[1].disable, r2[3].active);
                }
                bad++;
            }
        }
        if (!r[20].text2[0] || !r[21].active || r[21].disable ||
            !r[11].active || r[12].active || !r[7].active) {
            if (!bad) {
                _snprintf_s(why, sizeof why, _TRUNCATE,
                            "Zusatz: R20.text2=%d R21=%d/%d R11=%d R12=%d R7=%d",
                            r[20].text2[0] != 0, r[21].active, r[21].disable,
                            r[11].active, r[12].active, r[7].active);
            }
            bad++;
        }
    }
    if (bad == 0) {
        printf("PASS 42 rules-logic (R1-R%d, %d Faelle)\n", LR_LAST,
               2 * LR_LAST - 2 + 1); /* R6/R13 nur "greift" */
        (*pass)++;
    } else {
        printf("FAIL 42 rules-logic: %d Abweichung(en), erste: %s\n", bad, why);
        (*fail)++;
    }
}
