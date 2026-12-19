/* loc_items.c - W924 CAMP-ITEM-DROPS (K22, GitHub #269): Item-Drops der LoC-Kampagne beobachten (Block 1: Beleg).
 *
 * Ablauf im Spiel (B, Ghidra, docs/loc/LOC_CAMPAIGN.md "Item-Drops (W924)"):
 *   FUN_000F3C00 (Abrechnung nach dem Gefecht) ruft bei 0xF3C0C FUN_000F2750 (Drop-Wurf): nur Modus 0 (Kampagne,
 *   [[0x278850]+0x14] = [0x72799C]) und Ergebniscode [[0x278BB0]+0xC] 0/1 (Sieg); srand([0x2F7084]), ein rand() & 0xFF
 *   <= 8 (9/256); Pool = ODER der Stufenmasken 0x286350[0 .. Zug-1] (Zug = [0x727A88]); je Platz der eigenen Seite
 *   (Missionsdatensatz 0x5BFE88 + i*0x718, +0x24 = Pilot+0x24) ein gewichtetes Item nach [res+0x15C+2i], Flag [res+0x158].
 *   FUN_000FFAF0 (auf den Piloten buchen) ruft bei 0xFFAFF FUN_000FEDC0: nur der eigene Platz [0x3071B0] bekommt sein
 *   Item: Pilot+0x21C+Item += 1 (hoechstens 99). Verbrauch nach dem Gefecht FUN_00127460 (ausgeruestet +0x2BC/+0x2BE).
 *
 * Hier: beide Aufrufe ueber Thunks, die das Original rufen und eine Zeile LOCITEM schreiben. Zwei Schutzfaelle, die im
 * Original Speicher verderben bzw. abstuerzen wuerden: Zug 0 (Pool leer -> rand() % 0) und Flag gesetzt, aber eigener
 * Eintrag leer (0xFFFF -> Pilot+0x21B). Beides kommt mit unserem Server nicht vor (Zug 1..8); dann ohne Wurf bzw. ohne
 * Gutschrift, mit Warnung.
 * W924 Block 3 (I4): in der Kampagne entscheidet der Kampagnenserver (item_roll, loc_campbots.c; seit Nachtrag 5 / Review
 * W932 M1 erst am Missionsende, Flag [0x3068E0], ~4 s vor dieser Abrechnung; laeuft die Anfrage noch, wartet die Abrechnung
 * hoechstens LCE_ITEM_WAIT_MS):
 * nach dem Wurf des Originals werden Flag und Eintraege ersetzt - bei Server-Treffer und eigenem Sieg (Code 0/1) genau das
 * Server-Item auf dem eigenen Platz, sonst nichts. Ohne Serverentscheid (kein Kanal, Server ohne Item-Drops, keine Antwort)
 * kein Drop: der Server erkennte ihn nicht an und nahme ihn beim Speichern zurueck.
 * TEST loc_test_item_drop=1: der Vergleich "rand() & 0xFF <= 8" (0xF27C7, 3 Byte) prueft gegen 0xFFFFFFFF, der Wurf
 * gelingt immer - nur ohne Serverentscheid (alter Beleg I3). Nur Testlaeufe, Standard 0. Originalbytes nur als Laenge +
 * SHA-256 (W885 LOC-XBE-CLEAN). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_items.h"
#include "loc_campext.h"
#include "loc_campbots.h"
#include "sb_sha256.h"
#include "hcfg.h"
#include "hlog.h"
#include "notify.h"
#include "sb_lang.h"

typedef uint32_t u32;

#define LIT_VA_ROLL_CALL 0xF3C0Cu   /* call FUN_000F2750 in FUN_000F3C00 */
#define LIT_VA_CREDIT_CALL 0xFFAFFu /* call FUN_000FEDC0 in FUN_000FFAF0 */
#define LIT_VA_ROLL_CMP 0xF27C7u    /* cmp esi, imm8 (Drop-Schwelle) in FUN_000F2750 */
#define LIT_FN_ROLL 0xF2750u
#define LIT_FN_CREDIT 0xFEDC0u
#define LIT_PRES 0x278BB0u   /* Zeiger auf den Abrechnungsblock */
#define LIT_MODE 0x72799Cu   /* u8 Modus der Sitzung: 0 Kampagne, 1 Live Free Mission, 2 System Link */
#define LIT_ZUG 0x727A88u    /* u16 Zug der laufenden Runde (Kampagnenstatus vom Server) */
#define LIT_SLOT 0x3071B0u   /* int eigener Platz 0..9 */
#define LIT_PPILOT 0x72702Cu /* Zeiger auf den aktiven Piloten (0x718 Byte) */
#define LIT_N_ITEMS 30
#define LIT_N_SLOTS 10

typedef int(__cdecl *lit_roll_t)(void);
typedef void(__cdecl *lit_credit_t)(void);

static uint8_t *lit_res(void) { return (uint8_t *)(uintptr_t) * (const u32 *)(uintptr_t)LIT_PRES; }
static uint8_t *lit_pilot(void) { return (uint8_t *)(uintptr_t) * (const u32 *)(uintptr_t)LIT_PPILOT; }
static unsigned lit_mode(void) { return *(const uint8_t *)(uintptr_t)LIT_MODE; }
static unsigned lit_zug(void) { return *(const uint16_t *)(uintptr_t)LIT_ZUG; }
static int lit_slot(void) { return *(const int *)(uintptr_t)LIT_SLOT; }

/* ersetzt call FUN_000F2750 bei 0xF3C0C */
static int __cdecl lit_roll(void)
{
    uint8_t *res = lit_res();
    uint8_t *pil = lit_pilot();
    char row[160];
    size_t n = 0;
    int r, i, code;
    if (lit_mode() != 0) return ((lit_roll_t)(uintptr_t)LIT_FN_ROLL)(); /* Free/System Link: Original kehrt sofort um */
    code = *(const int *)(res + 0xC);
    if (lit_zug() == 0) { /* Pool leer: das Original teilte durch 0 (nur wenn der Wurf gelingt) */
        HLOG_W("LOCITEM: Zug 0 - Drop-Wurf ausgelassen (Ergebniscode %d)", code);
        return -1; /* FUN_000F2610 hat Flag und Eintraege schon geleert */
    }
    if (pil) { /* W924 I3: eigener Bestand vor der Abrechnung (Beleg: Drops ueberstehen Speichern + Neuladen) */
        char st[160];
        size_t m = 0;
        for (i = 0; i < LIT_N_ITEMS; i++)
            if (pil[0x21C + i] && m + 12 < sizeof st) m += (size_t)_snprintf_s(st + m, sizeof st - m, _TRUNCATE, " %d=%u", i, pil[0x21C + i]);
        st[m] = 0;
        HLOG_I("LOCITEM: Bestand vor der Abrechnung:%s", m ? st : " keine Items");
    }
    r = ((lit_roll_t)(uintptr_t)LIT_FN_ROLL)();
    {   /* W924 I4: der Server entscheidet (sonst kein Drop; TEST-Schalter nur ohne Serverentscheid) */
        uint32_t waited = 0;
        int sit = -1, tier = 0, dec = loc_campbots_item_wait(LCE_ITEM_WAIT_MS, &sit, &tier, &waited), slot = lit_slot();
        if (waited) HLOG_I("LOCITEM: Abrechnung wartete %u ms auf den Serverentscheid (%s)", (unsigned)waited, dec < 0 ? "keiner" : "da");
        if (dec >= 0 || !g_cfg.loc_test_item_drop) {
            int own = lce_item_own(dec, sit, code);
            *(u32 *)(res + 0x158) = 0;
            for (i = 0; i < LIT_N_SLOTS; i++) *(uint16_t *)(res + 0x15C + 2 * i) = 0xFFFFu;
            if (own >= 0 && slot >= 0 && slot < LIT_N_SLOTS) {
                *(u32 *)(res + 0x158) = 1;
                *(uint16_t *)(res + 0x15C + 2 * slot) = (uint16_t)own;
            }
            HLOG_I("LOCITEM: Serverentscheid %s%s", dec < 0 ? "keiner - kein Drop" : dec == 0 ? "kein Treffer" : "Treffer",
                   dec == 1 ? (own >= 0 ? " - eigener Sieg, Item wird gebucht" : " - kein Sieg, nichts gebucht") : "");
        }
    }
    row[0] = 0;
    if (*(const u32 *)(res + 0x158) != 0) {
        for (i = 0; i < LIT_N_SLOTS; i++) {
            uint16_t it = *(const uint16_t *)(res + 0x15C + 2 * i);
            if (it != 0xFFFFu && n + 16 < sizeof row) n += (size_t)_snprintf_s(row + n, sizeof row - n, _TRUNCATE, " P%d=%u", i, it);
        }
    }
    HLOG_I("LOCITEM: Abrechnung Kampagne Zug %u, Ergebniscode %d, Platz %d, Seite %u, Drop %s%s%s (eigen %d)", lit_zug(),
           code, lit_slot(), pil ? pil[0x24] : 0xFFu, *(const u32 *)(res + 0x158) ? "ja" : "nein", n ? ", Items" : "", row,
           r);
    return r;
}

/* W924 I8: Drop-Meldung (W787 notify, Texte loc.item_drop_t/_d EN/DE) nach der Gutschrift; Log nur Index und Bestand */
static void lit_note(int it, unsigned held)
{
    wchar_t ft[260], fd[260], t1[200], t2[400];
    if (sb_lang_w("loc.item_drop_t", ft, 260) != 0) return;
    if (sb_lang_w("loc.item_drop_d", fd, 260) != 0) fd[0] = 0;
    if (!lce_item_note(it, (int)held, ft, fd, t1, 200, t2, 400)) return;
    notify_post(NF_INFO, "camp.item", t1, t2, 9000u, NF_F_GOOD);
    HLOG_I("LOCITEM: Meldung Item %d (Bestand %u)", it, held);
}

/* ersetzt call FUN_000FEDC0 bei 0xFFAFF */
static void __cdecl lit_credit(void)
{
    uint8_t *res = lit_res();
    uint8_t *pil = lit_pilot();
    int slot = lit_slot(), it;
    unsigned before;
    if (*(const u32 *)(res + 0x158) == 0) {
        ((lit_credit_t)(uintptr_t)LIT_FN_CREDIT)(); /* kein Drop: Original tut nichts */
        return;
    }
    it = (slot >= 0 && slot < LIT_N_SLOTS) ? (int)*(const int16_t *)(res + 0x15C + 2 * slot) : -1;
    if (it < 0 || it >= LIT_N_ITEMS || !pil) { /* Original schriebe nach Pilot+0x21C+it (it = -1: +0x21B, Garage) */
        HLOG_W("LOCITEM: Gutschrift ausgelassen - eigener Eintrag leer (Platz %d, Item %d, Modus %u)", slot, it, lit_mode());
        return;
    }
    before = pil[0x21C + it];
    ((lit_credit_t)(uintptr_t)LIT_FN_CREDIT)();
    HLOG_I("LOCITEM: Gutschrift Platz %d Item %d: Bestand %u -> %u (Modus %u)", slot, it, before, pil[0x21C + it],
           lit_mode());
    if (pil[0x21C + it] > before) lit_note(it, pil[0x21C + it]);
}

static void lit_call(u32 va, void *target)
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

void loc_items_install(void)
{
    if (!sb_sha256_eq_hex((const void *)(uintptr_t)LIT_VA_ROLL_CALL, 5,
                          "566d4ab51852e68846f3d34672aea54d40c080cd6c53ab4c50cf8b7351ef714c") ||
        !sb_sha256_eq_hex((const void *)(uintptr_t)LIT_VA_CREDIT_CALL, 5,
                          "424968b8c95c6537adf62284ef16ea960413768474f52fc2e319cae9be8c66fc")) {
        HLOG_W("LOCBYTES LOCITEM @0x%X/0x%X: Byte-Mismatch - Item-Protokoll aus", LIT_VA_ROLL_CALL, LIT_VA_CREDIT_CALL);
        return;
    }
    lit_call(LIT_VA_ROLL_CALL, (void *)lit_roll);
    lit_call(LIT_VA_CREDIT_CALL, (void *)lit_credit);
    HLOG_I("LOCITEM: Drop-Wurf @0x%X und Gutschrift @0x%X protokolliert", LIT_VA_ROLL_CALL, LIT_VA_CREDIT_CALL);
    if (g_cfg.loc_test_item_drop) { /* TEST: Wurf gelingt immer (nur Testlaeufe) */
        uint8_t *p = (uint8_t *)(uintptr_t)LIT_VA_ROLL_CMP;
        DWORD old;
        if (!sb_sha256_eq_hex(p, 3, "e5c5226d41c4e1fb0417e94477f85f5a723d54fb28b8c3f3a949568ceac9cea1")) {
            HLOG_W("LOCBYTES LOCITEM-TEST @0x%X: Byte-Mismatch - Drop nicht erzwungen", LIT_VA_ROLL_CMP);
            return;
        }
        VirtualProtect(p, 3, PAGE_EXECUTE_READWRITE, &old);
        p[2] = 0xFF; /* Vergleichswert imm8 -> 0xFFFFFFFF (vorzeichenerweitert), jbe immer */
        VirtualProtect(p, 3, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 3);
        HLOG_W("LOCITEM: TEST loc_test_item_drop=1 - Drop-Wurf gelingt immer (nur Testlaeufe)");
    }
}
