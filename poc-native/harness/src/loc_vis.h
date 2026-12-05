/* loc_vis.h - W740 LOC-RASTER-GUARD: Leser der Sichtkarte von Line of Contact (Schutz, Diagnose, Selbsttest).
 * Regeln: loc_vis_rule.h. Installation: loc_boot.c (loc_xdk_internals, Bytevergleich). */
#ifndef LOC_VIS_H
#define LOC_VIS_H

#include <stdint.h>

#define LOC_VIS_NSITES 4

/* Lesestellen (je 15/16 Byte bis zum je, Bytevergleich in loc_boot.c) und Sprungziele (naked). */
#define LOC_VIS_SITE0 0x46992u /* FUN_00046840, Byte 0: mov eax,[0x300D70]; add edx,edi; cmp byte [eax+edx*4+0x20200],0 */
#define LOC_VIS_SITE1 0x46B52u /* FUN_00046A00, Byte 1: mov edx,[0x300D70]; add eax,edi; cmp byte [edx+eax*4+0x20201],0 */
#define LOC_VIS_SITE2 0x3CFD5u /* FUN_0003CEA0, Byte 2 (wie Byte 1, +0x20202) */
#define LOC_VIS_SITE3 0x3D185u /* FUN_0003D050, Byte 3 (wie Byte 1, +0x20203) */
void loc_vis_guard0(void);
void loc_vis_guard1(void);
void loc_vis_guard2(void);
void loc_vis_guard3(void);

/* DIAG (loc_vis_diag >= 1): Eintritt FUN_00048F40 (Render-Thread, je Bild vor 0x46840/0x46A00) bzw. Aufruf
 * FUN_00045AC0 in der Missionsschleife (0x2F210, Spiel-Thread, setzt den Fensterursprung). */
#define LOC_VIS_FRAME_SITE 0x48F40u
#define LOC_VIS_TICK_SITE 0x2F210u
void loc_vis_frame_hook(void);
void loc_vis_tick_hook(void);

/* Schalter loc_vis_guard uebernehmen (vor dem Setzen der Patches, loc_boot.c). */
void loc_vis_init(void);

/* Zaehler: Zugriffe ausserhalb der Tabelle je Lesestelle (ohne Lesen, Byte = 0). */
uint32_t loc_vis_outside_count(int site);

#endif
