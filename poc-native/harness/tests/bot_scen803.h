/* bot_scen803.h - W803 BOT-FIXED-MOUNTS (#245): Bot-Waffensaetze nach der Ausruestungsregel des Spiels (S68).
 *
 * Teil A (immer): Regelkern lbl_rule_apply/lbl_rule_check/lbl_rule_basic an einer gebauten Regel, bot_pick_loadout mit festen
 * Slots, Pruefsumme der eigenen Wahl ohne feste Slots wie vor W803.
 * Teil B (mit Spieldaten): Regel je VT-Typ aus loc.xbe (Umgebungsvariable SB_LOC_XBE = Pfad, nur gelesen, nichts davon im
 * Repo) wie loc_bot.c zur Laufzeit: Slot-Sperre 0x281140, Werks-Ausruestung 0x2810B0, Auswahlliste 0x285C20/24 ohne den
 * Filter FUN_000CFC10 (Waffe +0xB Bit 0x10); Gewicht/STD aus loc_botload (die Waffentabelle liegt nicht im XBE). Dann: jeder
 * VT, jedes Preset, Zufallswahl ueber viele Seeds, beliebige Wunschsaetze -> feste Waffe im Originalslot, gueltig,
 * deterministisch; Gegenpruefung gegen die Liste aus #245 (nur hier im Test, nie im Spielcode). Ohne SB_LOC_XBE wird Teil B
 * uebersprungen (im Spiel prueft loc_bots_diag dasselbe mit dem echten Speicher: LOCBOT-S68). */
#pragma once
#include "loc_botload.h"

#include <stdarg.h>
#include <stdlib.h>

/* ---- Teil B: kleiner XBE-Leser (nur Lesen der statischen Tabellen) ---- */
typedef struct { uint8_t *d; size_t n; uint32_t base, nsec, secaddr; } s803_xbe;

static const uint8_t *s803_at(const s803_xbe *x, uint32_t va, uint32_t len)
{
    uint32_t i;
    for (i = 0; i < x->nsec; i++) {
        size_t o = (size_t)(x->secaddr - x->base) + (size_t)i * 56u;
        uint32_t sva, srs, sra;
        if (o + 24u > x->n) return NULL;
        memcpy(&sva, x->d + o + 4, 4);
        memcpy(&sra, x->d + o + 12, 4);
        memcpy(&srs, x->d + o + 16, 4);
        if (va >= sva && va + len <= sva + srs && (size_t)sra + (va - sva) + len <= x->n) return x->d + sra + (va - sva);
    }
    return NULL; /* nicht im Abbild (BSS: erst zur Laufzeit gefuellt bzw. Null) */
}
static int s803_u32(const s803_xbe *x, uint32_t va, uint32_t *v)
{
    const uint8_t *p = s803_at(x, va, 4);
    if (!p) return 0;
    memcpy(v, p, 4);
    return 1;
}
static int s803_load(s803_xbe *x, const char *path)
{
    FILE *f = NULL;
    long n;
    memset(x, 0, sizeof *x);
    if (!path || !path[0] || fopen_s(&f, path, "rb") || !f) return 0;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0x200 || !(x->d = (uint8_t *)malloc((size_t)n)) || fread(x->d, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(x->d);
        x->d = NULL;
        return 0;
    }
    fclose(f);
    x->n = (size_t)n;
    memcpy(&x->base, x->d + 0x104, 4);
    memcpy(&x->nsec, x->d + 0x11C, 4);
    memcpy(&x->secaddr, x->d + 0x120, 4);
    return memcmp(x->d, "XBEH", 4) == 0 && x->nsec > 0 && x->nsec < 64;
}
/* wie FUN_000CFC10: 1 = nicht waehlbar; Eintrag nicht im Abbild (Haupt 0 im BSS) -> waehlbar wie zur Laufzeit (W752) */
static int s803_filter(const s803_xbe *x, int blk, unsigned id)
{
    uint32_t a, i, q;
    const uint8_t *b;
    if (!s803_u32(x, (blk ? 0x277AD0u : 0x2777C0u) + 4u * id, &a) || !s803_u32(x, a + 4u, &i) ||
        !s803_u32(x, (blk ? 0x277CD8u : 0x277960u) + 4u * i, &q) || !(b = s803_at(x, q + 0xBu, 1)))
        return 0;
    return (*b & 0x10u) != 0;
}
static int s803_rule(const s803_xbe *x, int vt, lbl_rule *r)
{
    uint32_t lst, pf, pw;
    int blk, k, s;
    memset(r, 0, sizeof *r);
    memset(r->fixed, LBL_NONE, sizeof r->fixed);
    for (blk = 0; blk < 2; blk++) {
        r->n[blk] = blk ? LBL_NSUB : LBL_NMAIN;
        for (k = 0; k < r->n[blk]; k++) r->weight[blk][k] = (uint8_t)lbl_weapon_weight(blk, k);
        if (!s803_u32(x, 0x285C20u + (uint32_t)vt * 0x18u + 4u * (uint32_t)blk, &lst) || !lst) return 0;
        for (k = 0; k < 64; k++) {
            const uint8_t *p = s803_at(x, lst + (uint32_t)k, 1);
            if (!p || *p == 0xFEu) break;
            if (*p < r->n[blk] && !s803_filter(x, blk, *p)) r->pick[blk][*p] = 1;
        }
    }
    if (s803_u32(x, 0x281140u + 4u * (uint32_t)vt, &pf) && s803_u32(x, 0x2810B0u + 4u * (uint32_t)vt, &pw)) {
        const uint8_t *fx = s803_at(x, pf, 6), *fw = s803_at(x, pw, 6);
        for (s = 0; fx && fw && s < 6; s++)
            if (fx[s]) r->fixed[s] = fw[s]; /* Sperren der VTs ohne feste Waffen liegen im BSS (Null) */
    }
    r->cap = lbl_vt_cap(vt);
    return 1;
}

static s803_xbe s803_x;
static int s803_src(int vt, lbl_rule *r) { return s803_x.d && lbl_playable(vt) && s803_rule(&s803_x, vt, r); }

/* ---- Teil A ---- */
static void s803_set(uint8_t *d, int n, ...)
{
    va_list ap;
    int i;
    va_start(ap, n);
    for (i = 0; i < n; i++) d[i] = (uint8_t)va_arg(ap, int);
    va_end(ap);
}

static void s803_mkrule(lbl_rule *r)
{
    int k;
    memset(r, 0, sizeof *r);
    memset(r->fixed, LBL_NONE, sizeof r->fixed);
    r->n[0] = 10;
    r->n[1] = 12;
    for (k = 0; k < 10; k++) r->weight[0][k] = (uint8_t)(2 + k % 4);
    for (k = 0; k < 12; k++) r->weight[1][k] = (uint8_t)(1 + k % 3);
    for (k = 1; k <= 5; k++) r->pick[0][k] = 1;
    for (k = 0; k <= 6; k++) r->pick[1][k] = 1;
    r->fixed[4] = 9; /* feste Nebenwaffe 9 (nicht waehlbar) in N2 */
    r->weight[1][9] = 0;
    r->cap = 30;
}

static void s803_rule_core(void)
{
    lbl_rule r;
    uint8_t out[6], w[6], m3[3], s3[3];
    uint16_t sl[6];
    char why[96];
    int lost, ok;

    s803_mkrule(&r);
    /* 1. feste Waffe im Slot, Wunsch rutscht in freie Slots, nicht waehlbare/doppelte/ueberzaehlige fallen weg */
    s803_set(m3, 3, 2, 7, 2);  /* 7 nicht waehlbar, 2 doppelt */
    s803_set(s3, 3, 9, 1, 3);  /* 9 = feste (nicht waehlbar) */
    ok = lbl_rule_apply(&r, m3, s3, out, &lost);
    CHECK(ok && out[0] == 2 && out[1] == LBL_NONE && out[3] == 1 && out[4] == 9 && out[5] == 3 && lost == 3,
          "S68 Regel: feste N2, Wunsch in freie Slots (H %u %u N %u %u %u, Verlust %d)", out[0], out[1], out[3], out[4], out[5], lost);
    s803_set(s3, 3, 0, 1, 2);
    ok = lbl_rule_apply(&r, m3, s3, out, &lost);
    CHECK(ok && out[3] == 0 && out[4] == 9 && out[5] == 1 && lost == 3, "S68 Regel: dritte Nebenwaffe ohne freien Slot faellt weg");
    /* 2. auch eine waehlbare Waffe nie doppelt neben der festen */
    r.pick[1][9] = 1;
    s803_set(s3, 3, 9, 0, 0xFF);
    ok = lbl_rule_apply(&r, m3, s3, out, &lost);
    CHECK(ok && out[3] == 0 && out[4] == 9 && out[5] == LBL_NONE && lost == 3, "S68 Regel: feste Waffe nicht doppelt");
    r.pick[1][9] = 0;
    /* 3. Gewicht: freie Slots von hinten (N3, N2, H3, H2), Slot 1 und feste nie */
    r.cap = 7;
    s803_set(m3, 3, 3, 4, 0xFF); /* 5 + 2 */
    s803_set(s3, 3, 1, 2, 0xFF); /* 2 + 3 */
    ok = lbl_rule_apply(&r, m3, s3, out, &lost);
    CHECK(ok && out[0] == 3 && out[1] == LBL_NONE && out[3] == 1 && out[4] == 9 && out[5] == LBL_NONE && lost == 2,
          "S68 Regel: Uebergewicht leert N3 und H2 (H %u %u N %u %u %u)", out[0], out[1], out[3], out[4], out[5]);
    r.cap = 4;
    ok = lbl_rule_apply(&r, m3, s3, out, &lost);
    CHECK(!ok && out[0] == 3 && out[3] == 1, "S68 Regel: Slot 1 nie geleert, zu schwer = ungueltig");
    r.cap = 30;
    /* 4. Slot 1 je Block: ohne Hauptwaffe ungueltig; Nebenslot 1 darf aus der festen Waffe kommen */
    s803_set(m3, 3, 0xFF, 0xFF, 0xFF);
    ok = lbl_rule_apply(&r, m3, s3, out, &lost);
    CHECK(!ok, "S68 Regel: ohne Hauptwaffe ungueltig");
    r.fixed[3] = 10;
    r.weight[1][10] = 0;
    s803_set(m3, 3, 1, 0xFF, 0xFF);
    s803_set(s3, 3, 0xFF, 0xFF, 0xFF);
    ok = lbl_rule_apply(&r, m3, s3, out, &lost);
    CHECK(ok && out[3] == 10 && out[4] == 9 && out[5] == LBL_NONE, "S68 Regel: Nebenslot 1 fest, ohne Wunsch-Nebenwaffe gueltig");
    r.fixed[3] = LBL_NONE;
    /* 5. Pruefung erkennt jede Verletzung */
    s803_set(w, 6, 1, 2, 0xFF, 0, 9, 0xFF);
    CHECK(lbl_rule_check(&r, w, why, (int)sizeof why), "S68 Pruefung: gueltiger Satz (%s)", why);
    w[4] = 1;
    CHECK(!lbl_rule_check(&r, w, why, (int)sizeof why) && strstr(why, "fest"), "S68 Pruefung: falsche Waffe im festen Slot (%s)", why);
    w[4] = 9; w[1] = 7;
    CHECK(!lbl_rule_check(&r, w, why, (int)sizeof why) && strstr(why, "waehlbar"), "S68 Pruefung: nicht waehlbar (%s)", why);
    w[1] = 1;
    CHECK(!lbl_rule_check(&r, w, why, (int)sizeof why) && strstr(why, "doppelt"), "S68 Pruefung: doppelt (%s)", why);
    w[1] = 2; r.cap = 6;
    CHECK(!lbl_rule_check(&r, w, why, (int)sizeof why) && strstr(why, "Gewicht"), "S68 Pruefung: Gewicht (%s)", why);
    r.cap = 30; w[3] = LBL_NONE;
    CHECK(!lbl_rule_check(&r, w, why, (int)sizeof why) && strstr(why, "Nebenslot 1"), "S68 Pruefung: Nebenslot 1 leer (%s)", why);
    /* 6. Rueckfall leichteste Waffen; Umsetzung in KI-Plaetze */
    ok = lbl_rule_basic(&r, out);
    CHECK(ok && out[0] == 4 && out[3] == 0 && out[4] == 9, "S68 Rueckfall: leichteste Haupt-/Nebenwaffe (H %u N %u)", out[0], out[3]);
    CHECK(lbl_ids_to_slots(out, 23, 33, sl, 0xFFFF) && sl[0] == 4 && sl[3] == 23 && sl[4] == 32 && sl[1] == 0xFFFF &&
              !lbl_ids_to_slots(out, 23, 5, sl, 0xFFFF) && sl[0] == 0xFFFF,
          "S68 Waffen-IDs -> KI-Plaetze (Neben + n_main), ausserhalb der Tabelle leer");
}

/* bot_pick_loadout mit festen Slots (Ersatzwelt) und unveraendert ohne */
static void s803_pick(void)
{
    bot_map *m = new_map();
    uint16_t out[6];
    uint32_t h = 2166136261u, sd;
    int t, k, s, ok = 1, ok2 = 1;
    bot_mission_init(m, 1u);
    for (t = 0; t < m->n_vts; t++)
        for (sd = 1; sd <= 50; sd++) {
            bot_pick_loadout(m, t, P(0), sd * 2654435761u, (int)sd % 10, 2, 2, out);
            for (k = 0; k < 6; k++) { h ^= out[k]; h *= 16777619u; }
        }
    printf("  S68 eigene Wahl ohne feste Slots: Pruefsumme %08X\n", h);
    CHECK(h == 0x8F63245Du, "S68 eigene Wahl ohne feste Slots wie vor W803 (Pruefsumme %08X)", h);
    /* mittlerer VT: Nebenwaffe SW_SALVO fest in N2, Hauptwaffe SW_MG fest in H1; waehlbar alles andere ohne Chaff */
    m->vt[ST_MEDIUM].valid |= BOT_VD_FIXED;
    for (s = 0; s < 6; s++) m->vt[ST_MEDIUM].fixed[s] = BOT_NONE;
    m->vt[ST_MEDIUM].fixed[0] = SW_MG;
    m->vt[ST_MEDIUM].fixed[4] = SW_SALVO;
    m->vt[ST_MEDIUM].pick = ((1ull << SW_COUNT) - 1ull) & ~((1ull << SW_MG) | (1ull << SW_SALVO) | (1ull << SW_CHAFF));
    for (sd = 1; sd <= 200; sd++) {
        uint16_t o2[6];
        int nm = 0, ns = 0;
        bot_pick_loadout(m, ST_MEDIUM, P(0), sd * 2654435761u, (int)sd % 10, 2, 2, out);
        bot_pick_loadout(m, ST_MEDIUM, P(0), sd * 2654435761u, (int)sd % 10, 2, 2, o2);
        if (memcmp(out, o2, sizeof out)) ok2 = 0;
        if (out[0] != SW_MG || out[4] != SW_SALVO) ok = 0;
        for (s = 0; s < 6; s++) {
            if (out[s] == BOT_NONE) continue;
            if (s < 3) nm++; else ns++;
            if (s != 0 && s != 4 && !((m->vt[ST_MEDIUM].pick >> out[s]) & 1u)) ok = 0;
            for (k = 0; k < s; k++)
                if (out[k] == out[s] && (k < 3) == (s < 3)) ok = 0;
        }
        if (nm != 2 || ns != 2) ok = 0;
    }
    CHECK(ok && ok2, "S68 bot_pick_loadout: feste Waffen im Slot, freie nur waehlbar, ohne Doppel, 2+2 Slots, deterministisch");
    free(m);

    /* Energie-/Nahkampfwaffe ohne Magazin (wie Cut-B/Bang-N/Shld-B: Flugbahntyp 5, wepdat Magazin 0, 20-200 m): want_fire feuert sie nie
     * (sl->mag <= 0) - die KI darf sie weder aktiv schalten noch selbst waehlen (Labor W803 vorher: bis 850 s je Mission aktiv, 0 Abzuege) */
    {
        sim_world *w;
        int t2, act_melee = 0, ticks = 0, sub_shots = 0, pick_melee = 0;
        m = new_map();
        m->weapon[SW_SUBMG].melee = 1;
        m->weapon[SW_SUBMG].v_proj = 0.0;
        m->weapon[SW_SUBMG].mag = 0;
        m->weapon[SW_SUBMG].mags = 1;
        m->weapon[SW_SUBMG].r_min = 20.0;
        m->weapon[SW_SUBMG].r_max = 200.0;
        m->weapon[SW_SUBMG].damage = 40.0;
        bot_mission_init(m, 3u);
        CHECK(m->wcaps[SW_SUBMG].usable && m->wcaps[SW_SUBMG].melee && !bot_wcaps_firable(&m->wcaps[SW_SUBMG]) &&
                  bot_wcaps_firable(&m->wcaps[SW_MISSILE]),
              "S68 Nahkampfwaffe ohne Magazin: nutzbar, aber nicht abfeuerbar (Rakete abfeuerbar)");
        for (t = 0; t < m->n_vts; t++)
            for (sd = 1; sd <= 50; sd++) {
                bot_pick_loadout(m, t, P(0), sd * 2654435761u, (int)sd % 10, 3, 3, out);
                for (k = 0; k < 6; k++) pick_melee += out[k] == SW_SUBMG;
            }
        CHECK(pick_melee == 0, "S68 eigene Wahl nimmt keine Waffe ohne Magazin (%d)", pick_melee);
        w = new_world(m, 803u, 600.0);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_ACE), 0.0, 0.0, 0.0);
        sim_loadout(w, 0, SW_CANNON, -1, SW_SUBMG, SW_MISSILE); /* Nahkampfwaffe in Nebenslot 1 (aktiv beim Start) */
        sim_add(w, 1, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0.0, 150.0, 3.14); /* W805: Ziel zugewandt, 150 m - keine Nahkampflage (S70) */
        for (t2 = 0; t2 < 1200; t2++) {
            sim_step(w);
            if (t2 >= 200) {
                ticks++;
                act_melee += w->vt[0].active_sub == 3;
            }
        }
        sub_shots = w->vt[0].shots_w[SW_MISSILE];
        printf("  S68 Nahkampfwaffe in N1: nach 10 s aktiv %d/%d Ticks, Raketen %d\n", act_melee, ticks, sub_shots);
        CHECK(act_melee == 0 && sub_shots > 0, "S68 KI schaltet von der Nahkampfwaffe auf die Rakete und feuert (aktiv %d, Raketen %d)",
              act_melee, sub_shots);
        free(w);
        free(m);
    }
}

/* ---- Teil B ---- */
static void s803_gamedata(void)
{
    static const struct { int vt; int slot; const char *name; } k_issue[] = { /* #245, Spielerbeobachtung - nur Gegenpruefung */
        { 24, 4, "Bang-N" }, { 11, 3, "Rail-G" }, { 11, 4, "MM" }, { 12, 3, "Rail-G" }, { 12, 4, "MM" }, { 25, 4, "Shld-B" },
        { 23, 1, "PPNG-S" }, { 29, 5, "Gauss" }, { 16, 4, "Cut-B" }, { 17, 4, "Cut-B" }, { 28, 4, "Shld-B" } };
    char path[512], txt[160], why[96];
    size_t pl = 0;
    lbl_rule r;
    int vt, p, i, s, nvt = 0, nfix = 0, issue_ok = 0, extra = 0, pre_ok = 0, pre_n = 0, lost_n = 0, auto_ok = 0, auto_n = 0;
    int rnd_ok = 0, rnd_n = 0, fix_ok = 0, fix_n = 0, det = 1, filt_fixed = 1;
    uint8_t out[6], o2[6];
    if (getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") || pl == 0) {
        printf("  S68 Spieldaten: uebersprungen (SB_LOC_XBE nicht gesetzt; im Spiel loc_bots_diag -> LOCBOT-S68)\n");
        return;
    }
    if (!s803_load(&s803_x, path)) {
        CHECK(0, "S68 Spieldaten: loc.xbe nicht lesbar");
        return;
    }
    for (vt = 0; vt < LBL_NTYPES; vt++) {
        uint32_t sd;
        if (!lbl_playable(vt)) continue;
        if (!s803_rule(&s803_x, vt, &r)) { CHECK(0, "S68 VT %d ohne Regel", vt); continue; }
        nvt++;
        for (s = 0; s < 6; s++) {
            int hit = -1;
            if (r.fixed[s] == LBL_NONE) continue;
            nfix++;
            if (r.pick[s / 3][r.fixed[s]]) filt_fixed = 0; /* feste Waffe waere waehlbar: anders als belegt */
            for (i = 0; i < (int)(sizeof k_issue / sizeof k_issue[0]); i++)
                if (k_issue[i].vt == vt && k_issue[i].slot == s) hit = i;
            if (hit >= 0 && !strcmp(lbl_weapon_name(s / 3, r.fixed[s]), k_issue[hit].name)) issue_ok++;
            else extra++;
            printf("  S68 VT %2d %-17s fest %s%d = %s (%u)\n", vt, lbl_vt_name(vt), s < 3 ? "H" : "N", s % 3 + 1,
                   lbl_weapon_name(s / 3, r.fixed[s]), r.fixed[s]);
        }
        /* jedes Preset (Einzel-VT mit Preset und Zufallswahl nehmen dieselben): gueltig, ohne Verlust, feste im Slot */
        for (p = 0; p < lbl_npresets(vt); p++) {
            int lost, ok = lbl_preset_apply(vt, p, &r, out, &lost);
            pre_n++;
            pre_ok += ok && lost == 0;
            lost_n += lost > 0;
            if (!ok || lost) {
                lbl_rule_check(&r, out, why, (int)sizeof why);
                printf("  S68 VT %d Preset %d: %s, verliert %d\n", vt, p, ok ? "gueltig" : why, lost);
            }
            for (s = 0; s < 6; s++)
                if (r.fixed[s] != LBL_NONE) { fix_n++; fix_ok += out[s] == r.fixed[s]; }
        }
        for (sd = 1; sd <= 400; sd++) { /* Zufall/Generation: Preset nach Seed */
            int a = lbl_pick_auto(vt, sd * 2654435761u), ok = lbl_preset_apply(vt, a, &r, out, NULL);
            lbl_preset_apply(vt, lbl_pick_auto(vt, sd * 2654435761u), &r, o2, NULL);
            if (memcmp(out, o2, 6)) det = 0;
            auto_n++;
            auto_ok += ok;
        }
        for (sd = 1; sd <= 2000; sd++) { /* beliebige Wunschsaetze (wie die eigene Wahl der KI), sonst Rueckfall */
            uint8_t wm[3], ws[3];
            uint32_t x = sd * 2654435761u ^ (uint32_t)vt * 40503u;
            int ok;
            for (i = 0; i < 3; i++) {
                x = x * 1103515245u + 12345u;
                wm[i] = (x >> 8) % 5u == 0 ? LBL_NONE : (uint8_t)((x >> 12) % LBL_NMAIN);
                x = x * 1103515245u + 12345u;
                ws[i] = (x >> 8) % 5u == 0 ? LBL_NONE : (uint8_t)((x >> 12) % LBL_NSUB);
            }
            ok = lbl_rule_apply(&r, wm, ws, out, NULL);
            lbl_rule_apply(&r, wm, ws, o2, NULL);
            if (memcmp(out, o2, 6)) det = 0;
            if (!ok) ok = lbl_rule_basic(&r, out);
            rnd_n++;
            rnd_ok += ok && lbl_rule_check(&r, out, NULL, 0);
            for (s = 0; s < 6; s++)
                if (r.fixed[s] != LBL_NONE) { fix_n++; fix_ok += out[s] == r.fixed[s]; }
        }
    }
    printf("  S68 Spieldaten: %d VTs, %d feste Slots (#245: %d/%d, weitere %d); Presets %d/%d ohne Verlust; Zufall %d/%d; "
           "Wunschsaetze %d/%d; feste im Slot %d/%d\n", nvt, nfix, issue_ok, (int)(sizeof k_issue / sizeof k_issue[0]), extra,
           pre_ok, pre_n, auto_ok, auto_n, rnd_ok, rnd_n, fix_ok, fix_n);
    CHECK(nvt == LBL_NPLAY && nfix == 11 && issue_ok == 11 && extra == 0, "S68 feste Slots aus den Spieldaten = Liste #245 (11/11)");
    CHECK(filt_fixed, "S68 jede feste Waffe ist in der Ausruestung nicht waehlbar (Filter des Spiels)");
    CHECK(pre_ok == pre_n && lost_n == 0, "S68 alle Presets gueltig und ohne Verlust (%d/%d)", pre_ok, pre_n);
    CHECK(auto_ok == auto_n && rnd_ok == rnd_n && fix_ok == fix_n && det,
          "S68 Zufallswahl, beliebige Wunschsaetze, feste Waffe im Originalslot, deterministisch");
    /* Anzeige mit Regelquelle: Jaralaccs NS-R Standard mit Cut-B an zweiter Nebenstelle; ohne Quelle nur die Wunschwaffen */
    lbl_set_rule_source(s803_src);
    lbl_preset_text(17, 0, txt, (int)sizeof txt);
    printf("  S68 Anzeige NS-R Preset 0 mit Regel: %s\n", txt);
    CHECK(strstr(txt, " / DL-GM, Cut-B, TP-mis") != NULL, "S68 Anzeige mit festen Waffen in Slot-Reihenfolge (%s)", txt);
    lbl_set_rule_source(NULL);
    lbl_preset_text(17, 0, txt, (int)sizeof txt);
    CHECK(strstr(txt, "Cut-B") == NULL, "S68 Anzeige ohne Regelquelle = Wunschwaffen (%s)", txt);
    free(s803_x.d);
    memset(&s803_x, 0, sizeof s803_x);
}

static void s68_fixed_mounts(void)
{
    s803_rule_core();
    s803_pick();
    s803_gamedata();
}
