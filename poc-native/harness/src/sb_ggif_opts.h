#pragma once
/* sb_ggif_opts.h - W886 KORN-GIF-INGAME: eine Regel fuer die Korn-GIF-Einstellungen (W871 GRAIN-GIF-OPTS) in Client
 * (hcfg.c lesen, Foto-Panel sb_overlay.c) und Launcher (launcher_cfg.c, Karte "Fotos & Screenshots").
 *  - [photo] grain_gif_size: Hoehe der 16:9-Grenzbox, Stufen 360/540/720/1080 bzw. 0 = volle Aufnahmegroesse;
 *    jeder andere Wert -> 540 (Standard, <= 960x540 wie W756).
 *  - [photo] grain_gif_secs: Dauer 1..3 s (20 Bilder/s); ausserhalb -> 1 (Standard).
 *  - Schaetzung der Dateigroesse je GIF (1/10 MB) und der Satz dazu (Texte gui.gg_est/_full/_mem, Launcher und Panel).
 * Nur Kopfdatei (static), damit hcfg_selftest (bindet hcfg.c ein) und der Launcher ohne weitere Quelle auskommen. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define SB_GGIF_NSIZES 5
#define SB_GGIF_SIZE_DEF 540
#define SB_GGIF_SECS_MIN 1
#define SB_GGIF_SECS_MAX 3
#define SB_GGIF_SECS_DEF 1

static const int kSbGgifSize[SB_GGIF_NSIZES] = { 360, 540, 720, 1080, 0 }; /* W871: 0 = Full */

/* Index der Stufe n in kSbGgifSize; unbekannt -> 1 (540) */
static __inline int sb_ggif_size_index(int n)
{
    int i;
    for (i = 0; i < SB_GGIF_NSIZES; i++) {
        if (kSbGgifSize[i] == n) { return i; }
    }
    return 1;
}

static __inline int sb_ggif_size_clamp(int n)
{
    return kSbGgifSize[sb_ggif_size_index(n)];
}

static __inline int sb_ggif_secs_clamp(int n)
{
    return (n >= SB_GGIF_SECS_MIN && n <= SB_GGIF_SECS_MAX) ? n : SB_GGIF_SECS_DEF;
}

/* naechste Stufe (dir > 0) bzw. vorige (dir < 0), im Kreis - Reihenfolge wie die Launcher-Liste */
static __inline int sb_ggif_size_step(int n, int dir)
{
    int i = sb_ggif_size_index(n);
    return kSbGgifSize[(i + (dir < 0 ? SB_GGIF_NSIZES - 1 : 1)) % SB_GGIF_NSIZES];
}

static __inline int sb_ggif_secs_step(int n, int dir)
{
    int s = sb_ggif_secs_clamp(n) + (dir < 0 ? -1 : 1);
    return s < SB_GGIF_SECS_MIN ? SB_GGIF_SECS_MAX : s > SB_GGIF_SECS_MAX ? SB_GGIF_SECS_MIN : s;
}

/* Schaetzung je GIF in 1/10 MB fuer die Stufe size_idx (0..4) und secs: je Sekunde fuer 16:9-Bilder der Stufe (Full:
 * 1080p-Fenster): Cockpit, nur die Monitore bewegen sich (~2,5 MB je Megapixel-Sekunde: SB 960x404 1,1 MB/s,
 * 1920x810 3,9 MB/s, 2560x1080 6,6 MB/s) | Korn ueber das ganze Bild (~13 MB je Megapixel-Sekunde: LoC-Aussenansicht
 * 960x404 4,6-5,0 MB/s) - Messung W756/W871 */
static __inline void sb_ggif_estimate(int size_idx, int secs, int *lo10, int *hi10)
{
    static const int kLo[SB_GGIF_NSIZES] = { 6, 13, 23, 52, 52 }, kHi[SB_GGIF_NSIZES] = { 30, 67, 119, 267, 267 };
    int i = (size_idx >= 0 && size_idx < SB_GGIF_NSIZES) ? size_idx : 1;
    secs = sb_ggif_secs_clamp(secs);
    *lo10 = kLo[i] * secs;
    *hi10 = kHi[i] * secs;
}

/* Satz zur Dateigroesse: fmt_est / fmt_full (je zwei %s) und mem (Hinweis Speichergrenze), dp = Dezimalzeichen */
static __inline void sb_ggif_estimate_text(int size_idx, int secs, const char *fmt_est, const char *fmt_full,
                                           const char *mem, char dp, char *out, size_t cap)
{
    int lo, hi;
    char a[16], b[16];
    if (size_idx < 0 || size_idx >= SB_GGIF_NSIZES) { size_idx = 1; }
    if (!dp) { dp = '.'; }
    sb_ggif_estimate(size_idx, secs, &lo, &hi);
    if (lo < 100) { _snprintf_s(a, sizeof a, _TRUNCATE, "%d%c%d", lo / 10, dp, lo % 10); } else { _snprintf_s(a, sizeof a, _TRUNCATE, "%d", (lo + 5) / 10); }
    if (hi < 100) { _snprintf_s(b, sizeof b, _TRUNCATE, "%d%c%d", hi / 10, dp, hi % 10); } else { _snprintf_s(b, sizeof b, _TRUNCATE, "%d", (hi + 5) / 10); }
    _snprintf_s(out, cap, _TRUNCATE, kSbGgifSize[size_idx] == 0 ? fmt_full : fmt_est, a, b);
    if (kSbGgifSize[size_idx] == 0 || (kSbGgifSize[size_idx] >= 1080 && secs >= 3)) { /* Speichergrenze moeglich */
        size_t n = strlen(out);
        _snprintf_s(out + n, cap - n, _TRUNCATE, " %s", mem);
    }
}
