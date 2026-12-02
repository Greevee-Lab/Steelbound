/* sb_cfgline.h - W664 MONQ-CLEAR2: gemeinsame Zeilenregel der cfg-Schreiber (Launcher launcher_cfg.c
 * lcfg_save_user_ex, Spiel sb_overlay.c sb_ovl_cfg_write), reine Funktionen ohne Globals (Selbsttests).
 *
 * Beide Leser (hcfg.c, launcher_cfg.c lcfg_load_file) lassen bei doppeltem Schluessel die LETZTE Zeile gewinnen,
 * die Schreiber ersetzten aber nur die ERSTE. Stand ein Schluessel zweimal in user.cfg (W664-Befund: ESC schrieb
 * monitor_quality ueber zwei Tabellenzeilen zweimal), blieb die zweite Zeile mit dem alten Wert stehen und
 * gewann beim naechsten Start - die Wahl im Launcher ging verloren. Regel deshalb fuer jeden Schreiber: erste
 * Zeile eines verwalteten Schluessels ersetzen, jede weitere Zeile desselben Schluessels faellt weg (wie schon
 * lcfg_write_player_block). So heilt jede alte Datei beim naechsten Speichern. ASCII only. */
#ifndef SB_CFGLINE_H
#define SB_CFGLINE_H

#include <string.h>

/* 1 = Zeile (ohne Zeilenende) setzt key ("  key = wert"). */
static __inline int sb_cfg_line_is_key(const char *line, const char *key)
{
    size_t n;
    if (!line || !key || !key[0]) { return 0; }
    line += strspn(line, " \t");
    n = strlen(key);
    if (strncmp(line, key, n) != 0) { return 0; }
    line += n + strspn(line + n, " \t");
    return *line == '=';
}

/* Was mit der Zeile passiert: Rueckgabe Index i des Schluessels keys[i] (0..nk-1) und *act = 1 (ersetzen, erstes
 * Vorkommen, done[i] wird gesetzt) bzw. 2 (verwerfen, Dublette); -1 und *act = 0 = fremde Zeile, unveraendert. */
static __inline int sb_cfg_line_act(const char *line, const char *const *keys, int nk, int *done, int *act)
{
    int i;
    *act = 0;
    for (i = 0; i < nk; i++) {
        if (sb_cfg_line_is_key(line, keys[i])) {
            *act = done[i] ? 2 : 1;
            done[i] = 1;
            return i;
        }
    }
    return -1;
}

#endif
