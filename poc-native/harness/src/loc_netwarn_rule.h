/* loc_netwarn_rule.h - W726 NET-INDICATOR: Regeln des Netz-Hinweises (wer stoert das Spiel und warum).
 *
 * Reines Modul ohne Spielspeicher, Log, Konfiguration oder Zeichnung (Selbsttest tests/loc_net_selftest.c, Fall W726).
 * Eingabe je Abtastung (Zeit von aussen): Messwerte je Mitspieler aus dem Transport (RTT, Schwankung, Verlust, Alter des
 * letzten Pakets), dem Halten von Stillstaenden (W519) und der Lockstep-/Rollback-Zuordnung (wessen Eingaben fehlen).
 * Ausgabe: hoechstens LNW_LINES Meldungen (Art, wer, Wert, Deckung fuer Ein-/Ausblenden) - die Anzeige (loc_netwarn.c)
 * macht daraus Text und waehlt den Platz. Nur Anzeige: nichts hier wirkt auf Spielzustand, Lockstep oder Rollback.
 *
 * Schwellen (begruendet mit dem steelnet-netlog 21.11.-05.12., BERICHT_M2 W726):
 *  - hoher Ping: RTT >= 300 ms 5 s am Stueck (zurueck unter 270 ms); einmal 6 s, danach erst wieder nach 3 min Pause
 *    (23 von 38 Matches liefen mit 200-300 ms ohne Abbruch - hoher Ping allein ist kein Fehler, niedrigster Vorrang).
 *  - Paketverlust: >= 5 % 3 s am Stueck (Leitungsnote "poor" W707), aus unter 2 % fuer 5 s; wie Ping einmal 8 s, danach
 *    erst nach 2 min Pause (Labor W726: der Transport fing 8-12 % ohne jeden Stau ab - bremst Verlust das Spiel, meldet das
 *    "bremst das Match").
 *  - Verbindung unruhig: zwei Aussetzer >= 1 s binnen 20 s, ein Aussetzer >= 2 s oder Schwankung >= 60 ms 3 s am
 *    Stueck; aus nach 10 s ohne Aussetzer und Schwankung < 40 ms.
 *  - bremst das Match (nur im Match): in mindestens 3 der letzten 5 Sekunden je >= 100 ms Wartezeit auf die Eingaben
 *    dieses Mitspielers (ein einzelner Ruckler fuellt hoechstens 2 Sekunden - bleibt unsichtbar); aus, wenn keine der
 *    letzten 5 Sekunden mehr >= 50 ms hat.
 *  - Verbindung weg: Spielstrom >= 4 s still (gehaltener Stillstand W519) mit Restzeit; danach "ist zurueck" 4 s. Ein so
 *    gemeldeter Aussetzer zaehlt nicht noch als "unruhig"; nach jedem Aussetzer 30 s kein "Verlust" (Labor W726: der
 *    Verlust-Schaetzer zeigt danach 24-32 % - die Pakete des Aussetzers selbst, derselbe Vorfall); dasselbe nach jeder
 *    Empfangsluecke >= 250 ms (kurze Aussetzer, die als "bremst" gemeldet werden).
 * Zuordnung: Mitspieler-Werte (RTT, Verlust, Unruhe) gehoeren zur Strecke zwischen zwei Rechnern. Sind alle (>= 2)
 * Mitspieler betroffen, liegt es am eigenen Rechner ("Your connection"); ist nur ein Mitspieler da, laesst sich die
 * Seite nicht belegen -> neutraler Text ohne Namen. Fehlende Eingaben (Lockstep/Rollback) und stille Spielstroeme sind
 * dem Mitspieler direkt zugeordnet (wessen Rahmen fehlen); fehlen die aller (>= 2), ist es die eigene Seite. Mit nur
 * einem Mitspieler gilt "bremst" nur dann als seins, wenn der Transport ihn in diesen Sekunden durchgehend hoerte (keine
 * Empfangsluecke >= 250 ms: seine Eingaben kamen spaet, die Leitung lief) - sonst war es die Leitung -> neutral.
 * Jede sichtbare Meldung bleibt mindestens LNW_MIN_SHOW_MS stehen, blendet in LNW_FADE_IN_MS ein und in
 * LNW_FADE_OUT_MS aus (kein Flackern). */
#pragma once
#include <stdint.h>

#define LNW_MAXP 11  /* Mitspieler je Abtastung (W788: TUN_MAX_LINKS - 1; vorher 8 - in einer 10er-Lobby fehlte der 9. Mitspieler) */
#define LNW_LINES 3  /* hoechstens so viele Zeilen gleichzeitig */
#define LNW_TRACK 12 /* angezeigte bzw. auslaufende Meldungen */

/* Schwellen (siehe oben) */
#define LNW_PING_ON 300
#define LNW_PING_OFF 270
#define LNW_PING_ON_MS 5000
#define LNW_PING_SHOW_MS 6000
#define LNW_PING_COOL_MS 180000
#define LNW_LOSS_ON 50  /* Promille */
#define LNW_LOSS_OFF 20
#define LNW_LOSS_ON_MS 3000
#define LNW_LOSS_OFF_MS 5000
#define LNW_LOSS_SHOW_MS 8000
#define LNW_LOSS_COOL_MS 120000
#define LNW_JIT_ON 60
#define LNW_JIT_OFF 40
#define LNW_JIT_ON_MS 3000
#define LNW_DROP_MS 1000      /* so lange ohne Paket = Aussetzer (Lebenszeichen alle 200 ms, LNQ_OUT_MS) */
#define LNW_DROP_LONG_MS 2000 /* ein Aussetzer dieser Laenge reicht */
#define LNW_DROP_WIN_MS 20000 /* sonst zwei in diesem Fenster */
#define LNW_UNST_OFF_MS 10000
#define LNW_SETTLE_MS 30000  /* nach einem Aussetzer so lange kein "Verlust" (der Schaetzer zaehlt die Pakete des Aussetzers mit) */
#define LNW_SLOW_NB 5         /* Sekunden-Eimer */
#define LNW_SLOW_ON_MS 100    /* Wartezeit je Sekunde ... */
#define LNW_SLOW_ON_NB 3      /* ... in so vielen der letzten LNW_SLOW_NB Sekunden */
#define LNW_SLOW_OFF_MS 50
#define LNW_LOST_MS 4000
#define LNW_BACK_MS 4000
#define LNW_MIN_SHOW_MS 4000
#define LNW_FADE_IN_MS 250
#define LNW_FADE_OUT_MS 800

/* Arten, aufsteigend nach Vorrang */
enum { LNW_K_NONE = 0, LNW_K_PING, LNW_K_UNSTABLE, LNW_K_LOSS, LNW_K_SLOW, LNW_K_LOST, LNW_K_BACK, LNW_K_N };
/* Wer: Mitspieler (Name), eigene Seite, nicht zuordenbar (neutral, ohne Namen) */
enum { LNW_WHO_PEER = 0, LNW_WHO_SELF = 1, LNW_WHO_ANON = 2 };

typedef struct lnw_peer_in {
    uint32_t id;       /* Kennung des Mitspielers (vip), != 0 */
    int up;            /* Verbindung steht */
    int rtt_ms;        /* geglaettete RTT, < 0 unbekannt */
    int jit_ms;        /* Schwankung (RTTVAR), < 0 unbekannt */
    int loss_pm;       /* Verlust (schlechtere Richtung), Promille, < 0 unbekannt */
    int rx_age_ms;     /* seit dem letzten Paket, < 0 unbekannt */
    unsigned slow_ms;  /* Summe der Wartezeit auf seine Eingaben (monoton, Lockstep/Rollback); Ruecksprung = neue Mission */
    unsigned rx_gaps;  /* Empfangsluecken >= 250 ms (monoton, Transport): Leitung war still */
} lnw_peer_in;

typedef struct lnw_in {
    unsigned now_ms;   /* monotone Zeit */
    int in_match;      /* Mission laeuft (nur dann "bremst das Match") */
    int npeer;
    lnw_peer_in p[LNW_MAXP];
    unsigned self_slow_ms; /* Wartezeit, in der die Eingaben aller (>= 2) Mitspieler fehlten (monoton) */
    unsigned stall_ms;     /* Wartezeit insgesamt (monoton, Lockstep-Stau bzw. Rollback-Zeitabgleich) */
    /* W519 gehaltener Stillstand (locnet_hold_info): Stroeme gehalten / insgesamt, laengste Luecke (Mitspieler, Stille,
     * Restzeit), Ende mit Fortsetzung (back_id != 0, einmalig) */
    int hold_active, hold_tracked;
    uint32_t hold_id;
    int hold_silent_ms, hold_left_ms;
    uint32_t back_id;
} lnw_in;

/* Eine Meldung (Schnittstelle zur Anzeige; spaeter Quelle fuer das allgemeine Hinweis-System #226) */
typedef struct lnw_msg {
    int kind;          /* LNW_K_* */
    int who;           /* LNW_WHO_* */
    uint32_t id;       /* Mitspieler bei LNW_WHO_PEER, sonst 0 */
    int value;         /* ms (Ping), Prozent (Verlust), Sekunden (Restzeit), sonst 0 */
    int prio;          /* Vorrang (hoeher = wichtiger) */
    float alpha;       /* Deckung 0..1 (Ein-/Ausblenden) */
    unsigned age_ms;   /* seit dem Erscheinen */
} lnw_msg;

/* Zustand je Mitspieler (intern) */
typedef struct lnw_pst {
    uint32_t id;
    int used;
    unsigned seen_ms;                   /* letzte Abtastung mit diesem Mitspieler */
    unsigned on_t[LNW_K_N];             /* Bedingung "an" erfuellt seit (0 = nein) */
    unsigned off_t[LNW_K_N];            /* Halte-Bedingung verloren seit (0 = haelt) */
    unsigned char act[LNW_K_N];         /* aktiv */
    int val[LNW_K_N];
    unsigned show_t[LNW_K_N], cool_t[LNW_K_N]; /* Einmal-Einblendung (Ping, Verlust): sichtbar bis / erneut fruehestens ab */
    int in_drop;
    unsigned drop_t0;                   /* Beginn des laufenden Aussetzers */
    unsigned drop_end[4];               /* Ende der letzten Aussetzer (Ring) */
    unsigned drop_len[4];
    int drop_n;
    unsigned out_end;                   /* Ende des letzten Aussetzers (0 = keiner) */
    int drop_lost;                      /* laufender Aussetzer wurde schon als "Verbindung weg" gemeldet */
    unsigned gap_seen, gap_t;           /* zuletzt gesehene Zahl der Empfangsluecken / Zeit der letzten neuen (0 = keine) */
    int gap_init;
    int slow_line;                      /* laufende Bremser-Episode hatte stille Leitung (bleibt bis zu ihrem Ende) */
    unsigned char coll[LNW_K_N];        /* Lage war als "eigene Verbindung" zusammengefasst - bis zu ihrem Ende kein Name */
    unsigned slow_last, slow_have;
    unsigned short bk[LNW_SLOW_NB];     /* Wartezeit je Sekunde (ms), [0] = juengste abgeschlossene */
    unsigned bk_acc;
    unsigned char bkg[LNW_SLOW_NB];     /* Empfangsluecken >= 250 ms je Sekunde (gleiche Eimer) */
    unsigned gap_last, gap_acc;
    unsigned short eff[LNW_SLOW_NB];    /* zugeordnete Wartezeit je Sekunde (lnw_slow_assign) */
} lnw_pst;

typedef struct lnw_track {
    int used, kind, who;
    uint32_t id;
    int value, prio;
    unsigned t_show, t_last, t_fade; /* erschienen / zuletzt gewollt / Ausblenden ab (0 = nein) */
} lnw_track;

typedef struct lnw_state {
    lnw_pst p[LNW_MAXP + 1];  /* [LNW_MAXP] = eigene Seite (Wartezeit auf alle) */
    lnw_track t[LNW_TRACK];
    unsigned bk_t0;                    /* gemeinsamer Sekundentakt der Eimer */
    int bk_have, t_have;
    unsigned short tbk[LNW_SLOW_NB];   /* Gesamt-Wartezeit je Sekunde */
    unsigned tacc, t_last;
    unsigned last_ms;
    int have;
    uint32_t lost_id; int lost_who;   /* zuletzt angezeigte "Verbindung weg" (fuer "ist zurueck") */
    unsigned lost_seen;
} lnw_state;

void lnw_reset(lnw_state *st);
/* Eine Abtastung (beliebiger Takt, typisch 4x/s). Rueckgabe = Zahl der Meldungen in out (<= max, <= LNW_LINES),
 * nach Vorrang sortiert. */
int lnw_step(lnw_state *st, const lnw_in *in, lnw_msg *out, int max);

/* Lockstep-Zuordnung (rein): je neuem Tick mit gestiegenem Stauzaehler die Wartezeit seit dem vorigen Tick (abzueglich
 * des Solltakts tick_ms je Tick) den Mitspieler-Plaetzen mit dem knappsten Ring zuschreiben (ihr Rahmen kam zuletzt).
 * Rueckgabe = zugeschriebene ms (0 = kein Stau), *blamed = Bitmaske der Plaetze. Gleichstand aller (>= 2) Mitspieler =
 * eigene Seite (*blamed = 0, *all = 1). */
typedef struct lnw_blame {
    int have;
    uint32_t tick, stall;
    unsigned t_ms;
} lnw_blame;
unsigned lnw_blame_step(lnw_blame *b, unsigned now_ms, uint32_t tick, uint32_t stall_total, const int *q, int npl,
                        uint32_t mask, int self, unsigned tick_ms, uint32_t *blamed, int *all);
