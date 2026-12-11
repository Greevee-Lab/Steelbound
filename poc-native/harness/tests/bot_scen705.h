/* bot_scen705.h - W705 BOT-VTPICK: VT-Tabelle, Waffen-Presets, Einzel-VT in der Bot-Liste (rein, ohne Spiel). */
#pragma once
#include "loc_botload.h"
#include "loc_botroster.h"

static const char *s705_lt(const char *k) { return k; } /* Uebersetzer-Attrappe: Schluessel selbst */

static void s705_loadout(void)
{
    char err[160], txt[LBR_TEXT_MAX], lab[128];
    int vt, p, i, n_play = 0, n_pre = 0, gen_n[4] = {0, 0, 0, 0}, ok_slots = 0, bad_slots = 0, cover = 1, det = 1;
    uint16_t out[6];
    uint8_t out8[6];
    lbr_roster r, r2;
    lbr_bot b;

    /* 1. Tabelle: 31 spielbare VTs, je 1-3 Presets nur aus erlaubten Waffen, Gewicht <= STD, mit Nebenwaffe */
    CHECK(lbl_check(err, (int)sizeof err), "S705 Preset-Tabelle: %s", err);
    for (vt = 0; vt < LBL_NTYPES; vt++) {
        if (!lbl_playable(vt)) continue;
        n_play++;
        gen_n[lbl_vt_gen(vt)]++;
        n_pre += lbl_npresets(vt);
    }
    printf("  S705 Tabelle: %d VTs (Gen 1/2/3: %d/%d/%d), %d Presets\n", n_play, gen_n[1], gen_n[2], gen_n[3], n_pre);
    CHECK(n_play == 31 && !lbl_playable(4) && !lbl_playable(32) && gen_n[1] == 10 && gen_n[2] == 16 && gen_n[3] == 5,
          "S705 31 spielbare VTs (ohne Dammy/32-34), Generationen 10/16/5");
    CHECK(!strcmp(lbl_vt_name(15), "Quasar") && !strcmp(lbl_vt_name(29), "Earth Shaker") && lbl_vt_price(29) == 100 &&
              lbl_order_vt(0) == 0 && lbl_vt_gen(lbl_order_vt(LBL_NPLAY - 1)) == 3 && lbl_order_index(4) < 0,
          "S705 Namen, Preis, Reihenfolge nach Generation");

    /* 2. Umsetzen in die Waffenplaetze der KI (W803: ueber die Ausruestungsregel; hier eine Regel ohne feste Slots, alles
     *    waehlbar): Preset unveraendert; fehlt eine Waffe in der Auswahl, verliert das Preset sie (Aufrufer waehlt selbst) */
    for (vt = 0; vt < LBL_NTYPES; vt++)
        for (p = 0; p < lbl_npresets(vt); p++) {
            const lbl_preset *ps = lbl_preset_get(vt, p);
            lbl_rule rr;
            uint8_t w[6];
            int s, lost, same = 1;
            memset(&rr, 0, sizeof rr);
            memset(rr.fixed, LBL_NONE, sizeof rr.fixed);
            rr.n[0] = LBL_NMAIN;
            rr.n[1] = LBL_NSUB;
            rr.cap = lbl_vt_cap(vt);
            for (s = 0; s < LBL_NSUB; s++) {
                if (s < LBL_NMAIN) { rr.pick[0][s] = 1; rr.weight[0][s] = (uint8_t)lbl_weapon_weight(0, s); }
                rr.pick[1][s] = 1;
                rr.weight[1][s] = (uint8_t)lbl_weapon_weight(1, s);
            }
            if (ps->sub[0] == LBL_NONE) rr.fixed[3] = 24; /* Preset ohne Nebenwaffe: Nebenslot 1 fest (wie Prominence, Rail-G 0 kg) */
            same = lbl_preset_apply(vt, p, &rr, w, &lost);
            for (s = 0; s < 3; s++) same &= ps->main[s] == w[s];
            for (s = 0; s < 3; s++) same &= (ps->sub[0] == LBL_NONE ? (s ? LBL_NONE : 24) : ps->sub[s]) == w[3 + s];
            if (same && lost == 0 && lbl_ids_to_slots(w, 23, 33, out, 0xFFFF) && out[0] == ps->main[0] &&
                out[3] == 23 + (ps->sub[0] == LBL_NONE ? 24 : ps->sub[0]))
                ok_slots++;
            if (ps->sub[0] != LBL_NONE) {
                rr.pick[1][ps->sub[0]] = 0;
                lbl_preset_apply(vt, p, &rr, w, &lost);
                if (lost == 1) bad_slots++;
            } else {
                bad_slots++;
            }
        }
    CHECK(ok_slots == n_pre && bad_slots == n_pre, "S705 Presets -> Waffenplaetze %d/%d, ohne waehlbare Waffe Verlust %d/%d",
          ok_slots, n_pre, bad_slots, n_pre);
    CHECK(!lbl_preset_apply(4, 0, NULL, out8, NULL) && !lbl_preset_apply(3, 3, NULL, out8, NULL) && out8[0] == LBL_NONE,
          "S705 nicht spielbar / Preset ausserhalb -> kein Waffensatz");

    /* 3. Zufall/Generation: Preset deterministisch aus Seed, jedes Preset kommt vor */
    for (vt = 0; vt < LBL_NTYPES; vt++) {
        int seen[LBL_MAXP] = {0, 0, 0};
        uint32_t sd;
        if (!lbl_playable(vt)) continue;
        for (sd = 1; sd < 400; sd++) {
            int a = lbl_pick_auto(vt, sd * 2654435761u);
            if (a != lbl_pick_auto(vt, sd * 2654435761u) || a < 0 || a >= lbl_npresets(vt)) det = 0;
            else seen[a] = 1;
        }
        for (p = 0; p < lbl_npresets(vt); p++) cover &= seen[p];
    }
    CHECK(det && cover, "S705 Auto-Preset deterministisch (%d), alle Presets erreichbar (%d)", det, cover);

    /* 4. Bearbeiten: schnelle Wahl Zufall/Gen, erweitert Einzel-VT (Einstieg bei der Generation) und Preset */
    memset(&b, 0, sizeof b);
    b.vt = LBR_VT_GEN2;
    lbr_cycle(&b, LBR_F_ONE, 1);
    i = b.vtype;
    CHECK(b.vt == LBR_VT_SINGLE && lbl_vt_gen(b.vtype) == 2 && b.preset == 0, "S705 Einzel-VT: Einstieg Gen 2 (%s)",
          lbl_vt_name(i));
    lbr_cycle(&b, LBR_F_PRESET, 1);
    CHECK(b.preset == (lbl_npresets(i) > 1 ? 1 : 0), "S705 Preset weiterschalten");
    lbr_cycle(&b, LBR_F_ONE, -1);
    lbr_cycle(&b, LBR_F_ONE, 1);
    CHECK(b.vt == LBR_VT_SINGLE && b.vtype == i && b.preset == 0, "S705 VT-Wechsel setzt Preset 0");
    for (p = 0; p < LBL_NPLAY + 1; p++) lbr_cycle(&b, LBR_F_ONE, 1);
    CHECK(b.vt == LBR_VT_SINGLE && b.vtype == i, "S705 Einzel-VT umlaufend (32 Stellungen inkl. aus)");
    lbr_cycle(&b, LBR_F_VT, 1);
    CHECK(b.vt == LBR_VT_RANDOM && b.vtype == 0 && b.preset == 0, "S705 schnelle Wahl nach Einzel-VT -> Zufall");
    lbr_cycle(&b, LBR_F_PRESET, 1);
    CHECK(b.preset == 0, "S705 Preset ohne Einzel-VT ohne Wirkung");
    b.vt = LBR_VT_RANDOM;
    lbr_cycle(&b, LBR_F_ONE, -1);
    CHECK(b.vt == LBR_VT_SINGLE && b.vtype == lbl_order_vt(LBL_NPLAY - 1), "S705 Einzel-VT rueckwaerts aus Zufall -> letzter");

    /* 5. Textform gemischt, Pruefsumme alter Listen unveraendert, neue Bots zufaellig */
    CHECK(lbr_parse_text("e1r,a23", &r, 7u) && lbr_hash(&r) == 0xD4E7006Bu, "S705 Pruefsumme ohne Einzel-VT wie vor W705");
    CHECK(lbr_parse_text("e2v151,a1r,e0v030", &r, 9u) && r.n == 3 && r.b[0].vt == LBR_VT_SINGLE && r.b[0].vtype == 15 &&
              r.b[0].preset == 1 && r.b[2].vtype == 3 && lbr_build_text(&r, txt, (int)sizeof txt) &&
              !strcmp(txt, "e2v151,a1r,e0v030"),
          "S705 Textform mit Einzel-VT (%s)", txt);
    CHECK(!lbr_parse_text("e1v041", &r2, 1u) && !lbr_parse_text("e1v323", &r2, 1u) && !lbr_parse_text("e1v271", &r2, 1u) &&
              !lbr_parse_text("e1v231", &r2, 1u) && !lbr_parse_text("e1v15", &r2, 1u) && !lbr_parse_text("e1v1a0", &r2, 1u) &&
              !lbr_parse_text("e1v153", &r2, 1u),
          "S705 Textform streng (Dammy, Typ 32, Preset ausserhalb, zu kurz, Zeichen)");
    lbr_parse_text("e2v151,e2v151,e2v151,e2v151,e2v151,e2v151,e2v151,e2v151,e2v151", &r2, 9u);
    CHECK(r2.n == 9 && lbr_build_text(&r2, txt, (int)sizeof txt) && (int)strlen(txt) < LBR_TEXT_MAX,
          "S705 9 Einzel-VTs passen in die Textform (%d Zeichen)", (int)strlen(txt));
    r2 = r;
    r2.b[0].preset = 0;
    CHECK(!lbr_equal(&r, &r2) && lbr_hash(&r) != lbr_hash(&r2), "S705 anderes Preset = andere Liste (Gegenprobe)");
    r2 = r;
    CHECK(lbr_add_default(&r2) && r2.b[3].vt == LBR_VT_RANDOM && r2.b[3].skill == r.b[2].skill, "S705 neuer Bot zufaellig");

    /* 6. Anzeige */
    lbr_vt_label(&r.b[0], s705_lt, lab, (int)sizeof lab);
    CHECK(!strcmp(lab, "Quasar (ovl.bt_vt_3)"), "S705 VT-Anzeige (%s)", lab);
    lbr_preset_label(&r.b[0], s705_lt, 1, lab, (int)sizeof lab);
    printf("  S705 Anzeige Quasar Preset 1: %s\n", lab);
    CHECK(!strncmp(lab, "ovl.bt_ld_rail: ", 16) && strstr(lab, "Rail-G") != NULL, "S705 Bewaffnung-Anzeige (%s)", lab);
    lbr_preset_label(&r.b[1], s705_lt, 1, lab, (int)sizeof lab);
    CHECK(!strcmp(lab, "ovl.bt_ld_auto"), "S705 Bewaffnung automatisch bei Zufall");
}
