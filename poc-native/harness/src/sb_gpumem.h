/* sb_gpumem.h - W780 GPU-VRAM-32BIT: eigener Grafikspeicher einer GPU als 64-Bit-Wert, auch im 32-Bit-Prozess.
 *
 * DXGI_ADAPTER_DESC.DedicatedVideoMemory ist SIZE_T, im 32-Bit-Prozess also 32 Bit breit: ab 4 GB ist der Wert falsch
 * (RTX 4090 mit 24 GB lieferte "3 GB"). Quelle hier: der Grafikkern selbst, D3DKMTQueryAdapterInfo(KMTQAITYPE_GETSEGMENTSIZE)
 * ueber die Adapter-LUID aus DXGI - dieselbe Groesse, aus der DXGI den Wert bildet, aber in ULONGLONG-Feldern
 * (D3DKMT_SEGMENTSIZEINFO). Die Funktionen werden zur Laufzeit aus gdi32.dll geholt (ab Windows 8; Wine/Proton stellen
 * sie je nach Version bereit). Fehlt der Weg, ist der Wert "unbekannt" (0) - nie der 32-Bit-Wert aus DXGI.
 *
 * Nicht benutzt: IDXGIAdapter3::QueryVideoMemoryInfo(LOCAL).Budget ist das Speicherbudget, das das Betriebssystem dem
 * Prozess gerade zugesteht (haengt von anderen Programmen ab, unter Windows deutlich kleiner als der Gesamtspeicher),
 * keine Kartengroesse - als Klasse waere eine 24-GB-Karte je nach Lage "16 GB". Keine Registry-Suche nach Geraetenamen.
 *
 * Gemeinsam fuer sb_emu.dll (Render-Log, Absturzbericht, Fotomodus, Leistungsbericht), Launcher (Diagnosepaket) und
 * Selbsttests. Keine Allokation, kein Log. */
#ifndef SB_GPUMEM_H
#define SB_GPUMEM_H
#include <windows.h>

enum { SB_GM_SRC_NONE = 0, SB_GM_SRC_KMT = 1, SB_GM_SRC_DESC64 = 2 };

typedef struct sb_gpumem {
    unsigned long long ded; /* eigener Grafikspeicher in Byte, 0 = unbekannt */
    int src;                /* SB_GM_SRC_*: woher der Wert stammt */
} sb_gpumem_t;

/* Echter eigener Grafikspeicher des Adapters mit dieser LUID (aus DXGI_ADAPTER_DESC.AdapterLuid). desc_ded ist
 * DedicatedVideoMemory aus derselben Beschreibung; er wird nur genommen, wenn SIZE_T 64 Bit breit ist (64-Bit-Prozess).
 * Rueckgabe 1 = bekannt, 0 = unbekannt (o->ded = 0). */
int sb_gpumem_query(const LUID *luid, SIZE_T desc_ded, sb_gpumem_t *o);

/* Reine Auswahlregel (Selbsttest): kmt_ok/kmt_ded = Ergebnis der D3DKMT-Abfrage, desc_ded/desc_bits = DXGI-Wert und
 * Breite von SIZE_T in Bit. Rueckgabe Byte (0 = unbekannt), *src = Quelle. */
unsigned long long sb_gpumem_pick(int kmt_ok, unsigned long long kmt_ded, unsigned long long desc_ded, unsigned desc_bits,
                                  int *src);

/* Byte -> MB (abgerundet), gesaettigt auf 0xFFFFFFFF; 0 bleibt 0 (unbekannt). */
unsigned sb_gpumem_mb(unsigned long long bytes);

/* Kurzname der Quelle fuers Log: "kmt", "dxgi64", "unbekannt". */
const char *sb_gpumem_src_name(int src);

/* W233-Grenzen der Fotomodus-Zwischenziele aus dem Grafikspeicher (Byte, 0 = unbekannt):
 * Einzelressource <= min(max(128 MB, 1/4 VRAM), 2048 MB), Summe <= min(3 GB, 60 % VRAM), mindestens 256 MB.
 * Unbekannt: 2048 MB / 3 GB (wie ohne Abfrage). */
void sb_gpumem_photo_limits(unsigned long long ded, double *res_max, double *total_max);

#endif
