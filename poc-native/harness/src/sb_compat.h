#pragma once
/* sb_compat.h - W713 PROTON-DIAG: Laufzeitumgebung erkennen (Windows / Wine / Proton / umu, DXVK oder wined3d,
 * Grafiktreiber-Familie, Shader-Compiler, Timer). Gemeinsam fuer sb_emu.dll und Steelbound.exe; einmal je Start im
 * Log (Zeilen "COMPAT:" und "COMPAT-GFX:"), im F11-Paket (Abschnitt [compat]), in Absturz-/Startberichten und als
 * Kurzkennung "compat" im opt-in-Absturzbericht (sb_crashtel.h).
 *
 * Datenschutz: nur Klassen und Versionen. Nie Pfade (STEAM_COMPAT_DATA_PATH usw. werden nur auf "gesetzt" geprueft
 * bzw. nur die Versionszeile der Proton-Prefix-Datei gelesen), nie Benutzer-/Rechnernamen, nie Adapter-Freitext ausser
 * im lokalen Log (der Adaptername steht dort schon seit W370).
 *
 * Erkennung: Wine = ntdll exportiert wine_get_version (Wine-Doku "Developer FAQ": so erkennt eine Anwendung Wine);
 * wine_get_build_id / wine_get_host_version liefern Bau-Kennung und Kernel. Proton/Steam/umu aus Umgebungsvariablen
 * (STEAM_COMPAT_*, SteamAppId/SteamGameId, PROTONPATH, UMU_ID, PRESSURE_VESSEL_*), Proton-Version aus der ersten Zeile
 * von <STEAM_COMPAT_DATA_PATH>/version (Proton schreibt dort die Prefix-Version, z. B. "9.0-203" bzw. "GE-Proton9-20")
 * oder dem Ordnernamen in PROTONPATH. DXVK = das D3D11-Geraet kennt IDXGIVkInteropDevice bzw. ID3D11VkExtDevice
 * (nur DXVK implementiert sie); wined3d = d3d11.dll ist eine Wine-eigene DLL ("Wine builtin DLL" im PE-Kopf).
 * Alles Reine (sb_compat_eval, _gpu_family, _token, _line) ist mit simulierten Werten pruefbar (compat_selftest). */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SB_CM_NONE = 0, SB_CM_NATIVE, SB_CM_WINE_BUILTIN, SB_CM_WINE_FAKE, SB_CM_N };
enum { SB_CG_UNKNOWN = 0, SB_CG_NVIDIA, SB_CG_AMD, SB_CG_INTEL, SB_CG_RADV, SB_CG_NVK, SB_CG_NOUVEAU, SB_CG_LLVMPIPE,
       SB_CG_WARP, SB_CG_VIRT, SB_CG_APPLE, SB_CG_OTHER, SB_CG_N };
enum { SB_CR_UNKNOWN = 0, SB_CR_NATIVE, SB_CR_DXVK, SB_CR_WINED3D, SB_CR_N };
/* Proton-/Wine-Schalter aus der Umgebung (nur "gesetzt und nicht 0") */
#define SB_CF_WINED3D 0x01u   /* PROTON_USE_WINED3D */
#define SB_CF_NOESYNC 0x02u   /* PROTON_NO_ESYNC */
#define SB_CF_NOFSYNC 0x04u   /* PROTON_NO_FSYNC */
#define SB_CF_WAYLAND 0x08u   /* PROTON_ENABLE_WAYLAND */
#define SB_CF_LOG 0x10u       /* PROTON_LOG */
#define SB_CF_OVR_D3D 0x20u   /* WINEDLLOVERRIDES nennt d3d11/dxgi */
#define SB_CF_OVR_DCOMP 0x40u /* WINEDLLOVERRIDES nennt d3dcompiler_47 */
/* Shader-Compiler-Probe */
/* W857: SB_CS_OLD = einfache vs_4_0/ps_4_0 gehen, der Merkmal-Shader (Ternary, Schleifen-/Verzweigungsattribute) nicht
 * (Wine 8: vkd3d-HLSL zu alt); SB_CS_FAILED = schon der einfache Shader scheitert (Wine 7: E_NOTIMPL, kein SM4). */
enum { SB_CS_UNTESTED = 0, SB_CS_OK, SB_CS_MISSING, SB_CS_NOENTRY, SB_CS_FAILED, SB_CS_OLD, SB_CS_N };

typedef struct {
    int wine;            /* 1 = unter Wine (auch Proton/umu) */
    char wine_ver[24];   /* wine_get_version, bereinigt ("9.21") */
    int staging;         /* Bau-Kennung nennt "Staging" */
    char host_sys[16];   /* "Linux", "Darwin", "FreeBSD" (bereinigt) */
    char host_rel[32];   /* Kernel-Release (bereinigt, gekuerzt) */
    int steam;           /* SteamAppId/SteamGameId/STEAM_COMPAT_APP_ID gesetzt */
    int proton;          /* Proton erkannt (Steam oder umu) */
    int ge;              /* GE-Proton */
    char proton_ver[12]; /* "9.0" bzw. "9.20" ("" = unbekannt) */
    int umu;             /* umu-launcher (UMU_ID bzw. GAMEID + PROTONPATH) */
    int slr;             /* Steam Linux Runtime (pressure-vessel) */
    int deck;            /* SteamDeck=1 */
    unsigned flags;      /* SB_CF_* */
    /* Grafik (sb_compat_set_gpu nach dem D3D11-Geraet) */
    int gfx;             /* 1 = Grafikteil gesetzt */
    int d3d11_mod, dxgi_mod, dcomp_mod; /* SB_CM_* */
    int dxvk;            /* -1 unbekannt, 0 nein, 1 ja */
    char dxvk_ver[16];   /* Dateiversion der d3d11.dll unter DXVK, falls vorhanden ("" = keine) */
    int renderer;        /* SB_CR_* */
    unsigned gpu_vendor; /* PCI-Hersteller */
    int gpu_fam;         /* SB_CG_* */
    unsigned fl;         /* D3D_FEATURE_LEVEL */
    int dcomp;           /* SB_CS_* */
    unsigned dcomp_hr;   /* HRESULT der Probe (0 = ok) */
    int timer_us;        /* gemessene Sleep(1)-Dauer in us (0 = nicht gemessen) */
    /* Adressraum (sb_compat_vaprobe, MB): hoechste Anwendungsadresse, frei unter 256 MB (Summe / groesster Block),
     * frei in 0x80000000-0x8FFFFFFF und 0xF0000000-0xFFFEFFFF (Xbox-Spiegel von LoC, loc_mem.c) */
    int va;              /* 1 = gemessen */
    unsigned va_max_mb, va_lo_free_mb, va_lo_big_mb, va_80_free_mb, va_f0_free_mb;
    /* Probe-Reservierung 16 MB bei 0x88000000 / 0xF8000000 (sofort wieder frei): 0 = nicht versucht, 1 = gelingt,
     * 2 = scheitert. Unter Wine meldet VirtualQuery die obere Haelfte als reserviert, obwohl sie belegbar ist. */
    int va_80_try, va_f0_try;
} sb_compat_t;

/* Umgebungsvariable lesen (NULL = nicht gesetzt); fuer Tests austauschbar */
typedef const char *(*sb_compat_env_fn)(void *ctx, const char *name);
typedef struct {
    const char *wine_ver;       /* NULL = kein Wine */
    const char *wine_build;     /* wine_get_build_id (darf NULL sein) */
    const char *host_sys;       /* wine_get_host_version (duerfen NULL sein) */
    const char *host_rel;
    sb_compat_env_fn env;       /* NULL = keine Umgebung */
    void *env_ctx;
    const char *prefix_version; /* erste Zeile von <STEAM_COMPAT_DATA_PATH>/version, NULL = keine */
} sb_compat_in_t;

/* Rein: Umgebungsteil aus den Eingaben (Grafikteil bleibt leer). */
void sb_compat_eval(sb_compat_t *c, const sb_compat_in_t *in);
/* Echte Umgebung (ntdll, Umgebungsvariablen, Prefix-Datei). */
void sb_compat_detect(sb_compat_t *c);
/* "M.m" am Anfang bzw. nach "GE-Proton" (rein; 1 = gefunden). */
int sb_compat_proton_ver(const char *s, char *out, size_t cap, int *ge);

/* PE-Kopf eines geladenen Moduls einordnen (SB_CM_*); base NULL = NONE. */
int sb_compat_mod_kind(const void *base);
/* Modul nach Namen (nur bereits geladene, GetModuleHandle) -> SB_CM_*. */
int sb_compat_module(const char *name);
/* Feste Dateiversion (VS_FIXEDFILEINFO) eines geladenen Moduls als "a.b.c" (1 = vorhanden). */
int sb_compat_mod_version(const char *name, char *out, size_t cap);
/* Rein: Grafiktreiber-Familie aus Hersteller-ID und Adapterbeschreibung (UTF-8). */
int sb_compat_gpu_family(unsigned vendor, const char *desc);
/* Grafikteil setzen: dxvk_iface = 1, wenn das Geraet eine DXVK-Schnittstelle kennt (0 nein, -1 nicht geprueft). */
void sb_compat_set_gpu(sb_compat_t *c, unsigned vendor, const char *desc, unsigned fl, int dxvk_iface);
/* Shader-Compiler pruefen: d3dcompiler_47 laden (System-Ordner), kleinen vs_4_0/ps_4_0 uebersetzen, dann (W857) einen
 * ps_4_0 mit Sprachmerkmalen der Spiel-Shader. Setzt c->dcomp*, c->dcomp_mod. Rueckgabe SB_CS_*. Laeuft im Spiel
 * (Meilenstein shader) und unter Wine/Proton im Launcher vor dem Start (lst_shader_check). */
int sb_compat_dcomp_probe(sb_compat_t *c);
/* Sleep(1)-Aufloesung messen (8 Durchlaeufe, ~8-16 ms); us. */
int sb_compat_timer_us(void);
/* Adressraum des eigenen Prozesses vermessen (VirtualQuery, nur Zahlen). Unter altem 32-bit-Wine liegen dort
 * Unix-Bibliotheken; LoC braucht die Spiegel 0x80000000|P und 0xF0000000|P, SB freien Platz unter 256 MB. */
void sb_compat_vaprobe(sb_compat_t *c);
/* Rein: dasselbe ueber eine Liste freier Bereiche (Selbsttest). base/size in Bytes, n Eintraege. */
void sb_compat_va_eval(sb_compat_t *c, const unsigned long long *base, const unsigned long long *size, int n,
                       unsigned long long max_addr);

/* Kurzkennung fuer den Bericht: "win", "wine9.21", "proton9.0", "protonge9.20", "umu-protonge9.20" ([a-z0-9.-],
 * hoechstens 20 Zeichen). Rueckgabe Laenge. */
int sb_compat_token(const sb_compat_t *c, char *out, size_t cap);
/* Logzeilen (ohne Zeitstempel/Zeilenende): Umgebung bzw. Grafik. */
int sb_compat_line(const sb_compat_t *c, char *out, size_t cap);
int sb_compat_gfx_line(const sb_compat_t *c, char *out, size_t cap);
/* Abschnitt "[compat]" fuer info.txt (CRLF-Zeilen). */
int sb_compat_section(const sb_compat_t *c, char *out, size_t cap);

const char *sb_compat_gpu_name(int fam);
const char *sb_compat_mod_name(int k);
const char *sb_compat_renderer_name(int r);
const char *sb_compat_dcomp_name(int s);

/* Prozessweiter Stand (einmal je Start erkannt). */
sb_compat_t *sb_compat_global(void);

#ifdef __cplusplus
}
#endif
