/* loc_commteam.c - W760 LOC-VTSEL-DROP (GitHub #239): COMM-Anruf und Live-Cam nur im eigenen Team und nur zu Piloten, die
 * im Match sind (LOC_BOOT §125, Regel in loc_commteam_rule.h).
 *
 * Hook: der einzige Aufruf von FUN_000708B0 (Teamkanaele aus der Lobby-Seitentabelle) in FUN_000C3100 (Missionsstart,
 * nach dem Anlegen der VTs; Tail-Sprung jmp @0xC3200, kehrt direkt zum Aufrufer zurueck) geht auf lct_hook: Original aufrufen, dann die Kanaltabelle 0x38FCD0 mit Maske und VT-Team
 * abgleichen. Eine Logzeile je Missionsstart (Seitentabelle, Maske, VT-Teams, entfernte Eintraege; keine Namen/Eingaben).
 * loc_comm_team_guard=0: nur die Logzeile, Tabelle wie im Original (Vorher-Lauf). */
#include "loc_commteam.h"
#include "loc_commteam_rule.h"
#include "loc_bot.h"
#include "hcfg.h"
#include "hlog.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define LCT_VA_START 0xC3100u   /* FUN_000C3100 Missionsstart (VTs anlegen, dann Teamkanaele) */
#define LCT_VA_START_LEN 261u
#define LCT_VA_CHAN_FN 0x708B0u /* FUN_000708B0 Teamkanaele */
#define LCT_CHAN 0x38FCD0u      /* int32 [10][5] */
#define LCT_SIDE_PTR 0x37A4E4u  /* *: Lobby-Seitentabelle, 4 B je Platz, Byte 0 = Seite (3 = frei) */
#define LCT_MASK 0x306830u      /* Teilnehmermaske der Mission */
#define LCT_NPL 0x3071A0u       /* Spielerzahl (hoechster Platz + 1) */
#define LCT_ME 0x3071B0u        /* eigener Platz */
#define LCT_VT_TEAM 0x5C515Cu   /* u16 je VT, Abstand 0xAE8 */
#define LCT_VTS 0xAE8u

typedef void(__cdecl *lct_fn0)(void);
static volatile LONG s_lct_notes;

static void __cdecl lct_hook(void)
{
    ((lct_fn0)(uintptr_t)LCT_VA_CHAN_FN)();
    __try {
        int32_t *chan = (int32_t *)(uintptr_t)LCT_CHAN;
        const uint8_t *side = *(const uint8_t *const *)(uintptr_t)LCT_SIDE_PTR;
        uint32_t mask = *(volatile const uint32_t *)(uintptr_t)LCT_MASK;
        int n = (int)*(volatile const uint32_t *)(uintptr_t)LCT_NPL;
        int me = (int)*(volatile const uint32_t *)(uintptr_t)LCT_ME;
        uint16_t team[LCT_SLOTS];
        int32_t work[LCT_SLOTS * LCT_CH];
        char buf[512];
        int i, k, o, removed;
        if (n < 0) n = 0;
        if (n > LCT_SLOTS) n = LCT_SLOTS;
        for (i = 0; i < LCT_SLOTS; i++)
            team[i] = *(volatile const uint16_t *)(uintptr_t)(LCT_VT_TEAM + (uint32_t)i * LCT_VTS);
        memcpy(work, chan, sizeof work);
        removed = lct_filter(work, n, mask, team);
        if (g_cfg.loc_comm_team_guard && removed) memcpy(chan, work, sizeof work);
        if (InterlockedIncrement(&s_lct_notes) > 64) return;
        o = sprintf_s(buf, sizeof buf, "n=%d maske=0x%X ich=%d", n, mask, me);
        for (i = 0; i < n && o > 0 && o < (int)sizeof buf - 48; i++) {
            o += sprintf_s(buf + o, sizeof buf - o, " p%d:%s seite=%d team=%u%s", i, ((mask >> i) & 1u) ? "an" : "aus",
                           side ? (int)side[i * 4] : -1, (unsigned)team[i], loc_bot_slot_is((uint32_t)i) ? " bot" : "");
        }
        if (me >= 0 && me < LCT_SLOTS && o > 0 && o < (int)sizeof buf - 40) {
            o += sprintf_s(buf + o, sizeof buf - o, " kanaele[ich]=");
            for (k = 0; k < LCT_CH && o > 0 && o < (int)sizeof buf - 8; k++)
                o += sprintf_s(buf + o, sizeof buf - o, "%s%d", k ? "," : "", (int)chan[me * LCT_CH + k]);
        }
        HLOG_I("LOCCOMMTEAM: Missionsstart %s - %d Eintrag/Eintraege ueber Teamgrenze oder ausser Match%s", buf, removed,
               removed ? (g_cfg.loc_comm_team_guard ? " entfernt" : " (loc_comm_team_guard=0: bleiben)") : "");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        HLOG_W("LOCCOMMTEAM: Kanaltabelle nicht lesbar - Original bleibt");
    }
}

void loc_commteam_install(void)
{
    const unsigned char *p = (const unsigned char *)(uintptr_t)LCT_VA_START;
    unsigned i, site = 0, hits = 0;
    __try {
        for (i = 0; i + 5 <= LCT_VA_START_LEN; i++) {
            int rel;
            if (p[i] != 0xE8 && p[i] != 0xE9) continue; /* Tail-Sprung: jmp FUN_000708B0 @0xC3200 (E9) */
            memcpy(&rel, p + i + 1, 4);
            if (LCT_VA_START + i + 5u + (unsigned)rel == LCT_VA_CHAN_FN) {
                site = LCT_VA_START + i;
                hits++;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        hits = 0;
    }
    if (hits != 1) {
        HLOG_W("LOCBYTES LOCCOMMTEAM: Aufruf der Teamkanaele nicht eindeutig (%u Treffer) - Original bleibt", hits);
        return;
    }
    {
        unsigned char *q = (unsigned char *)(uintptr_t)site;
        int rel = (int)((unsigned)(uintptr_t)lct_hook - (site + 5u));
        DWORD old;
        VirtualProtect(q, 5, PAGE_EXECUTE_READWRITE, &old);
        memcpy(q + 1, &rel, 4);
        VirtualProtect(q, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), q, 5);
    }
    HLOG_I("LOCCOMMTEAM: Teamkanaele mit Maske/VT-Team abgeglichen (@0x%X, loc_comm_team_guard=%d)", site,
           g_cfg.loc_comm_team_guard);
}
