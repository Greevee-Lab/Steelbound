/* loc_hostmig.h - W520 HOSTMIG: Host-Wechsel der LoC-Lobby im Spiel (LOC_BOOT §96). */
#pragma once

/* Je Bild aus loc_render.c (nur LoC-Profil): Ereignis des Transports (host_changed) -> Hinweis; Lobby-Zustand des
 * Spiels beobachten (0x31 = Host verloren -> host_gone an den Dienst); Neuaufbau der Spiel-Session ueber das Menue-Pad
 * (neuer Host: Match erstellen, uebrige: suchen und beitreten). */
void loc_hostmig_frame(unsigned f);
/* W540 HOSTMIG-MEM: Hook am Aufruf des Lobby-Verteilers (FUN_00057710 in FUN_00057DA0) fuer den Wechsel im Spielspeicher.
 * Nur online (Treffpunkt), mit loc_host_migration=1 und loc_hostmig_mem=1, ohne loc_hostmig_rebuild; nach loc_net_install. */
void loc_hostmig_install(void);
/* Tasten des Neuaufbaus fuer das virtuelle Menue-Pad (loc_pad.c): Bit 0..3 = hoch/runter/links/rechts, 4 = START,
 * 8 = A, 9 = B. 0 ohne laufenden Neuaufbau. */
unsigned loc_hostmig_pad_bits(void);
