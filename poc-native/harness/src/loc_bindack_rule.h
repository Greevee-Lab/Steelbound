/* loc_bindack_rule.h - Sicherheitspruefung 13.12.2026 (N2, B1; zu W856): Auswertung von BIND_ACK und Drossel fuer den
 * Neu-Durchstich nach einem Zuordnungswechsel (rein, ohne Netz; Selbsttest loc_net_selftest Teil N2).
 *
 * BIND_ACK (11 Byte: "SBN1" | 0x02 | IPv4 | Port, SECURITY.md §5.1) traegt keinen MAC; geschuetzt ist es nur durch die
 * Absenderadresse des Treffpunkts. Seit W856 loest eine andere Zuordnung im BIND_ACK einen neuen Durchstich zu allen
 * Mitspielern aus. Wer die Absenderadresse faelscht und den Port raet (ein Mitspieler kennt ihn aus peer_info), kann
 * BIND_ACK in beliebiger Zahl schicken. Eine Umleitung ist nicht moeglich: die Ziele des Durchstichs kommen aus peer_info
 * ueber TLS, die Zuordnung dient nur dem Vergleich.
 *
 * Regel:
 * - Fenster: jedes eigene BIND2 oeffnet ein Fenster von LOC_BA_WIN_MS (bis zum naechsten BIND2 hoechstens). Darin werden
 *   alle BIND_ACK gesammelt, ausserhalb verworfen und nur gezaehlt. Ausgewertet wird erst am Fensterende (Zeit um oder
 *   naechstes BIND2), so dass ein gefaelschtes das echte nicht verdraengen kann.
 * - Eindeutig = mindestens eines, alle mit derselben Zuordnung, hoechstens LOC_BA_MAX (der Treffpunkt antwortet einmal
 *   je BIND2; mehr ist eine Flut). Nur ein eindeutiges Fenster setzt "gebunden" und uebernimmt die Zuordnung; ist sie
 *   anders als die bekannte, ist das ein echter eigener Wechsel: Neu-Durchstich und neues Probenbudget (RESET).
 * - Widerspruechlich (verschiedene Zuordnungen oder mehr als LOC_BA_MAX): nichts uebernehmen, zaehlen. Nennt das Fenster
 *   eine andere als die bekannte Zuordnung, kann darunter ein echter Wechsel sein: Neu-Durchstich ohne neues Budget
 *   (so unterdrueckt eine Flut mit der alten Zuordnung den Wechsel nicht dauerhaft). Eine Flut mit der richtigen
 *   Zuordnung loest nichts aus.
 * - Drossel: hoechstens ein Neu-Durchstich je LOC_BA_REMAP_MS, ein gedrosselter wird vorgemerkt und einmal nachgeholt.
 * - Logzeilen: eine je Neu-Durchstich mit den Zaehlern seither, verworfene und widerspruechliche hoechstens alle
 *   LOC_BA_LOG_MS in einer Sammelzeile. Adressen nie ins Log.
 *
 * Zeiten in ms (tl_now). Der Zustand ist nullinitialisiert gueltig. */
#ifndef LOC_BINDACK_RULE_H
#define LOC_BINDACK_RULE_H

#include <stdint.h>

#define LOC_BA_WIN_MS 3000.0    /* Fenster nach dem eigenen BIND2 (Treffpunkt antwortet sofort) */
#define LOC_BA_MAX 8            /* mehr BIND_ACK in einem Fenster = Flut, nie eindeutig */
#define LOC_BA_REMAP_MS 10000.0 /* hoechstens ein Neu-Durchstich je 10 s */
#define LOC_BA_LOG_MS 60000.0   /* Sammelzeile hoechstens jede Minute */

/* Ergebnis von loc_ba_sent / loc_ba_tick (Bitmaske) */
#define LOC_BA_R_BOUND 1    /* eindeutiges Fenster: beim Treffpunkt gebunden */
#define LOC_BA_R_FIRST 2    /* erste Zuordnung bekannt */
#define LOC_BA_R_PUNCH 4    /* jetzt neu stanzen */
#define LOC_BA_R_RESET 8    /* dabei neues Probenbudget (nur nach eindeutigem eigenem Wechsel) */
#define LOC_BA_R_CONFLICT 16 /* widerspruechliches Fenster (gezaehlt) */

typedef struct loc_bindack {
    double sent_at;       /* letztes eigenes BIND2 */
    int open;             /* Fenster offen */
    int n;                /* BIND_ACK im Fenster */
    int differ;           /* im Fenster verschiedene Zuordnungen */
    uint32_t w_ip;        /* erste Zuordnung im Fenster (Netzreihenfolge) */
    uint16_t w_port;
    int known;            /* Zuordnung beim Treffpunkt bekannt (nur Vergleich, nie ins Log) */
    uint32_t map_ip;
    uint16_t map_port;
    int has_pre;          /* pre_*: Zuordnung vor dem letzten eindeutigen Wechsel */
    uint32_t pre_ip;
    uint16_t pre_port;
    unsigned revert_n;    /* zurueckgenommene Wechsel (eindeutig falsches Fenster, das Folgefenster korrigiert) */
    int remapped;         /* schon einmal neu gestanzt (remap_last gueltig) */
    double remap_last;    /* letzter Neu-Durchstich */
    int remap_pending;    /* Neu-Durchstich wartet auf die Drossel */
    int pending_reset;    /* ... und bekommt dann ein neues Budget */
    double drop_log_last; /* letzte Sammelzeile */
    unsigned drop_n;      /* verworfene BIND_ACK seit der letzten Logzeile */
    unsigned held_n;      /* gedrosselte Wechsel seit der letzten Logzeile */
    unsigned conflict_n;  /* widerspruechliche Fenster seit der letzten Logzeile */
} loc_bindack;

static __inline int loc_ba_may_punch(const loc_bindack *b, double now)
{
    return !b->remapped || now - b->remap_last >= LOC_BA_REMAP_MS;
}

/* Moeglicher Wechsel: PUNCH (+RESET) oder vorgemerkt. */
static __inline int loc_ba_remap(loc_bindack *b, double now, int reset)
{
    int r;
    if (!loc_ba_may_punch(b, now)) {
        b->remap_pending = 1;
        b->pending_reset |= reset;
        b->held_n++;
        return 0;
    }
    r = LOC_BA_R_PUNCH | ((reset || b->pending_reset) ? LOC_BA_R_RESET : 0);
    b->remapped = 1;
    b->remap_last = now;
    b->remap_pending = 0;
    b->pending_reset = 0;
    return r;
}

/* Fenster auswerten und schliessen.
 * Eindeutig falsches Fenster (Fenster schloss vor dem echten BIND_ACK - RTT ueber 300 ms vor dem Binden, zwei
 * Paar-Ereignisse kurz hintereinander - und enthielt nur eine Faelschung): es wird wie ein Wechsel behandelt. Nennt das
 * naechste eindeutige Fenster innerhalb der Drossel wieder die Zuordnung davor, ist das eine Ruecknahme: Zuordnung
 * zurueck, kein weiterer Neu-Durchstich, kein weiteres Budget. Bestaetigt ein eindeutiges Fenster die bekannte
 * Zuordnung, entfaellt ein nur aus Widerspruch vorgemerkter Neu-Durchstich. */
static __inline int loc_ba_close(loc_bindack *b, double now)
{
    int r = 0;
    int other;
    b->open = 0;
    if (b->n == 0) return 0;
    if (!b->differ && b->n <= LOC_BA_MAX) {
        r |= LOC_BA_R_BOUND;
        if (!b->known) {
            r |= LOC_BA_R_FIRST;
        } else if (b->w_ip != b->map_ip || b->w_port != b->map_port) {
            if (b->has_pre && b->w_ip == b->pre_ip && b->w_port == b->pre_port && !loc_ba_may_punch(b, now)) {
                b->remap_pending = 0; /* Ruecknahme innerhalb der Drossel */
                b->pending_reset = 0;
                b->has_pre = 0;
                b->revert_n++;
            } else {
                b->has_pre = 1;
                b->pre_ip = b->map_ip;
                b->pre_port = b->map_port;
                r |= loc_ba_remap(b, now, 1); /* eindeutiger eigener Wechsel */
            }
        } else if (b->remap_pending && !b->pending_reset) {
            b->remap_pending = 0; /* Widerspruch war keiner: bekannte Zuordnung bestaetigt */
        }
        b->known = 1;
        b->map_ip = b->w_ip;
        b->map_port = b->w_port;
    } else {
        b->conflict_n++;
        r |= LOC_BA_R_CONFLICT;
        other = b->differ || b->w_ip != b->map_ip || b->w_port != b->map_port;
        if (b->known && other) r |= loc_ba_remap(b, now, 0); /* vielleicht ein Wechsel: stanzen, nichts uebernehmen */
    }
    b->n = 0;
    b->differ = 0;
    return r;
}

/* Eigenes BIND2 gesendet: ein offenes Fenster wird ausgewertet, ein neues oeffnet (KEEPALIVE2 bekommt keine Antwort). */
static __inline int loc_ba_sent(loc_bindack *b, double now)
{
    int r = b->open ? loc_ba_close(b, now) : 0;
    b->sent_at = now;
    b->open = 1;
    b->n = 0;
    b->differ = 0;
    return r;
}

/* Steuerverbindung neu (Fortsetzung mit neuem udp_key oder Trennung): das offene Fenster gehoert zum alten BIND2 und
 * wird verworfen, ein vorgemerkter Neu-Durchstich auch (bei Trennung enden die Verbindungen, bei Fortsetzung bindet das
 * naechste BIND2 neu). Bekannte Zuordnung und Drossel bleiben: der UDP-Socket bleibt derselbe, ein Wechsel waehrend der
 * Pause wird so im ersten eindeutigen Fenster erkannt. */
static __inline void loc_ba_session(loc_bindack *b)
{
    b->open = 0;
    b->n = 0;
    b->differ = 0;
    b->remap_pending = 0;
    b->pending_reset = 0;
}

/* BIND_ACK von der Adresse des Treffpunkts: 1 = im Fenster gesammelt, 0 = verworfen (gezaehlt). */
static __inline int loc_ba_ack(loc_bindack *b, double now, uint32_t ip, uint16_t port)
{
    if (!b->open || now < b->sent_at || now - b->sent_at > LOC_BA_WIN_MS) {
        b->drop_n++;
        return 0;
    }
    if (b->n == 0) {
        b->w_ip = ip;
        b->w_port = port;
    } else if (ip != b->w_ip || port != b->w_port) {
        b->differ = 1;
    }
    if (b->n < 0x7FFFFFFF) b->n++;
    return 1;
}

/* Takt: Fensterende auswerten, einen vorgemerkten Neu-Durchstich nachholen. */
static __inline int loc_ba_tick(loc_bindack *b, double now)
{
    int r = 0;
    if (b->open && now - b->sent_at > LOC_BA_WIN_MS) r |= loc_ba_close(b, now);
    if (!(r & LOC_BA_R_PUNCH) && b->remap_pending && loc_ba_may_punch(b, now)) r |= loc_ba_remap(b, now, 0);
    return r;
}

/* Takt: 1 = Sammelzeile (verworfene, widerspruechliche) jetzt schreiben; der Aufrufer liest die Zaehler und setzt sie
 * auf 0. */
static __inline int loc_ba_drop_log_due(loc_bindack *b, double now)
{
    if ((!b->drop_n && !b->conflict_n) || now - b->drop_log_last < LOC_BA_LOG_MS) return 0;
    b->drop_log_last = now;
    return 1;
}

#endif
