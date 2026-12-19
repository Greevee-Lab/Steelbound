/* loc_gnd.c - W854 ISSUE-252: Einsink-Wirkung FUN_00014640 von Line of Contact (Absturz game+000146d0, c0000005 Lesen).
 *
 * Ursache (Regeln und Belege: loc_gnd_rule.h, docs/BERICHT_M2.md W854): Wird ein Kartenobjekt mit Modell 0x458 zerstoert
 * (Mission 7: 198 Stueck), laesst die Wirkungsroutine Typ 15 es einsinken und prueft je Tick fuer jeden aktiven Spieler,
 * ob dessen Bodenpolygon (VT+0x740) zu einem solchen Objekt gehoert: Objekttabelle [0x2F70AC] + Index * 0x60 + 2 ==
 * 0x458 - ohne Bereichspruefung. Steht ein VT auf Gelaende (Index 0x7FFF, der Normalfall), liest die Routine ~3 MB
 * hinter der Tabelle. Auf der Xbox ist das ein beliebiges
 * Wort im flachen RAM (praktisch nie 0x458), im Client liegt die Tabelle im Host-Speicher; ist dahinter nichts
 * angelegt, stuerzt das Spiel ab. Im Lockstep rechnen alle Clients denselben Zustand -> mehrere Spieler gleichzeitig.
 * Wie W277 (0xB6919, dasselbe Feld im Fahrzeug-Update); das Spiel prueft es an 0xB75CC selbst auf 0x7FFF.
 *
 * Behebung: Index in der Tabelle -> bitgleich wie bisher; sonst gilt die Pruefung als "nicht 0x458" (wie das Spiel an
 * 0xB75CC und auf der Xbox), ohne hinter die Tabelle zu lesen. Log LOCGND je (Spieler, Index), hoechstens 16 Zeilen.
 * Keine Ausnahme wird unterdrueckt.
 *
 * Schalter: loc_gnd_guard (FIX, Standard 1; 0 = Originalcode, nur Labor/Gegenprobe), loc_gnd_diag (DIAG: 1 = je Karte
 * Tabelle/Objekte mit Modell 0x458/Speicher hinter der Tabelle und jeder Wechsel des Bodenpolygons je Spieler (LOCGND-DIAG);
 * 2 = zusaetzlich TEST: ist der Speicher an Tabelle + 0x7FFF * 0x60 frei, wird er ohne Zugriff reserviert - die
 * Speicherlage der Nutzerabstuerze, damit die Gegenprobe (loc_gnd_guard=0) dort sicher abstuerzt). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_gnd.h"
#include "loc_gnd_rule.h"
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;

#define LG_TABLE 0x2F70ACu   /* Objekttabelle (Zeiger) */
#define LG_COUNT 0x30675Cu   /* Eintraege der Objekttabelle */
#define LG_PLAYERS 0x3071A0u /* Anzahl Spielerplaetze */
#define LG_MASK 0x306830u    /* aktive Spieler (Bit je Platz) */
#define LG_SLOTS 16

static volatile LONG s_guard = 1, s_diag;
static volatile LONG s_out;

#define LOC_GND_NOTE_MAX 16
static struct { int slot, idx; } s_note[LOC_GND_NOTE_MAX];
static int s_note_n;
static CRITICAL_SECTION s_cs;

static u32 rd32(u32 va) { return *(volatile u32 *)(uintptr_t)va; }

/* Aus dem Stub (Spiel-Thread), nur mit Schutz: Index ausserhalb, nicht gelesen. */
static void __cdecl loc_gnd_note(int slot, const int16_t *field)
{
    int i, idx = *field;
    InterlockedIncrement(&s_out);
    EnterCriticalSection(&s_cs);
    for (i = 0; i < s_note_n; i++)
        if (s_note[i].slot == slot && s_note[i].idx == idx) break;
    if (i == s_note_n && s_note_n < LOC_GND_NOTE_MAX) {
        s_note[s_note_n].slot = slot;
        s_note[s_note_n].idx = idx;
        s_note_n++;
        HLOG_I("LOCGND: Spieler %d ohne Bodenpolygon in der Objekttabelle (Index %d, %u Eintraege) - Einsink-Pruefung "
               "0x146D0 gilt als 'nicht 0x458' wie 0xB75CC (W854)", slot, idx, rd32(LG_COUNT));
    }
    LeaveCriticalSection(&s_cs);
}

/* ---------------------------------------------------------------- DIAG */
static u32 s_d_table, s_d_count;
static int s_d_last[LG_SLOTS];
static int s_d_lines;
static u32 s_d_in, s_d_outn, s_d_458;

static const char *mem_state(DWORD st)
{
    return st == MEM_FREE ? "frei" : st == MEM_RESERVE ? "reserviert" : st == MEM_COMMIT ? "belegt" : "?";
}

static void diag_map(u32 table, u32 count)
{
    MEMORY_BASIC_INFORMATION mbi;
    u32 i, n458 = 0, behind = table + (u32)LOC_GND_NONE * LOC_GND_STRIDE + 2u;
    const char *st = "?";
    if (s_d_table)
        HLOG_I("LOCGND-DIAG: Karte Ende - Pruefungen in der Tabelle %u (davon 0x458 %u), ausserhalb %u", s_d_in, s_d_458,
               s_d_outn);
    s_d_table = table;
    s_d_count = count;
    s_d_in = s_d_outn = s_d_458 = 0;
    for (i = 0; i < LG_SLOTS; i++) s_d_last[i] = 0x10000; /* unbekannt */
    for (i = 0; table && i < count; i++)
        if (*(volatile uint16_t *)(uintptr_t)(table + i * LOC_GND_STRIDE + 2u) == LOC_GND_MODEL) n458++;
    memset(&mbi, 0, sizeof mbi);
    if (VirtualQuery((const void *)(uintptr_t)behind, &mbi, sizeof mbi)) st = mem_state(mbi.State);
    HLOG_I("LOCGND-DIAG: Karte Tabelle 0x%X (%u Eintraege, Ende 0x%X), Objekte mit Modell 0x458: %u, Plaetze %u, "
           "Maske 0x%X; Index 0x7FFF liest 0x%X: %s (Bereich 0x%X..0x%X, Schutz 0x%X)", table, count,
           table + count * LOC_GND_STRIDE, n458, rd32(LG_PLAYERS), rd32(LG_MASK), behind, st,
           (u32)(uintptr_t)mbi.BaseAddress, (u32)((uintptr_t)mbi.BaseAddress + mbi.RegionSize), mbi.Protect);
    if (s_diag >= 2 && mbi.State == MEM_FREE) { /* TEST: Speicherlage der Nutzerabstuerze */
        void *p = VirtualAlloc((void *)(uintptr_t)(behind & ~0xFFFFu), 0x10000, MEM_RESERVE, PAGE_NOACCESS);
        HLOG_I("LOCGND-DIAG: TEST Speicher hinter der Tabelle ohne Zugriff reserviert: %s (0x%X)", p ? "ja" : "nein",
               (u32)(uintptr_t)p);
    }
}

/* Aus dem Stub vor jeder Pruefung (Spiel-Thread), nur mit loc_gnd_diag. */
static void __cdecl loc_gnd_diag_rec(int slot, const int16_t *field)
{
    u32 table = rd32(LG_TABLE), count = rd32(LG_COUNT);
    int idx = *field, in = loc_gnd_in_table((int16_t)idx, count);
    EnterCriticalSection(&s_cs);
    if (table != s_d_table || count != s_d_count) diag_map(table, count);
    if (in) {
        s_d_in++;
        if (loc_gnd_is_458((const uint8_t *)(uintptr_t)table, count, (int16_t)idx)) s_d_458++;
    } else {
        s_d_outn++;
    }
    if (slot >= 0 && slot < LG_SLOTS && s_d_last[slot] != idx) {
        if (s_d_lines < 400) {
            s_d_lines++;
            HLOG_I("LOCGND-DIAG: Spieler %d Bodenpolygon %d -> %d (%s)", slot, s_d_last[slot], idx,
                   !in ? "ausserhalb der Tabelle"
                       : loc_gnd_is_458((const uint8_t *)(uintptr_t)table, count, (int16_t)idx) ? "Modell 0x458"
                                                                                               : "anderes Modell");
        }
        s_d_last[slot] = idx;
    }
    LeaveCriticalSection(&s_cs);
}

/* Sprung bei 0x146C1 (5 Byte ueber movsx eax,word [edx]; mov ebp,[0x2F70AC]; lea eax,[eax+eax*2]; shl eax,5 bis
 * 0x146CF, Bytevergleich 24 Byte bis 0x146D8). EDX = &VT[i]+0x740, ECX = Platz i. Index in der Tabelle (und Gegenprobe
 * loc_gnd_guard=0): dieselben Register wie das Original, weiter mit dem Vergleich des Spiels bei 0x146D0 (bitgleich;
 * ohne Schutz faellt die Zugriffsverletzung wie beim Nutzer an 0x146D0). Ausserhalb: weiter bei 0x146D9 (naechster
 * Platz, inc ecx setzt die Flags neu) = "nicht 0x458"; EBP wie im Original (Tabelle), bei 0x146F5 vom Stapel geholt. */
__declspec(naked) void loc_gnd_guard(void)
{
    __asm {
        cmp dword ptr [s_diag], 0
        je check
        pushad
        push edx
        push ecx
        call loc_gnd_diag_rec
        add esp, 8
        popad
    check:
        movsx eax, word ptr [edx]
        cmp eax, dword ptr ds:[0x30675C]
        jae outside
    orig:
        mov ebp, dword ptr ds:[0x2F70AC]
        lea eax, [eax + eax * 2]
        shl eax, 5
        push 0x146D0 /* Vergleich und Sprung im Spielcode (0x146D0 cmp, 0x146D7 je - unveraendert) */
        ret
    outside:
        cmp dword ptr [s_guard], 0
        je orig /* Gegenprobe (loc_gnd_guard=0): Originalcode liest hinter die Tabelle */
        pushad
        push edx
        push ecx
        call loc_gnd_note
        add esp, 8
        popad
        mov ebp, dword ptr ds:[0x2F70AC]
        push 0x146D9
        ret
    }
}

/* ---------------------------------------------------------------- DIAG/TEST je Tick (loc_bot.c, Spiel-Thread) */
#define LG_DAMAGE_FN 0xCF2A0u /* FUN_000CF2A0(Index, Schaden, Trefferinfo*, 0): Objektschaden, zerstoert -> Wirkung */
#define LG_VT 0x5C50D0u
#define LG_VT_STRIDE 0xAE8u
typedef void(__cdecl *lg_damage_fn)(int idx, int damage, u32 *hit, int a4);
static u32 s_t_table, s_t_count, s_t_tick0, s_t_last;
static int s_t_done, s_test;

static void tick_scan(u32 table, u32 count, u32 tick)
{
    u32 i, n458 = 0, n454 = 0, mask = rd32(LG_MASK), np = rd32(LG_PLAYERS);
    char vt[160];
    int o = 0;
    for (i = 0; i < count; i++) {
        u32 e = table + i * LOC_GND_STRIDE;
        uint16_t m = *(volatile uint16_t *)(uintptr_t)(e + 2u);
        if (m == 0x454) n454++;
        if (m != LOC_GND_MODEL) continue;
        if (++n458 <= 8)
            HLOG_I("LOCGND-DIAG: Objekt 0x458 Nr. %u bei (%.0f, %.0f, %.0f) Wert %d Flags 0x%X", i,
                   *(volatile float *)(uintptr_t)(e + 0xCu), *(volatile float *)(uintptr_t)(e + 0x10u),
                   *(volatile float *)(uintptr_t)(e + 0x14u), *(volatile int16_t *)(uintptr_t)e,
                   rd32(e + 0x2Cu));
    }
    for (i = 0; i < np && i < LG_SLOTS && o < (int)sizeof vt - 12; i++)
        if (mask & (1u << i))
            o += _snprintf_s(vt + o, sizeof vt - o, _TRUNCATE, " %u:%d", i,
                             *(volatile int16_t *)(uintptr_t)(LG_VT + i * LG_VT_STRIDE + 0x740u));
    vt[o] = 0;
    HLOG_I("LOCGND-DIAG: Missionsstart Tick %u: Tabelle %u Eintraege, Modell 0x458: %u, 0x454: %u; VT+0x740 je Platz:%s",
           tick, count, n458, n454, vt);
}

static void tick_destroy(u32 table, u32 count, u32 tick)
{
    u32 i, n = 0;
    for (i = 0; i < count; i++) {
        u32 e = table + i * LOC_GND_STRIDE, hit[10];
        if (*(volatile uint16_t *)(uintptr_t)(e + 2u) != LOC_GND_MODEL) continue;
        memset(hit, 0, sizeof hit);
        hit[0] = e;              /* wie die Aufrufer (z. B. 0xAD9C7): Objekt, Verursacher = VT (Platz 0, Zaehler +0x944), */
        hit[2] = LG_VT;          /* Art 0x30, Ort -1.0 = ohne */
        hit[3] = 0x30u;
        hit[5] = 0xBF800000u;
        ((lg_damage_fn)(uintptr_t)LG_DAMAGE_FN)((int)i, 0x7FFF, hit, 0);
        n++;
    }
    HLOG_I("LOCGND-DIAG: TEST Tick %u: %u Objekte mit Modell 0x458 zerstoert (FUN_000CF2A0, Schaden 0x7FFF, Verursacher Platz 0)", tick, n);
}

void loc_gnd_tick(uint32_t tick)
{
    u32 table, count;
    if (!s_diag && !s_test) return;
    if (tick == s_t_last) return;
    s_t_last = tick;
    table = rd32(LG_TABLE);
    count = rd32(LG_COUNT);
    if (!table || !count) return;
    if (table != s_t_table || count != s_t_count) {
        s_t_table = table;
        s_t_count = count;
        s_t_tick0 = tick;
        s_t_done = 0;
        tick_scan(table, count, tick);
    }
    if (s_test > 0 && !s_t_done && tick - s_t_tick0 >= (u32)s_test) {
        s_t_done = 1;
        tick_destroy(table, count, tick);
    }
}

int loc_gnd_init(void)
{
    s_test = g_cfg.loc_gnd_test;
    InitializeCriticalSection(&s_cs);
    s_guard = g_cfg.loc_gnd_guard ? 1 : 0;
    s_diag = g_cfg.loc_gnd_diag;
    if (!s_guard) HLOG_W("LOCGND: Schutz 0x146D0 aus (loc_gnd_guard=0, nur Labor/Gegenprobe)");
    return s_guard || s_diag;
}
