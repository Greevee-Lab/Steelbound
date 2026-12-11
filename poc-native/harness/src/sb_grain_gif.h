#pragma once
/* sb_grain_gif.h - W756 GRAIN-GIF (GitHub #228): Taste speichert das aktuelle Bild als 1-Sekunden-GIF mit laufendem
 * Monitor-Korn (Endlosschleife). Das Bild steht, nur das Korn bewegt sich.
 *
 * Ablauf (sb_grain_gif.c):
 *  - Aktion "grain_gif" (Profil [client], Standard ohne Belegung; Fenster-Taste in sb_overlay.c, Pad-Flanke in
 *    hooks_input.c) -> sb_ggif_request.
 *  - sb_ggif_tick (Spiel-Thread, je Present, auch in der Pause): braucht die Draw-Liste des juengsten Ticks - mit
 *    FPS-INTERP liegt sie immer vor (auch in der Pause), ohne wird sie wie beim Foto bei Bedarf aufgezeichnet
 *    (ISSUE-PHOTO, sb_interp_rec1_*; nur im laufenden Spiel). Dann SB_GG_FRAMES Neuzeichnungen dieses Ticks
 *    (sb_interp_pause_render, t = 1) mit je eigenem Korn-Versatz (render_interp_grain.h ip_grain_d_gif; Bild 0 ohne
 *    Versatz = das Tick-Bild), Nachbearbeitung wie beim Schnell-Screenshot ([photo] photo_fx), Ausschnitt wie dort
 *    (4:3-Rahmen bei Vollbild-Ansicht/edge_mode=1), flaechentreu verkleinert auf hoechstens SB_GG_MAXW x SB_GG_MAXH
 *    (Seitenverhaeltnis bleibt). Kein Einfluss auf Spielzustand, Replays oder das Netz: es wird nur neu gezeichnet und
 *    gelesen; das Spiel laeuft weiter (keine Pause, auch online).
 *  - GIF-Kodierung (sb_gif.c) und Datei in einem eigenen Thread, Ablage im Fotoordner wie Screenshots
 *    (Steelbound_..._M<nn>.gif), Log ohne Ordner (Nutzerpfad), Einblendung ueber sb_ggif_result (sb_overlay.c).
 *  - Ohne Monitor-Korn im Bild (SB: Monitor-Effekt bzw. Korn aus -> das Spiel zeichnet das Korn nicht) oder ohne
 *    Tick-Liste (ausserhalb der Mission, Pause ohne FPS-INTERP, VR) wird nichts gespeichert, Hinweis statt Datei. */

#ifdef __cplusplus
extern "C" {
#endif

#define SB_GG_FRAMES 20u  /* 20 Bilder x 50 ms = 1 s */
#define SB_GG_DELAY_CS 5u /* Anzeigedauer je Bild in 1/100 s */
#define SB_GG_MAXW 960u
#define SB_GG_MAXH 540u

/* Ergebnis / Hinweis */
#define SB_GG_OK 0
#define SB_GG_E_NOREC 1   /* keine Tick-Liste (ausserhalb der Mission, Pause ohne FPS-INTERP) */
#define SB_GG_E_NOGRAIN 2 /* Bild ohne Monitor-Korn */
#define SB_GG_E_VR 3      /* VR-Betrieb */
#define SB_GG_E_FAIL 4    /* Grafik/Speicher/Datei */
typedef struct {
    int ok;            /* 1 gespeichert */
    int err;           /* SB_GG_* */
    char name[160];    /* Dateiname ohne Ordner */
    unsigned w, h, frames;
    unsigned kb;       /* Dateigroesse */
    double ms_cap, ms_enc;
} sb_ggif_res_t;

/* Anforderung (beliebiger Thread). Laeuft schon eine Aufnahme: ignoriert. */
void sb_ggif_request(const char *why);
int sb_ggif_busy(void);
/* Spiel-Thread, je Present (laufendes Spiel und Pause), ausserhalb von ctx_lock. paused = 1 im Pausen-Present. */
void sb_ggif_tick(int paused);
/* 1 = Ergebnis liegt vor (einmal geliefert). */
int sb_ggif_result(sb_ggif_res_t *r);

#ifdef __cplusplus
}
#endif
