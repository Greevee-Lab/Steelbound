#pragma once
/* render_vabudget.h - W746 INTEL-VA: Adressraum-Regel der Zwischenbild-Tick-Puffer (reine Rechnung, ohne D3D).
 *
 * Befund (Absturzberichte 0.8.0/0.9.0, BERICHT_M2 "W746"): Mit Intel-Grafik lag jeder Bericht mit Speicherangabe
 * ueber 3 GB belegtem Adressraum (32-Bit-Prozess, 4 GB). Die Tick-Puffer der Zwischenbilder belegten ab dem Start
 * fest 60 MB VB + 64 MB Stream 2 je Satz - ohne treibereigene Command Lists 8 Saetze plus 4 GPU-Kopien, zusammen
 * bis 1,5 GB, wo der Treiber DYNAMIC-/GPU-Puffer im Prozess abbildet (WARP-Nachstellung: LoC-Menue 3,6 GB).
 *
 * Regel: (1) Die Puffer wachsen nach dem gemessenen Bedarf eines Ticks (Bedarf + 1/4, auf 64 K gerundet, Deckel).
 * (2) Ein Puffer wird nur angelegt/vergroessert, wenn danach mindestens floor_mb Adressraum frei bleibt; sonst bleibt
 * der bisherige und zu grosse Ticks kommen ohne Zwischenbild (statt eines Treiberabsturzes). */
#ifdef __cplusplus
extern "C" {
#endif

#define SB_VAB_FLOOR_MB 768u /* Standard ip_va_floor_mb */

/* neuer Sollwert: want, wenn need hineinpasst; sonst need + need/4 auf 64 K gerundet, hoechstens max */
unsigned sb_vab_grow(unsigned want, unsigned need, unsigned max);
/* 1 = nach bytes bleiben mindestens floor_mb MB von avail frei (floor_mb 0 = immer) */
int sb_vab_room(unsigned long long avail, unsigned long long bytes, unsigned floor_mb);

/* W817 ISSUE-248: Feedback-Clip (F9) nur, wenn danach die Untergrenze frei bleibt. Bedarf = gemessene Spitze der
 * Aufnahme (Lesepuffer, 3 Staging-Texturen in Backbuffer-Groesse, MF-H264-Kodierer mit 2 Threads, JPG-Reserve):
 * gemessen +209 MB bei 2560x1440 (BERICHT_M2 "W817"), mit Reserve 256 MB. */
#define SB_VAB_CLIP_MB 256u
int sb_vab_clip_ok(unsigned long long avail, unsigned floor_mb);

#ifdef __cplusplus
}
#endif
