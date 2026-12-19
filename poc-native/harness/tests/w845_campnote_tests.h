/* w845_campnote_tests.h - W845 KAMP-K34: Kaufablehnung und Beute (loc_camp.c loccamp_watch_*), rein.
 * Eingebunden in loc_net_selftest.c (CHECK/CHECKF von dort). Rahmen wie sbcampaign command/rx.rs, tx.rs
 * (VtAdd 0x1042/0x2042, VtCapture 0x1046/0x2046, Little-Endian; Status 2 = economy::VT_ADD_REFUSED). */
#pragma once

static int w845_put16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    return 2;
}
static int w845_put32(uint8_t *p, uint32_t v)
{
    w845_put16(p, v & 0xFFFFu);
    w845_put16(p + 2, v >> 16);
    return 4;
}
/* Anfrage VtAdd: Typen */
static int w845_add_req(uint8_t *f, const uint16_t *t, int n)
{
    int i, o = 4;
    o += w845_put16(f + o, (unsigned)n);
    for (i = 0; i < n; i++) o += w845_put16(f + o, t[i]);
    w845_put16(f, (unsigned)(o - 4));
    w845_put16(f + 2, LOCCAMP_CMD_VTADD_REQ);
    return o;
}
/* Antwort VtAdd bzw. VtCapture (cap = 1: mit 16 B Name) */
static int w845_list_resp(uint8_t *f, unsigned cmd, int cap, unsigned status, const uint16_t *t, const uint32_t *s, int n)
{
    int i, o = 4;
    f[o++] = (uint8_t)status;
    if (cap) {
        memset(f + o, 0, LOCCAMP_NAME_LEN);
        memcpy(f + o, "Enemy", 5);
        o += LOCCAMP_NAME_LEN;
    }
    o += w845_put16(f + o, (unsigned)n);
    for (i = 0; i < n; i++) {
        o += w845_put16(f + o, t[i]);
        o += w845_put32(f + o, s[i]);
    }
    w845_put16(f, (unsigned)(o - 4));
    w845_put16(f + 2, cmd);
    return o;
}
static int w845_cap_req(uint8_t *f, const uint16_t *t, const uint32_t *s, int n)
{
    int i, o = 4;
    memset(f + o, 0, LOCCAMP_NAME_LEN);
    memcpy(f + o, "Enemy", 5);
    o += LOCCAMP_NAME_LEN;
    o += w845_put16(f + o, (unsigned)n);
    for (i = 0; i < n; i++) {
        o += w845_put16(f + o, t[i]);
        o += w845_put32(f + o, s[i]);
    }
    w845_put16(f, (unsigned)(o - 4));
    w845_put16(f + 2, LOCCAMP_CMD_CAPTURE_REQ);
    return o;
}

/* Kauf: Anfrage (Typen), Antwort (Typen mit Serien ab 100); Rueckgabe loccamp_watch_down, Meldung in *nt.
 * piece: Anfrage in Stuecken dieser Groesse (1 = Byte fuer Byte). */
static int w845_buy(const uint16_t *req, int nreq, const uint16_t *got, int ngot, int piece, loccamp_note *nt)
{
    loccamp_watch w;
    uint8_t f[600], r[600];
    uint32_t ser[LOCCAMP_LIST_MAX];
    int n = w845_add_req(f, req, nreq), i, m;
    for (i = 0; i < ngot; i++) ser[i] = 100u + (uint32_t)i;
    loccamp_watch_init(&w);
    for (i = 0; i < n; i += piece) loccamp_watch_up(&w, f + i, n - i < piece ? n - i : piece);
    m = w845_list_resp(r, LOCCAMP_CMD_VTADD, 0, ngot < nreq ? 2u : 0u, got, ser, ngot);
    return loccamp_watch_down(&w, r, m, nt);
}

static void w845_campnote_tests(void)
{
    loccamp_note nt;
    int i, cnt[LOCCAMP_CL_N] = {0};
    for (i = 0; i < 40; i++) cnt[loccamp_vt_class((unsigned)i)]++;
    CHECKF(cnt[LOCCAMP_CL_GEN1] == 10 && cnt[LOCCAMP_CL_GEN2W] == 7 && cnt[LOCCAMP_CL_GEN2S] == 5 && cnt[LOCCAMP_CL_GEN3] == 3 &&
               cnt[LOCCAMP_CL_PRIZE] == 2 && cnt[LOCCAMP_CL_JARN] == 1 && cnt[LOCCAMP_CL_JARCLAIM] == 3 &&
               cnt[LOCCAMP_CL_UNKNOWN] == 9,
           "W845: Klassen wie k06_economy.sql (Gen1 10, schwach 7, stark 5, Gen3 3, Preis 2, Jar N 1, Jar Claim 3, Typ 4 + >31 unbekannt) - %d/%d/%d/%d/%d/%d/%d/%d",
           cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5], cnt[6], cnt[7]);
    CHECK(loccamp_vt_class(30) == LOCCAMP_CL_GEN2W && loccamp_vt_class(15) == LOCCAMP_CL_GEN3 &&
              loccamp_vt_class(25) == LOCCAMP_CL_GEN2S && loccamp_vt_class(18) == LOCCAMP_CL_JARN &&
              loccamp_vt_class(28) == LOCCAMP_CL_JARCLAIM && loccamp_vt_class(29) == LOCCAMP_CL_PRIZE &&
              loccamp_vt_class(31) == LOCCAMP_CL_GEN1 && loccamp_vt_class(4) == LOCCAMP_CL_UNKNOWN,
          "W845: Stichproben Yellow Jacket, Quasar, Siegeszug, Jaralaccs N/Macabre, Earth Shaker, Decider Volcanic, Typ 4");

    {   /* Text je Grund */
        static const uint16_t blade2_vitzh[] = {6, 6, 0}, vitzh_blade[] = {0, 6}, quasar[] = {15}, mix[] = {6, 15},
                              vitzh2[] = {0, 0}, jarn[] = {18}, claim3[] = {11, 19, 17}, prize[] = {3};
        int r = w845_buy(blade2_vitzh, 3, vitzh_blade, 2, 64, &nt);
        CHECKF(r == 1 && nt.kind == LOCCAMP_NOTE_BUY && nt.asked == 3 && nt.got == 2 && nt.refused[LOCCAMP_CL_GEN2W] == 1 &&
                   !strcmp(nt.title_key, "loc.camp_buy_t") && !strcmp(nt.text_key, "loc.camp_buy_gen2w"),
               "W845: 2 Blade + Vitzh, 1 Blade fehlt -> schwache Gen 2 (r %d, %d/%d, %s)", r, nt.got, nt.asked,
               nt.text_key ? nt.text_key : "-");
        r = w845_buy(quasar, 1, NULL, 0, 64, &nt);
        CHECK(r == 1 && nt.asked == 1 && nt.got == 0 && !strcmp(nt.text_key, "loc.camp_buy_claim"),
              "W845: Quasar, leere Liste -> Bezugsschein");
        r = w845_buy(claim3, 3, NULL, 0, 64, &nt);
        CHECK(r == 1 && nt.refused[LOCCAMP_CL_GEN2S] == 1 && nt.refused[LOCCAMP_CL_GEN3] == 1 &&
                  nt.refused[LOCCAMP_CL_JARCLAIM] == 1 && !strcmp(nt.text_key, "loc.camp_buy_claim"),
              "W845: M2 + Regal Dress N + NS-R abgelehnt -> Bezugsschein (alle Claim-Klassen)");
        r = w845_buy(jarn, 1, NULL, 0, 64, &nt);
        CHECK(r == 1 && !strcmp(nt.text_key, "loc.camp_buy_jarn"), "W845: Jaralaccs N -> Grenze Jaralaccs N");
        r = w845_buy(vitzh2, 2, NULL, 0, 64, &nt);
        CHECK(r == 1 && nt.got == 0 && !strcmp(nt.text_key, "loc.camp_buy_gen1"), "W845: 2 Vitzh, leer -> Hangar/Konto (Gen 1)");
        r = w845_buy(mix, 2, NULL, 0, 64, &nt);
        CHECK(r == 1 && !strcmp(nt.text_key, "loc.camp_buy_other"), "W845: Blade + Quasar, leer -> allgemeiner Text");
        r = w845_buy(prize, 1, NULL, 0, 64, &nt);
        CHECK(r == 1 && !strcmp(nt.text_key, "loc.camp_buy_other"), "W845: Rundenpreis -> allgemeiner Text");
        r = w845_buy(blade2_vitzh, 3, blade2_vitzh, 3, 64, &nt);
        CHECK(r == 0 && nt.kind == LOCCAMP_NOTE_NONE, "W845: alles geliefert -> keine Meldung");
        r = w845_buy(blade2_vitzh, 3, vitzh_blade, 2, 1, &nt);
        CHECK(r == 1 && nt.got == 2 && !strcmp(nt.text_key, "loc.camp_buy_gen2w"), "W845: Anfrage Byte fuer Byte -> gleiche Meldung");
        r = w845_buy(blade2_vitzh, 3, vitzh_blade, 2, 5, &nt);
        CHECK(r == 1 && nt.got == 2, "W845: Anfrage in 5-Byte-Stuecken -> gleiche Meldung");
        r = w845_buy(vitzh2, 2, quasar, 1, 64, &nt); /* Server liefert etwas nicht Bestelltes: zaehlt nicht als geliefert */
        CHECK(r == 1 && nt.got == 0 && nt.refused[LOCCAMP_CL_GEN1] == 2, "W845: fremder Typ in der Antwort wird keinem Wunsch zugeordnet");
    }

    {   /* Strom: andere Rahmen davor, eine Antwort je Anfrage, fremde Antwortrahmen lassen die Anfrage offen */
        loccamp_watch w;
        uint8_t up[1200], r[600], o[64];
        static const uint16_t req[] = {30, 0}, got[] = {0};
        static const uint32_t s1[] = {7};
        int n = 0, m;
        loccamp_watch_init(&w);
        w845_put16(up + n, 0); w845_put16(up + n + 2, 0x1041); n += 4;            /* ShopList ohne Nutzlast */
        w845_put16(up + n, 8); w845_put16(up + n + 2, 0x1047); n += 4;            /* VtSortie mit 8 B */
        w845_put16(up + n, 1); w845_put16(up + n + 2, 6); w845_put32(up + n + 4, 0); n += 8;
        n += w845_add_req(up + n, req, 2);
        w845_put16(up + n, 0); w845_put16(up + n + 2, 0x1010); n += 4;            /* Ping danach */
        for (i = 0; i < n; i += 3) loccamp_watch_up(&w, up + i, n - i < 3 ? n - i : 3);
        CHECK(w.add_n == 2 && w.add_t[0] == 30 && w.add_t[1] == 0 && w.have == 0 && w.skip == 0 && !w.off,
              "W845: VtAdd zwischen ShopList, VtSortie und Ping erkannt (3-Byte-Stuecke)");
        o[0] = 1; o[1] = 0; o[2] = 0x21; o[3] = 0x20; o[4] = 1; /* GetUserInfo-Antwort: kein Kauf */
        CHECK(loccamp_watch_down(&w, o, 5, &nt) == 0 && w.add_n == 2, "W845: fremde Antwort (0x2021) laesst die Anfrage offen");
        m = w845_list_resp(r, LOCCAMP_CMD_VTADD, 0, 2, got, s1, 1);
        CHECK(loccamp_watch_down(&w, r, m, &nt) == 1 && nt.got == 1 && !strcmp(nt.text_key, "loc.camp_buy_gen2w"),
              "W845: Yellow Jacket fehlt -> schwache Gen 2");
        CHECK(loccamp_watch_down(&w, r, m, &nt) == 0, "W845: zweite Antwort ohne neue Anfrage -> nichts");
        m = w845_list_resp(r, LOCCAMP_CMD_VTADD, 0, 2, NULL, NULL, 0);
        CHECK(loccamp_watch_down(&w, r, m, &nt) == 0, "W845: Antwort ohne Anfrage (neue Verbindung) -> nichts");
        /* kaputte Anfrage: Laenge passt nicht zur Zahl */
        n = w845_add_req(up, req, 2);
        up[0] = (uint8_t)(up[0] + 2);
        up[n] = up[n + 1] = 0;
        loccamp_watch_up(&w, up, n + 2);
        CHECK(w.add_n == -1 && w.have == 0, "W845: Anfrage mit falscher Laenge -> nicht ausgewertet");
        /* kaputte Antwort: Laenge passt nicht */
        n = w845_add_req(up, req, 2);
        loccamp_watch_up(&w, up, n);
        m = w845_list_resp(r, LOCCAMP_CMD_VTADD, 0, 2, got, s1, 1);
        r[0] = (uint8_t)(r[0] - 1);
        CHECK(loccamp_watch_down(&w, r, m - 1, &nt) == 0 && w.add_n == -1, "W845: Antwort mit falscher Laenge -> nichts, Anfrage zu");
        /* Laenge > 0x1400: Mitlesen aus */
        w845_put16(up, 0x1401); w845_put16(up + 2, 0x1042);
        loccamp_watch_up(&w, up, 4);
        n = w845_add_req(up, req, 2);
        loccamp_watch_up(&w, up, n);
        CHECK(w.off == 1 && w.add_n == -1, "W845: Rahmen > 0x1400 -> Mitlesen aus");
        /* 65 Eintraege (mehr als das Gateway annimmt) -> nicht ausgewertet, Rest uebersprungen */
        loccamp_watch_init(&w);
        {
            uint16_t many[65];
            for (i = 0; i < 65; i++) many[i] = 0;
            n = w845_add_req(up, many, 65);
            loccamp_watch_up(&w, up, n);
            CHECK(w.add_n == -1 && w.have == 0 && w.skip == 0, "W845: 65 VTs -> nicht ausgewertet, Strom bleibt synchron");
            n = w845_add_req(up, req, 2);
            loccamp_watch_up(&w, up, n);
            CHECK(w.add_n == 2, "W845: naechste Anfrage danach wieder erkannt");
        }
    }

    {   /* Beute */
        loccamp_watch w;
        uint8_t f[600], r[600];
        static const uint16_t t[] = {21, 6}, tg[] = {6}, tx[] = {21, 6};
        static const uint32_t s[] = {5001, 7002}, sg[] = {7002}, sx[] = {5001, 9999};
        int n, m;
        loccamp_watch_init(&w);
        n = w845_cap_req(f, t, s, 2);
        loccamp_watch_up(&w, f, n);
        CHECK(w.cap_n == 2 && w.cap_s[1] == 7002, "W845: VtCapture-Anfrage mit Name und 2 VTs erkannt");
        m = w845_list_resp(r, LOCCAMP_CMD_CAPTURE, 1, 0, tg, sg, 1);
        CHECKF(loccamp_watch_down(&w, r, m, &nt) == 1 && nt.kind == LOCCAMP_NOTE_CAPTURE && nt.asked == 2 && nt.got == 1 &&
                   nt.refused[LOCCAMP_CL_GEN2S] == 1 && !strcmp(nt.title_key, "loc.camp_cap_t") &&
                   !strcmp(nt.text_key, "loc.camp_cap_d"),
               "W845: Behemoth nicht angenommen -> Beute-Hinweis (%d/%d)", nt.got, nt.asked);
        loccamp_watch_up(&w, f, n);
        m = w845_list_resp(r, LOCCAMP_CMD_CAPTURE, 1, 0, tx, sx, 2);
        CHECK(loccamp_watch_down(&w, r, m, &nt) == 1 && nt.got == 1, "W845: Beute mit anderer Serie zaehlt nicht als angenommen");
        loccamp_watch_up(&w, f, n);
        m = w845_list_resp(r, LOCCAMP_CMD_CAPTURE, 1, 0, t, s, 2);
        CHECK(loccamp_watch_down(&w, r, m, &nt) == 0, "W845: alle Beute-VTs angenommen -> nichts");
        /* Kauf und Beute getrennt: eine Kaufantwort schliesst keine Beute-Anfrage */
        loccamp_watch_up(&w, f, n);
        {
            static const uint16_t q[] = {0};
            int k = w845_add_req(f + n, q, 1);
            loccamp_watch_up(&w, f + n, k);
        }
        m = w845_list_resp(r, LOCCAMP_CMD_VTADD, 0, 2, NULL, NULL, 0);
        CHECK(loccamp_watch_down(&w, r, m, &nt) == 1 && nt.kind == LOCCAMP_NOTE_BUY && w.cap_n == 2,
              "W845: Kaufantwort laesst die Beute-Anfrage offen");
    }

    {   /* Zufall: beliebige Stroeme und Antworten - nie ausserhalb der Puffer, Zustand im Rahmen */
        loccamp_watch w;
        uint8_t b[700];
        unsigned seed = 845u, bad = 0;
        int k, j;
        loccamp_watch_init(&w);
        for (k = 0; k < 20000; k++) {
            int n = (int)((seed = seed * 1103515245u + 12345u) >> 16) % 700;
            for (j = 0; j < n; j++) b[j] = (uint8_t)((seed = seed * 1103515245u + 12345u) >> 16);
            if (k % 3 == 0 && n >= 4) { /* oft ein gueltiger Kopf */
                b[2] = (k & 4) ? 0x42 : 0x46;
                b[3] = (k & 8) ? 0x10 : 0x20;
                b[1] = 0;
            }
            if (k % 2) loccamp_watch_up(&w, b, n);
            else (void)loccamp_watch_down(&w, b, n, &nt);
            if (w.have < 0 || w.have > (int)sizeof w.buf || w.add_n > LOCCAMP_LIST_MAX || w.cap_n > LOCCAMP_LIST_MAX ||
                (nt.kind && (nt.got < 0 || nt.got >= nt.asked)))
                bad++;
            if (w.off) loccamp_watch_init(&w);
        }
        CHECKF(bad == 0, "W845: 20 000 Zufallsfaelle ohne Zustandsfehler (%u)", bad);
    }
}
