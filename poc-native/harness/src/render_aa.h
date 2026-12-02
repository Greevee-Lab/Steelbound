/* render_aa.h - W592 EDGE-AA: MSAA-Zwillinge fuer Welt-/Monitor-RTs und den Backbuffer, Alpha-to-Coverage,
 * Mip-Kette fuer die interne Aufloesung (aa_ss). Standard aus (aa_msaa=0, aa_ss=100): kein Eintrag, jeder
 * Aufruf reicht unveraendert an D3D11 durch (Original bitgleich).
 *
 * Grundsatz: Alle bisherigen Teile (Spiel-Sampling, Zwischenbild-Aufzeichnung/-Wiedergabe, Readback, Foto,
 * Screenshots, Nachbearbeitung) sehen weiterhin nur die normale Textur T. Gezeichnet wird in einen
 * MSAA-Zwilling M gleicher Groesse (eigene MSAA-Tiefe, nach der Original-DSV geschluesselt). Vor jedem Lesen
 * von T (Zielwechsel, Present, Selbstkopie, BB-Kopie) wird M nach T aufgeloest. Wurde T direkt beschrieben
 * (Schattenkopien der Wiedergabe, Nachbearbeitung im Present), laedt der naechste Draw T zurueck nach M. */
#ifndef RENDER_AA_H
#define RENDER_AA_H
/* nach render_int.h bzw. render_interp_int.h einbinden (COBJMACROS, d3d11.h) */

#define AA_K_NONE 0
#define AA_K_WORLD 1 /* Welt-/Monitor-RT (render_rtt.c, skalierbar 256..512, ohne CPU-Rueckschrieb) */
#define AA_K_BB 2    /* Backbuffer bzw. FPS-INTERP-Offscreen-Backbuffer (Cockpit, LoC-Welt) */

extern int g_aa_on;               /* 1 = MSAA oder Mip-Kette aktiv (schnelles Gatter) */
extern volatile long g_aa_nstale; /* Zwillinge, die vor dem naechsten Draw aus T geladen werden muessen */

void aa_cfg_apply(void);          /* Gatter aus g_cfg (Start, ESC-Menue); legt nichts an */
int aa_samples(void);             /* wirksame MSAA-Stufe (geprueft), 0 = aus */
int aa_kind_of(ID3D11RenderTargetView *rtv);
int aa_twin_on(ID3D11RenderTargetView *rtv); /* 1 = Draws in dieses Ziel laufen ueber einen MSAA-Zwilling */
/* Ersatz fuer OMSetRenderTargets an den Bindestellen (kind: Hinweis fuer die Anmeldung, 0 = nur vorhandene) */
void aa_om_set(ID3D11DeviceContext *c, ID3D11RenderTargetView *rtv, ID3D11DepthStencilView *dsv, int kind);
void aa_clear_rtv(ID3D11DeviceContext *c, ID3D11RenderTargetView *rtv, const FLOAT col[4]);
void aa_clear_dsv(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv, UINT fl, FLOAT z, UINT8 st);
void aa_resolve_res(ID3D11DeviceContext *c, ID3D11Resource *res); /* T muss aktuell sein (Kopie/Lesen) */
void aa_flush(ID3D11DeviceContext *c, int fl); /* gebundenen Zwilling aufloesen (Present, Wiedergabe-Ende); fl Bit 0 = BB veraltet, Bit 1 = Spiel-Present (aa_bbsync) */
void aa_note_write(ID3D11Resource *res); /* T direkt beschrieben -> Zwilling laden */
void aa_ctx_rebound(ID3D11DeviceContext *c); /* W657: Ziele roh zurueckgebunden (ip_state_restore) -> Buchfuehrung angleichen */
void aa_predraw(ID3D11DeviceContext *c, int a2c); /* vor jedem Draw: Laden, A2C (1 an, 0 aus, -1 unberuehrt) */
void aa_unmap_views(ID3D11RenderTargetView **rtv, ID3D11DepthStencilView **dsv); /* Zwilling -> Original */
/* W642: Selbst-Sampling-Draw direkt in T (gebundener Zwilling -> Original), danach T als neuer markieren */
int aa_direct_begin(ID3D11DeviceContext *c, ID3D11RenderTargetView **sr, ID3D11DepthStencilView **sd, ID3D11Resource **tres);
void aa_direct_end(ID3D11DeviceContext *c, ID3D11RenderTargetView *sr, ID3D11DepthStencilView *sd, ID3D11Resource *tres);
void aa_forget_res(ID3D11Resource *res); /* vor Freigabe/ResizeBuffers */
void aa_frame(void);              /* je Present (Spiel-Thread): Aufraeumen, DIAG-Zeile */
unsigned aa_ss_factor(unsigned n); /* rt_scale-Faktor n mit aa_ss (100/150/200 %), hoechstens 8 */
int aa_ss_mips(void);             /* 1 = skalierte Welt-RTs mit Mip-Kette anlegen */
int aa_ss_active(void);           /* W631: wirksames aa_ss (Startwert, ESC-Aenderung wirkt nach Neustart) */
#define AA_AB_N 7                 /* TEST aa_ab: original, fxaa, smaa, msaa2, msaa4, msaa8, alle */
void aa_diag_at(int k);          /* DIAG(W592): Alpha-Test-Draw zaehlen (1 gemischt, 2 ohne Zwilling, 3 A2C, 4+f andere) */
int aa_ab_slot(unsigned n);       /* TEST(W592) aa_ab: Option des Bilds n (0..AA_AB_N-1), -1 = kein Vergleichsbild */
#endif
