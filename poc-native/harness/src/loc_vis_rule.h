/* loc_vis_rule.h - W740 LOC-RASTER-GUARD: Regeln fuer die Leser der Sichtkarte von Line of Contact (rein, ohne
 * Spielspeicher; Selbsttest loc_net_selftest Teil W740, Spiel-Selbsttest loc_vis_diag=2).
 *
 * Sichtkarte: 256x256-Rendertarget A8R8G8B8 (FUN_00038B80), Dauer-Lock pBits [0x300D70], Pitch [0x300D6C] = 1024,
 * also genau 0x10000 Zellen zu 4 Byte (256 KB). Je Bild zeichnet das Spiel vier Sichtfaecher (Byte 0..3) um den
 * Fensterursprung, die CPU liest danach je Grobzelle (100 m) des Kartenrasters ein Byte (Sichtbarkeit):
 *
 *   FUN_00046840 Byte 0, Mitte Position A [0x307348 + 12*[0x3071E0]], Ursprung [0x306BB4]/[0x3069B4]
 *   FUN_00046A00 Byte 1, Mitte Position B [0x308200 + 12*[0x3071E0]], Ursprung [0x3070F0]/[0x306C3C]  (0x46B5A)
 *   FUN_0003CEA0 Byte 2, Mitte Position A, Ursprung wie Byte 0
 *   FUN_0003D050 Byte 3, Mitte Position B, Ursprung wie Byte 1
 *
 * Zelle (x, z) -> Feinzelle (2x+1, 2z+1) (5000 Einheiten), Index lin = ((2z+1) - oz) * 256 - ox + (2x+1), gelesen
 * wird pBits + 0x20200 + Byte + 4 * lin, also Zelle 0x8080 + lin der Tabelle. Die Schleife laeuft ueber das Quadrat
 * Mitte +- r (r = Radius / 10000 bzw. / 2), geklemmt nur an den Kartengrenzen - nie am 256er-Fenster. Den
 * Ursprung schreibt der Spiel-Thread je Tick (FUN_00045AC0) aus dem Schreibpuffer [0x306A6C] der doppelt gepufferten
 * Positionen, die Mitte liest der Render-Thread aus dem Lesepuffer [0x3071E0]. Liegen beide weit auseinander, liegt
 * lin ausserhalb der Tabelle (Xbox: beliebiges RAM, Wirkung nur auf die Zeichenliste; Client: Zugriffsverletzung).
 *
 * loc_vis_in_table: Zelle 0x8080 + lin liegt in der Tabelle (vorzeichenlos, also auch negative/uebergelaufene).
 * loc_vis_window: Schleifengrenzen und lin-Bereich genau wie das Spiel (32-Bit-Arithmetik mit Ueberlauf). */
#ifndef LOC_VIS_RULE_H
#define LOC_VIS_RULE_H

#include <stdint.h>

#define LOC_VIS_CELLS 0x10000u  /* 256 x 256 Zellen */
#define LOC_VIS_CENTER 0x8080u  /* Zelle der Fenstermitte (pBits + 0x20200) */

static __inline int loc_vis_in_table(uint32_t lin)
{
    return (uint32_t)(lin + LOC_VIS_CENTER) < LOC_VIS_CELLS;
}

/* lin der Grobzelle (x, z) bei Fensterursprung (ox, oz) in Feinzellen; wie das Spiel ohne Ueberlaufpruefung. */
static __inline uint32_t loc_vis_lin(int32_t x, int32_t z, int32_t ox, int32_t oz)
{
    uint32_t fx = (uint32_t)(int32_t)((x * 10000 + 5000) / 5000); /* imul 0x68DB8BAD, sar 11: Division mit Abschneiden */
    uint32_t fz = (uint32_t)(int32_t)((z * 10000 + 5000) / 5000);
    return ((fz - (uint32_t)oz) << 8) - (uint32_t)ox + fx;
}

typedef struct {
    int32_t x0, x1, z0, z1;      /* Schleife x in [x0, x1), z in [z0, z1) */
    uint32_t cells, outside;     /* Zellen gesamt, davon ausserhalb der Tabelle */
    int32_t lin_lo, lin_hi;      /* kleinster/groesster lin (vorzeichenbehaftet gedeutet) */
} loc_vis_win_t;

/* cx/cz: Mittelzelle (bei den Lesern mit movsx bereits auf 16 Bit gekuerzt), r: Radius in Zellen, cols/rows:
 * Kartenraster [0x3069DC]/[0x306C6C], ox/oz: Fensterursprung. Gleiche Klemmung wie 0x46A87..0x46ABA. */
static __inline void loc_vis_window(int32_t cx, int32_t cz, int32_t r, int32_t cols, int32_t rows, int32_t ox, int32_t oz,
                                    loc_vis_win_t *w)
{
    int32_t d = r + r, x, z;
    w->x0 = cx - r;
    w->z0 = cz - r;
    if (w->x0 < 0) w->x0 = 0;
    if (w->z0 < 0) w->z0 = 0;
    if (d + w->x0 + 1 > cols) w->x0 = cols - d - 1;
    if (d + w->z0 + 1 > rows) w->z0 = rows - d - 1;
    w->x1 = d + w->x0 + 1;
    w->z1 = d + w->z0 + 1;
    w->cells = w->outside = 0;
    w->lin_lo = 0x7FFFFFFF;
    w->lin_hi = (int32_t)0x80000000;
    for (x = w->x0; x < w->x1; x++) {
        for (z = w->z0; z < w->z1; z++) {
            uint32_t lin = loc_vis_lin(x, z, ox, oz);
            w->cells++;
            if (!loc_vis_in_table(lin)) w->outside++;
            if ((int32_t)lin < w->lin_lo) w->lin_lo = (int32_t)lin;
            if ((int32_t)lin > w->lin_hi) w->lin_hi = (int32_t)lin;
        }
    }
}

#endif
