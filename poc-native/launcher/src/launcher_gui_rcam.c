/* launcher_gui_rcam.c - W882 REPLAY-KAMERA: Seite Steuerung > Replay camera (beide Spiele).
 * Nachtrag 13.12. (Nutzer): kein Werkzeug, sondern Steuerung - Unterpunkt der Leiste unter "Steuerung"
 * (Controller = bisherige Seite, Replay camera = diese Seite; Muster wie Packs W650).
 *  - Links Karte "Freie Replay-Kamera" (Experimental-Kolben): Schalter replay_freecam (Spieler-Standard an, Nutzer 13.12.), Kurztext mit der
 *    aktuellen Taste fuer an/aus, Listen Tempo (m/s), Daempfung, Sichtfeld-Grenzen, Tiefenschaerfe beim Einschalten
 *    (aus/fest/Auto-Fokus), Fokus, Staerke. Werte = cfg-Schluessel replay_freecam_* / replay_dof* (Client: sb_rcam.c).
 *  - Rechts Karte "Bedienung im Replay": aktuelle Belegung der Kamera-Aktionen aus dem gewaehlten Profil (Gruppe
 *    Replay camera der Belegungsliste, keine fest verdrahteten Tasten), "Belegen..." oeffnet den Belegungsdialog auf
 *    dieser Gruppe.
 * ASCII-Quelltext; Texte in lang/*.lang (gui.rcam_*). */
#include "launcher_gui_int.h"

int g_ctl_tab; /* 0 Controller, 1 Replay camera */

static const int kSpeed[] = { 3, 6, 12, 25, 50, 100 };          /* m/s */
static const int kDamp[] = { 0, 150, 300, 600, 1000 };          /* ms */
static const int kFov[][2] = { { 10, 100 }, { 5, 120 }, { 20, 90 } };
static const int kFocus[] = { 5, 15, 30, 60, 120, 250, 500 };   /* m */
static const int kStr[] = { 25, 50, 75, 100 };                  /* % */
#define RC_N(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* Linke Karte: Beschriftung 130, Liste rechts davon */
#define RC_LX (CX0 + 18)
#define RC_LW 130
#define RC_CX (RC_LX + RC_LW + 6)
#define RC_CW (COLW - 36 - RC_LW - 6)
#define RC_ROW0 (CY0 + 186)
#define RC_PITCH 40
/* Rechte Karte: Zeilen Aktion | Tasten */
#define RK_LW 118
#define RK_ROW0 (CY0 + 44)
#define RK_PITCH 28

/* ------------------------------------------------------------------ Belegung aus dem Profil */
static lctrl_bind_t s_kb;   /* gross: nie auf dem Stapel */
static int s_kb_ok;
static char s_kt[LCTRL_ELEM_N][120];

static void rc_keys_fill(void)
{
    int i;
    s_kb_ok = 1;
    for (i = 0; i < LCTRL_ELEM_N; i++) {
        s_kt[i][0] = '\0';
        if (lctrl_elem_group(i) == BIND_GRP_RCAM || strcmp(kCtrlElems[i].key, "replay_help") == 0) {
            bind_row_keys(&s_kb, i, s_kt[i], sizeof s_kt[i]);
        }
    }
    if (g_page == P_CTRL && g_ctl_tab == 1) {
        redraw_all();
    }
}

void rcam_keys_refresh(void)
{
    char prof[64], path[1200];
    const char *name;
    ctrl_profile_from_ui(prof, sizeof prof);
    name = prof[0] ? prof : LCFG_PROFILE_DEFAULT; /* wie open_bind_dialog: leer = Standardprofil */
    if (lctrl_input_profile_path(g_client_dir, name, path, sizeof path) != 0 ||
        u8_GetFileAttributes(path) == INVALID_FILE_ATTRIBUTES) {
        lctrl_bind_load_text("", &s_kb); /* Standardbelegung der Replay-Aktionen (bind_lrp_default) */
    } else {
        lctrl_bind_load_file(path, &s_kb);
    }
    rc_keys_fill();
}

/* Selbsttest: Belegung aus einem Profiltext statt der Profildatei */
void rcam_keys_from_text(const char *text)
{
    lctrl_bind_load_text(text ? text : "", &s_kb);
    rc_keys_fill();
}

/* Kurztext der linken Karte mit der aktuellen Taste fuer an/aus (Zeichnen, Selbsttest) */
void rcam_card_text(char *t, size_t cap)
{
    _snprintf_s(t, cap, _TRUNCATE, LT("gui.rcam_txt"), rcam_keys_of("replay_freecam"));
}

const char *rcam_keys_of(const char *action)
{
    int i = lctrl_bind_elem_index(action);
    if (!s_kb_ok) {
        rcam_keys_refresh();
    }
    return i >= 0 && i < LCTRL_ELEM_N ? s_kt[i] : "";
}

/* Zeilen der rechten Karte: Beschriftung + bis zu vier Aktionen (Tasten mit " / " getrennt) */
static const struct {
    const char *lkey;
    const char *act[4];
} kRows[] = {
    { "gui.rcam_k_onoff", { "replay_freecam" } },
    { "gui.rcam_k_move", { "rcam_forward", "rcam_back", "rcam_left", "rcam_right" } },
    { "gui.rcam_k_updown", { "rcam_up", "rcam_down" } },
    { "gui.rcam_k_pan", { "rcam_turn_left", "rcam_turn_right" } },
    { "gui.rcam_k_tilt", { "rcam_look_up", "rcam_look_down" } },
    { "gui.rcam_k_zoom", { "rcam_zoom_in", "rcam_zoom_out" } },
    { "gui.rcam_k_roll", { "rcam_roll_left", "rcam_roll_right" } },
    { "gui.rcam_k_speed", { "rcam_fast", "rcam_slow" } },
    { "gui.rcam_k_reset", { "rcam_reset" } },
    { "gui.rcam_k_dof", { "rcam_dof" } },
    { "gui.rcam_k_focus", { "rcam_focus_near", "rcam_focus_far" } },
    { "gui.rcam_k_clean", { "rcam_clean" } },
    { "gui.rcam_k_help", { "replay_help" } },
};

static void rk_row_text(int r, char *t, size_t cap)
{
    int a;
    t[0] = '\0';
    for (a = 0; a < 4 && kRows[r].act[a]; a++) {
        if (a) {
            strncat_s(t, cap, "  /  ", _TRUNCATE);
        }
        strncat_s(t, cap, rcam_keys_of(kRows[r].act[a]), _TRUNCATE);
    }
}

/* ------------------------------------------------------------------ Listen */
static int rc_nearest(const int *v, int n, int x)
{
    int i, b = 0, bd = 0x7FFFFFFF;
    for (i = 0; i < n; i++) {
        int d = v[i] > x ? v[i] - x : x - v[i];
        if (d < bd) { bd = d; b = i; }
    }
    return b;
}

static void rc_fill(HWND c, const int *v, int n, const char *fmt)
{
    int i;
    for (i = 0; i < n; i++) {
        char t[48];
        _snprintf_s(t, sizeof t, _TRUNCATE, fmt, v[i]);
        combo_add(c, t);
    }
}

static void rc_fill_texts(void)
{
    HWND c;
    int i;
    if ((c = ctl(ID_RCAM_DAMP)) != NULL) {
        ComboBox_ResetContent(c);
        for (i = 0; i < RC_N(kDamp); i++) {
            char t[48];
            if (kDamp[i] == 0) _snprintf_s(t, sizeof t, _TRUNCATE, "%s", LT("gui.rcam_off"));
            else _snprintf_s(t, sizeof t, _TRUNCATE, "%d.%02d s", kDamp[i] / 1000, (kDamp[i] % 1000) / 10);
            combo_add(c, t);
        }
    }
    if ((c = ctl(ID_RCAM_DOF)) != NULL) {
        ComboBox_ResetContent(c);
        combo_add(c, LT("gui.rcam_off"));
        combo_add(c, LT("gui.rcam_dof_fix"));
        combo_add(c, LT("gui.rcam_dof_auto"));
    }
}

static void rc_xtip(char *t, size_t cap)
{
    _snprintf_s(t, cap, _TRUNCATE, "%s\n%s", LT("gui.exp_tip"), LT("gui.exp_tip_rcam"));
}

void rcam_build(HWND w)
{
    HWND c;
    int i;
    char tip[1200];
    rc_xtip(tip, sizeof tip);
    /* Unterpunkte der Leiste (Lage setzt nav_sub_layout) */
    mk(w, K_NAV, ID_NAVSUB_CTL0, PG_ALL, 12, TITLE_H + 16, NAV_W - 24, GFXSUB_H, LT("gui.ctl_tab_main"), 0);
    mk(w, K_NAV, ID_NAVSUB_CTL0 + 1, PG_ALL, 12, TITLE_H + 16, NAV_W - 24, GFXSUB_H, LT("gui.ctl_tab_rcam"), 0);
    mk(w, K_ICON, ID_RCAM_XEXP, P_CTRL, CX0 + COLW - 18 - XI_W, CY0 + 12, XI_W, XI_H, tip, 0); /* Experimental */
    mk(w, K_TOGGLE, ID_RCAM_ON, P_CTRL, RC_LX, CY0 + 44, COLW - 36, 28, LT("gui.rcam_on"), 0);
    c = mk(w, K_COMBO, ID_RCAM_SPEED, P_CTRL, RC_CX, RC_ROW0, RC_CW, 30, "", 0);
    rc_fill(c, kSpeed, RC_N(kSpeed), "%d m/s");
    mk(w, K_COMBO, ID_RCAM_DAMP, P_CTRL, RC_CX, RC_ROW0 + RC_PITCH, RC_CW, 30, "", 0);
    c = mk(w, K_COMBO, ID_RCAM_FOV, P_CTRL, RC_CX, RC_ROW0 + 2 * RC_PITCH, RC_CW, 30, "", 0);
    for (i = 0; i < RC_N(kFov); i++) {
        char t[48];
        _snprintf_s(t, sizeof t, _TRUNCATE, "%d-%d\xC2\xB0", kFov[i][0], kFov[i][1]);
        combo_add(c, t);
    }
    mk(w, K_COMBO, ID_RCAM_DOF, P_CTRL, RC_CX, RC_ROW0 + 3 * RC_PITCH, RC_CW, 30, "", 0);
    c = mk(w, K_COMBO, ID_RCAM_FOCUS, P_CTRL, RC_CX, RC_ROW0 + 4 * RC_PITCH, RC_CW, 30, "", 0);
    rc_fill(c, kFocus, RC_N(kFocus), "%d m");
    c = mk(w, K_COMBO, ID_RCAM_STR, P_CTRL, RC_CX, RC_ROW0 + 5 * RC_PITCH, RC_CW, 30, "", 0);
    rc_fill(c, kStr, RC_N(kStr), "%d %%");
    mk(w, K_ACCENT, ID_RCAM_BIND, P_CTRL, COL2 + 18, CY0 + 496 - 18 - 32, COLW - 36, 32, LT("gui.rcam_bind"), 0);
    rc_fill_texts();
}

int rcam_visible(int id, int page)
{
    if (id >= ID_NAVSUB_CTL0 && id < ID_NAVSUB_CTL0 + CTL_NTAB) {
        return -1; /* Leiste: loctab_visible (nur auf Steuerung bzw. beim Einfahren) */
    }
    if ((id < ID_RCAM_ON || id > ID_RCAM_XEXP) && id != ID_RCAM_BIND) {
        return -1;
    }
    return page == P_CTRL && g_ctl_tab == 1;
}

void ctl_tab_open(int tab)
{
    int i;
    g_ctl_tab = tab == 1 ? 1 : 0;
    show_page(P_CTRL);
    if (g_ctl_tab == 1) {
        rcam_keys_refresh(); /* Profil kann sich auf Controller geaendert haben */
    }
    for (i = 0; i < CTL_NTAB; i++) {
        if (ctl(ID_NAVSUB_CTL0 + i)) {
            InvalidateRect(ctl(ID_NAVSUB_CTL0 + i), NULL, FALSE);
        }
    }
    redraw_all();
}

int rcam_command(int id, int code)
{
    if (id >= ID_NAVSUB_CTL0 && id < ID_NAVSUB_CTL0 + CTL_NTAB) {
        if (code == BN_CLICKED) {
            ctl_tab_open(id - ID_NAVSUB_CTL0);
        }
        return 1;
    }
    if (id == ID_RCAM_BIND) {
        if (code == BN_CLICKED) {
            g_bind_start_grp = BIND_GRP_RCAM;
            open_bind_dialog();
            g_bind_start_grp = -1;
            rcam_keys_refresh(); /* gespeicherte Belegung (ggf. neues Profil) */
        }
        return 1;
    }
    return 0;
}

/* Seite Steuerung > Replay camera */
void rcam_paint(void)
{
    static const char *const kL[6] = { "gui.rcam_speed", "gui.rcam_damp", "gui.rcam_fov", "gui.rcam_dof",
                                       "gui.rcam_focus", "gui.rcam_str" };
    char t[600];
    int r;
    card(CX0, CY0, COLW, 496, LT("gui.rcam_title"));
    rcam_card_text(t, sizeof t);
    label(F_SMALL, t, RC_LX, CY0 + 80, COLW - 36, 104, C_DIM);
    for (r = 0; r < 6; r++) {
        label1(F_SMALL, LT(kL[r]), RC_LX, RC_ROW0 + r * RC_PITCH, RC_LW, 30, C_DIM);
    }
    label(F_TINY, LT("gui.rcam_note"), RC_LX, RC_ROW0 + 6 * RC_PITCH + 2, COLW - 36, 496 - (RC_ROW0 - CY0) - 6 * RC_PITCH - 14,
          C_DIM);

    card(COL2, CY0, COLW, 496, LT("gui.rcam_keys_title"));
    for (r = 0; r < RC_N(kRows); r++) {
        int y = RK_ROW0 + r * RK_PITCH;
        rk_row_text(r, t, sizeof t);
        label(F_SMALL, LT(kRows[r].lkey), COL2 + 18, y, RK_LW, RK_PITCH, C_DIM); /* beide oben buendig (Tasten ggf. 2 Zeilen) */
        label(F_TINY, t, COL2 + 18 + RK_LW + 6, y + 2, COLW - 36 - RK_LW - 6, RK_PITCH, C_TEXT);
    }
    label(F_TINY, LT("gui.rcam_k_pad"), COL2 + 18, RK_ROW0 + RC_N(kRows) * RK_PITCH + 2, COLW - 36,
          CY0 + 496 - 18 - 32 - 6 - (RK_ROW0 + RC_N(kRows) * RK_PITCH + 2), C_DIM);
}

void rcam_from_settings(const launcher_settings_t *s)
{
    int i, f = 0;
    ui_set_checked(ID_RCAM_ON, s->replay_freecam ? 1 : 0);
    combo_sel(ctl(ID_RCAM_SPEED), rc_nearest(kSpeed, RC_N(kSpeed), s->replay_freecam_speed));
    combo_sel(ctl(ID_RCAM_DAMP), rc_nearest(kDamp, RC_N(kDamp), s->replay_freecam_damp));
    for (i = 0; i < RC_N(kFov); i++) {
        if (kFov[i][0] == s->replay_freecam_fov_min && kFov[i][1] == s->replay_freecam_fov_max) f = i;
    }
    combo_sel(ctl(ID_RCAM_FOV), f);
    combo_sel(ctl(ID_RCAM_DOF), (s->replay_dof >= 0 && s->replay_dof <= 2) ? s->replay_dof : 0);
    combo_sel(ctl(ID_RCAM_FOCUS), rc_nearest(kFocus, RC_N(kFocus), s->replay_dof_focus));
    combo_sel(ctl(ID_RCAM_STR), rc_nearest(kStr, RC_N(kStr), s->replay_dof_strength));
}

/* Nur geaenderte Listen uebernehmen: Werte ausserhalb der Raster (cfg von Hand) bleiben erhalten. */
static void rc_take(int id, const int *v, int n, int *field)
{
    int sel = ctl(id) ? ComboBox_GetCurSel(ctl(id)) : -1;
    if (sel >= 0 && sel < n && sel != rc_nearest(v, n, *field)) *field = v[sel];
}

void rcam_to_settings(launcher_settings_t *s)
{
    int sel;
    s->replay_freecam = ui_checked(ID_RCAM_ON) ? 1 : 0;
    rc_take(ID_RCAM_SPEED, kSpeed, RC_N(kSpeed), &s->replay_freecam_speed);
    rc_take(ID_RCAM_DAMP, kDamp, RC_N(kDamp), &s->replay_freecam_damp);
    sel = ctl(ID_RCAM_FOV) ? ComboBox_GetCurSel(ctl(ID_RCAM_FOV)) : -1;
    if (sel >= 0 && sel < RC_N(kFov)) {
        s->replay_freecam_fov_min = kFov[sel][0];
        s->replay_freecam_fov_max = kFov[sel][1];
    }
    sel = ctl(ID_RCAM_DOF) ? ComboBox_GetCurSel(ctl(ID_RCAM_DOF)) : -1;
    if (sel >= 0 && sel <= 2) s->replay_dof = sel;
    rc_take(ID_RCAM_FOCUS, kFocus, RC_N(kFocus), &s->replay_dof_focus);
    rc_take(ID_RCAM_STR, kStr, RC_N(kStr), &s->replay_dof_strength);
}

/* Sprachwechsel */
void rcam_relabel(void)
{
    int a = ctl(ID_RCAM_DAMP) ? ComboBox_GetCurSel(ctl(ID_RCAM_DAMP)) : 0;
    int b = ctl(ID_RCAM_DOF) ? ComboBox_GetCurSel(ctl(ID_RCAM_DOF)) : 0;
    char tip[1200];
    if (ctl(ID_RCAM_ON)) ui_settext(ctl(ID_RCAM_ON), LT("gui.rcam_on"));
    if (ctl(ID_RCAM_BIND)) ui_settext(ctl(ID_RCAM_BIND), LT("gui.rcam_bind"));
    if (ctl(ID_NAVSUB_CTL0)) ui_settext(ctl(ID_NAVSUB_CTL0), LT("gui.ctl_tab_main"));
    if (ctl(ID_NAVSUB_CTL0 + 1)) ui_settext(ctl(ID_NAVSUB_CTL0 + 1), LT("gui.ctl_tab_rcam"));
    rc_xtip(tip, sizeof tip);
    if (ctl(ID_RCAM_XEXP)) ui_settext(ctl(ID_RCAM_XEXP), tip);
    rc_fill_texts();
    combo_sel(ctl(ID_RCAM_DAMP), a < 0 ? 0 : a);
    combo_sel(ctl(ID_RCAM_DOF), b < 0 ? 0 : b);
    if (s_kb_ok) {
        rcam_keys_refresh(); /* "nicht belegt" in der neuen Sprache */
    }
}
