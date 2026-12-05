/* loc_botui.c - W668 BOT-NEXT: Bot-Overlay im Spiel (Modell). Beschreibung s. loc_botui.h. */
#include "loc_botui.h"
#include "loc_bot.h"
#include "loc_rulenet.h"
#include "hcfg.h"
#include "hlog.h"
#include "sb_overlay.h"

int loc_botui_avail(void)
{
    return g_cfg.loc_boot && (loc_bot_syslink() || loc_rule_syslink());
}

int loc_botui_status(void)
{
    lbr_roster r;
    int role = LBR_ROLE_OFFLINE, mis;
    if (!g_cfg.loc_boot) return LBU_NOLOC;
    if (!loc_bot_syslink()) return loc_rule_syslink() ? LBU_NOCORE : LBU_NOSYSLINK; /* W689: Grund nennen */
    mis = loc_rule_bots_get(&r, NULL, &role);
    if (role == LBR_ROLE_JOIN) return LBU_JOIN;
    if (mis) return LBU_MISSION;
    return LBU_EDIT;
}

const char *loc_botui_status_key(int st)
{
    switch (st) {
    case LBU_EDIT: return "ovl.bt_st_edit";
    case LBU_JOIN: return "ovl.bt_st_join";
    case LBU_MISSION: return "ovl.bt_st_mission";
    case LBU_NOCORE: return "ovl.bt_st_nocore";
    default: return "ovl.bt_st_nosl";
    }
}

int loc_botui_view_side(int side)
{
    int flip = 0, br = 0;
    if (!loc_rule_bots_view(&flip, &br)) flip = br = 0;
    return loc_rule_bots_view_side(side, flip, br);
}

void loc_botui_view(int *flip, int *br)
{
    int f = 0, b = 0, hb = 0;
    if (!loc_rule_bots_view(&f, &b)) f = b = 0;
    if (!b && loc_bot_lobby_humans(NULL, NULL, &hb)) b = hb;
    if (flip) *flip = b ? 0 : f;
    if (br) *br = b;
}

void loc_botui_get(lbr_roster *r, int *src)
{
    loc_rule_bots_get(r, src, NULL);
}

int loc_botui_set(const lbr_roster *r)
{
    char txt[LBR_TEXT_MAX + 16];
    const char *path = hcfg_user_cfg_path();
    if (loc_botui_status() != LBU_EDIT || !loc_rule_bots_set_local(r)) return 0;
    if (lbr_build_text(r, txt, (int)sizeof txt) < 0) txt[0] = 0;
    if (path && path[0]) { /* letzte Liste fuer den Launcher-Schnellstart (Bots selbst bleiben aus, bis jemand sie anlegt) */
        static const char *const keys[1] = { "loc_bots_roster" };
        static const char *const secs[1] = { "game" };
        const char *vals[1];
        vals[0] = txt;
        if (sb_ovl_cfg_write(path, 1, keys, secs, vals) < 0) HLOG_W("LOCBOTS: user.cfg nicht geschrieben (%s)", path);
    }
    HLOG_I("LOCBOTS: Bot-Overlay - Liste \"%s\" (%d Bots)", txt, r->n);
    return 1;
}
