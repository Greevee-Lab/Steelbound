/* loc_trade.c - W935 CAMP-TRADE-REJECT: abgelehnter Handel der LoC-Kampagne beendet die Sitzung nicht mehr.
 *
 * Ablauf im Spiel (B, Ghidra, docs/loc/LOC_CAMPAIGN.md "Abgelehnter Handel (W935)"): Der Handel FUN_0005B920 holt ein
 * Token (0x104A), sendet TradeUserInfo (0x104B, Zustand 4/5) und danach TradeVT (0x1045, Zustand 8/9). Die Antworten
 * werten FUN_00120B80 (Status 0 -> 1 gebucht, 4 -> 2 Verzoegerung) bzw. FUN_001206A0 (0 -> 1, 4 -> 3) aus; jeder
 * andere Status geht an FUN_0011FAA0, das fuer alle Schreibbefehle (darunter 0x104B, 0x304B, 0x1045, nicht 0x104A)
 * FUN_001194F0(2) ruft: Kampagnenverbindung beendet, "The Campaign mode cannot be played at this point.". Den
 * Fehlerzweig von FUN_0005B920 (Zustand 5: Pilot nicht uebernehmen, +0xDB24 = 2 "Trade failed"; Zustand 9: +0xDB24 = 3,
 * VT-Liste neu laden) erreicht das Original so nie, ohne die Sitzung zu verlieren.
 *
 * Hier: beide Aufrufe ueber Thunks. Meldet der Kampagnenserver Status 1 (sbcampaign command::TRADE_REFUSED: Handel
 * inhaltlich abgelehnt, nichts gebucht) auf genau diese Anfrage, waehrend das Spiel ueber den Server handelt (dieselbe
 * Bedingung wie FUN_0005B920: [[0x361708]+4] == 0; [0x72799C] ist im Chatraum nicht 0, Lauf E1b), gibt der Thunk -1 zurueck, ohne das
 * Original (und damit FUN_0011FAA0) zu rufen; das Spiel nimmt seinen eigenen Fehlerzweig und bleibt im Raum bzw.
 * Debriefing. Alles andere (0, 4, andere Fehler, andere Modi) laeuft unveraendert ueber das Original. Originalbytes nur
 * als Laenge + SHA-256 (W885 LOC-XBE-CLEAN).
 *
 * W941 M2 (ganz oder gar nicht): Der Server haelt den Pilotteil eines Handels mit VT-Teil zurueck und bucht ihn erst
 * zusammen mit TradeVT. Das Spiel uebernimmt den Pilotteil aber schon nach TradeUserInfo Status 0 (Zustand 5:
 * FUN_00109A30(1) direkt nach der Antwort). Darum sichert der Thunk bei Status 0 den Piloten [0x72702C] (0x718 Byte)
 * vor der Uebernahme und schreibt ihn zurueck, wenn der Server danach den VT-Teil mit Status 1 ablehnt: Der Pilot im
 * Spiel entspricht dann wieder dem gespeicherten Stand des Servers (Items/Versorgungspunkte nicht verloren, nichts
 * erhalten); die VT-Liste laedt das Spiel danach ohnehin neu (Zustand 10/11).
 *
 * W935 Nachtrag 2 (VT-Liste > 60): Das Spiel schreibt VT-Listen vom Server ohne Grenze. FUN_0011FBA0 (Anzahl u16 im
 * Empfangspuffer 0x723C88 + Versatz, dann je 6 Byte Typ/Seriennummer) entpackt in Puffer der Aufrufer fuer 60
 * Eintraege (FUN_001204B0, FUN_00120550, FUN_001206A0, FUN_001207B0, FUN_00120900) bzw. 1 (FUN_00120950); die siebte
 * Aufrufstelle (FUN_00120870, 0x12088B) uebergibt nur Nullzeiger und ueberspringt die Liste. FUN_000E5840 schreibt die
 * Liste danach in die 60 VT-Plaetze des Piloten (+0x3C), dahinter liegen ab +0x21C die Item-Zaehler. Die Anmeldung
 * FUN_00121C40 entpackt Pilot (Laenge u16, Puffer 0x718) und VT-Liste (eigene Schleife, 60) aus zwei Puffern
 * ([0x27DD2C], [0x27DD28]). Ein Server mit mehr Eintraegen ueberschriebe Stack bzw. Pilot. Hier: Thunks an genau diesen
 * Aufrufen kuerzen die Anzahl im Empfangspuffer vor dem Original auf die Plaetze (Rest verworfen, Log mit Anzahl); die
 * Antwortfunktionen lesen nach der Liste nichts mehr (Versatz lokal). Ein ehrlicher Server schickt nie mehr (sbcampaign
 * hangar::VT_SLOTS), dann laeuft alles unveraendert.
 *
 * W935 Nachtrag 4 (Ansage des VT-Teils): Der Server kann einen VT-Teil im Piloten nicht immer sehen (gleiche Kennung
 * abgegeben und "erhalten", Partner versteckt den empfangenen VT; volle VT-Liste). Darum ruft FUN_0005B920 den Aufbau
 * von TradeUserInfo (FUN_00120A90, Aufruf 0x5BE3D in Zustand 4) ueber einen Thunk: nach dem Original haengt er an den
 * Rahmen im Sendepuffer (0x725088, gesendet mit Laenge + 4) die Ansage (loc_trade.h, ltr_announce_append), ob unter den
 * Handelsobjekten einer Seite VTs sind - genau die Bedingung, unter der das Spiel danach TradeVT sendet. Der Server
 * lehnt ohne Ansage oder bei widerspruechlichen Ansagen ab (Status 1) und haelt den Pilotteil bei angesagtem VT-Teil
 * bis TradeVT zurueck. Die drei Stellen (Aufbau, beide Antworten) werden nur gemeinsam umgeleitet. */
#include <windows.h>
#include <stdint.h>
#include <string.h>

#include "loc_trade.h"
#include "sb_sha256.h"
#include "hlog.h"

typedef uint32_t u32;

#define LTR_VA_UI_CALL 0x5BE8Au /* call FUN_00120B80 (Antwort TradeUserInfo) in FUN_0005B920, Zustand 5 */
#define LTR_VA_VT_CALL 0x5C12Du /* call FUN_001206A0 (Antwort TradeVT) in FUN_0005B920, Zustand 9 */
#define LTR_FN_UI_ANSWER 0x120B80u
#define LTR_FN_VT_ANSWER 0x1206A0u
#define LTR_PSESS 0x361708u  /* Zeiger auf den Sitzungsblock; [+4] == 0: Handel ueber den Kampagnenserver (FUN_0005B920) */
#define LTR_REQ_LO 0x72508Au /* Sendepuffer: Anfragecode u16 little-endian (0x4B 0x10 = 0x104B; FUN_0011FA20 liest */
#define LTR_REQ_HI 0x72508Bu /* ihn als 0x4B10) */
#define LTR_STATUS 0x723C8Cu /* Empfangspuffer: Statusbyte der Antwort */
#define LTR_PPILOT 0x72702Cu /* Zeiger auf den Piloten im Spiel (FUN_001099A0/FUN_00109A30, 0x718 Byte) */
#define LTR_PILOT_LEN 0x718u
#define LTR_VA_UI_BUILD_CALL 0x5BE3Du /* call FUN_00120A90 (Aufbau TradeUserInfo) in FUN_0005B920, Zustand 4 */
#define LTR_FN_UI_BUILD 0x120A90u
#define LTR_SENDBUF 0x725088u

/* W935 Nachtrag 2: Listen-Entpacker (Aufrufstellen: k_ltr_unpack_sites in loc_trade.h). */
#define LTR_FN_UNPACK 0x11FBA0u /* FUN_0011FBA0(u16 *anzahl, u16 *typen, u32 *serien, int *versatz), cdecl */
#define LTR_RXBUF 0x723C88u     /* Empfangspuffer der Antworten (Status bei +4) */
#define LTR_FN_SIGNIN 0x121C40u /* FUN_00121C40 (Anmeldung: Pilot + VT-Liste), cdecl, 7 Argumente */
#define LTR_VA_SIGNIN_CALL 0x10FF3Bu /* in FUN_0010FEA0 */
#define LTR_PP_SIGNIN_VT 0x27DD28u   /* Zeiger auf den Puffer der VT-Liste: Anzahl u16 bei +5, Eintraege ab +7 */
#define LTR_PP_SIGNIN_PILOT 0x27DD2Cu /* Zeiger auf den Puffer des Piloten: Laenge u16 bei +0x16, Daten ab +0x18 */

typedef void(__cdecl *ltr_unpack_t)(void *count, void *types, void *serials, int *off);
typedef int(__cdecl *ltr_signin_t)(void *a, void *b, void *c, void *d, void *e, void *f, void *g);


/* Anzahl u16 little-endian an p auf cap kuerzen; 1 = gekuerzt. Nur Anzahlen, nie Inhalte im Log. */
static int ltr_cap_u16(uint8_t *p, unsigned cap, const char *what)
{
    unsigned n = (unsigned)p[0] | ((unsigned)p[1] << 8);
    unsigned keep = ltr_list_keep(n, cap);
    if (keep == n) return 0;
    p[0] = (uint8_t)(keep & 0xFFu);
    p[1] = (uint8_t)(keep >> 8);
    HLOG_W("LOCTRADE: %s vom Kampagnenserver mit %u Eintraegen, %u Plaetze - Rest verworfen", what, n, cap);
    return 1;
}

static void ltr_unpack_capped(void *count, void *types, void *serials, int *off, unsigned cap)
{
    if (off) ltr_cap_u16((uint8_t *)(uintptr_t)(LTR_RXBUF + (u32)*off), cap, "VT-Liste");
    ((ltr_unpack_t)(uintptr_t)LTR_FN_UNPACK)(count, types, serials, off);
}

static void __cdecl ltr_unpack_60(void *count, void *types, void *serials, int *off)
{
    ltr_unpack_capped(count, types, serials, off, LTR_VT_SLOTS);
}

static void __cdecl ltr_unpack_1(void *count, void *types, void *serials, int *off)
{
    ltr_unpack_capped(count, types, serials, off, 1u);
}

static int __cdecl ltr_signin(void *a, void *b, void *c, void *d, void *e, void *f, void *g)
{
    uint32_t vt = *(const uint32_t *)(uintptr_t)LTR_PP_SIGNIN_VT;
    uint32_t pilot = *(const uint32_t *)(uintptr_t)LTR_PP_SIGNIN_PILOT;
    if (vt) ltr_cap_u16((uint8_t *)(uintptr_t)(vt + 5u), LTR_VT_SLOTS, "VT-Liste der Anmeldung");
    if (pilot) ltr_cap_u16((uint8_t *)(uintptr_t)(pilot + 0x16u), LTR_PILOT_BYTES, "Pilot der Anmeldung (Byte)");
    return ((ltr_signin_t)(uintptr_t)LTR_FN_SIGNIN)(a, b, c, d, e, f, g);
}

/* W941: Pilot vor der Uebernahme des Handels (nur Speicher, nie geloggt). */
static uint8_t s_pilot_before[LTR_PILOT_LEN];
static int s_pilot_saved;

typedef int(__cdecl *ltr_ui_answer_t)(void *delay_out);
typedef int(__cdecl *ltr_vt_answer_t)(void *a, void *b, void *c);

static unsigned ltr_mode(void)
{
    uint32_t sess = *(const uint32_t *)(uintptr_t)LTR_PSESS;
    return sess ? *(const uint8_t *)(uintptr_t)(sess + 4) : 0xFFu;
}

static int ltr_refused(unsigned req_expected, const char *what)
{
    unsigned mode = ltr_mode();
    unsigned req = *(const uint8_t *)(uintptr_t)LTR_REQ_LO | ((unsigned)*(const uint8_t *)(uintptr_t)LTR_REQ_HI << 8);
    unsigned status = *(const uint8_t *)(uintptr_t)LTR_STATUS;
    /* Nur Statuscodes, keine Inhalte (Pilot-/VT-Daten werden nie geloggt). */
    HLOG_I("LOCTRADE: Antwort %s (Anfrage 0x%04X) Status %u, Handel %s", what, req, status,
           mode == 0 ? "ueber den Kampagnenserver" : "ohne Server");
    return ltr_is_refusal(mode, req_expected, req, status);
}

typedef void(__cdecl *ltr_ui_build_t)(void *ident, uint32_t token, uint32_t len, void *pilot);

/* W935 Nachtrag 4: TradeUserInfo wie das Original aufbauen, dann die Ansage des VT-Teils anhaengen (nur Handel ueber
 * den Kampagnenserver). Log nur ja/nein und Laenge, keine Inhalte. */
static void __cdecl ltr_ui_build(void *ident, uint32_t token, uint32_t len, void *pilot)
{
    uint32_t sess;
    int vt;
    unsigned n;
    ((ltr_ui_build_t)(uintptr_t)LTR_FN_UI_BUILD)(ident, token, len, pilot);
    if (ltr_mode() != 0u) return;
    sess = *(const uint32_t *)(uintptr_t)LTR_PSESS;
    vt = ltr_trade_has_vt((const uint8_t *)(uintptr_t)sess);
    n = ltr_announce_append((uint8_t *)(uintptr_t)LTR_SENDBUF, LTR_SEND_CAP, vt);
    if (n)
        HLOG_I("LOCTRADE: TradeUserInfo mit Ansage VT-Teil %s (%u Byte Nutzdaten)", vt ? "ja" : "nein", n);
    else
        HLOG_W("LOCTRADE: TradeUserInfo ohne Ansage (Rahmen zu lang) - der Server lehnt den Handel ab");
}

static int __cdecl ltr_ui_answer(void *delay_out)
{
    int ret;
    s_pilot_saved = 0;
    if (ltr_refused(LTR_REQ_USERINFO, "TradeUserInfo")) {
        HLOG_I("LOCTRADE: Kampagnenserver lehnt den Handel ab (TradeUserInfo Status %u) - nichts gebucht, Sitzung bleibt",
               LTR_STATUS_REFUSED);
        return LTR_RET_FAILED;
    }
    ret = ((ltr_ui_answer_t)(uintptr_t)LTR_FN_UI_ANSWER)(delay_out);
    if (ltr_save_pilot(ltr_mode(), ret)) {
        uint32_t pilot = *(const uint32_t *)(uintptr_t)LTR_PPILOT;
        if (pilot) {
            memcpy(s_pilot_before, (const void *)(uintptr_t)pilot, LTR_PILOT_LEN);
            s_pilot_saved = 1;
        }
    }
    return ret;
}

static int __cdecl ltr_vt_answer(void *a, void *b, void *c)
{
    if (ltr_refused(LTR_REQ_VT, "TradeVT")) {
        uint32_t pilot = *(const uint32_t *)(uintptr_t)LTR_PPILOT;
        if (ltr_restore_pilot(s_pilot_saved, 1) && pilot) {
            memcpy((void *)(uintptr_t)pilot, s_pilot_before, LTR_PILOT_LEN);
            HLOG_I("LOCTRADE: VT-Teil abgelehnt - Pilot auf den Stand vor dem Handel zurueckgesetzt (Server bucht nichts)");
        }
        s_pilot_saved = 0;
        HLOG_I("LOCTRADE: Kampagnenserver lehnt den VT-Tausch ab (TradeVT Status %u) - VTs bleiben, Sitzung bleibt",
               LTR_STATUS_REFUSED);
        return LTR_RET_FAILED;
    }
    s_pilot_saved = 0;
    return ((ltr_vt_answer_t)(uintptr_t)LTR_FN_VT_ANSWER)(a, b, c);
}

static void ltr_call(u32 va, void *target)
{
    uint8_t *p = (uint8_t *)(uintptr_t)va;
    intptr_t rel = (uint8_t *)target - (p + 5);
    DWORD old;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE8;
    memcpy(p + 1, &rel, 4);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}

/* W935 Nachtrag 2: VT-Listen auf die Plaetze des Spiels begrenzen (unabhaengig von der Handelsweiche). */
static void ltr_vtlist_install(void)
{
    unsigned i, n = 0;
    for (i = 0; i < sizeof k_ltr_unpack_sites / sizeof k_ltr_unpack_sites[0]; i++) {
        if (!sb_sha256_eq_hex((const void *)(uintptr_t)k_ltr_unpack_sites[i].va, 5, k_ltr_unpack_sites[i].sha)) {
            HLOG_W("LOCBYTES LOCTRADE @0x%X (%s): Byte-Mismatch - VT-Liste dort ohne Grenze (Original)",
                   k_ltr_unpack_sites[i].va, k_ltr_unpack_sites[i].fn);
            continue;
        }
        ltr_call(k_ltr_unpack_sites[i].va, k_ltr_unpack_sites[i].cap == 1u ? (void *)ltr_unpack_1 : (void *)ltr_unpack_60);
        n++;
    }
    if (sb_sha256_eq_hex((const void *)(uintptr_t)LTR_VA_SIGNIN_CALL, 5,
                         "9dd53e97a5444a9c82666403bdce1ee42ffab7e89542e40cd092c822d287d920")) {
        ltr_call(LTR_VA_SIGNIN_CALL, (void *)ltr_signin);
        n++;
    } else {
        HLOG_W("LOCBYTES LOCTRADE @0x%X (FUN_00121C40): Byte-Mismatch - Anmeldung ohne Grenze (Original)",
               LTR_VA_SIGNIN_CALL);
    }
    HLOG_I("LOCTRADE: VT-Listen der Kampagnenantworten auf %u Plaetze begrenzt (%u von %u Stellen)", LTR_VT_SLOTS, n,
           LTR_UNPACK_SITES + 1u);
}

void loc_trade_install(void)
{
    ltr_vtlist_install();
    if (!sb_sha256_eq_hex((const void *)(uintptr_t)LTR_VA_UI_BUILD_CALL, 5,
                          "5ca3d6e2a83f8e2f308815786b960d7f949c5842d40827423bef7b9680490bea") ||
        !sb_sha256_eq_hex((const void *)(uintptr_t)LTR_VA_UI_CALL, 5,
                          "6909519036c93d96cf1974601baefc53732ab9737c773ca32e5e24676e1e3bef") ||
        !sb_sha256_eq_hex((const void *)(uintptr_t)LTR_VA_VT_CALL, 5,
                          "a5114f546b1fa9397caf52979ec34d0e79be1385a5894d5e7aadbebea60e9d10")) {
        HLOG_W("LOCBYTES LOCTRADE @0x%X/0x%X/0x%X: Byte-Mismatch - Handel ohne Ansage, Ablehnung beendet die Sitzung "
               "(Original)", LTR_VA_UI_BUILD_CALL, LTR_VA_UI_CALL, LTR_VA_VT_CALL);
        return;
    }
    ltr_call(LTR_VA_UI_BUILD_CALL, (void *)ltr_ui_build);
    ltr_call(LTR_VA_UI_CALL, (void *)ltr_ui_answer);
    ltr_call(LTR_VA_VT_CALL, (void *)ltr_vt_answer);
    HLOG_I("LOCTRADE: TradeUserInfo @0x%X mit Ansage des VT-Teils, Handelsantworten @0x%X/0x%X umgeleitet (Status %u = "
           "abgelehnt, Sitzung bleibt)", LTR_VA_UI_BUILD_CALL, LTR_VA_UI_CALL, LTR_VA_VT_CALL, LTR_STATUS_REFUSED);
}
