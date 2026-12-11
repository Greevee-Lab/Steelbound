/* loc_wsel.c - W752 LOC-CRASH-67C55: Waffenwahl der Ausruestung von Line of Contact.
 *
 * Ursache (Absturzbericht 0.9.0, Host nach > 60 min, Phase Lobby ~20 s nach BEGIN, av c0000005 lesend bei 0x67C55):
 * Ist in der Ausruestung (Szene 17; im Mehrspieler ARMS SELECTION nach VT SELECTION -> CUSTOM, ueber 0xF6DA0) ein
 * Slot geoeffnet, sucht FUN_00067B70 je Bild die aktuelle Slot-Waffe in einer gefilterten 20-Byte-Liste auf dem
 * Stapel - ohne Grenze. In 11 festen Slots von 9 VT-Typen liegt ab Werk eine Waffe, die der Filter herausnimmt (Regeln
 * und Belege: loc_wsel_rule.h, BERICHT_M2 "W752"): die Suche liest dann den Stapel aufwaerts (im Client nur ~380 Byte
 * bis zum Stapelende) und dahinter weiter bis zu einem zufaellig gleichen Byte (Xbox: Ergebnis bei festem Slot
 * unbenutzt) oder bis zum ersten nicht belegten Speicher (Client: Zugriffsverletzung, je nach Speicherlage).
 *
 * Behebung: Suche nur in den 20 Byte, die das Spiel gebaut hat - Treffer dort bitgleich wie bisher; ohne Treffer
 * wird nicht weitergelesen, das Spiel macht weiter wie bei einem leeren Slot (Pfad 0x67C86: Nachfolger erster
 * Eintrag, Vorgaenger letzter Eintrag). Beim festen Slot aendert sich nichts Sichtbares (Eingabe wird dort nicht
 * ausgewertet). Keine Ausnahme wird unterdrueckt. Kein Lockstep-Zustand: nur Menue vor der Mission. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_wsel.h"
#include "loc_wsel_rule.h"
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;
typedef uint8_t u8;

#define LW_STATE_PTR 0x252270u  /* *: Zustand der Ausruestung (+3 VT, +4 Satz, +0x14.. Slots) */
#define LW_VTTAB 0x285C20u      /* je VT 0x18 B: +0 Hauptwaffenliste, +4 Nebenwaffenliste (0xFF leer, Ende 0xFE) */
#define LW_PRESET 0x2810B0u     /* je VT Zeiger auf die Werks-Ausruestung (8 B, FUN_00127050) */
#define LW_FIXED 0x281140u      /* je VT Zeiger auf die Slot-Sperren (1 = fest, FUN_00065060) */
#define LW_FILTER_FN 0xCFC10u   /* int __cdecl FUN_000CFC10(int art, int waffe): 1 = nicht waehlbar (Bit 0x10) */
#define LW_ONLINE 0x7279DCu     /* u8: 1 = Mehrspieler-Ausruestung (ARMS SELECTION mit Countdown) */
#define LW_NVT 32               /* VT-Typen 0..31 (Eintrag 4 leer) */
#define LW_LIST_MAX 64
#define LW_NOTE_MAX 24

typedef int(__cdecl *lw_filter_fn)(int art, int waffe);

static volatile LONG s_miss;
static volatile LONG s_note_lock;
static int s_note_n;
static u32 s_note_key[LW_NOTE_MAX];
static int s_diag, s_selftest_done;
static u32 s_probe_at; /* DIAG: Beginn der Stapel-Messung = Puffer+1 in FUN_00067B70 (erstes Byte der Originalsuche) */

static int s_probe_done;

static void lw_selftest(void);
static void lw_stack_probe(void);

/* DIAG (loc_wsel_diag >= 2): bei der ersten Suche Stapel-Messung ab dem Puffer, dazu der Selbsttest (falls der Haken
 * 0x68D8F ihn noch nicht ausgefuehrt hat). Spiel-Thread. */
static void lw_probe_once(const u8 *buf)
{
    if (s_diag < 2 || s_probe_done) return;
    s_probe_done = 1;
    s_probe_at = (u32)(uintptr_t)buf + 1u;
    lw_stack_probe();
    if (!s_selftest_done) {
        s_selftest_done = 1;
        lw_selftest();
    }
}

uint32_t loc_wsel_miss_count(void) { return (uint32_t)s_miss; }

void loc_wsel_init(void)
{
    s_diag = g_cfg.loc_wsel_diag;
}

static u32 lw_rd(u32 va) { return *(volatile u32 *)(uintptr_t)va; }

/* Liste des VT (art 0 Haupt, 1 Neben) bis 0xFE kopieren; 0 = kein Eintrag. */
static int lw_list(u32 vt, int art, u8 *out)
{
    u32 p;
    int i;
    if (vt >= LW_NVT) return 0;
    p = lw_rd(LW_VTTAB + vt * 0x18u + (art ? 4u : 0u));
    if (!p) return 0;
    for (i = 0; i < LW_LIST_MAX; i++) {
        out[i] = *(volatile const u8 *)(uintptr_t)(p + (u32)i);
        if (out[i] == LOC_WSEL_END) return i + 1;
    }
    return 0;
}

/* Slot-Sperre des VT (slot 0..5): 1 fest, 0 frei, -1 unbekannt. */
static int lw_fixed(u32 vt, u32 slot)
{
    u32 p;
    if (vt >= LW_NVT || slot >= 6) return -1;
    p = lw_rd(LW_FIXED + vt * 4u);
    if (!p) return -1;
    return *(volatile const u8 *)(uintptr_t)(p + slot) ? 1 : 0;
}

/* Filter des Spiels fuer die Eintraege einer Liste (nur dort aufgerufen: FUN_000CFC10 indiziert Tabellen). */
static void lw_filter(int art, const u8 *list, int n, u8 filt[256])
{
    lw_filter_fn fn = (lw_filter_fn)(uintptr_t)LW_FILTER_FN;
    int i;
    for (i = 0; i < n; i++) {
        u8 w = list[i];
        if (w != LOC_WSEL_END && w != LOC_WSEL_EMPTY) filt[w] = fn(art, w) ? 1 : 0;
    }
}

static void lw_fmt(const u8 *buf, char *s, size_t cap)
{
    size_t o = 0;
    int i;
    s[0] = 0;
    for (i = 0; i < LOC_WSEL_BUF && o + 4 < cap; i++) {
        o += (size_t)snprintf(s + o, cap - o, "%s%02X", i ? " " : "", buf[i]);
        if (buf[i] == LOC_WSEL_END) break;
    }
}

static int __cdecl lw_find(const u8 *buf, u32 cur)
{
    return loc_wsel_find(buf, (u8)cur);
}

/* Was laege fuer die Originalsuche hinter dem Stapelende? Speicherbereiche ab hi der Reihe nach (VirtualQuery): in
 * zusammenhaengend belegtem, lesbarem Speicher das erste Byte = cur suchen (hoechstens 64 MB); der erste freie,
 * reservierte oder nicht lesbare Bereich waere die Zugriffsverletzung bei 0x67C55. Nur DIAG, nur lesen. */
static void lw_beyond(ULONG_PTR hi, u8 cur, char *out, size_t cap)
{
    MEMORY_BASIC_INFORMATION mi;
    ULONG_PTR a = hi, total = 0;
    const DWORD rd_ok = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                        PAGE_EXECUTE_WRITECOPY;
    while (total < 64u * 1024u * 1024u) {
        ULONG_PTR end, i;
        if (!VirtualQuery((LPCVOID)a, &mi, sizeof mi)) {
            snprintf(out, cap, "dahinter kein Speicher (0x%08lX) -> Zugriffsverletzung bei 0x67C55", (unsigned long)a);
            return;
        }
        if (mi.State != MEM_COMMIT || !(mi.Protect & rd_ok) || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
            snprintf(out, cap, "%lu Byte hinter dem Stapelende %s (0x%08lX) -> Zugriffsverletzung bei 0x67C55",
                     (unsigned long)total, mi.State == MEM_FREE ? "frei" : mi.State == MEM_RESERVE ? "nur reserviert"
                                                                                       : "nicht lesbar", (unsigned long)a);
            return;
        }
        end = (ULONG_PTR)mi.BaseAddress + mi.RegionSize;
        __try {
            for (i = a; i < end; i++)
                if (*(volatile const u8 *)i == cur) {
                    snprintf(out, cap, "Treffer %lu Byte hinter dem Stapelende (belegter Speicher, Typ 0x%lX) - kein "
                             "Absturz in dieser Speicherlage", (unsigned long)(total + (i - a)), (unsigned long)mi.Type);
                    return;
                }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            snprintf(out, cap, "Lesefehler hinter dem Stapelende -> Zugriffsverletzung bei 0x67C55");
            return;
        }
        total += end - a;
        a = end;
    }
    snprintf(out, cap, "kein Treffer in 64 MB hinter dem Stapelende");
}

/* Suche ohne Treffer: zaehlen, je Lage (VT, Art, Slot, Waffe) einmal protokollieren - mit dem, was das Original auf
 * diesem Stapel getan haette (Treffer n Byte hinter dem Puffer bzw. kein Treffer bis zum Stapelende und was dahinter
 * liegt). */
static void __cdecl lw_note(const u8 *buf, u32 cur, u32 slot, u32 art)
{
    u32 st = lw_rd(LW_STATE_PTR), vt = st ? *(volatile const u8 *)(uintptr_t)(st + 3u) : 0xFFu, key;
    ULONG_PTR lo = 0, hi = 0;
    int i, fresh = 0, fx, room, hit;
    char ls[80], orig[120], beyond[160];
    InterlockedIncrement(&s_miss);
    key = (vt << 24) | ((art & 1u) << 16) | ((slot & 0xFFu) << 8) | (cur & 0xFFu);
    while (InterlockedExchange(&s_note_lock, 1)) Sleep(0);
    for (i = 0; i < s_note_n; i++)
        if (s_note_key[i] == key) break;
    if (i == s_note_n && s_note_n < LW_NOTE_MAX) {
        s_note_key[s_note_n++] = key;
        fresh = 1;
    }
    InterlockedExchange(&s_note_lock, 0);
    lw_probe_once(buf);
    if (!fresh) return;
    fx = lw_fixed(vt, slot + (art ? 3u : 0u));
    GetCurrentThreadStackLimits(&lo, &hi);
    room = (hi > (ULONG_PTR)buf) ? (int)(hi - (ULONG_PTR)buf) : 0;
    hit = loc_wsel_orig_scan(buf, room, (u8)cur);   /* nur der eigene Stapel zwischen Puffer und Stapelende */
    beyond[0] = 0;
    if (hit >= 0)
        snprintf(orig, sizeof orig, "Treffer %d Byte hinter dem Puffer", hit + 1 - LOC_WSEL_BUF);
    else {
        snprintf(orig, sizeof orig, "kein Treffer bis zum Stapelende (%d Byte)", room);
        lw_beyond(hi, (u8)cur, beyond, sizeof beyond);
    }
    lw_fmt(buf, ls, sizeof ls);
    HLOG_W("LOCWSEL: Waffenwahl 0x67B70: VT %u %s %u Waffe 0x%02X nicht in der Auswahlliste [%s] - Suche bleibt im "
           "Puffer (%d B), weiter wie leerer Slot (W752) | Slot %s, Original: %s%s%s", vt, art ? "Neben" : "Haupt",
           slot + 1u, cur & 0xFFu, ls, LOC_WSEL_BUF, fx == 1 ? "fest" : fx == 0 ? "frei" : "?", orig,
           beyond[0] ? ", " : "", beyond);
}

/* DIAG (loc_wsel_diag >= 1): jede Suche mit Treffer je Lage einmal protokollieren (Slot geoeffnet, Liste, Index);
 * >= 2: beim ersten Mal Selbsttest aller VT-Typen und Stapel-Messung ab dem Rahmen von FUN_00067B70. */
static void __cdecl lw_seen(const u8 *buf, u32 cur, u32 slot, u32 art, int idx)
{
    u32 st = lw_rd(LW_STATE_PTR), vt = st ? *(volatile const u8 *)(uintptr_t)(st + 3u) : 0xFFu, key;
    int i, fresh = 0, fx;
    char ls[80];
    if (idx < 0) return; /* ohne Treffer: lw_note */
    key = 0x80000000u | ((vt & 0x7Fu) << 24) | ((art & 1u) << 16) | ((slot & 0xFFu) << 8) | (cur & 0xFFu);
    while (InterlockedExchange(&s_note_lock, 1)) Sleep(0);
    for (i = 0; i < s_note_n; i++)
        if (s_note_key[i] == key) break;
    if (i == s_note_n && s_note_n < LW_NOTE_MAX) {
        s_note_key[s_note_n++] = key;
        fresh = 1;
    }
    InterlockedExchange(&s_note_lock, 0);
    if (fresh) {
        fx = lw_fixed(vt, slot + (art ? 3u : 0u));
        lw_fmt(buf, ls, sizeof ls);
        HLOG_I("LOCWSEL-DIAG: Waffenwahl 0x67B70: VT %u %s %u Waffe 0x%02X in der Auswahlliste [%s] Index %d (Slot %s)", vt,
               art ? "Neben" : "Haupt", slot + 1u, cur & 0xFFu, ls, idx, fx == 1 ? "fest" : fx == 0 ? "frei" : "?");
    }
    lw_probe_once(buf);
}

/* 0x67C43..0x67C5D: cur = [esp+0x12], Puffer [esp+0x20], edi = Index. cur = 0xFF -> 0x67C86 wie das Original.
 * Treffer im Puffer -> 0x67C5E mit edi = Index, al = cur, dl = Puffer[0] wie nach der Originalschleife. Ohne Treffer:
 * nicht weiterlesen, edi = 0, weiter bei 0x67C86 (leerer Slot). esi = Slot 0..2, [esp+0x18] = Art (0 Haupt, 1 Neben). */
__declspec(naked) void loc_wsel_guard(void)
{
    __asm {
        mov al, byte ptr [esp + 0x12]
        xor edi, edi
        cmp al, 0xFF
        je empty
        mov dl, byte ptr [esp + 0x20]
        pushad
        movzx eax, al
        push eax
        lea ecx, [esp + 4 + 0x20 + 0x20]
        push ecx
        call lw_find
        add esp, 8
        mov dword ptr [esp], eax      /* gesichertes edi = Index bzw. -1 */
        popad
        cmp s_diag, 0
        je nodiag
        pushad
        push edi
        push dword ptr [esp + 4 + 0x20 + 0x18]
        push esi
        movzx eax, al
        push eax
        lea ecx, [esp + 16 + 0x20 + 0x20]
        push ecx
        call lw_seen
        add esp, 20
        popad
    nodiag:
        test edi, edi
        js miss
        push 0x67C5E
        ret
    miss:
        pushad
        push dword ptr [esp + 0x20 + 0x18]
        push esi
        movzx eax, al
        push eax
        lea ecx, [esp + 12 + 0x20 + 0x20]
        push ecx
        call lw_note
        add esp, 16
        popad
        xor edi, edi
    empty:
        push 0x67C86
        ret
    }
}

/* ---------------------------------------------------------------- DIAG an der Ausruestungs-Vorbereitung */

static void lw_diag_state(void)
{
    u32 st = lw_rd(LW_STATE_PTR), vt, k;
    u8 list[2][LW_LIST_MAX], filt[2][256], buf[2][LOC_WSEL_BUF];
    char sl[6][24];
    int n[2], art;
    if (!st) return;
    vt = *(volatile const u8 *)(uintptr_t)(st + 3u);
    memset(filt, 0, sizeof filt);
    for (art = 0; art < 2; art++) {
        n[art] = lw_list(vt, art, list[art]);
        lw_filter(art, list[art], n[art], filt[art]);
        if (n[art] <= 0 || loc_wsel_build(list[art], n[art], filt[art], buf[art]) < 0) memset(buf[art], 0, LOC_WSEL_BUF);
    }
    for (k = 0; k < 6; k++) {
        u8 w = *(volatile const u8 *)(uintptr_t)(st + 0x14u + k);
        int in = (w == LOC_WSEL_EMPTY) || loc_wsel_find(buf[k / 3], w) >= 0, fx = lw_fixed(vt, k);
        snprintf(sl[k], sizeof sl[k], "%02X%s%s", w, in ? "" : "!", fx == 1 ? "f" : "");
        sl[k][sizeof sl[k] - 1] = 0;
    }
    HLOG_I("LOCWSEL-DIAG: Ausruestung Netz %u VT %u Satz %u Slots H %s %s %s N %s %s %s (! = nicht in der Auswahlliste, "
           "f = fest)", *(volatile const u8 *)(uintptr_t)LW_ONLINE, vt, *(volatile const u8 *)(uintptr_t)(st + 4u),
           sl[0], sl[1], sl[2], sl[3], sl[4], sl[5]);
}

/* Erwartete Lagen aus der statischen Auswertung (loc.xbe, BERICHT_M2 "W752"): VT, Slot 0..5. */
static const u8 k_expect[][2] = { { 11, 3 }, { 11, 4 }, { 12, 3 }, { 12, 4 }, { 16, 4 }, { 17, 4 }, { 23, 1 },
                                  { 24, 4 }, { 25, 4 }, { 28, 4 }, { 29, 5 } };

/* Gegenprobe der Originalsuche: Puffer am Ende einer Seite, dahinter eine nicht zugreifbare Seite. 1 = Ausnahme. */
static int lw_orig_faults(const u8 *buf, u8 cur, u8 *page)
{
    volatile const u8 *p = page + 4096 - LOC_WSEL_BUF;
    int i = 0, fault = 0;
    memcpy(page + 4096 - LOC_WSEL_BUF, buf, LOC_WSEL_BUF);
    __try {
        if (p[0] != cur) {
            do { i++; } while (p[i] != cur);   /* wie 0x67C4D..0x67C5C */
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        fault = 1;
    }
    return fault;
}

/* Wie weit liefe die Originalsuche auf dem echten Stapel des Spiel-Threads? Ab s_probe_at (genau das erste Byte, das
 * die Originalschleife in FUN_00067B70 nach buf[0] liest) bis zum Stapelende je Werkswaffe der festen Slots: erster
 * Treffer bzw. keiner. Nur lesen im eigenen Stapel, DIAG. */
static void lw_stack_probe(void)
{
    ULONG_PTR lo = 0, hi = 0;
    const u8 *p = (const u8 *)(uintptr_t)s_probe_at;
    char s[200];
    size_t o = 0;
    u32 j;
    int room, i;
    u8 seen[256];
    GetCurrentThreadStackLimits(&lo, &hi);
    if ((ULONG_PTR)p < lo || (ULONG_PTR)p >= hi) return; /* nicht im eigenen Stapel (kein Haken gelaufen) */
    room = (int)(hi - (ULONG_PTR)p);
    memset(seen, 0, sizeof seen);
    s[0] = 0;
    for (j = 0; j < sizeof k_expect / sizeof k_expect[0] && o + 24 < sizeof s; j++) {
        u32 pp = lw_rd(LW_PRESET + (u32)k_expect[j][0] * 4u);
        u8 w;
        if (!pp) continue;
        w = *(volatile const u8 *)(uintptr_t)(pp + k_expect[j][1]);
        if (seen[w]) continue;
        seen[w] = 1;
        for (i = 0; i < room; i++)
            if (((volatile const u8 *)p)[i] == w) break;
        o += (size_t)snprintf(s + o, sizeof s - o, i < room ? " %02X:+%d" : " %02X:fehlt", w, i);
    }
    s[sizeof s - 1] = 0;
    HLOG_I("LOCWSEL-STACK: Stapel des Spiel-Threads ab der Suche 0x67C55 %d Byte bis zum Stapelende; erster "
           "Treffer je Werkswaffe der festen Slots (Originalsuche):%s", room, s);
}

/* Alle VT-Typen wie das Spiel: Liste mit dem Filter des Spiels bauen, Werks-Ausruestung und jede waehlbare Waffe
 * suchen. Treffer = Original-Index (bitgleich), ohne Treffer nur die erwarteten festen Slots; Gegenprobe ohne Schutz
 * stoesst dort auf die nicht zugreifbare Seite, mit Treffer nicht. */
static void lw_selftest(void)
{
    u8 *page = (u8 *)VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD old;
    u32 vt;
    int ok = 0, bad = 0, miss = 0, exp_hit = 0, faults = 0, nofault = 0, art, k;
    if (!page) {
        HLOG_E("LOCWSEL-SELFTEST: VirtualAlloc fehlgeschlagen");
        return;
    }
    VirtualProtect(page + 4096, 4096, PAGE_NOACCESS, &old);
    for (vt = 0; vt < LW_NVT; vt++) {
        u32 pp = lw_rd(LW_PRESET + vt * 4u);
        u8 list[LW_LIST_MAX], filt[256], buf[LOC_WSEL_BUF];
        for (art = 0; art < 2; art++) {
            int n = lw_list(vt, art, list), m, i;
            if (n <= 0) continue;
            memset(filt, 0, sizeof filt);
            lw_filter(art, list, n, filt);
            m = loc_wsel_build(list, n, filt, buf);
            if (m < 0) {
                bad++;
                HLOG_E("LOCWSEL-SELFTEST: VT %u Art %d Liste passt nicht in den Puffer", vt, art);
                continue;
            }
            for (i = 0; i < m; i++) {   /* jede waehlbare Waffe (und 0xFF/0xFE): bitgleich */
                if (loc_wsel_find(buf, buf[i]) == loc_wsel_orig_scan(buf, LOC_WSEL_BUF, buf[i])) ok++;
                else bad++;
                if (lw_orig_faults(buf, buf[i], page)) bad++;
            }
            for (k = 0; k < 3 && pp; k++) {   /* Werks-Ausruestung */
                u32 slot = (u32)(art * 3 + k);
                u8 w = *(volatile const u8 *)(uintptr_t)(pp + slot);
                int f = loc_wsel_find(buf, w), e = 0, j;
                if (w == LOC_WSEL_EMPTY) continue;
                for (j = 0; j < (int)(sizeof k_expect / sizeof k_expect[0]); j++)
                    if (k_expect[j][0] == vt && k_expect[j][1] == slot) e = 1;
                if (f >= 0) {
                    if (e) bad++;
                    else ok++;
                    continue;
                }
                miss++;
                if (e && lw_fixed(vt, slot) == 1) exp_hit++;
                else {
                    bad++;
                    HLOG_E("LOCWSEL-SELFTEST: unerwartet VT %u Slot %u Waffe 0x%02X nicht in der Liste", vt, slot, w);
                }
                if (lw_orig_faults(buf, w, page)) faults++;
                else nofault++;
            }
        }
    }
    VirtualFree(page, 0, MEM_RELEASE);
    if (miss !=(int)(sizeof k_expect / sizeof k_expect[0]) || exp_hit != miss || nofault) bad++;
    if (bad)
        HLOG_E("LOCWSEL-SELFTEST: FEHLER (%d) - Treffer bitgleich %d, ohne Treffer %d (erwartet %u, fest %d), "
               "Gegenprobe Ausnahme %d/%d", bad, ok, miss, (unsigned)(sizeof k_expect / sizeof k_expect[0]), exp_hit,
               faults, faults + nofault);
    else
        HLOG_I("LOCWSEL-SELFTEST: ok - %d Treffer bitgleich, %d feste Slots mit Werkswaffe ausserhalb der Auswahlliste "
               "(Schutz: nicht gefunden), Gegenprobe ohne Schutz %d/%d Zugriffsverletzung", ok, miss, faults, miss);
}

static void __cdecl lw_after_init(void)
{
    if (s_diag >= 1) lw_diag_state();
    if (s_diag >= 2 && !s_selftest_done) {
        s_selftest_done = 1;
        lw_selftest();
    }
}

/* 0x68D8F "call 0x67860" (Argument liegt schon auf dem Stapel), danach weiter bei 0x68D94. */
__declspec(naked) void loc_wsel_init_hook(void)
{
    __asm {
        mov eax, 0x67860
        call eax
        pushad
        call lw_after_init
        popad
        push 0x68D94
        ret
    }
}
