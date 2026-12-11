/* loc_tun_lq.c - W707 NET-POLISH: Leitungsqualitaet der Spielverbindungen (Transport-Seite).
 *
 * Zweck: Spieler und Support sollen sehen, ob ein Hakeln von der Leitung kommt (Verlust, Schwankung, Aussetzer) oder
 * nicht. Nichts wird daran geregelt - die Werte gehen nur in F3, den F11-Bericht und (mit Zustimmung) den Netzbericht.
 *
 * Aussetzer: eine bestehende Verbindung (Lebenszeichen alle 200 ms) bringt mindestens LNQ_OUT_MS kein Paket; gezaehlt
 * beim naechsten Paket (tl_lq_outage aus tl_rx). Takt 1x/s (tl_lq_tick): schlechteste verbundene Verbindung (Verlust
 * in Promille, schlechtere Richtung; RTTVAR), Bewertung locnet_line_grade, Sekunden der Mission je Stufe. Ein
 * Missionsbeginn (Spielzustand ueber game_fn) setzt die Mission-Werte zurueck. Alles unter t->cs, nur Zahlen. */
#include "loc_tun_int.h"

void tl_lq_outage(loctun *t, double gap_ms, double now)
{
    unsigned ms = gap_ms > 3600000.0 ? 3600000u : (unsigned)gap_ms;
    t->lq_tot_out++;
    t->lq_out_n++;
    if (ms > t->lq_out_max) t->lq_out_max = ms;
    t->lq_last_out = now > 0.0 ? now : 1.0;
    t->lq_last_out_ms = (int)ms;
    tl_logf(t, "LOCLINE: Aussetzer der Verbindung %u ms (kein Paket des Mitspielers) - in diesem Match %u", ms, t->lq_out_n);
}

void tl_lq_tick(loctun *t, double now)
{
    int i, nup = 0, loss = 0, jit = 0, mis = 0, since;
    loctun_game_info gi;
    if (now - t->lq_tick < 1000.0) return;
    t->lq_tick = now;
    for (i = 0; i < TUN_MAX_LINKS; i++) {
        const tlink *L = &t->links[i];
        int l;
        if (!L->used || !L->up || L->cid == 0) continue;
        nup++;
        l = L->loss_in > L->loss_peer ? L->loss_in : L->loss_peer;
        if (l > loss) loss = l;
        if ((int)(L->rttvar + 0.5) > jit) jit = (int)(L->rttvar + 0.5);
    }
    memset(&gi, 0, sizeof gi);
    if (t->game_fn && t->game_fn(&gi)) mis = gi.in_mission ? 1 : 0;
    if (mis && !t->lq_mis) { /* Missionsbeginn: Mission-Werte neu */
        t->lq_out_n = t->lq_out_max = t->lq_poor = t->lq_unst = t->lq_mis_s = 0;
        for (i = 0; i < TUN_MAX_LINKS; i++) t->links[i].out_n = 0; /* W788: Aussetzer je Verbindung im Match */
    }
    t->lq_mis = mis;
    since = t->lq_last_out > 0.0 ? (now - t->lq_last_out > 3600000.0 ? 3600000 : (int)(now - t->lq_last_out)) : -1;
    t->lq_loss = loss;
    t->lq_jit = jit;
    t->lq_grade = nup ? locnet_line_grade(loss, jit, since) : -1;
    if (mis && nup) {
        t->lq_mis_s++;
        if (t->lq_grade == LNQ_POOR) {
            t->lq_poor++;
            t->lq_tot_poor++;
        } else if (t->lq_grade == LNQ_UNSTABLE) {
            t->lq_unst++;
            t->lq_tot_unst++;
        }
    }
}

int loctun_lq_get(loctun *t, loctun_lq *o)
{
    double now;
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    o->grade = -1;
    o->since_out_ms = -1;
    if (!t) return 0;
    EnterCriticalSection(&t->cs);
    now = tl_now(t);
    o->grade = t->lq_grade;
    o->loss_pm = t->lq_loss;
    o->jit_ms = t->lq_jit;
    o->since_out_ms = t->lq_last_out > 0.0 ? (now - t->lq_last_out > 3600000.0 ? 3600000 : (int)(now - t->lq_last_out)) : -1;
    o->last_out_ms = t->lq_last_out_ms;
    o->out_n = t->lq_out_n;
    o->out_max_ms = t->lq_out_max;
    o->poor_s = t->lq_poor;
    o->unst_s = t->lq_unst;
    o->mis_s = t->lq_mis_s;
    o->tot_out = t->lq_tot_out;
    o->tot_poor = t->lq_tot_poor;
    o->tot_unst = t->lq_tot_unst;
    LeaveCriticalSection(&t->cs);
    return 1;
}
