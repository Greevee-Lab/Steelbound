/* loc_menuwidget.h - W541 MENU-WIDGET: Hauptmenue-Uebersicht (Kampagnenkarte + Lobby-Uebersicht), Beschreibung in
 * loc_menuwidget.c. Gesteuert von loc_lobbywidget.c (Seitenerkennung, Schalter, Taste, Datenquelle). */
#pragma once

struct ID3D11RenderTargetView;
struct lmi_info;

/* Spiel-Thread: show = Uebersicht zeigen (Seite aktiv, Daten da), scr = Seite (loc_lobbywidget.h), mi = Daten,
 * camp_age_ms = Alter der Kampagnenangaben (Countdown). */
void lmw_update(int show, int scr, const struct lmi_info *mi, unsigned camp_age_ms);
/* W947 (#273): Netzweg des Widgets (LW_NET_*, loc_lobbywidget.h lw_net_from) aus loc_netmenu_mode() und g_cfg */
int lmw_net(void);
/* Render-Thread */
int lmw_visible(void);
void lmw_draw(struct ID3D11RenderTargetView *rtv, int save);
void lmw_restore(void);
int lmw_shot_due(char *name, unsigned cap);
