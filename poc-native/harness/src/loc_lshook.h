/* loc_lshook.h - W887 ROLLBACK-AUSBAU: Lockstep-Haken der Missionsschleife (nur LoC-Profil mit Netz-HLE).
 *
 * Aus der frueheren Rollback-Anbindung (loc_rollback.c/loc_rb_*.c, Archiv docs/ROLLBACK_ARCHIV.md) blieben nur die Teile,
 * die der Lockstep braucht (Verhalten wie bis 0.9 mit Rollback aus):
 *  - Feld-Warten @0x2F2F7: Vorgriff Sicht/Zielen (W613 loc_ls_instant_look), Weltanker der HUD-Marken (W643),
 *    Haenger-Zuordnung LOCHITCH je Lockstep-Rahmen (W469).
 *  - Entnahme FUN_0004E920: Bot-Plaetze (W660/W662), sonst Original.
 *  - eigener Rahmen FUN_0004EC80: Missionsbeginn (Vorlauf-Flag), Zeitstempel des letzten eigenen Rahmens (W420).
 *  - Regelung @0x1D0BF: Ringfuellstaende der Bot-Plaetze, dann Lockstep-Regler (loc_lsarb_game.c).
 * Logs nur Zaehler/Ticks, keine Eingaben. */
#pragma once

int loc_ls_install(void);       /* nach loc_sync_install/loc_pace_install (loc_boot.c), vor loc_lsarb_install */
void loc_ls_tick(int waited_s); /* Watchdog-Takt (Sekunden): LOCHITCH-SUM alle 10 s */
/* 1 = Entnahme-Haken @0x4E920 aktiv (Bots moeglich) */
int loc_ls_hooked(void);
/* 1 = seit Prozessstart wurde eine Lockstep-Mission begonnen (steigende Flanke des Vorlauf-Flags im eigenen Rahmen).
 * Bleibt bis zum Prozessende 1 - wie bis 0.9 der Missionszustand der frueheren Eingabeschicht (W474 CHATTABS). */
int loc_ls_in_mission(void);
/* Mitspieler der laufenden bzw. letzten Mission (Host: verbundene Plaetze, Client: Plaetze - 1), -1 = unbekannt */
int loc_ls_npeers(void);
/* Zahlen fuer das F11-Paket (Missionen, Mitspieler); 0 = Haken nicht installiert */
int loc_ls_diag(char *buf, int cap);
/* W469: je Lockstep-Rahmen (ls_record in loc_sync.c, Spiel-Thread): Abstand messen, bei Haenger LOCHITCH. stallf =
 * Stauframe-Zaehler des Spiels. Nur Ganzzahlen (laeuft im Thunk; x87-Stapel des Spiels bleibt unberuehrt). */
void loc_ls_hitch_frame(unsigned stallf);
/* W420 LOC-CLIPDUMP: GetTickCount|1 des letzten eigenen Rahmens (FUN_0004EC80), 0 = nie */
extern volatile long g_loc_ls_own_ms;
