/* loc_trade.h - W935 CAMP-TRADE-REJECT: abgelehnter Handel der LoC-Kampagne ohne Sitzungsende.
 * Befund und Ablauf: docs/loc/LOC_CAMPAIGN.md "Abgelehnter Handel (W935)". */
#pragma once

#include <stdint.h>

/* Antwortstatus des Kampagnenservers fuer einen inhaltlich abgelehnten Handel (sbcampaign command::TRADE_REFUSED). */
#define LTR_STATUS_REFUSED 1u
/* Anfragecodes, deren Antwort hier umgeleitet wird (Code im Sendepuffer [0x72508A] lo, [0x72508B] hi). */
#define LTR_REQ_USERINFO 0x104Bu /* TradeUserInfo -> Antwort FUN_00120B80 */
#define LTR_REQ_VT 0x1045u       /* TradeVT -> Antwort FUN_001206A0 */
/* Rueckgabe an FUN_0005B920 bei Ablehnung: weder 1 (gebucht) noch 2/3 (Verzoegerung bzw. VT-Teil gebucht) ->
 * Fehlerzweig des Spiels (Zustand 5: +0xDB24 = 2 "Trade failed", Zustand 9: +0xDB24 = 3), ohne FUN_0011FAA0. */
#define LTR_RET_FAILED (-1)

/* Reine Entscheidung (Selbsttest): 1 = Antwort ist eine Ablehnung, die das Spiel ohne Sitzungsende als gescheiterten
 * Handel behandeln soll. Nur Handel ueber den Kampagnenserver (mode = [[0x361708]+4] == 0, wie FUN_0005B920), nur
 * die erwartete Anfrage, nur genau dieser Status; jeder andere Status (0 gebucht, 4 Verzoegerung, sonstige Fehler) bleibt beim Original. */
static __inline int ltr_is_refusal(unsigned mode, unsigned req_expected, unsigned req_sent, unsigned status)
{
    return mode == 0u && req_sent == req_expected && status == LTR_STATUS_REFUSED;
}

/* W941 M2: Pilot vor der Uebernahme sichern - nur Handel ueber den Kampagnenserver und nur, wenn die Antwort auf
 * TradeUserInfo "gebucht" (1) ergibt (danach ruft FUN_0005B920 FUN_00109A30(1)). */
static __inline int ltr_save_pilot(unsigned mode, int ui_ret)
{
    return mode == 0u && ui_ret == 1;
}

/* W941 M2: gesicherten Piloten zurueckschreiben - nur wenn er in diesem Handel gesichert wurde und der Server den
 * VT-Teil abgelehnt hat (dann hat er auch den Pilotteil nicht gebucht). */
static __inline int ltr_restore_pilot(int saved, int vt_refused)
{
    return saved != 0 && vt_refused != 0;
}

/* W935 Nachtrag 2: VT-Listen vom Kampagnenserver nie ueber die Plaetze des Spiels hinaus schreiben. Der Pilot hat 60
 * VT-Plaetze (Pilot+0x3C, FUN_000E5840 schreibt ungeprueft); die Antwortfunktionen entpacken jede VT-Liste ueber
 * FUN_0011FBA0 in Puffer fuer 60 Eintraege (Stack bzw. [0x722E70]+0x324/+0x39C), FUN_00120950 in einen fuer 1, die
 * Anmeldung (FUN_00121C40) mit eigener Schleife ebenfalls in 60. Der Pilot der Anmeldung passt in 0x718 Byte. */
#define LTR_VT_SLOTS 60u
#define LTR_PILOT_BYTES 0x718u

/* Aufrufe von FUN_0011FBA0 (je 5 Byte call rel32, per SHA-256 geprueft) und die Eintraege im Puffer des Aufrufers.
 * loc.xbe hat sieben Aufrufe; der siebte (0x12088B in FUN_00120870) uebergibt nur Nullzeiger (nichts geschrieben). */
#define LTR_UNPACK_SITES 6u
static const struct {
    unsigned va;        /* call FUN_0011FBA0 in der Antwortfunktion */
    const char *sha;
    const char *fn;
    unsigned cap;  /* Eintraege im Puffer des Aufrufers */
} k_ltr_unpack_sites[] = {
    { 0x1204D4u, "a62be3511554255c66d11edfdcefce879096df170578aa2ffea766dd244d448d", "FUN_001204B0", LTR_VT_SLOTS },
    { 0x120576u, "943444815a13cfcd841c210e7c5f3387a1ea1dabff1cf17725c88713526c155a", "FUN_00120550", LTR_VT_SLOTS },
    { 0x1206C4u, "1202ed4cc2a774d8e62e311714b470bc122e4cc26069758488475ca2335b4144", "FUN_001206A0", LTR_VT_SLOTS },
    /* W935 Nachtrag 3 (N2): aus FUN_001014A0 mit Stack-Puffern 120/240 Byte (60), Versatz 0x15 */
    { 0x1207DFu, "7a441edd8114e6640098dc0270a0bf60423dc36eb42f4a3111b76b424f3aadbd", "FUN_001207B0", LTR_VT_SLOTS },
    { 0x120924u, "51a5acb2661a1f97f412d723b9b6a642b7a07583a23ccd20857365dfa88e784d", "FUN_00120900", LTR_VT_SLOTS },
    { 0x120974u, "9aefa41267f8325145560f5bd8635df912448684599e7b130b5be0f94cc2c12e", "FUN_00120950", 1u },
};

/* Reine Entscheidung (Selbsttest): wie viele Eintraege einer Liste mit `count` Eintraegen in `cap` Plaetze geschrieben
 * werden; der Rest wird verworfen. */
static __inline unsigned ltr_list_keep(unsigned count, unsigned cap)
{
    return count > cap ? cap : count;
}

/* W935 Nachtrag 4: Ansage des VT-Teils an den Kampagnenserver. Das Spiel haelt die Handelsobjekte beider Seiten im
 * Sitzungsblock [0x361708]: zwei Listen zu 5 Plaetzen (eigene Angebote ab +0xD628, die des Partners ab +0xD134, vor
 * TradeUserInfo in Zustand 0/1 von FUN_0005B920 ausgetauscht), je 0xFC Byte: Art u32 (1 = VT, 2 = Item, 5 = VP),
 * Anzahl u32, Typ u32, dann die Seriennummern. TradeVT sendet das Spiel genau dann, wenn ein Platz Art 1 mit Anzahl > 0
 * hat (Zustand 8). Diese Bedingung sagt der Client mit TradeUserInfo an: eigener Block (kein Spielbyte) hinter den
 * Pilotdaten, "SBVA", Version 1, Flags (Bit 0 = VT-Teil); Gegenstueck sbcampaign rx::TRADE_ANNOUNCE_MAGIC. */
#define LTR_TRADE_LIST_OWN 0xD628u
#define LTR_TRADE_LIST_PEER 0xD134u
#define LTR_TRADE_SLOTS 5u
#define LTR_TRADE_SLOT_BYTES 0xFCu
#define LTR_TRADE_KIND_VT 1u
#define LTR_ANN_LEN 6u
#define LTR_ANN_VERSION 1u
#define LTR_ANN_FLAG_VT 1u
#define LTR_SEND_CAP 0x1400u /* Sendepuffer 0x725088 (Rahmen: Laenge u16 der Nutzdaten, Code u16, Nutzdaten) */

static __inline uint32_t ltr_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Reine Entscheidung (Selbsttest): 1 = unter den Handelsobjekten einer Seite ist ein VT (dann folgt TradeVT).
 * sess = Sitzungsblock ([0x361708]). Anzahl als vorzeichenbehaftet wie im Spiel (0 < Anzahl). */
static __inline int ltr_trade_has_vt(const uint8_t *sess)
{
    static const unsigned lists[2] = { LTR_TRADE_LIST_OWN, LTR_TRADE_LIST_PEER };
    unsigned l, i;
    for (l = 0; l < 2u; l++) {
        for (i = 0; i < LTR_TRADE_SLOTS; i++) {
            const uint8_t *slot = sess + lists[l] + i * LTR_TRADE_SLOT_BYTES;
            if (ltr_rd32(slot) == LTR_TRADE_KIND_VT && (int32_t)ltr_rd32(slot + 4) > 0) return 1;
        }
    }
    return 0;
}

/* Reine Aenderung (Selbsttest): haengt an den Rahmen frame (Laenge u16 der Nutzdaten bei +0, Nutzdaten ab +4) die
 * Ansage an und erhoeht die Laenge. Rueckgabe: neue Nutzdatenlaenge, 0 = passt nicht in cap (Rahmen unveraendert). */
static __inline unsigned ltr_announce_append(uint8_t *frame, unsigned cap, int vt_part)
{
    unsigned len = (unsigned)frame[0] | ((unsigned)frame[1] << 8);
    uint8_t *p;
    if (4u + len + LTR_ANN_LEN > cap || len + LTR_ANN_LEN > 0xFFFFu) return 0;
    p = frame + 4u + len;
    p[0] = 'S';
    p[1] = 'B';
    p[2] = 'V';
    p[3] = 'A';
    p[4] = (uint8_t)LTR_ANN_VERSION;
    p[5] = (uint8_t)(vt_part ? LTR_ANN_FLAG_VT : 0u);
    len += LTR_ANN_LEN;
    frame[0] = (uint8_t)(len & 0xFFu);
    frame[1] = (uint8_t)(len >> 8);
    return len;
}

/* loc_boot.c: Antworten auf TradeUserInfo/TradeVT in FUN_0005B920 (Aufrufe 0x5BE8A, 0x5C12D) umleiten; VT-Listen
 * der Kampagnenantworten auf die Plaetze des Spiels begrenzen (W935 Nachtrag 2). */
void loc_trade_install(void);
