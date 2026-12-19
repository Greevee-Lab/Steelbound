/* loc_botlobby.c - W710 BOT-LOBBYLIST: Bots als Zeilen in der Spielerliste der System-Link-Lobby (LoC 1.0); W836 KAMP-K30:
 * ebenso in der Session-Lobby von Xbox-Live-Sitzungen (gleiche Zeichenfunktionen).
 * Siehe loc_botlobby.h, Regeln loc_botlobby_rule.h, Doku docs/loc/LOC_BOT.md §15.
 *
 * Nutzer 3.12.: "die Bots mit in der Liste der Spieler anzeigen, wenn sie geadded sind" - "Ja, einreihen."
 *
 * Grundsatz: Die Bots werden NICHT Teilnehmer des Lobby-Netzes. PEERS+0 (Adresse) des Bot-Platzes bleibt leer, die
 * Verbindungs-, Stille-, Host-Wechsel- und Startlogik sieht den Platz weiterhin frei (FUN_0004F5A0 unveraendert). Nur die
 * Zeichenfunktionen der Lobby-Liste sehen die Bots - als Ansicht fuer die Dauer eines Zeichenaufrufs:
 *   1. Vor dem Zeichnen (Thunks an den Aufrufen der Listenfunktionen) rechnet loc_bot_seat_list dieselbe Belegung wie der
 *      Missionsstart (lb_prepare); je Bot-Platz werden Pilot (PEERS+0x4C, wie beim Start aus dem Eintrag des Hosts),
 *      Seite, Zeilen-Index (Pilot+0x25), Name "BOT <Staerke>", Status (PEERS+0x2F0) und die Bereit-Bytes (+0/+1 der
 *      Tabelle [0x37A4D8]) gesichert und gesetzt.
 *   2. FUN_000F1E10 (Platz belegt, nur von der Oberflaeche benutzt) meldet die Bot-Plaetze nur in genau diesem Thread
 *      und nur waehrend dieses Aufrufs als belegt - Liste, Zaehler "n / 5" und Bereit-Zaehler zaehlen die Bots dann mit.
 *   3. Danach werden alle gesicherten Bytes zurueckgeschrieben. Spiel-Logik (Lobby-Schleife, Netz, BEGIN-Pruefung W711)
 *      laeuft im selben Thread nie dazwischen (Beleg LOC_BOT §15: Lobby-Schleife, Nachrichten und Menue-Zeichnen in einem
 *      Thread) und sieht den Originalzustand.
 * Bedienung: In der Spielerauswahl (Menuepunkte 0x44D "Pilotdaten" / 0x44F "Spieler entfernen") oeffnet A auf einer
 * Bot-Zeile beim Host das Bot-Overlay auf diesem Bot (Bearbeiten/Entfernen); Gaeste: Originalverhalten (Fehlton).
 *
 * Eingriffe (Originalbytes vorher verglichen, sonst ganz aus):
 *   0xF1E10  Einstieg FUN_000F1E10 (25 B)                -> lbl_occ (Ansicht: Bot-Plaetze belegt, sonst Original)
 *   0xFD0CB  call FUN_000FCFE0 (Lobby SESSION, Zustand 3) -> lbl_draw3
 *   0xFAA2F  call FUN_000FA7D0 (Liste Zustand 4, Battle Royal) -> lbl_draw4a
 *   0xFAA36  call FUN_000FA590 (Liste Zustand 4, Seiten)  -> lbl_draw4b
 *   0xFC77B  call FUN_00125970(6,8) in FUN_000FC730 (A in der Spielerauswahl) -> lbl_sel_btn */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_botlobby.h"
#include "loc_botlobby_rule.h"
#include "loc_bot.h"
#include "loc_botui.h"
#include "sb_lang.h"
#include "sb_sha256.h" /* W885 LOC-XBE-CLEAN */
#include "sb_overlay.h"
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;

#define LBL_VA_OCCF 0xF1E10u   /* FUN_000F1E10: Platz belegt (Oberflaeche) - ganz ersetzt */
#define LBL_VA_DRAW3 0xFD0CBu  /* call 0xFCFE0: Lobby SESSION (Zustand 3), "FRIENDS ( DEF ) n / 5" */
#define LBL_VA_DRAW4A 0xFAA2Fu /* call 0xFA7D0: Liste Zustand 4, Battle Royal (10 Zeilen) */
#define LBL_VA_DRAW4B 0xFAA36u /* call 0xFA590: Liste Zustand 4, zwei Seiten */
#define LBL_VA_SELA 0xFC77Bu   /* call 0x125970 (push 8, push 6) in FUN_000FC730: A in der Spielerauswahl */
#define LBL_FN_OCC 0x4F5A0u    /* Adresse in PEERS+0 != 0 */
#define LBL_FN_DRAW3 0xFCFE0u
#define LBL_FN_DRAW4A 0xFA7D0u
#define LBL_FN_DRAW4B 0xFA590u
#define LBL_FN_BTN 0x125970u   /* short (Geraet, Taste): Taste gedrueckt */
#define LBL_FN_SND 0xDFE40u    /* Menueton */
#define LBL_FN_BRMODE 0xF2220u /* char (0): 1 = Battle Royal (Zeilen ohne Seiten, wie FUN_000F83F0) */
#define LBL_FN_ROWPL 0xF83F0u  /* int (Zeile): Platz der Zeile, -1 = leer */
#define LBL_PEERS 0x3116B0u    /* *: 0x300 B je Platz; +0x4C Pilot (0x2A4 B), +0x2F0/+0x2F4 Status */
#define LBL_READY 0x37A4D8u    /* *: 0x14 B je Platz; +0 bereit (Zustand 3), +1 STANDBY (Zustand 4) */
#define LBL_UI 0x278F58u       /* *: Lobby-Oberflaeche; +0x24 Menuepunkt, +0x2DA Zeile der Spielerauswahl */
#define LBL_ROW_SAVE 0x2B4u    /* PEERS+0x4C .. +0x300 */
#define LBL_SND_OK 0x1C7       /* Ton wie "Spieler entfernen" bestaetigt (FUN_000FC730) */

typedef int(__cdecl *fni_t)(int);
typedef void(__cdecl *fn0_t)(void);
typedef short(__cdecl *fnbtn_t)(int, int);
typedef char(__cdecl *fnc_t)(int);
typedef void(__cdecl *fnsnd_t)(int);

/* Bot-Zeilen eines Zeitpunkts (Belegung + Zeilen-Index) */
typedef struct {
    int n, own, br;
    loc_bot_seat st[LBR_MAX];
    int side[LBR_MAX], ridx[LBR_MAX];
} lbl_rows;

static volatile LONG s_ok;
static volatile DWORD s_view_tid; /* Thread des laufenden Zeichenaufrufs mit Ansicht (0 = keine) */
static volatile LONG s_view_mask; /* Bot-Plaetze der Ansicht */
static struct {
    int n, slot[LBR_MAX];
    uint8_t row[LBR_MAX][LBL_ROW_SAVE], rdy[LBR_MAX][2];
} s_save;
static char s_sig[160]; /* zuletzt geloggte Zeilen (Log nur bei Aenderung) */

static u32 rd32(u32 va) { return *(volatile const u32 *)(uintptr_t)va; }
static unsigned rd8(u32 va) { return *(volatile const uint8_t *)(uintptr_t)va; }

/* Bot-Zeilen jetzt (nur Bot-Sitzung - System Link bzw. W836 Xbox-Live-Sitzung -, nur Lobby: loc_bot_seat_list prueft beides
 * und liefert in der Mission nichts). 0 = keine. */
static int lbl_compute(lbl_rows *o)
{
    int nh = 0, hside[10], hidx[10], i, k;
    u32 P;
    memset(o, 0, sizeof *o);
    o->n = loc_bot_seat_list(o->st, LBR_MAX, &o->own);
    if (o->n <= 0) return o->n = 0;
    P = rd32(LBL_PEERS);
    if (!P) return o->n = 0;
    o->br = ((fnc_t)(uintptr_t)LBL_FN_BRMODE)(0) == 1;
    for (i = 0; i <= 9; i++) { /* Menschen in der Liste = Plaetze mit Adresse (wie FUN_000F83F0) */
        if (!((fni_t)(uintptr_t)LBL_FN_OCC)(i)) continue;
        hside[nh] = (int)(rd8(P + (u32)i * 0x300u + 0x70u) & 1u);
        hidx[nh] = (int)rd8(P + (u32)i * 0x300u + 0x71u);
        nh++;
    }
    for (k = 0; k < o->n; k++) {
        o->side[k] = o->st[k].side & 1;
        if (((fni_t)(uintptr_t)LBL_FN_OCC)(o->st[k].slot)) o->side[k] = -1; /* Platz doch belegt: nie ueberschreiben */
    }
    lbl_row_slots(o->n, o->side, nh, hside, hidx, o->br, o->ridx);
    for (k = 0; k < o->n; k++)
        if (o->side[k] < 0) o->ridx[k] = -1;
    return o->n;
}

static void lbl_log_rows(const lbl_rows *r)
{
    char sig[160];
    int k, n = 0;
    sig[0] = 0;
    for (k = 0; k < r->n && n < (int)sizeof sig - 24; k++)
        n += _snprintf_s(sig + n, sizeof sig - (size_t)n, _TRUNCATE, "%s%d:P%d/S%d/Z%d", k ? " " : "", r->st[k].idx,
                         r->st[k].slot, r->st[k].side, r->ridx[k]);
    if (strcmp(sig, s_sig) == 0) return;
    strcpy_s(s_sig, sizeof s_sig, sig);
    HLOG_I("LOCBOTLIST: Bot-Zeilen in der Lobby-Liste (Eintrag:Platz/Seite/Zeilen-Index, eigene Seite %d%s): %s", r->own,
           r->br ? ", Battle Royal" : "", sig[0] ? sig : "keine");
}

/* Ansicht an: Bot-Zeilen in PEERS/Bereit-Tabelle eintragen (gesichert). 1 = Ansicht aktiv. */
static int lbl_view_on(void)
{
    lbl_rows r;
    u32 P, R;
    LONG mask = 0;
    int k;
    if (s_view_tid) return 0;
    loc_bot_lobby_note(); /* W715: Menschen je Seite fuer das Bot-Panel */
    if (!lbl_compute(&r)) {
        if (s_sig[0]) lbl_log_rows(&r);
        return 0;
    }
    lbl_log_rows(&r);
    P = rd32(LBL_PEERS);
    R = rd32(LBL_READY);
    if (!R) return 0;
    s_save.n = 0;
    __try {
        const uint8_t *host = (const uint8_t *)(uintptr_t)(P + 0x4Cu); /* Pilot des Hosts (Platz 0), wie lb_prepare */
        for (k = 0; k < r.n; k++) {
            int s = r.st[k].slot, j = s_save.n;
            uint8_t *row = (uint8_t *)(uintptr_t)(P + (u32)s * 0x300u);
            uint8_t *rdy = (uint8_t *)(uintptr_t)(R + (u32)s * 0x14u);
            char nm[LBL_NAME_LEN];
            if (r.ridx[k] < 0 || s == 0) continue; /* ohne Zeile (Seite voll) bzw. Platz des Hosts */
            s_save.slot[j] = s;
            memcpy(s_save.row[j], row + 0x4C, LBL_ROW_SAVE);
            memcpy(s_save.rdy[j], rdy, 2);
            s_save.n++;
            memcpy(row + 0x4C, host, 0x2A4u);
            memset(row + 0x2F0, 0, 0x10u);
            row[0x4C + 0x24] = (uint8_t)r.st[k].side;
            row[0x4C + 0x25] = (uint8_t)r.ridx[k];
            loc_bot_pilot_faction(row + 0x4C, r.st[k].fac); /* W863: Fraktion der Seite (nur Kampagne, sonst -1) */
            lbl_name(nm, LT(lbr_skill_key(r.st[k].skill)));
            memcpy(row + 0x4C + 0x28, nm, LBL_NAME_LEN);
            rdy[0] = 1;
            rdy[1] = 1;
            mask |= 1L << s;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        mask = 0;
    }
    if (!s_save.n) return 0;
    InterlockedExchange(&s_view_mask, mask);
    s_view_tid = GetCurrentThreadId();
    return 1;
}

static void lbl_view_off(void)
{
    u32 P = rd32(LBL_PEERS), R = rd32(LBL_READY);
    int j;
    s_view_tid = 0;
    InterlockedExchange(&s_view_mask, 0);
    __try {
        for (j = s_save.n - 1; j >= 0; j--) {
            int s = s_save.slot[j];
            memcpy((uint8_t *)(uintptr_t)(P + (u32)s * 0x300u + 0x4Cu), s_save.row[j], LBL_ROW_SAVE);
            memcpy((uint8_t *)(uintptr_t)(R + (u32)s * 0x14u), s_save.rdy[j], 2);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    s_save.n = 0;
}

/* Ersatz FUN_000F1E10 (Original: 0..9 -> FUN_0004F5A0, sonst 0) */
static int __cdecl lbl_occ(int p)
{
    if (p < 0 || p > 9) return 0;
    if (s_view_mask && ((s_view_mask >> p) & 1) && s_view_tid == GetCurrentThreadId()) return 1;
    return ((fni_t)(uintptr_t)LBL_FN_OCC)(p);
}

static void __cdecl lbl_draw3(void)
{
    int v = lbl_view_on();
    ((fn0_t)(uintptr_t)LBL_FN_DRAW3)();
    if (v) lbl_view_off();
}

static void __cdecl lbl_draw4a(void)
{
    int v = lbl_view_on();
    ((fn0_t)(uintptr_t)LBL_FN_DRAW4A)();
    if (v) lbl_view_off();
}

static void __cdecl lbl_draw4b(void)
{
    int v = lbl_view_on();
    ((fn0_t)(uintptr_t)LBL_FN_DRAW4B)();
    if (v) lbl_view_off();
}

/* A in der Spielerauswahl: auf einer Bot-Zeile (Host, "Pilotdaten"/"Spieler entfernen") Bot-Overlay auf diesem Bot statt
 * Fehlton; die Taste gilt dann als verbraucht. */
static int lbl_sel_bot(void)
{
    lbl_rows r;
    u32 ui = rd32(LBL_UI);
    int item, row, k;
    if (!ui || loc_botui_status() != LBU_EDIT) return 0;
    item = (int)rd32(ui + 0x24u);
    if (item != 0x44D && item != 0x44F) return 0;
    row = (int)(signed char)rd8(ui + 0x2DAu);
    if (((fni_t)(uintptr_t)LBL_FN_ROWPL)(row) >= 0) return 0; /* Zeile eines Menschen: Original */
    if (!lbl_compute(&r)) return 0;
    k = lbl_row_bot(row, r.own, r.br, r.n, r.side, r.ridx);
    if (k < 0 || r.st[k].slot == 0) return 0;
    if (!sb_ovl_request_bot_edit(r.st[k].idx, "Lobby-Zeile")) return 0;
    ((fnsnd_t)(uintptr_t)LBL_FN_SND)(LBL_SND_OK);
    HLOG_I("LOCBOTLIST: A auf Bot-Zeile %d (Menuepunkt 0x%X) -> Bot-Overlay auf Eintrag %d (Platz %d)", row, item,
           r.st[k].idx + 1, r.st[k].slot);
    return 1;
}

static int __cdecl lbl_sel_btn(int dev, int key)
{
    short v = ((fnbtn_t)(uintptr_t)LBL_FN_BTN)(dev, key);
    if (v && lbl_sel_bot()) return 0;
    return v;
}

/* Sprung/Aufruf auf target schreiben (len Bytes, Rest NOP). Die Originalbytes prueft loc_botlobby_install vorher. */
static void lbl_put(u32 va, int len, uint8_t op, void *target)
{
    uint8_t *p = (uint8_t *)(uintptr_t)va;
    intptr_t rel = (uint8_t *)target - (p + 5);
    DWORD old;
    VirtualProtect(p, (SIZE_T)len, PAGE_EXECUTE_READWRITE, &old);
    p[0] = op;
    memcpy(p + 1, &rel, 4);
    if (len > 5) memset(p + 5, 0x90, (size_t)len - 5u);
    VirtualProtect(p, (SIZE_T)len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, (SIZE_T)len);
}

static int lbl_site_ok(u32 va, u32 len, const char *sha)
{
    return sb_sha256_eq_hex((const void *)(uintptr_t)va, len, sha);
}

void loc_botlobby_install(void)
{
    /* W885 LOC-XBE-CLEAN: Originalbytes nur als Laenge + SHA-256. OCCF = FUN_000F1E10 (25 Byte, ganz ersetzt), DRAW3 =
     * call 0xFCFE0, DRAW4A = call 0xFA7D0, DRAW4B = call 0xFA590, SELA = call 0x125970 (je 5 Byte). */
    if (s_ok) return;
    if (!lbl_site_ok(LBL_VA_OCCF, 25, "d7d9da191fdb89b0c1954e3c39c01c94f71b5f14d04d00cc4423191834b2ceb4") ||
        !lbl_site_ok(LBL_VA_DRAW3, 5, "dc1b18fcf40862ae344c90448a7ffa7dbf9c372df0df6bf204390ea8f49b759c") ||
        !lbl_site_ok(LBL_VA_DRAW4A, 5, "acb6850b0b19a551526e0d7173cfe83b4fb2529406789ff8691afc7d5bd8625f") ||
        !lbl_site_ok(LBL_VA_DRAW4B, 5, "c546d6b5cdfd3b08034097215aba44f42efcb533302030c0024476fa445b3166") ||
        !lbl_site_ok(LBL_VA_SELA, 5, "9805813496356e3cccc82d8c3e7ae4751adcdb1f2a1cada1618bd2d855bc2192")) {
        HLOG_W("LOCBYTES LOCBOTLIST @0x%X/0x%X/0x%X/0x%X/0x%X: Byte-Mismatch - Bot-Zeilen in der Lobby aus", LBL_VA_OCCF,
               LBL_VA_DRAW3, LBL_VA_DRAW4A, LBL_VA_DRAW4B, LBL_VA_SELA);
        return;
    }
    /* Reihenfolge: erst die Ersatzfunktion (ohne Ansicht = Original), dann die Zeichen-Thunks */
    lbl_put(LBL_VA_OCCF, 6, 0xE9, (void *)lbl_occ);
    lbl_put(LBL_VA_DRAW3, 5, 0xE8, (void *)lbl_draw3);
    lbl_put(LBL_VA_DRAW4A, 5, 0xE8, (void *)lbl_draw4a);
    lbl_put(LBL_VA_DRAW4B, 5, 0xE8, (void *)lbl_draw4b);
    lbl_put(LBL_VA_SELA, 5, 0xE8, (void *)lbl_sel_btn);
    InterlockedExchange(&s_ok, 1);
    HLOG_I("LOCBOTLIST: Bots in der Lobby-Liste bereit (Platz belegt @0x%X nur beim Zeichnen, Listen @0x%X/@0x%X/@0x%X, "
           "Auswahl @0x%X; PEERS-Adresse der Bot-Plaetze bleibt leer)",
           LBL_VA_OCCF, LBL_VA_DRAW3, LBL_VA_DRAW4A, LBL_VA_DRAW4B, LBL_VA_SELA);
}
