#pragma once
/* loc_slowpc.h - W859 SLOW-PC (GitHub #259): Langsamer-PC-Warnung im LoC-Netzspiel (online und System Link).
 *
 * Erkennt (Regeln loc_slowpc_core.h), dass der eigene Rechner den Missionstakt (20 Ticks/s) laenger nicht haelt und
 * damit im Lockstep alle Mitspieler bremst - abgegrenzt vom Warten auf Mitspieler/Netz. Dann:
 *  - Banner ueber notify_post (NF_WARN, Schluessel "perf.slowpc"): beim ersten Mal, danach hoechstens alle 5 min;
 *  - Datei slow_pc.txt im Ausgabeordner (Zeitpunkt, Ticks/s, Bilder/s, Ursache GPU/CPU, Einstellungen) - der Launcher
 *    zeigt danach eine wegklickbare Warnung mit Rat (launcher_gui_slowpc.c).
 * Alles bleibt lokal: nichts wird gesendet, keine Eingaben, nur Zahlen. Schalter loc_slowpc_warn (Standard 1).
 * Bild-/Tick-/GPU-Zeiten kommen aus der Leistungsanzeige (sb_perfhud.c misst, solange loc_slowpc_meas() 1 ist - nur in
 * einer Netz-Mission). */
#ifdef __cplusplus
extern "C" {
#endif

int loc_slowpc_meas(void); /* 1 = Messung der Leistungsanzeige gebraucht (Netz-Mission laeuft) */
void loc_slowpc_frame(double ft_ms, double pres_ms);                               /* je echtem Present */
void loc_slowpc_tick(double period, double busy, double game, double render, double interp, double pres); /* je Tick */
void loc_slowpc_gpu(double ms);                                                    /* GPU-Zeit eines gezeigten Bildes */
/* Abtastung (loc_netwarn.c, 4x/s): net = eigener Transport mit >= 1 Mitspieler, match = Mission laeuft,
 * hold = Stillstand gehalten (Mitspieler weg), wait_ms = zugeordnete Lockstep-Wartezeit gesamt (W726). */
void loc_slowpc_sample(unsigned now_ms, int net, int match, int hold, unsigned wait_ms);
void loc_slowpc_exit(void); /* geordnetes Ende: laufende Episode in die Datei */

#ifdef __cplusplus
}
#endif
