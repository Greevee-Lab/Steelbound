/* sb_view.h - W595 VIEW-DIST: Experimental-Regler Sichtweite (view_dist), Nebel-Ende (view_fog) und Sonne
 * (sun_azim/sun_elev). Standard = Original: dann schreibt das Modul nichts (bitgleich). Quelltext ASCII. */
#ifndef SB_VIEW_H
#define SB_VIEW_H

/* Je Present (Render-Thread, nach dem Screenshot-Block): Zielwerte in die Spiel-Globals schreiben bzw. die
 * Original-Werte zurueckschreiben. SB: nur in der Mission. LoC: nur Sichtweite/Nebel und nur, wenn der wirksame
 * Lobby-Modus es erlaubt (sb_view_loc_allowed). */
void sb_view_present(unsigned n);

/* Draw-Hook (render_im.c, P2-Matrix): Draws ohne Z-Test in Welt-RTs (Himmelskuppel) behalten den Schnitt an der
 * Original-Fernebene (view_skyfix). Ohne erweiterte Sichtweite ohne Wirkung. */
void sb_view_zclip(float m[4][4], float zadd[4]);

/* LoC: 1 = Sichtweite darf gelten (Arcade-Lobby oder ohne Netz), 0 = LoC-Standard (Sim-Lobby, Kampagne, Treffpunkt
 * ohne Lobby). SB: immer 1. why (optional) = Sprachschluessel des Hinweises fuer gesperrte Zeilen. */
int sb_view_allowed(const char **why);

/* Maximum je Spiel (SBV_MAX_SB / SBV_MAX_LOC). */
int sb_view_max_pct(void);

/* W614 Kartenversatz (sb_viewmap.c): Sicht-Zellenkarte ueber 63 Zellen fuer Sichtweite > 130 % (nur SB, EU).
 * available: 1 = moeglich (EU-Abbild, Eingriff nicht gescheitert). want (Render-Thread): Versatz erwuenscht.
 * session (render_rtt.c, SetRenderTarget, Spiel-Thread): Versatz fuer die Karten-Sitzung festlegen.
 * im (render_im.c, IM-End): Ecken der Karten-Draws um den Versatz verschieben. */
int sb_viewmap_available(void);
void sb_viewmap_want(int on);
void sb_viewmap_session(unsigned surf);
void sb_viewmap_im(float *verts, unsigned n, unsigned slots);
/* W882 REPLAY-KAMERA: Sicht-Zellenkarte aus der freien Kamera (Ort x/z, Gier rad, halber waagerechter Sichtwinkel rad);
 * on = 0 -> wieder wie das Spiel. xform: Faecher-Ecken drehen/aufweiten (render_im.c, vor CPU- und GPU-Raster). */
void sb_viewmap_freecam(int on, double x, double z, double yaw, double half_hfov);
void sb_viewmap_freecam_xform(float *verts, unsigned n, unsigned slots);
/* Versatz der laufenden Karten-Sitzung (0/0 sonst) - CPU-Raster (render_rtt.c) verschiebt exakt in Festkomma. */
void sb_viewmap_cur_shift(int *dx, int *dy);

/* TEST(W595) aus stage_ab (view.txt "pct= fog= azim= elev="): Werte fuer die aktive Variante, -1 = Einstellung. */
void sb_view_ab_set(int on, int pct, int fog, int azim, int elev);

#endif
