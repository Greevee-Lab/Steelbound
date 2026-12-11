/* notify_selftest.c - W787 NOTIFY: Selbsttest des reinen Kerns (notify_core.c) ohne Spiel, Fenster oder D3D.
 * Prueft Warteschlange (neu, Ersetzen per Schluessel, Entprellen, Zaehler, keine Wiederholung, Vorrang/Stapeln, feste
 * Meldungen bis zur Aufloesung, Stufen der Einstellung) und Platzwahl gegen Sperrflaechen in mehreren Layouts,
 * Aufloesungen und Seitenverhaeltnissen (4:3, 16:9, 4:3 mit Balken, 21:9, 4K). Nur synthetische Texte. */
#include "notify_core.h"
#include <stdio.h>
#include <string.h>

static unsigned g_n, g_fail;

static void ck(int ok, const char *what)
{
    g_n++;
    if (!ok) {
        g_fail++;
        printf("FEHLER: %s\n", what);
    }
}

static int views(const nf_state *s, uint32_t now, nf_view *v)
{
    return nf_view_list(s, now, v, NF_VIEW_MAX);
}

static void t_queue(void)
{
    nf_state s;
    nf_view v[NF_VIEW_MAX];
    uint32_t t = 1000, k1 = nf_hash("test.a");
    int n, r;
    nf_reset(&s);
    r = nf_post(&s, t, NF_LEVEL_ALL, k1, NF_INFO, L"Saved", L"file 1", 2000, 0);
    ck(r == NF_R_NEW, "neu");
    n = views(&s, t, v);
    ck(n == 0, "vor nf_step unsichtbar");
    nf_step(&s, t, NF_LEVEL_ALL);
    n = views(&s, t, v);
    ck(n == 1 && v[0].alpha == 0.0f && v[0].slide > 0.99f, "Einblenden beginnt bei 0");
    nf_step(&s, t + NF_FADE_IN_MS, NF_LEVEL_ALL);
    n = views(&s, t + NF_FADE_IN_MS, v);
    ck(n == 1 && v[0].alpha > 0.99f && v[0].slide < 0.01f, "nach Einblendzeit voll");
    /* Ersetzen per Schluessel: Text neu, kein neues Einblenden */
    r = nf_post(&s, t + 1000, NF_LEVEL_ALL, k1, NF_WARN, L"Saved", L"file 2", 2000, 0);
    ck(r == NF_R_UPDATE, "Ersetzen per Schluessel");
    nf_step(&s, t + 1000, NF_LEVEL_ALL);
    n = views(&s, t + 1000, v);
    ck(n == 1 && wcscmp(v[0].t2, L"file 2") == 0 && v[0].prio == NF_WARN && v[0].alpha > 0.99f,
       "Ersetzt an Ort und Stelle, bleibt voll sichtbar");
    /* Anzeigedauer beginnt neu: bei t+1000+2000-220 noch da */
    nf_step(&s, t + 2700, NF_LEVEL_ALL);
    ck(views(&s, t + 2700, v) == 1 && v[0].alpha > 0.99f, "Anzeigedauer nach Ersetzen neu");
    nf_step(&s, t + 3000, NF_LEVEL_ALL);
    n = views(&s, t + 3000 + 100, v);
    ck(n == 1 && v[0].alpha < 1.0f, "Ablauf blendet aus");
    nf_step(&s, t + 3000 + NF_FADE_OUT_MS, NF_LEVEL_ALL);
    ck(s.n == 0 && views(&s, t + 3500, v) == 0, "nach Ausblenden entfernt");
    /* gleiche Meldung kurz nach dem Ende: nicht erneut */
    r = nf_post(&s, t + 3600, NF_LEVEL_ALL, k1, NF_WARN, L"Saved", L"file 2", 2000, 0);
    ck(r == NF_R_REPEAT && s.n == 0, "keine Wiederholung binnen NF_REPEAT_MS");
    r = nf_post(&s, t + 3450 + NF_REPEAT_MS + 10, NF_LEVEL_ALL, k1, NF_WARN, L"Saved", L"file 2", 2000, 0);
    ck(r == NF_R_NEW, "nach NF_REPEAT_MS wieder erlaubt");
}

static void t_debounce(void)
{
    nf_state s;
    nf_view v[NF_VIEW_MAX];
    uint32_t t = 50000, k = nf_hash("net.ping.0");
    int i, r = 0;
    nf_reset(&s);
    nf_post(&s, t, NF_LEVEL_ALL, k, NF_WARN, L"high ping", NULL, 1500, 0);
    nf_step(&s, t, NF_LEVEL_ALL);
    for (i = 1; i <= 40; i++) { /* jede 250 ms dieselbe Meldung (Abtastung 4x/s): kein Flackern, kein Zaehler */
        r = nf_post(&s, t + (uint32_t)i * 250u, NF_LEVEL_ALL, k, NF_WARN, L"high ping", NULL, 1500, 0);
        nf_step(&s, t + (uint32_t)i * 250u, NF_LEVEL_ALL);
        if (views(&s, t + (uint32_t)i * 250u, v) != 1 || v[0].alpha < 0.99f) break;
    }
    ck(i == 41 && r == NF_R_UPDATE && v[0].count == 1, "Entprellen: 10 s gleiche Meldung bleibt ruhig stehen");
    /* Zaehler fuer Nutzer-Aktionen */
    nf_reset(&s);
    k = nf_hash("shot");
    nf_post(&s, t, NF_LEVEL_ALL, k, NF_INFO, L"Screenshot saved", NULL, 2000, NF_F_COUNT);
    r = nf_post(&s, t + 100, NF_LEVEL_ALL, k, NF_INFO, L"Screenshot saved", NULL, 2000, NF_F_COUNT);
    ck(r == NF_R_UPDATE && s.it[0].count == 1, "Zaehler: Prellen < NF_COUNT_MS zaehlt nicht");
    r = nf_post(&s, t + 600, NF_LEVEL_ALL, k, NF_INFO, L"Screenshot saved", NULL, 2000, NF_F_COUNT);
    r = nf_post(&s, t + 1200, NF_LEVEL_ALL, k, NF_INFO, L"Screenshot saved", NULL, 2000, NF_F_COUNT);
    ck(r == NF_R_MERGE && s.n == 1 && s.it[0].count == 3, "Zaehler: gleiche Meldung zusammengefasst (x3)");
    /* Schluessel 0: aus dem Text (gleicher Text = gleiche Meldung) */
    nf_reset(&s);
    nf_post(&s, t, NF_LEVEL_ALL, 0, NF_INFO, L"A", L"b", 0, 0);
    r = nf_post(&s, t + 50, NF_LEVEL_ALL, 0, NF_INFO, L"A", L"b", 0, 0);
    ck(r == NF_R_UPDATE && s.n == 1, "Schluessel 0: gleicher Text zusammengefasst");
    r = nf_post(&s, t + 60, NF_LEVEL_ALL, 0, NF_INFO, L"Ab", L"", 0, 0);
    ck(r == NF_R_NEW && s.n == 2, "Schluessel 0: anderer Text getrennt (Trenner Titel/Text)");
}

static void t_stack(void)
{
    nf_state s;
    nf_view v[NF_VIEW_MAX];
    uint32_t t = 9000;
    int n, i;
    char kb[16];
    nf_reset(&s);
    for (i = 0; i < 5; i++) {
        _snprintf_s(kb, sizeof kb, _TRUNCATE, "info.%d", i);
        nf_post(&s, t + (uint32_t)i, NF_LEVEL_ALL, nf_hash(kb), NF_INFO, L"Info", NULL, 5000, 0);
    }
    nf_step(&s, t + 10, NF_LEVEL_ALL);
    n = views(&s, t + 400, v);
    ck(n == NF_SHOW && s.n == 5, "Stapel: hoechstens NF_SHOW sichtbar, Rest wartet");
    ck(n == 3 && v[0].seq < v[1].seq && v[1].seq < v[2].seq, "Stapel: aelter zuerst (feste Reihenfolge)");
    nf_post(&s, t + 500, NF_LEVEL_ALL, nf_hash("prob"), NF_PROBLEM, L"Problem", NULL, 0, NF_F_STICKY);
    nf_step(&s, t + 500, NF_LEVEL_ALL);
    n = views(&s, t + 500, v);
    ck(n == 4 && v[0].prio == NF_PROBLEM, "Problem verdraengt eine Info und steht oben");
    {
        int hiding = 0;
        for (i = 0; i < s.n; i++) hiding += s.it[i].hiding;
        ck(hiding == 1, "verdraengte Info blendet aus");
    }
    /* feste Meldung bleibt ueber jede Anzeigedauer, Aufloesung beendet sie */
    for (i = 1; i <= 60; i++) nf_step(&s, t + 500 + (uint32_t)i * 500u, NF_LEVEL_ALL);
    n = views(&s, t + 30500, v);
    ck(n >= 1 && v[0].prio == NF_PROBLEM && v[0].alpha > 0.99f, "feste Meldung steht nach 30 s noch");
    ck(s.n == 1, "Infos sind abgelaufen (wartende rueckten nach und liefen ab)");
    ck(nf_clear(&s, t + 30600, nf_hash("prob")) == 1, "Aufloesung gefunden");
    nf_step(&s, t + 30600, NF_LEVEL_ALL);
    nf_step(&s, t + 30600 + NF_FADE_OUT_MS + 1, NF_LEVEL_ALL);
    ck(s.n == 0, "nach Aufloesung ausgeblendet und entfernt");
    /* Mindestanzeige: sofort aufgeloest -> trotzdem NF_MIN_SHOW_MS sichtbar */
    nf_post(&s, t + 40000, NF_LEVEL_ALL, nf_hash("blink"), NF_WARN, L"kurz", NULL, 0, NF_F_STICKY);
    nf_step(&s, t + 40000, NF_LEVEL_ALL);
    nf_clear(&s, t + 40100, nf_hash("blink"));
    nf_step(&s, t + 40100 + 1000, NF_LEVEL_ALL);
    ck(views(&s, t + 41100, v) == 1 && v[0].alpha > 0.99f, "Mindestanzeige nach schneller Aufloesung");
    nf_step(&s, t + 40000 + NF_MIN_SHOW_MS + 1, NF_LEVEL_ALL);
    nf_step(&s, t + 40000 + NF_MIN_SHOW_MS + NF_FADE_OUT_MS + 2, NF_LEVEL_ALL);
    ck(s.n == 0, "danach weg");
    /* feste Meldung, die verdraengt wird, wartet und kommt wieder */
    nf_reset(&s);
    nf_post(&s, t, NF_LEVEL_ALL, nf_hash("w"), NF_WARN, L"warte", NULL, 0, NF_F_STICKY);
    for (i = 0; i < 3; i++) {
        _snprintf_s(kb, sizeof kb, _TRUNCATE, "p.%d", i);
        nf_post(&s, t + 1 + (uint32_t)i, NF_LEVEL_ALL, nf_hash(kb), NF_PROBLEM, L"P", NULL, 3000, 0);
    }
    nf_step(&s, t + 10, NF_LEVEL_ALL);
    ck(views(&s, t + 10, v) == NF_SHOW && v[0].prio == NF_PROBLEM && s.n == 4, "feste Warnung wartet hinter drei Problemen");
    for (i = 0; i < 20; i++) nf_step(&s, t + 10 + (uint32_t)i * 500u, NF_LEVEL_ALL);
    n = views(&s, t + 10000, v);
    ck(n == 1 && v[0].prio == NF_WARN, "verdraengte feste Meldung erscheint wieder");
    /* volle Warteschlange: unwichtigste verdraengt, feste bleiben */
    nf_reset(&s);
    for (i = 0; i < NF_MAX; i++) {
        _snprintf_s(kb, sizeof kb, _TRUNCATE, "f.%d", i);
        nf_post(&s, t + (uint32_t)i, NF_LEVEL_ALL, nf_hash(kb), i == 0 ? NF_PROBLEM : NF_INFO, L"x", NULL, 0,
                i == 0 ? NF_F_STICKY : 0);
    }
    ck(nf_post(&s, t + 100, NF_LEVEL_ALL, nf_hash("neu"), NF_WARN, L"neu", NULL, 0, 0) == NF_R_NEW && s.n == NF_MAX &&
           s.it[0].prio == NF_PROBLEM,
       "volle Warteschlange: Info verdraengt, feste Meldung bleibt");
}

static void t_levels(void)
{
    nf_state s;
    nf_view v[NF_VIEW_MAX];
    uint32_t t = 70000;
    nf_reset(&s);
    ck(nf_post(&s, t, NF_LEVEL_OFF, 0, NF_PROBLEM, L"p", NULL, 0, 0) == NF_R_DROP, "Stufe aus: Problem verworfen");
    ck(nf_post(&s, t, NF_LEVEL_OFF, nf_hash("lost"), NF_PROBLEM, L"lost", NULL, 0, NF_F_STICKY | NF_F_ESSENTIAL) == NF_R_NEW,
       "Stufe aus: Spiel-wartet-Meldung (NF_F_ESSENTIAL) bleibt");
    ck(nf_post(&s, t, NF_LEVEL_WARN, 0, NF_INFO, L"i", NULL, 0, 0) == NF_R_DROP, "Stufe Warnungen: Info verworfen");
    ck(nf_post(&s, t, NF_LEVEL_WARN, 0, NF_WARN, L"w", NULL, 0, 0) == NF_R_NEW, "Stufe Warnungen: Warnung erlaubt");
    ck(nf_post(&s, t, NF_LEVEL_ALL, 0, NF_INFO, L"i2", NULL, 0, 0) == NF_R_NEW, "Stufe alle: Info erlaubt");
    nf_step(&s, t, NF_LEVEL_ALL);
    ck(views(&s, t + 300, v) == 3, "drei sichtbar");
    nf_step(&s, t + 300, NF_LEVEL_OFF); /* Einstellung im ESC-Menue umgestellt */
    nf_step(&s, t + 300 + NF_FADE_OUT_MS + 1, NF_LEVEL_OFF);
    ck(s.n == 1 && (s.it[0].flags & NF_F_ESSENTIAL), "Umstellen auf aus: nur die wesentliche bleibt");
    {
        int k;
        for (k = 0; k < NF_LEVEL_N; k++) {
            ck(nf_level_ok(k, NF_PROBLEM, 0) == (k >= NF_LEVEL_WARN), "Stufentabelle Problem");
            ck(nf_level_ok(k, NF_INFO, 0) == (k == NF_LEVEL_ALL), "Stufentabelle Info");
            ck(nf_level_ok(k, NF_INFO, NF_F_ESSENTIAL) == 1, "Stufentabelle wesentlich");
        }
    }
}

/* ------------------------------------------------------------------ Platzwahl */
static void lay_init(nf_place_in *in, int sw, int sh, int bw, int bh, int game, int ctx, int w, int h)
{
    memset(in, 0, sizeof *in);
    in->sw = sw;
    in->sh = sh;
    in->box.w = bw;
    in->box.h = bh;
    in->box.x = (sw - bw) / 2;
    in->box.y = (sh - bh) / 2;
    in->game = game;
    in->ctx = ctx;
    in->w = w;
    in->h = h;
    in->margin = sh / 72 > 8 ? sh / 72 : 8;
    in->gap = in->margin / 2;
    in->prev_cand = -1;
}

static void lay_busy(nf_place_in *in, int x, int y, int w, int h)
{
    nf_rect r;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    in->busy[in->nbusy++] = r;
}

static int lay_ov(const nf_rect *a, int x, int y, int w, int h)
{
    return x < a->x + a->w && a->x < x + w && y < a->y + a->h && a->y < y + h;
}

/* frei von allen Anmeldungen und Kernbereichen, ganz auf dem Bildschirm */
static int lay_free(const nf_place_in *in, const nf_place_out *o)
{
    nf_rect z[NF_MAXZONE];
    int wt[NF_MAXZONE], nz = nf_zones(in, z, wt, NF_MAXZONE), i;
    if (o->x < 0 || o->y < 0 || o->x + in->w > in->sw || o->y + in->h > in->sh) return 0;
    for (i = 0; i < in->nbusy; i++)
        if (lay_ov(&in->busy[i], o->x, o->y, in->w, in->h)) return 0;
    for (i = 0; i < nz; i++)
        if (lay_ov(&z[i], o->x, o->y, in->w, in->h)) return 0;
    return o->cost == 0;
}

static void t_place(void)
{
    nf_place_in in;
    nf_place_out o;
    char msg[160];
    /* SB Menue 4:3 960x720: oben mittig wie der bisherige Hinweis */
    lay_init(&in, 960, 720, 960, 720, NF_GAME_SB, NF_CTX_MENU, 300, 60);
    ck(nf_place(&in, &o) && o.cand == NF_C_TOP && lay_free(&in, &o) && o.align == NF_AL_CENTER, "SB Menue 4:3: oben mittig");
    /* SB Cockpit 4:3 ohne Balken, schmaler Stapel: Rahmen oben links, frei von Monitoren/Mitte */
    lay_init(&in, 960, 720, 960, 720, NF_GAME_SB, NF_CTX_COCKPIT, 160, 50);
    ck(nf_place(&in, &o) && o.cand == NF_C_BOX_TL && lay_free(&in, &o), "SB Cockpit 4:3: Rahmen oben links, frei");
    /* breiter Stapel passt nicht in den Rahmen: kleinste Stoerung, nie ueber der Bildmitte */
    lay_init(&in, 960, 720, 960, 720, NF_GAME_SB, NF_CTX_COCKPIT, 300, 50);
    ck(nf_place(&in, &o) && o.cost > 0 && (o.cand == NF_C_BOX_TL || o.cand == NF_C_BOX_TR) &&
           !(o.x < 480 + 72 && o.x + in.w > 480 - 72 && o.y < 360 + 72 && o.y + in.h > 360 - 72),
       "SB Cockpit 4:3 breit: kleinste Stoerung am Rahmen, Bildmitte frei");
    /* SB Cockpit 4:3 im 16:9-Fenster: Seitenbalken (Spielbild bleibt frei) */
    lay_init(&in, 1280, 720, 960, 720, NF_GAME_SB, NF_CTX_COCKPIT, 140, 50);
    ck(nf_place(&in, &o) && o.cand == NF_C_BAR_L && lay_free(&in, &o) && o.x + in.w <= in.box.x, "SB Cockpit 4:3 in 16:9: linker Balken");
    /* Balken zu schmal fuer den Stapel (Hor+-Cockpit im 16:9-Fenster): oben links am Bildschirmrand, frei vom Monitor */
    {
        nf_place_in w2;
        lay_init(&w2, 1280, 720, 960, 720, NF_GAME_SB, NF_CTX_COCKPIT, 296, 118);
        ck(nf_place(&w2, &o) && o.cand == NF_C_BOX_TL && o.x < w2.box.x && lay_free(&w2, &o),
           "SB Cockpit 16:9-Fenster, breiter Stapel: am Bildschirmrand oben links, frei");
        /* Wiedergabe: Schriftzug REPLAY ist Kernbereich - Stapel rueckt darunter */
        w2.replay = 1;
        ck(nf_place(&w2, &o) && lay_free(&w2, &o) && o.y >= (int)(0.15f * 720.0f), "SB Wiedergabe: unter dem Schriftzug REPLAY");
        /* Menue: Ecken bleiben am Spielbild (Balken im Menue leer) */
        w2.ctx = NF_CTX_MENU;
        w2.replay = 0;
        w2.prev_cand = NF_C_BOX_TL;
        ck(nf_place(&w2, &o) && o.cand == NF_C_BOX_TL && o.x >= w2.box.x, "Menue: Ecke am Spielbild");
    }
    /* linker Balken belegt (Chat im Seitenbalken W508): rechter Balken */
    lay_busy(&in, 0, 0, 160, 720);
    ck(nf_place(&in, &o) && o.cand == NF_C_BAR_R && lay_free(&in, &o), "Balken links belegt: rechter Balken");
    /* LoC Lobby 16:9: unten rechts ueber Infopanel und Wasserzeichen gestapelt, Chat unten links */
    lay_init(&in, 1280, 720, 1280, 720, NF_GAME_LOC, NF_CTX_MENU, 280, 46);
    lay_busy(&in, 1100, 696, 170, 14);  /* Wasserzeichen */
    lay_busy(&in, 960, 560, 310, 130);  /* Lobby-Infopanel */
    lay_busy(&in, 10, 500, 420, 210);   /* Chat */
    ck(nf_place(&in, &o) && o.cand == NF_C_SCR_BR && lay_free(&in, &o) && o.y + in.h <= 560, "LoC Lobby: unten rechts ueber dem Infopanel");
    /* LoC Match 16:9 mit F2 (oben rechts) und F3 (oben links): unter F3 im Rahmen, Monitore/Mitte frei */
    lay_init(&in, 1280, 720, 1280, 720, NF_GAME_LOC, NF_CTX_COCKPIT, 300, 70);
    lay_busy(&in, 8, 8, 422, 175);   /* F3 */
    lay_busy(&in, 1008, 8, 264, 190); /* F2 */
    ck(nf_place(&in, &o) && o.cand == NF_C_BOX_TL && lay_free(&in, &o) && o.y >= 183, "LoC Match 16:9 F2+F3: unter F3 im Rahmen");
    /* bisheriger Kandidat bleibt, solange frei (kein Springen) */
    lay_init(&in, 1280, 720, 1280, 720, NF_GAME_LOC, NF_CTX_COCKPIT, 300, 70);
    in.prev_cand = NF_C_BOX_TR;
    ck(nf_place(&in, &o) && o.cand == NF_C_BOX_TR && lay_free(&in, &o), "bisheriger Kandidat bleibt");
    lay_busy(&in, 900, 0, 380, 300);
    ck(nf_place(&in, &o) && o.cand == NF_C_BOX_TR && o.y >= 300 && lay_free(&in, &o), "bisheriger Kandidat: unter das neue Panel geruckt");
    lay_busy(&in, 900, 300, 380, 150);
    ck(nf_place(&in, &o) && o.cand == NF_C_BOX_TL && lay_free(&in, &o), "bisheriger Kandidat ganz belegt: Wechsel");
    /* Vollbild-Spielbild (Cockpit aus) 4:3: oben links, HUD-Leisten und Mitte frei */
    lay_init(&in, 960, 720, 960, 720, NF_GAME_SB, NF_CTX_VIEW, 300, 60);
    ck(nf_place(&in, &o) && lay_free(&in, &o) && o.x + in.w <= 480, "SB ohne Cockpit 4:3: frei, linke Haelfte");
    /* grosse Aufloesungen: 21:9 3440x1440 mit 4:3-Spielbild (Balken), 4K 16:9 LoC Cockpit */
    lay_init(&in, 3440, 1440, 1920, 1440, NF_GAME_SB, NF_CTX_COCKPIT, 560, 120);
    ck(nf_place(&in, &o) && o.cand == NF_C_BAR_L && lay_free(&in, &o), "21:9 3440x1440 SB Cockpit: Balken");
    lay_init(&in, 3840, 2160, 3840, 2160, NF_GAME_LOC, NF_CTX_COCKPIT, 600, 150);
    ck(nf_place(&in, &o) && o.cand == NF_C_BOX_TL && lay_free(&in, &o), "4K LoC Cockpit: Rahmen oben links");
    /* 16:9-Bild im 4:3-Fenster (Balken oben/unten) */
    lay_init(&in, 1024, 768, 1024, 576, NF_GAME_LOC, NF_CTX_COCKPIT, 200, 50);
    ck(nf_place(&in, &o) && lay_free(&in, &o) && o.y >= in.box.y, "16:9 im 4:3-Fenster: im Spielbild, frei");
    /* alles belegt: trotzdem eine Lage (kleinste Stoerung), Kosten > 0 */
    lay_init(&in, 960, 720, 960, 720, NF_GAME_SB, NF_CTX_MENU, 300, 60);
    lay_busy(&in, 0, 0, 960, 720);
    ck(nf_place(&in, &o) && o.cost > 0, "alles belegt: kleinste Stoerung");
    /* passt gar nicht */
    lay_init(&in, 320, 240, 320, 240, NF_GAME_SB, NF_CTX_MENU, 400, 60);
    ck(nf_place(&in, &o) == 0, "zu gross: keine Lage");
    /* Gegenprobe Kernbereiche: Cockpit hat Hauptmonitor, Menue keine */
    {
        nf_rect z[NF_MAXZONE];
        int wt[NF_MAXZONE];
        lay_init(&in, 960, 720, 960, 720, NF_GAME_SB, NF_CTX_COCKPIT, 100, 40);
        ck(nf_zones(&in, z, wt, NF_MAXZONE) == 6, "SB Cockpit: 6 Kernbereiche (mit Digitalanzeigen)");
        in.game = NF_GAME_LOC;
        ck(nf_zones(&in, z, wt, NF_MAXZONE) == 4, "LoC Cockpit: 4 Kernbereiche");
        in.game = NF_GAME_SB;
        in.ctx = NF_CTX_MENU;
        ck(nf_zones(&in, z, wt, NF_MAXZONE) == 0, "Menue: keine Kernbereiche");
        in.ctx = NF_CTX_VIEW;
        ck(nf_zones(&in, z, wt, NF_MAXZONE) == 6, "Spielbild ohne Cockpit: 6 Kernbereiche");
        in.replay = 1;
        ck(nf_zones(&in, z, wt, NF_MAXZONE) == 7, "Wiedergabe: + Schriftzug REPLAY");
        in.replay = 0;
        /* oben rechts liegt die Radarkarte: auch als bisheriger Kandidat nicht frei -> oben links */
        in.w = 260;
        in.h = 80;
        in.prev_cand = NF_C_BOX_TR;
        ck(nf_place(&in, &o) && o.cand == NF_C_BOX_TL && lay_free(&in, &o), "ohne Cockpit: Radar oben rechts gemieden");
    }
    _snprintf_s(msg, sizeof msg, _TRUNCATE, "%s / %s", nf_cand_name(NF_C_SCR_BR), nf_ctx_name(NF_CTX_COCKPIT));
    ck(strlen(msg) > 5, "Namen");
}

int main(void)
{
    t_queue();
    t_debounce();
    t_stack();
    t_levels();
    t_place();
    printf("notify_selftest: %u Pruefungen, %u Fehler -> %s\n", g_n, g_fail, g_fail ? "FEHLER" : "OK");
    return g_fail ? 1 : 0;
}
