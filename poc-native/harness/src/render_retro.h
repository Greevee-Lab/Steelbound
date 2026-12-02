#pragma once
/* render_retro.h - W666 SB-EXTRAS: Retro-Look der Mission (fx_retro: PS2 / Game Boy), render_retro.c.
 * Beschreibung der Looks: render_retro_core.h. ASCII only. */
struct ID3D11ShaderResourceView;
struct ID3D11RenderTargetView;
struct ID3D11Resource;

/* Aktiver Look dieses Bildes: 0 = aus, 1 = PS2, 2 = Game Boy (SB-Mission, nicht VR, Pass bereit). */
int sb_retro_mode(void);
/* Pass "retro" der Nachbearbeitungskette (render_post.c, vor edge). Unter ctx_lock. */
void sb_retro_apply(struct ID3D11RenderTargetView *rtv, struct ID3D11Resource *res);
/* Mip-Grenze der Spieltexturen (sb_tex_get): Look aktiv -> Ansicht ab der Stufe mit Kante <= sb_retro_tex_cap(Look)
 * (eigene, zwischengespeicherte SRV), sonst s unveraendert (Look aus: kein Zugriff, bitgleich). */
struct ID3D11ShaderResourceView *sb_retro_tex(struct ID3D11ShaderResourceView *s);
