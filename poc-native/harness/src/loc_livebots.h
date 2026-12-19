/* loc_livebots.h - W846 KAMP-K51: Bot-Plaetze je Seite einer eigenen Xbox-Live-/Kampagnen-Session an steelnet melden.
 *
 * Der Host fuellt Kampagnen-Lobbys mit Bots auf (W836, loc_bots_fill). Damit Suche/Quick Match, das Menue-Widget und
 * der Launcher zeigen koennen, welche Plaetze Bots halten, meldet der Host der Session die Zahl je Seite:
 * live_update {"sid", "bot_slots":[Seite des Hosts, Gegenseite]} (net/steelnet/PROTOKOLL.md "W846", SECURITY.md §86).
 * Nur Zahlen, nie Namen, Staerken oder die Liste. Der Dienst prueft streng (Hostseite 0..4, Gegenseite 0..5, Summe
 * <= 9, nur Match-Sessions) und zeigt hoechstens die freien Plaetze (Menschen zuerst).
 *
 * Wert im Netzkern (loc_net_core.h pub_bot_sides, Regelkanal schreibt, Transport liest):
 *   Bit 24 gueltig (Host einer Bot-Sitzung), Bit 0-7 Bots auf der Seite des Hosts, Bit 8-15 Bots der Gegenseite.
 * Reine Helfer (auch loc_net_selftest). */
#ifndef LOC_LIVEBOTS_H
#define LOC_LIVEBOTS_H

#include <stdio.h>

#define LVB_HOST_MAX 4      /* Seite des Hosts: 5 Plaetze, einer gehoert dem Host */
#define LVB_OTHER_MAX 5     /* Gegenseite: 5 Plaetze */
#define LVB_VALID 0x1000000L
#define LVB_GAP_MS 3000.0   /* hoechstens eine Meldung je 3 s (Dienst: gemeinsame live_*-Ratengrenze 2/s, Stoss 10) */
#define LVB_RETRY_MS 15000.0 /* nach rate_limited */
#define LVB_NONE (-1L)      /* in dieser Session noch nichts gemeldet */

/* Packen: Bots je Seite (beliebige Zahlen, auf den gueltigen Bereich gekappt). valid = 0 -> 0 (nichts). */
static __inline long lvb_pack(int valid, int host_side, int other_side)
{
    if (!valid) return 0;
    if (host_side < 0) host_side = 0;
    if (other_side < 0) other_side = 0;
    if (host_side > LVB_HOST_MAX) host_side = LVB_HOST_MAX;
    if (other_side > LVB_OTHER_MAX) other_side = LVB_OTHER_MAX;
    return LVB_VALID | (long)host_side | ((long)other_side << 8);
}

/* Gewuenschtes Paar aus dem Netzkern-Wert: ohne gueltigen Wert 0/0 (keine Bots). Rueckgabe gepackt ohne Bit 24
 * (h | o << 8), immer im Bereich des Dienstes. */
static __inline long lvb_want(long packed)
{
    int h, o;
    if (!(packed & LVB_VALID)) return 0;
    h = (int)(packed & 0xFF);
    o = (int)((packed >> 8) & 0xFF);
    if (h > LVB_HOST_MAX) h = LVB_HOST_MAX;
    if (o > LVB_OTHER_MAX) o = LVB_OTHER_MAX;
    return (long)h | ((long)o << 8);
}

/* Jetzt melden? want = lvb_want, sent = zuletzt gemeldet (LVB_NONE = in dieser Session nichts; der Dienst kennt dann
 * 0/0), age_ms = seit der letzten Meldung. 1 = senden. */
static __inline int lvb_step(long want, long sent, double age_ms)
{
    if (sent == LVB_NONE) return want != 0;          /* neue Session: nur Bots melden (0/0 ist der Dienst-Stand) */
    if (want == sent) return 0;
    return age_ms >= LVB_GAP_MS;
}

/* Anfrage bauen. 1 = ok. */
static __inline int lvb_json(const char *sid_hex, long want, int ref, char *out, int cap)
{
    int r;
    if (!sid_hex || !out || cap <= 0) return 0;
    r = _snprintf_s(out, (size_t)cap, _TRUNCATE,
                    "{\"t\":\"live_update\",\"lv\":1,\"sid\":\"%s\",\"bot_slots\":[%d,%d],\"ref\":\"lb%d\"}", sid_hex,
                    (int)(want & 0xFF), (int)((want >> 8) & 0xFF), ref);
    return r > 0;
}

#endif
