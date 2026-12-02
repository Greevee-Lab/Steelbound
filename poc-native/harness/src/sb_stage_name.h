/* sb_stage_name.h - W579 SB-ATMOS: Erkennen der Stage-Licht-Dateien (header-only, ohne Abhaengigkeiten,
 * auch im render_selftest). Quelltext ASCII.
 *
 * SB1:  D:\media\stgdata\stgdatNN.stg  (Spiel baut den Namen aus "%s%s%02d%s", Pfad/"stgdat"/Nummer/".stg")
 * LoC:  D:\media\StgData\std<v>_<nn>.stg bzw. alte std<nn>.stg
 * drel = Pfad relativ zur Laufwerkswurzel (krnl_file: "media\stgdata\stgdat05.stg", Gross/Klein beliebig).
 * Rueckgabe 1 = Stage-Datei; fname bekommt den Dateinamen (ohne Ordner, Schreibweise wie im Spiel),
 * *kind = 1 SB (STGDAT) bzw. 2 LoC (std). Nur Dateinamen aus [A-Za-z0-9_.], keine Pfadteile, sonst 0. */
#ifndef SB_STAGE_NAME_H
#define SB_STAGE_NAME_H
#include <stddef.h>
#include <string.h>

static int sb_stage_lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static int sb_stage_pfx(const char *s, const char *p)
{
    for (; *p; s++, p++) {
        if (sb_stage_lc((unsigned char)*s) != *p) { return 0; }
    }
    return 1;
}

static int sb_stage_name_ok(const char *drel, char *fname, size_t cap, int *kind)
{
    const char *fn = NULL, *dir = NULL, *s;
    size_t n, dn, k;
    if (kind) { *kind = 0; }
    if (!drel || !fname || cap < 2) { return 0; }
    fname[0] = '\0';
    for (s = drel; *s; s++) {
        if (*s == '\\' || *s == '/') { dir = fn; fn = s + 1; }
    }
    if (!fn || !*fn) { return 0; }
    if (!dir) { dir = drel; }
    dn = (size_t)(fn - 1 - dir);
    if (dn != 7 || !sb_stage_pfx(dir, "stgdata")) { return 0; } /* Ordner genau "stgdata" */
    n = strlen(fn);
    if (n < 8 || n >= cap || n > 32) { return 0; }
    if (!sb_stage_pfx(fn + n - 4, ".stg")) { return 0; }
    for (k = 0; k < n; k++) {
        int c = (unsigned char)fn[k];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) { return 0; }
    }
    if (sb_stage_pfx(fn, "stgdat")) {
        if (kind) { *kind = 1; }
    } else if (sb_stage_pfx(fn, "std")) {
        if (kind) { *kind = 2; }
    } else {
        return 0;
    }
    memcpy(fname, fn, n + 1);
    return 1;
}

#endif
