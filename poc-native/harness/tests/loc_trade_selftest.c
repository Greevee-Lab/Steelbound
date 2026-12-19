/* loc_trade_selftest.c - W935 CAMP-TRADE-REJECT: Entscheidung "abgelehnter Handel ohne Sitzungsende" (loc_trade.h)
 * ohne Spiel. Nur Kampagne, nur die erwartete Anfrage, nur Status 1; 0 (gebucht), 4 (Verzoegerung) und andere Fehler
 * bleiben beim Original. Rueckgabe -1 fuehrt in FUN_0005B920 in den Fehlerzweig (weder 1 noch 2/3). */
#include <stdio.h>
#include <string.h>
#include "loc_trade.h"

static int s_ok, s_n;
#define CHECK(c, msg)                                                   \
    do {                                                                \
        s_n++;                                                          \
        if (c) s_ok++;                                                  \
        else printf("FAIL: %s (Zeile %d)\n", msg, __LINE__);            \
    } while (0)

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

int main(void)
{
    unsigned st, mode;
    /* Die beiden umgeleiteten Antworten. */
    CHECK(ltr_is_refusal(0, LTR_REQ_USERINFO, 0x104B, 1), "TradeUserInfo Status 1 in der Kampagne");
    CHECK(ltr_is_refusal(0, LTR_REQ_VT, 0x1045, 1), "TradeVT Status 1 in der Kampagne");
    /* Andere Status bleiben beim Original (0 gebucht, 4 Verzoegerung/VT-Teil, sonstige Fehler). */
    for (st = 0; st < 256; st++) {
        if (st == LTR_STATUS_REFUSED) continue;
        CHECK(!ltr_is_refusal(0, LTR_REQ_USERINFO, 0x104B, st), "TradeUserInfo anderer Status -> Original");
        CHECK(!ltr_is_refusal(0, LTR_REQ_VT, 0x1045, st), "TradeVT anderer Status -> Original");
    }
    /* Nur Modus 0 (Kampagne); Live Free Mission 1 und System Link 2 handeln ohne Server. */
    for (mode = 1; mode < 4; mode++) CHECK(!ltr_is_refusal(mode, LTR_REQ_USERINFO, 0x104B, 1), "anderer Modus -> Original");
    /* Nur die Anfrage, deren Antwort erwartet wird (0x304B Bestaetigung, 0x104A Token, vertauscht). */
    CHECK(!ltr_is_refusal(0, LTR_REQ_USERINFO, 0x304B, 1), "0x304B -> Original");
    CHECK(!ltr_is_refusal(0, LTR_REQ_USERINFO, 0x104A, 1), "0x104A -> Original");
    CHECK(!ltr_is_refusal(0, LTR_REQ_USERINFO, 0x1045, 1), "TradeVT an der TradeUserInfo-Stelle -> Original");
    CHECK(!ltr_is_refusal(0, LTR_REQ_VT, 0x104B, 1), "TradeUserInfo an der TradeVT-Stelle -> Original");
    /* Rueckgabe fuer den Fehlerzweig: weder 1 (gebucht) noch 2 (Verzoegerung) noch 3 (VT-Teil gebucht). */
    {
        volatile int ret = LTR_RET_FAILED;
        volatile unsigned refused = LTR_STATUS_REFUSED;
        CHECK(ret != 1 && ret != 2 && ret != 3, "Rueckgabe trifft den Fehlerzweig");
        CHECK(refused != 0 && refused != 4, "Status 1 kollidiert nicht mit 0/4 des Spiels");
    }
    /* W941 M2: Pilot nur bei gebuchtem TradeUserInfo im Kampagnenhandel sichern, nur nach Ablehnung des VT-Teils
     * zurueckschreiben. */
    CHECK(ltr_save_pilot(0, 1), "TradeUserInfo gebucht -> Pilot sichern");
    CHECK(!ltr_save_pilot(0, 2), "Verzoegerung -> nicht sichern");
    CHECK(!ltr_save_pilot(0, LTR_RET_FAILED), "abgelehnt -> nicht sichern");
    CHECK(!ltr_save_pilot(0, 0), "Fehler -> nicht sichern");
    for (mode = 1; mode < 4; mode++) CHECK(!ltr_save_pilot(mode, 1), "ohne Server -> nicht sichern");
    CHECK(!ltr_save_pilot(0xFFu, 1), "keine Sitzung -> nicht sichern");
    CHECK(ltr_restore_pilot(1, 1), "gesichert + VT-Teil abgelehnt -> zurueckschreiben");
    CHECK(!ltr_restore_pilot(0, 1), "nicht gesichert -> nichts schreiben");
    CHECK(!ltr_restore_pilot(1, 0), "VT-Teil gebucht -> nichts schreiben");
    /* W935 Nachtrag 2: VT-Listen nie ueber die Plaetze des Spiels (60 im Piloten, 1 in FUN_00120950). */
    {
        volatile unsigned slots = LTR_VT_SLOTS;
        CHECK(slots == 60u, "60 VT-Plaetze (Pilot+0x3C bis +0x21C)");
        CHECK(0x3Cu + slots * 8u == 0x21Cu, "die Plaetze enden genau vor den Item-Zaehlern");
    }
    CHECK(ltr_list_keep(0, LTR_VT_SLOTS) == 0, "leere Liste bleibt leer");
    CHECK(ltr_list_keep(59, LTR_VT_SLOTS) == 59, "59 unveraendert");
    CHECK(ltr_list_keep(60, LTR_VT_SLOTS) == 60, "60 unveraendert");
    CHECK(ltr_list_keep(61, LTR_VT_SLOTS) == 60, "61 -> 60");
    CHECK(ltr_list_keep(0xFFFFu, LTR_VT_SLOTS) == 60, "65535 -> 60");
    CHECK(ltr_list_keep(1, 1) == 1 && ltr_list_keep(2, 1) == 1 && ltr_list_keep(0, 1) == 0, "Puffer fuer 1 Eintrag");
    CHECK(ltr_list_keep(0x718u, LTR_PILOT_BYTES) == 0x718u && ltr_list_keep(0x719u, LTR_PILOT_BYTES) == 0x718u,
          "Pilot der Anmeldung hoechstens 0x718 Byte");
    {
        unsigned n;
        for (n = 0; n <= 0xFFFFu; n++) {
            unsigned k = ltr_list_keep(n, LTR_VT_SLOTS);
            if (k > LTR_VT_SLOTS || (n <= LTR_VT_SLOTS && k != n)) {
                CHECK(0, "Grenze fuer alle u16-Anzahlen");
                break;
            }
        }
        CHECK(n == 0x10000u, "alle 65536 Anzahlen innerhalb der Plaetze");
    }
    /* W935 Nachtrag 3 (N2): alle sechs schreibenden Aufrufe von FUN_0011FBA0 begrenzt, je mit der Puffergroesse. */
    {
        volatile unsigned rows = (unsigned)(sizeof k_ltr_unpack_sites / sizeof k_ltr_unpack_sites[0]);
        unsigned i, j, n60 = 0, n1 = 0, dup = 0, has_7df = 0;
        CHECK(rows == LTR_UNPACK_SITES, "6 Aufrufstellen in der Tabelle");
        for (i = 0; i < LTR_UNPACK_SITES; i++) {
            n60 += k_ltr_unpack_sites[i].cap == LTR_VT_SLOTS;
            n1 += k_ltr_unpack_sites[i].cap == 1u;
            has_7df |= k_ltr_unpack_sites[i].va == 0x1207DFu && k_ltr_unpack_sites[i].cap == LTR_VT_SLOTS;
            for (j = i + 1; j < LTR_UNPACK_SITES; j++) dup |= k_ltr_unpack_sites[i].va == k_ltr_unpack_sites[j].va;
            CHECK(k_ltr_unpack_sites[i].sha && k_ltr_unpack_sites[i].sha[64] == 0, "SHA-256 mit 64 Zeichen");
        }
        CHECK(n60 == 5u && n1 == 1u, "fuenf Puffer fuer 60, einer fuer 1 Eintrag");
        CHECK(!dup, "keine Aufrufstelle doppelt");
        CHECK(has_7df, "0x1207DF (FUN_001207B0, aus FUN_001014A0) auf 60 begrenzt");
    }
    /* W935 Nachtrag 4: Ansage des VT-Teils (Handelsobjekte beider Seiten) und Anhaengen an TradeUserInfo. */
    {
        static uint8_t sess[LTR_TRADE_LIST_OWN + LTR_TRADE_SLOTS * LTR_TRADE_SLOT_BYTES];
        static const unsigned lists[2] = { LTR_TRADE_LIST_OWN, LTR_TRADE_LIST_PEER };
        unsigned l, i, all = 1;
#define SLOT(l_, i_) (sess + lists[l_] + (i_) * LTR_TRADE_SLOT_BYTES)
#define PUT32(p_, v_) put32((p_), (uint32_t)(v_))
        volatile unsigned peer_end = LTR_TRADE_LIST_PEER + LTR_TRADE_SLOTS * LTR_TRADE_SLOT_BYTES;
        volatile unsigned serials = (LTR_TRADE_SLOT_BYTES - 12u) / 4u;
        CHECK(peer_end <= LTR_TRADE_LIST_OWN, "Liste des Partners endet vor den eigenen Angeboten");
        CHECK(serials == 60u, "je Platz 60 Seriennummern");
        memset(sess, 0, sizeof sess);
        CHECK(!ltr_trade_has_vt(sess), "keine Handelsobjekte -> kein VT-Teil");
        PUT32(SLOT(0, 0), 2u); PUT32(SLOT(0, 0) + 4, 3u);
        PUT32(SLOT(1, 1), 5u); PUT32(SLOT(1, 1) + 4, 500u);
        CHECK(!ltr_trade_has_vt(sess), "Items + VP -> kein VT-Teil");
        PUT32(SLOT(1, 2), 1u);
        CHECK(!ltr_trade_has_vt(sess), "VT-Platz mit Anzahl 0 -> kein VT-Teil (Zustand 8 sendet nichts)");
        PUT32(SLOT(1, 2) + 4, 0xFFFFFFFFu);
        CHECK(!ltr_trade_has_vt(sess), "negative Anzahl -> kein VT-Teil (wie 0 < Anzahl im Spiel)");
        for (l = 0; l < 2u; l++) {
            for (i = 0; i < LTR_TRADE_SLOTS; i++) {
                memset(sess, 0, sizeof sess);
                PUT32(SLOT(l, i), LTR_TRADE_KIND_VT);
                PUT32(SLOT(l, i) + 4, 1u);
                all &= ltr_trade_has_vt(sess) == 1;
            }
        }
        CHECK(all, "ein VT auf jedem der 10 Plaetze (eigene und Partner) -> VT-Teil");
        /* N1-Fall: Opfer gibt VT X + Items, "erhaelt" X vom Betrueger - beide Listen tragen einen VT. */
        memset(sess, 0, sizeof sess);
        PUT32(SLOT(0, 0), 1u); PUT32(SLOT(0, 0) + 4, 1u); PUT32(SLOT(0, 0) + 8, 4u); PUT32(SLOT(0, 0) + 12, 77u);
        PUT32(SLOT(0, 1), 2u); PUT32(SLOT(0, 1) + 4, 2u);
        PUT32(SLOT(1, 0), 1u); PUT32(SLOT(1, 0) + 4, 1u); PUT32(SLOT(1, 0) + 8, 4u); PUT32(SLOT(1, 0) + 12, 77u);
        CHECK(ltr_trade_has_vt(sess), "versteckter Empfang (gleiche Kennung) -> VT-Teil angesagt");
        memset(sess, 0, sizeof sess);
        PUT32(SLOT(0, 4), 2u); PUT32(SLOT(0, 4) + 4, 1u);
        PUT32(SLOT(1, 4), 1u); PUT32(SLOT(1, 4) + 4, 60u);
        CHECK(ltr_trade_has_vt(sess), "Items gegen VT des Partners (letzter Platz) -> VT-Teil");
#undef SLOT
#undef PUT32
    }
    {
        static uint8_t buf[LTR_SEND_CAP];
        const unsigned ui_len = 0x16u + LTR_PILOT_BYTES; /* Name 16, Token 4, Laenge 2, Pilot (FUN_00120A90) */
        unsigned n;
        memset(buf, 0xCC, sizeof buf);
        buf[0] = (uint8_t)(ui_len & 0xFFu);
        buf[1] = (uint8_t)(ui_len >> 8);
        buf[2] = 0x4B;
        buf[3] = 0x10;
        n = ltr_announce_append(buf, LTR_SEND_CAP, 1);
        CHECK(n == ui_len + LTR_ANN_LEN, "Ansage verlaengert die Nutzdaten um 6");
        CHECK(buf[0] == (uint8_t)(n & 0xFFu) && buf[1] == (uint8_t)(n >> 8), "Laengenfeld angepasst (Senden mit Laenge + 4)");
        CHECK(buf[2] == 0x4B && buf[3] == 0x10, "Anfragecode unveraendert");
        CHECK(memcmp(buf + 4 + ui_len, "SBVA\x01\x01", 6) == 0, "Block SBVA, Version 1, VT-Teil");
        CHECK(buf[4 + ui_len + 6] == 0xCC, "nichts dahinter geschrieben");
        buf[0] = (uint8_t)(ui_len & 0xFFu);
        buf[1] = (uint8_t)(ui_len >> 8);
        CHECK(ltr_announce_append(buf, LTR_SEND_CAP, 0) == ui_len + 6u && buf[4 + ui_len + 5] == 0, "ohne VT-Teil Flag 0");
        CHECK(4u + ui_len + 6u <= LTR_SEND_CAP, "TradeUserInfo + Ansage passt in den Sendepuffer");
        buf[0] = (uint8_t)((LTR_SEND_CAP - 4u - 5u) & 0xFFu);
        buf[1] = (uint8_t)((LTR_SEND_CAP - 4u - 5u) >> 8);
        CHECK(ltr_announce_append(buf, LTR_SEND_CAP, 1) == 0, "passt nicht -> 0");
        CHECK(buf[0] == (uint8_t)((LTR_SEND_CAP - 9u) & 0xFFu) && buf[1] == (uint8_t)((LTR_SEND_CAP - 9u) >> 8),
              "passt nicht -> Laenge unveraendert");
        buf[0] = (uint8_t)((LTR_SEND_CAP - 4u - 6u) & 0xFFu);
        buf[1] = (uint8_t)((LTR_SEND_CAP - 4u - 6u) >> 8);
        CHECK(ltr_announce_append(buf, LTR_SEND_CAP, 1) == LTR_SEND_CAP - 4u, "genau voll passt");
    }
    printf("loc_trade_selftest: %d/%d OK\n", s_ok, s_n);
    return s_ok == s_n ? 0 : 1;
}
