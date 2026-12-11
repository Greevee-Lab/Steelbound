#pragma once
/* sb_perfrep.h - W768 PERF-REPORT: Sammler des anonymen Leistungsberichts im Spiel (nur mit perf_report=1 oder 2).
 *
 * Ohne Zustimmung (perf_report=0, Standard bis gefragt; 1 = sammeln, Launcher zeigt vor dem ersten Senden, 2 = senden) gibt es keinen Zustand, keine Messung und keine Datei: der
 * erste Aufruf loescht eine alte Warteschlange und Ablage (Zustimmung zurueckgezogen), danach kostet jeder Hook einen
 * int-Test. Mit Zustimmung liest der Sammler die Messpunkte der Leistungsanzeige mit (sb_perfhud.c: Bildzeit,
 * Present-Aufruf, Spiel-Tick-Anteile, GPU-Zeit per Timestamp-Query) - nur Zeiten, nie Spielspeicher schreiben, nie
 * Eingaben; Spielzustand und Netz-Timing bleiben unberuehrt.
 *
 * Phasen: Menue (LoC inkl. Lobby), Mission/Match ruhig, Kampf (LoC: Geschosse der Waffen im Flug in den letzten 3 s,
 * Geschossliste loc_proj; SB: keine Kampf-Erkennung, alles Mission). Je Sekunde Kontext (Bots, Einheiten, Spieler,
 * Zwischenbilder) und Problemfenster (sbpr_pwin). Missions-/Matchstarts: SB Ladebildschirm bis Mission, LoC Mission
 * gemeldet bis erster Lockstep-Rahmen (davon Warten = Bilder in normaler Bildzeit, das Spiel laedt nicht mehr).
 *
 * Am geordneten Ende (Fenster zu, d3d11_render.c) eine Zeile in perf_report_q.txt (Ausgabeordner). Gesendet wird nie
 * aus dem Spiel waehrend einer Mission: LoC beim naechsten Anmelden am Treffpunkt (loc_tun_netrep.c), sonst der
 * Launcher nach dem Spielende (launcher_netrep_q.c). */
#ifdef __cplusplus
extern "C" {
#endif

extern volatile int g_sbpr_on; /* 1 = Zustimmung und Sammler bereit (Hot-Path-Test) */

void sb_perfrep_frame(double ft_ms, double pres_ms, unsigned skip_tot, double tgt_ms); /* je echtem Present */
void sb_perfrep_tick(double period, double busy, double game, double render, double interp, double pres); /* je Spiel-Tick */
void sb_perfrep_gpu(double ms);  /* GPU-Zeit eines gezeigten Bildes */
void sb_perfrep_exit(void *hwnd); /* geordnetes Ende (UI-Thread, hwnd = Spielfenster): Bericht bauen und einreihen (einmal, nie warten) */
int sb_perfrep_wanted(void);     /* perf_report=1/2 (Messung der Leistungsanzeige einschalten) */

#ifdef __cplusplus
}
#endif
