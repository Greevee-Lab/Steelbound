/* W786 WATCHDOG-MUTE: Auftragskern des Diagnose-Threads.
 *
 * Befund (BERICHT_M2 W784/W786): Der Watchdog-Thread fuehrte die Stack-Forensik (W644-Fruehforensik, STALL-Stacks)
 * selbst aus - Symbolinitialisierung (DbgHelp, laedt die Symboldateien aller Module), Thread anhalten, Stack-Walk.
 * Blieb ein Schritt haengen (Datei-/E/A-Stillstand, Sperre), verstummte der Watchdog bis zum Prozessende: keine
 * 5-s-Zeilen, kein LOCLAT/LOCHITCH-SUM, kein STALL, kein Haenger-Bericht.
 *
 * Regel: Der Watchdog entscheidet nur und gibt die Forensik als Auftrag an einen eigenen Diagnose-Thread. Er wartet nie
 * darauf; ist der Diagnose-Thread belegt, wird der Auftrag verworfen (gezaehlt). Haengt ein Auftrag laenger als
 * hang_ms, meldet der Watchdog das einmal mit Auftrag und Schritt, und spaeter, wenn der Auftrag doch endet.
 *
 * Rein (nur Interlocked, keine Zeitquelle, kein Log): Zeit kommt als Parameter, damit perfrep_selftest den Kern prueft.
 * Schreiber: post/check nur der Watchdog-Thread, take/mark/done nur der Diagnose-Thread. */
#ifndef WD_FX_H
#define WD_FX_H

#include <windows.h>

enum { WDFX_NONE = 0, WDFX_EARLY = 1, WDFX_STALL_FULL = 2, WDFX_STALL_EIP = 3 };          /* Auftraege */
enum { WDFX_S_IDLE = 0, WDFX_S_SYM = 1, WDFX_S_SUSP = 2, WDFX_S_WALK = 3, WDFX_S_HOST = 4 }; /* Schritte */
enum { WDFX_EV_NONE = 0, WDFX_EV_HANG = 1, WDFX_EV_FREE = 2 };                            /* check() */

#define WDFX_HANG_MS 10000u /* Diagnose-Auftrag laenger als 10 s = haengt (Meldung, Watchdog laeuft weiter) */
#define WDFX_FN static __inline

typedef struct {
    volatile LONG job;          /* wartender Auftrag (0 = keiner) */
    volatile LONG run;          /* laufender Auftrag (0 = frei) */
    volatile LONG step;         /* Schritt des laufenden Auftrags */
    volatile LONG seq;          /* Nummer des laufenden bzw. letzten Auftrags */
    volatile LONG64 t0;         /* Beginn des laufenden Auftrags (ms) */
    volatile LONG64 dur;        /* Dauer des letzten beendeten Auftrags (ms) */
    unsigned hang_ms;           /* 0 = WDFX_HANG_MS */
    /* nur Watchdog-Thread */
    LONG warned_seq;            /* Auftrag, dessen Haengen gemeldet ist */
    int warn_open;              /* Haengen gemeldet, Ende noch nicht */
    unsigned skipped;           /* verworfene Auftraege (Diagnose belegt) */
} wdfx_state;

/* Watchdog: Auftrag abgeben, nie warten. 1 = angenommen, 0 = verworfen (Diagnose-Thread belegt). */
WDFX_FN int wdfx_post(wdfx_state *s, LONG job)
{
    if (s->run != 0 || InterlockedCompareExchange(&s->job, job, 0) != 0) {
        s->skipped++;
        return 0;
    }
    return 1;
}

/* Diagnose-Thread: naechsten Auftrag uebernehmen (0 = keiner). */
WDFX_FN LONG wdfx_take(wdfx_state *s, unsigned long long now)
{
    LONG job = InterlockedExchange(&s->job, 0);
    if (!job) { return 0; }
    InterlockedExchange64(&s->t0, (LONG64)now);
    InterlockedExchange(&s->step, WDFX_S_IDLE);
    InterlockedIncrement(&s->seq);
    InterlockedExchange(&s->run, job);
    return job;
}

WDFX_FN void wdfx_mark(wdfx_state *s, LONG step)
{
    InterlockedExchange(&s->step, step);
}

WDFX_FN void wdfx_done(wdfx_state *s, unsigned long long now)
{
    InterlockedExchange64(&s->dur, (LONG64)(now - (unsigned long long)s->t0));
    InterlockedExchange(&s->step, WDFX_S_IDLE);
    InterlockedExchange(&s->run, 0);
}

/* Watchdog, je Takt: WDFX_EV_HANG einmal je haengendem Auftrag (age = bisherige Dauer, job/step = wo),
 * WDFX_EV_FREE, wenn ein gemeldeter Auftrag doch endet (age = Gesamtdauer). */
WDFX_FN int wdfx_check(wdfx_state *s, unsigned long long now, unsigned *age, LONG *job, LONG *step)
{
    LONG r = s->run, q = s->seq;
    unsigned lim = s->hang_ms ? s->hang_ms : WDFX_HANG_MS;
    if (s->warn_open && (r == 0 || q != s->warned_seq)) {
        s->warn_open = 0;
        if (age) { *age = (unsigned)s->dur; }
        return WDFX_EV_FREE;
    }
    if (r != 0 && q != s->warned_seq && now - (unsigned long long)s->t0 >= lim) {
        s->warned_seq = q;
        s->warn_open = 1;
        if (age) { *age = (unsigned)(now - (unsigned long long)s->t0); }
        if (job) { *job = r; }
        if (step) { *step = s->step; }
        return WDFX_EV_HANG;
    }
    return WDFX_EV_NONE;
}

WDFX_FN const char *wdfx_job_name(LONG job)
{
    return job == WDFX_EARLY ? "Fruehforensik" : job == WDFX_STALL_FULL ? "STALL-Stacks" : job == WDFX_STALL_EIP ? "STALL-EIP" : "?";
}

WDFX_FN const char *wdfx_step_name(LONG step)
{
    switch (step) {
    case WDFX_S_SYM: return "Symbole laden";
    case WDFX_S_SUSP: return "Thread anhalten/Kontext";
    case WDFX_S_WALK: return "Stack/Symbole";
    case WDFX_S_HOST: return "Fenster/Threads";
    default: return "Beginn";
    }
}

#endif
