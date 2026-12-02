/* render_fx_rem.h - W133 REM-FX: Effekt-Remaster-Optionen (Standard aus = Original).
 * Schnittstelle fuer render_im.c (Effekt-Draws), render_interp.c (120-FPS-
 * Wiedergabe), d3d11_render.c (Nachbearbeitung/Present) und sb_overlay.c
 * (ESC-Seite "Effekte"). Beschreibung s. render_fx_rem.c. */
#ifndef RENDER_FX_REM_H
#define RENDER_FX_REM_H

/* has_tex-Bits der IM-Draws (render_im.c / Interp-Aufzeichnung). Bit 0 und
 * 8..24 sind belegt (Textur, Alpha-Test, ALPHAKILL). */
#define FXR_BIT_SOFT  0x02000000u /* weicher Partikel: Tiefen-Kopie t4, Parameter b2 */
#define FXR_BIT_RGB   0x04000000u /* mit SOFT: Faktor auch auf RGB (additive Quelle ONE) */
#define FXR_BIT_SPARK 0x08000000u /* prozeduraler Glutpunkt (uv = lokale Quad-Koordinate) */
#define FXR_BIT_LIGHT 0x10000000u /* Licht-Quad (Radialabfall, Blend DEST_COLOR/ONE) */
#define FXR_MASK (FXR_BIT_SOFT | FXR_BIT_SPARK | FXR_BIT_LIGHT)
/* W580 SB-FX: Zusatz-Draws mit Tiefe (immer zusammen mit FXR_BIT_SOFT, damit die 120-FPS-Wiedergabe die
 * Tiefen-Kopie ihres Schatten-Ziels an t4 bindet, fxr_rep_op) */
#define FXR_BIT_GLOW  0x20000000u /* Leuchten: Halo um additive Effekte (uv = lokale Quad-Koordinate) */
#define FXR_BIT_AO    0x40000000u /* Kontaktschatten: Vollbild-Quad, Blend DEST_COLOR/ZERO */
/* W589 SB-FX2: Bildraum-Pass (immer mit FXR_BIT_SOFT), Art in Bits 8..11 (FXR_POST_*); Hitzeflimmern liest zusaetzlich
 * eine Farbkopie des Ziels an t5 (die Wiedergabe kopiert ihr Schatten-Ziel, fxr_rep_op rtv) */
#define FXR_BIT_POST  0x80000000u
#define FXR_POST_PLIGHT 1u
#define FXR_POST_HFOG   2u
#define FXR_POST_RAYS   3u
#define FXR_POST_HAZE   4u
#define FXR_POST_GLASS  5u
#define FXR_POST_HVIEW  6u /* DIAG fx_ao_view=4: Hoehenbaender (Eichung Hoehennebel) */

extern int g_fxr_bypass;      /* Overlay "Vergleich (B)" / A/B: 1 = alle Effekt-Optionen voruebergehend aus */
extern unsigned g_fxr_reck;   /* naechster rec_draw: 1 = Effekt-Draw des Spiels, 2 = eigener Zusatz-Draw */
extern float g_fxr_recp[8];   /* naechster rec_draw mit FXR_MASK: Parameter (b2) */

int fxr_active(void);         /* irgendeine Option an (billig, je Draw) */
int fxr_ckp_active(void);     /* Explosions-Licht Cockpit an (Nachbearbeitung) */

/* render_im.c: vor der VSH-Transformation (Rohpositionen pos[i*pst]) -
 * klassifiziert den Draw; Rueckgabe 1 = Effekt-Draw in einer Welt-RT. */
int fxr_pre(int vsh_em, const float m[4][4], const float zadd[4], const float *pos, size_t pst, unsigned n, int rhw,
            unsigned prim);
/* has_tex-Bits fuer den laufenden Draw (0 = keine) */
unsigned fxr_draw_bits(void);
/* direkt vor dem Draw (Zustand gesetzt): Tiefen-Kopie, PS/b2/t4 binden */
void fxr_bind(void);
/* nach dem Draw (ov = Vertices vor der Expansion, RT-Pixel): t4 frei,
 * Energie/Glut-Ausloeser, Zusatz-Draws (Glut, Licht) */
void fxr_after(const im_vertex_t *ov, unsigned n);
/* Draw ohne Effekt-Klasse (Tiefe der Welt kann sich geaendert haben) */
void fxr_note_other(void);
/* W580 render_rtt.c: das Spiel wechselt das Renderziel (gebundenes Ziel noch aktiv) - Kontaktschatten
 * (falls im Bild noch nicht vor dem ersten Effekt gezeichnet) und Leuchten fuer ein Welt-RT */
void fxr_rt_leave(void);
/* W589 SB-FX2: irgendeine SB-FX-Option (W580/W589) an; Sonnen-Testpunkt (render_im.c) / Testende (render_visq.c) */
int fxr_sbfx_on(void);
void fxr_sun_point(const im_vertex_t *v, unsigned n);
void fxr_sun_end(unsigned index);
/* TEST(W589) sbfx_ab: Option-Reihe (d3d11_render.c Present-Ende / Partnerbilder, render_shade.c Schatten aus) */
void fxr_sbab_present_end(unsigned n);
const char *fxr_sbab_name(unsigned n);
int fxr_sbab_phase(unsigned n); /* TEST(W589): Phase 0..10 der Option-Reihe oder -1 */
int fxr_ab_noshadow(void);

/* render_interp.c: Wiedergabe */
typedef struct { void *dsv; int dirty; int bound; int used; } fxr_rep_t;
void fxr_rep_begin(fxr_rep_t *s);
int fxr_rep_op(ID3D11DeviceContext *c, fxr_rep_t *s, unsigned has_tex, const float fxp[8],
               ID3D11DepthStencilView *dsv, ID3D11RenderTargetView *rtv, int deferred); /* W589 rtv: Farbkopie */
void fxr_rep_end(ID3D11DeviceContext *c, fxr_rep_t *s);
void fxr_interp_note(unsigned fxk, unsigned why, int lerp); /* Statistik je Effekt-Draw */

/* d3d11_render.c */
void fxr_present(unsigned n);                                 /* je Present (Spiel-Bild) */
void fxr_post(ID3D11RenderTargetView *rtv, ID3D11Resource *res); /* Cockpit-Licht auf das gezeigte Bild */
void fxr_shot_tick(unsigned n);                               /* DIAG fxr_ab: Bildpaare */

/* sb_overlay.c: Presets */
int fxr_preset_match(void);   /* W626: Effekte wie 0 Original, 1 Enhanced, 2 Remastered, -1 benutzerdefiniert */
void fxr_preset_apply(int q);
const char *fxr_preset_key(int q); /* W142: Sprachschluessel (ovl.v_*), Anzeige via sb_lang */

#endif
