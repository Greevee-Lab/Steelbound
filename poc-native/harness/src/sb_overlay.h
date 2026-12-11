#pragma once
/* sb_overlay.h - W118 REM-OVERLAY: Einstellungs-Overlay zur Laufzeit (ESC).
 *
 * ESC (Fenster-Nachricht an das Spielfenster) oeffnet ein kompaktes Overlay
 * im Stil der Spielmenues (gruene Monochrom-/Militaer-HUD-Optik), ESC
 * schliesst es. Das Spiel laeuft und rendert dahinter weiter (Live-
 * Vorschau); solange das Overlay offen ist, gehen echte Tastatur-/Maus-/
 * Pad-Eingaben ans Overlay, nicht ans Spiel (key_down, hooks_input).
 * Umschaltbar: Bildrate, Shading, Monitor-Effekte (Korn/Stoerung),
 * Bildraender, Maus, HD-Texturen 2x/4x (B = A/B-Vergleich); Darstellung/
 * Aufloesung nur "nach Neustart". "Als Standard speichern" schreibt die
 * Spieler-cfg (user.cfg) wie der Launcher (verwaltete Keys ersetzen,
 * Rest unveraendert).
 *
 * Schrift: Windows-Systemschrift (GDI, Consolas) in eine eigene Textur -
 * keine Spielinhalte im Code (Community Edition, EDITIONEN.md).
 *
 * Schalter: [overlay] overlay (1 = an, 0 = aus: ESC geht wie bisher durch),
 * overlay_test (Test-Hook, leer = aus), overlay_save_path (leer = user.cfg
 * neben sb_native.cfg bzw. SB_USER_CFG). Geschlossen zeichnet das Overlay
 * nichts (Standardpfad bitgleich). */
#ifdef __cplusplus
extern "C" {
#endif

#ifndef _WINDEF_
#include <windows.h>
#endif

struct ID3D11RenderTargetView;

/* Fenster-Nachricht (UI-Thread). 1 = vom Overlay verbraucht (nicht an
 * Spiel/DefWindowProc weiterreichen). */
int sb_ovl_wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp);
/* 1 = echte Eingaben duerfen das Spiel nicht erreichen (Overlay offen). */
int sb_ovl_input_blocked(void); /* zaehlt gesperrte Abfragen (Beleg) */
int sb_ovl_open(void);            /* ohne Zaehler */
int sb_ovl_peek(void);            /* W193: 1 = Menue per gehaltener Taste ausgeblendet (bleibt offen) */
/* Present-Anfang (Render-Thread): Tasten verarbeiten, Werte anwenden,
 * Test-Hook-Skript. */
void sb_ovl_present_begin(unsigned n_present);
/* Overlay auf rtv zeichnen (unter ctx_lock). save=1: Bereich vorher sichern
 * (Spiel-Backbuffer, sb_ovl_restore nach dem Present). */
void sb_ovl_draw(struct ID3D11RenderTargetView *rtv, int save);
/* Gesicherten Bereich zuruecklegen (nach dem Present, unter ctx_lock). */
void sb_ovl_restore(void);
/* Present-Ende (zwischen den Bildern): Bildraten-Wechsel, der Views
 * braucht. */
void sb_ovl_present_end(void);
/* TEST(PERF-BENCH,W137): Bildratenwechsel (interp_fps) wie aus dem Overlay anfordern */
void sb_ovl_request_fps(int fps);
/* W223 FPS-RATES: Monitor-Hz des Fensters melden (auto folgt); 0 = noch nicht bereit */
int sb_ovl_fps_monitor(int hz);
void sb_ovl_monitor_hz(int hz); /* W309 FPS-MONITOR: Rate des Spielmonitors (Kennzeichen) */
/* 1 = Test-Hook-Screenshot in diesem Bild faellig (nach dem Zeichnen). */
int sb_ovl_shot_due(char *name, unsigned cap);
/* W188 GAME-MENU: ESC oeffnet zuerst das Spielmenue (Weiter, Einstellungen,
 * Fotomodus (ausgegraut), Feedback, Beenden mit Rueckfrage); die Seiten oben
 * sind eine Tab-Zeile (TAB/Umschalt+TAB, Pfeile auf der Tab-Zeile, Pad
 * LB/RB). Maus (Klick/Rad/Zeiger), Tastatur und Gamepad bedienen alle
 * Bildschirme. Offenes Menue pausiert das Spiel (menu_pause, sb_pause.c).
 * Pause-Tasten der Profil-Aktion "pause" (hooks_input.c, n=0 -> PAUSE). */
void sb_ovl_set_pause_binding(const int *vks, int n, unsigned padmask);
/* Pause-Aktion aus der Belegung (Pad/Controller, Spiel-Thread): oeffnet den Pause-Bildschirm. */
void sb_ovl_request_pause(const char *why);
/* W195 PHOTO-MODE: Foto-Tasten der Profil-Aktion "photo" (hooks_input.c, n=0 -> F12) und Foto-Aktion aus
 * Pad/Controller (Spiel-Thread): oeffnet den Fotomodus (bei offenem Menue: dorthin wechseln/Foto). */
void sb_ovl_set_photo_binding(const int *vks, const int *mods, int n, unsigned padmask); /* W290: mods (Bit 0 Shift, 1 Strg, 2 Alt) */
/* W290 QUICK-SHOT: Tasten der Aktion "quick_shot" (Standard F12), Anforderung aus Fenster/Pad/Test (Spiel-Thread ok). */
void sb_ovl_set_qshot_binding(const int *vks, const int *mods, int n, unsigned padmask);
void sb_ovl_request_qshot(const char *why);
void sb_ovl_request_photo(const char *why);
/* W668 BOT-NEXT: Tasten der Aktion "bot_menu" (n = 0: aus) / Bot-Overlay anfordern (Pad-Flanke; nur LoC-System-Link-Lobby,
 * sonst 0 = ohne Wirkung) */
void sb_ovl_set_bots_binding(const int *vks, const int *mods, int n);
/* W756 GRAIN-GIF: Tasten der Aktion "grain_gif" (n = 0: aus, Standard) / Korn-GIF anfordern (Pad-Flanke, Taste, Test) */
void sb_ovl_set_ggif_binding(const int *vks, const int *mods, int n);
void sb_ovl_request_ggif(const char *why);
int sb_ovl_request_bots(const char *why);
/* W710 BOT-LOBBYLIST: Bot-Overlay direkt auf Eintrag idx (A auf einer Bot-Zeile der Lobby); 1 = angefordert */
int sb_ovl_request_bot_edit(int idx, const char *why);
/* W211: attachment hotkeys; empty profile bindings disable the action.
 * Requests are ignored while any menu or clip is active. clip: 0 shot, 1 video. */
void sb_ovl_set_feedback_binding(int clip, const int *vks, int n);
void sb_ovl_request_feedback(int clip);
/* W254 REPLAY-LAUNCHER: Hinweis (bis 6 Zeilen UTF-8, uebersetzt), beliebige Taste schliesst. */
void sb_ovl_notice(const char *const *lines, int n);
void sb_ovl_notice_ex(const char *title_key, const char *tag_key, const char *const *lines, int n); /* W272 */

/* ---- W122: kleine gemeinsame API (Zeichenweg) fuer alle Overlays. Look (Farben,
 * Schriften, Abstaende, DIB/Textur, Umrechnung) seit W461 in overlay_style.h. ---- */
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;
struct ID3D11Resource;
/* gesicherter Backbuffer-Bereich (ohne FPS-INTERP: Spiel-BB bleibt bitgleich) */
typedef struct {
    struct ID3D11Texture2D *tex;
    struct ID3D11Resource *dst;
    unsigned w, h, x, y;
    int fmt, saved;
} sb_ovl_save_t;
void sb_ovl_save_take(sb_ovl_save_t *s, struct ID3D11RenderTargetView *rtv, unsigned x, unsigned y, unsigned w,
                      unsigned h);
void sb_ovl_save_put(sb_ovl_save_t *s);
/* vormultiplizierte BGRA-Textur 1:1 (Texel-Load, nie gestreckt) bei x0,y0
 * auf rtv zeichnen; Kontextzustand gesichert. Unter ctx_lock. 1 = ok. */
int sb_ovl_quad(struct ID3D11RenderTargetView *rtv, struct ID3D11ShaderResourceView *srv, unsigned x0, unsigned y0,
                unsigned w, unsigned h);
/* ---- W197 VR-MENU: Panels in eigener Aufloesung fuer die VR-Flaechen (vr.c) ----
 * Gemeinsame Textur: vormultipliziertes BGRA mit Mip-Kette (Filterung in der Brille). */
typedef struct {
    struct ID3D11Texture2D *up;           /* DYNAMIC, Hochladen */
    struct ID3D11Texture2D *tex;          /* DEFAULT, Mip-Kette */
    struct ID3D11ShaderResourceView *srv;
    unsigned w, h;
} sb_ovl_vrtex_t;
/* bits (w x h, vormultipliziert, top-down) in t hochladen und Mips bilden. Unter ctx_lock. 1 = ok. */
int sb_ovl_vrtex_upload(sb_ovl_vrtex_t *t, const unsigned *bits, unsigned w, unsigned h);
/* Zustand der Menue-Flaeche fuer den VR-Thread (unter ctx_lock). */
typedef struct {
    int open;                             /* 1 = Overlay offen (auch ausgeblendet per Peek-Taste) */
    int screen;                           /* Bildschirm (SC_*), aendert sich -> Menue-Shot */
    struct ID3D11ShaderResourceView *srv; /* Panel-Textur (NULL = noch nicht gezeichnet) */
    unsigned tw, th;                      /* Texel */
    float uw, uh;                         /* Panel-Groesse in Bezugseinheiten (540 = Hoehe der 4:3-Box) */
    int cursor;                           /* 1 = Mausposition bekannt (im Fenster) */
    float cu, cv;                         /* Mausposition relativ zum Panel (0..1 = auf dem Panel, ausserhalb moeglich) */
} sb_ovl_vr_t;
/* 1 = Menue sichtbar und Panel-Textur vorhanden (o immer gefuellt). Unter ctx_lock. */
int sb_ovl_vr_panel(sb_ovl_vr_t *o);

/* cfg-Datei schreiben wie "Als Standard speichern" (Launcher-Verfahren):
 * erste Zeile je Key ersetzen, Rest unveraendert, fehlende Keys unter [sec]
 * anhaengen. Anzahl Keys bzw. -1. */
int sb_ovl_cfg_write(const char *path, int n, const char *const *keys, const char *const *secs,
                     const char *const *vals);

#ifdef __cplusplus
}
#endif
