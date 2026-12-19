/* sb_rcam.c - W882 REPLAY-KAMERA (Experimental): freie Live-Kamera in Spiel-Replays (Beschreibung in sb_rcam.h). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "sb_rcam.h"
#include "sb_rcam_core.h"
#include "hcfg.h"
#include "hlog.h"
#include "sb_profile.h"
#include "sb_lang.h"
#include "overlay_style.h"
#include "hooks_int.h"  /* replay_inject (TEST) */
#include "xdk_hooks.h"  /* hooks_frame_count */
#include "render_vexp.h"
#include "loc_replayctl.h"
#include "sb_view.h" /* W614/W882: Sicht-Zellenkarte */

typedef uint32_t u32;

int hooks_game_replay(void); /* hooks_input.c: SB-Spiel-Replay laeuft (W299-Regel) */

/* ---- SB (EU-Adressen, SBA) ---- */
#define RC_SB_VIEW 0x357E20u    /* Sicht der Wiedergabe-/Weltkamera (LookAtLH) */
#define RC_SB_PROJ 0x357870u    /* Projektion (PerspectiveFovLH) */
#define RC_SB_ASPECT 0x356F00u
#define RC_SB_FAR 0x354688u
#define RC_SB_CAM 0x3B8CF4u     /* Wiedergabe-Ansicht 0..6 */
#define RC_SB_FLAT 0x3516DCu    /* u16 Vollbild-/Aussenansicht-Flag */
#define RC_SB_SITE 0x420F7u     /* call PerspectiveFovLH(&[0x357870], ...) im Aussenkamera-Zweig */
#define RC_SB_FOVLH 0x194766u
#define RC_SB_VIEWMODE 3u       /* Aussenkamera ohne Sonderfaelle (2/4 haben eigene Hoehen-/Neigungsregeln) */
/* ---- LoC (Retail-VAs) ---- */
#define RC_LOC_SITE0 0x2F16Fu   /* call FUN_00045AC0 im Replay-Zweig von FUN_0002F100 */
#define RC_LOC_SITE1 0x2F210u   /* call FUN_00045AC0 im Simulationszweig */
#define RC_LOC_CAMFN 0x45AC0u
#define RC_LOC_BUF 0x306A6Cu    /* Schreibpuffer P (0/1) */
#define RC_LOC_POS 0x307348u    /* + P*12: Ort x,y,z */
#define RC_LOC_YAW 0x306AC0u
#define RC_LOC_PITCH 0x307254u
#define RC_LOC_ROLL 0x307018u
#define RC_LOC_ZOOM 0x307284u   /* Sichtfeld = ([0x1EDC80] - Zoom) * [0x1EDC90] rad */
#define RC_LOC_FOVK0 0x1EDC80u
#define RC_LOC_FOVK1 0x1EDC90u
#define RC_LOC_PROJ 0x307360u   /* + P*64: Projektion (FUN_0012FDFD) */
#define RC_LOC_NEAR 0x30690Cu
#define RC_LOC_FAR 0x306918u
#define RC_LOC_CAMSEL 0x3071D0u /* Viewer Punkt 2 (Kamera-Abstand), 0x10 = freie Kamera des Spiels */
#define RC_LOC_CAMSEL2 0x306A78u
#define RC_LOC_DEMO 0x306914u
#define RC_LOC_GMODE 0x306B30u  /* Spielmodus: 2 = Replay-Wiedergabe (W457) */
#define RC_LOC_MODE 0x306EC8u   /* Kamera-Modus von FUN_00021BF0 (0x11 = spieleigene freie Kamera laeuft) */

static rcam_state_t s_cam;
static rcam_param_t s_par;
static volatile LONG s_active, s_clean;
static int s_hooked, s_pending_init, s_prev[IMAP_LRP_N];
static rcam_pose_t s_game;      /* SB: Pose der Spielkamera dieses Bildes (vor der Uebersteuerung) */
static int s_game_ok, s_reset_req, s_reset_keep; /* Zuruecksetzen: zur aktuellen Spielkamera (SB) bzw. neu am VT (LoC) */
static int s_rh = 1; /* Matrizen der Wiedergabe rechtshaendig (Projektion [11] = -1; SB beim Einschalten, LoC im ersten Haken) */
static int s_rh_known;
static u32 s_saved[2];
static int s_saved_label, s_saved_logo;
static struct {
    double move[3], look[2], mouse[2], zoom, roll, mult, focus;
} s_in;
static LARGE_INTEGER s_qpf, s_tlast;
static double s_unit = 1.0;             /* Spiel-Einheiten je Meter (SB 1, LoC 100) */
static volatile LONG s_dof_mode;
static float s_dof_focus, s_dof_auto, s_zn = 0.1f, s_zf = 1000.0f, s_fovy = 1.0f;
static volatile LONG s_shot_req, s_shot_n;
static char s_shot_name[48];
static unsigned s_on_f, s_n_apply;

static u32 rc_rd(u32 a)
{
    u32 v = 0;
    __try { v = *(volatile const u32 *)(uintptr_t)a; } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0; }
    return v;
}
static float rc_rdf(u32 a)
{
    u32 v = rc_rd(a);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
static void rc_wr(u32 a, u32 v)
{
    __try { *(volatile u32 *)(uintptr_t)a = v; } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static void rc_wrf(u32 a, float f)
{
    u32 v;
    memcpy(&v, &f, 4);
    rc_wr(a, v);
}

int sb_rcam_active(void) { return s_active != 0; }

static int rc_clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void rc_params(void)
{
    s_par.speed = (double)rc_clampi(g_cfg.replay_freecam_speed, 1, 200) * s_unit;
    s_par.turn = (double)rc_clampi(g_cfg.replay_freecam_turn, 5, 360) * RCAM_PI / 180.0;
    s_par.zoom = 0.8;
    s_par.roll = 45.0 * RCAM_PI / 180.0;
    s_par.damp_s = (double)rc_clampi(g_cfg.replay_freecam_damp, 0, 2000) / 1000.0;
    s_par.fov_min = (double)rc_clampi(g_cfg.replay_freecam_fov_min, 5, 120);
    s_par.fov_max = (double)rc_clampi(g_cfg.replay_freecam_fov_max, (int)s_par.fov_min, 150);
}

/* LoC: Wiedergabe laeuft (Modus 2, keine Titel-Demo; TEST: Demo-Flag 0 wie W457). Anders als loc_rpc_viewer auch mit
 * offenem Pausenmenue (START) - die freie Kamera bleibt dann stehen, Aktionen wirken erst wieder im Viewer. */
static int rc_loc_replay(void)
{
    return rc_rd(RC_LOC_GMODE) == 2u && rc_rd(RC_LOC_DEMO) == 0u;
}

/* Spiel-Wiedergabe laeuft */
static int rc_replay(void)
{
    if (g_sba_loc) return rc_loc_replay();
    return hooks_game_replay();
}

/* Freie Kamera moeglich: SB erst mit gestartetem VT ([0x53831C] == 1; davor wertet FUN_00037290 die Wiedergabe-Ansicht
 * nicht aus und der Monitor zeigt die Startsequenz, W290_rp7). Treffer-Cockpit ([0x3520DC] = 1) erzwingt im Spiel
 * kurz die Cockpit-Ansicht; die freie Kamera bleibt an und wirkt danach weiter. LoC: im Viewer immer. */
#define RC_SB_VTON 0x53831Cu
static int rc_ready(void)
{
    if (g_sba_loc) return 1;
    return rc_rd(SBA(RC_SB_VTON)) == 1u;
}

/* ------------------------------------------------------------------ Haken */
static int rc_patch_call(u32 site, u32 target, void *fn, const char *name)
{
    uint8_t *p = (uint8_t *)(uintptr_t)site;
    int32_t rel;
    DWORD old;
    __try {
        if (p[0] != 0xE8) { HLOG_W("RCAM: Haken %s @0x%X: kein CALL (0x%02X) - uebergangen", name, site, p[0]); return 0; }
        memcpy(&rel, p + 1, 4);
        if (site + 5u + (u32)rel != target) {
            HLOG_W("RCAM: Haken %s @0x%X: Ziel 0x%X statt 0x%X - uebergangen", name, site, site + 5u + (u32)rel, target);
            return 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    rel = (int32_t)((intptr_t)fn - (intptr_t)(p + 5));
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(p + 1, &rel, 4);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    HLOG_I("RCAM: Haken %s @0x%X", name, site);
    return 1;
}

static double rc_dt(void)
{
    LARGE_INTEGER t;
    double dt;
    if (sb_vexp_rec()) return 1.0 / 30.0; /* Video-Export: Spieltakt statt Echtzeit (W255 rendert nicht in Echtzeit) */
    QueryPerformanceCounter(&t);
    dt = s_tlast.QuadPart ? (double)(t.QuadPart - s_tlast.QuadPart) / (double)s_qpf.QuadPart : 0.0;
    s_tlast = t;
    return dt;
}

/* Ein Schritt mit den gesammelten Eingaben (Spiel-Thread, im Kamera-Haken). */
static void rc_step(void)
{
    rcam_input_t in;
    double dt = rc_dt();
    memset(&in, 0, sizeof in);
    memcpy(in.move, s_in.move, sizeof in.move);
    memcpy(in.look, s_in.look, sizeof in.look);
    in.mouse[0] = s_in.mouse[0];
    in.mouse[1] = s_in.mouse[1];
    s_in.mouse[0] = s_in.mouse[1] = 0.0;
    in.zoom = s_in.zoom;
    in.roll = s_in.roll;
    in.mult = s_in.mult;
    if (s_rh) { /* rechtshaendige Welt: Bildschirm-rechts = -r, Drehung nach rechts = Gier kleiner (rcam_selftest RH) */
        in.move[0] = -in.move[0];
        in.look[0] = -in.look[0];
        in.mouse[0] = -in.mouse[0];
        in.roll = -in.roll;
    }
    rcam_step(&s_cam, &in, &s_par, dt);
    if (g_cfg.replay_freecam_test && (s_n_apply % 30u) == 0u) /* TEST/DIAG: Pose (nur Kamerazustand, keine Eingaben) */
        HLOG_I("RCAM-POSE: n=%u ort=%.1f,%.1f,%.1f gier=%.3f nick=%.3f roll=%.3f sichtfeld=%.1f | spielkamera %s %.1f,%.1f,%.1f",
               s_n_apply, s_cam.shown.pos[0], s_cam.shown.pos[1], s_cam.shown.pos[2], s_cam.shown.yaw, s_cam.shown.pitch,
               s_cam.shown.roll, s_cam.shown.fov, s_game_ok ? "ok" : "-", s_game.pos[0], s_game.pos[1], s_game.pos[2]);
    if (s_in.focus != 0.0) { /* Schaerfeebene: Faktor e^1,5 je Sekunde, 0,5 m .. 5 km */
        double fo = (double)s_dof_focus * exp(s_in.focus * 1.5 * (dt > 0.25 ? 0.25 : dt));
        s_dof_focus = (float)rcam_clampd(fo, 0.5 * s_unit, 5000.0 * s_unit);
    }
    s_n_apply++;
}

/* SB: Aufruf PerspectiveFovLH im Aussenkamera-Zweig (stdcall, 5 Argumente). */
typedef void *(__stdcall *rc_fovlh_t)(void *, float, float, float, float);
static void *__stdcall rc_sb_proj(void *out, float fovy, float aspect, float zn, float zf)
{
    void *r = ((rc_fovlh_t)(uintptr_t)SBA(RC_SB_FOVLH))(out, fovy, aspect, zn, zf);
    if (s_active && s_cam.valid) {
        float v[16], pm[16];
        double asp = aspect > 0.1f ? aspect : 4.0 / 3.0;
        __try { /* Spielkamera dieses Bildes (eben gebaut, Aussenkamera der Wiedergabe) fuer "Zuruecksetzen" */
            memcpy(v, (const void *)(uintptr_t)SBA(RC_SB_VIEW), sizeof v);
            s_game_ok = s_rh ? rcam_pose_from_view_rh(v, &s_game) : rcam_pose_from_view(v, &s_game);
            s_game.fov = (double)fovy * 180.0 / RCAM_PI;
        } __except (EXCEPTION_EXECUTE_HANDLER) { s_game_ok = 0; }
        if (s_reset_req && s_game_ok) {
            s_reset_req = 0;
            s_cam.home = s_game;
            rcam_pose_sane(&s_cam.home, &s_par);
            rcam_reset(&s_cam);
        }
        rc_step();
        if (s_rh) { /* wie das Spiel (LookAtRH/PerspectiveFovRH); LH wuerde das Bild spiegeln und die Dreiecke umdrehen */
            rcam_view_rh(&s_cam.shown, v);
            rcam_proj_rh(pm, s_cam.shown.fov * RCAM_PI / 180.0, asp, zn, zf);
        } else {
            rcam_view_lh(&s_cam.shown, v);
            rcam_proj_lh(pm, s_cam.shown.fov * RCAM_PI / 180.0, asp, zn, zf);
        }
        __try {
            memcpy((void *)(uintptr_t)SBA(RC_SB_VIEW), v, sizeof v);
            memcpy((void *)(uintptr_t)SBA(RC_SB_PROJ), pm, sizeof pm);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        s_zn = zn;
        s_zf = zf;
        s_fovy = (float)(s_cam.shown.fov * RCAM_PI / 180.0);
        /* Sicht-Zellenkarte (Gelaende/Objekt-Auswahl, W614) aus der freien Kamera; Reserve 25 % fuer Hor+/Rollen */
        sb_viewmap_freecam(1, s_cam.shown.pos[0], s_cam.shown.pos[2], s_cam.shown.yaw,
                           atan(tan(s_fovy * 0.5) * asp) * 1.25 + fabs(s_cam.shown.roll) * 0.5);
    }
    return r;
}

/* LoC: Pose der Spielkamera lesen (nach FUN_00021BF0 dieses Takts). */
static int rc_loc_pose(rcam_pose_t *p)
{
    u32 P = rc_rd(RC_LOC_BUF) & 1u;
    float k0 = rc_rdf(RC_LOC_FOVK0), k1 = rc_rdf(RC_LOC_FOVK1), z = rc_rdf(RC_LOC_ZOOM);
    int k;
    for (k = 0; k < 3; k++) p->pos[k] = rc_rdf(RC_LOC_POS + P * 12u + (u32)k * 4u);
    p->yaw = rc_rdf(RC_LOC_YAW);
    p->pitch = rc_rdf(RC_LOC_PITCH);
    p->roll = -rc_rdf(RC_LOC_ROLL); /* Spiel: oben = (0,1,0) * RotYawPitchRoll -> Vorzeichen umgekehrt zur Pose */
    p->fov = (double)(k0 - z) * (double)k1 * 180.0 / RCAM_PI;
    if (!(p->fov > 1.0 && p->fov < 170.0)) p->fov = 60.0;
    return p->pos[0] == p->pos[0];
}

typedef void(__cdecl *rc_void_t)(void);
static void __cdecl rc_loc_cam(void)
{
    int ov = s_active && rc_loc_replay();
    u32 zsave = 0;
    if (ov) {
        u32 P = rc_rd(RC_LOC_BUF) & 1u;
        float k0 = rc_rdf(RC_LOC_FOVK0), k1 = rc_rdf(RC_LOC_FOVK1);
        int k;
        zsave = rc_rd(RC_LOC_ZOOM);
        /* Start erst, wenn die spieleigene freie Kamera (0x10 -> 0x11) steht: deren Pose liegt am betrachteten VT. Die
         * vorige Viewer-Kamera kann die Karte (hoch ueber dem Feld) oder das Cockpit sein. Rueckfall nach 60 Takten. */
        if (s_reset_req) { /* Zuruecksetzen: spieleigene Freikamera neu am betrachteten VT, deren Pose als Ziel */
            s_reset_req = 0;
            rc_wr(RC_LOC_MODE, 0x10u);
            s_pending_init = 1;
            s_reset_keep = 1;
        }
        if (s_pending_init && rc_rd(RC_LOC_MODE) != 0x11u && ++s_pending_init < 62) {
            ov = 0;
            if (s_reset_keep && s_cam.valid) ov = 1; /* waehrend des Neustarts der Spielkamera die eigene Pose halten */
        }
        if (ov && s_pending_init && rc_rd(RC_LOC_MODE) == 0x11u && s_reset_keep) { /* Neustart fertig: gedaempft hinfahren */
            rcam_pose_t gp;
            if (rc_loc_pose(&gp)) {
                s_cam.home = gp;
                rcam_pose_sane(&s_cam.home, &s_par);
                rcam_reset(&s_cam);
            }
            s_pending_init = 0;
            s_reset_keep = 0;
        }
        if (ov && s_pending_init && !s_reset_keep) {
            rcam_pose_t gp;
            if (rc_loc_pose(&gp)) {
                rcam_start(&s_cam, &gp, &s_par);
                HLOG_I("RCAM: Startpose LoC ort=%.0f,%.0f,%.0f gier=%.3f nick=%.3f sichtfeld=%.1f", gp.pos[0], gp.pos[1],
                       gp.pos[2], gp.yaw, gp.pitch, gp.fov);
            }
            s_pending_init = 0;
        }
        if (s_cam.valid) {
            rc_step();
            for (k = 0; k < 3; k++) rc_wrf(RC_LOC_POS + P * 12u + (u32)k * 4u, (float)s_cam.shown.pos[k]);
            rc_wrf(RC_LOC_YAW, (float)s_cam.shown.yaw);
            rc_wrf(RC_LOC_PITCH, (float)s_cam.shown.pitch);
            rc_wrf(RC_LOC_ROLL, (float)-s_cam.shown.roll);
            if (k1 > 1e-9f) rc_wrf(RC_LOC_ZOOM, (float)(k0 - (s_cam.shown.fov * RCAM_PI / 180.0) / k1));
        }
    }
    ((rc_void_t)(uintptr_t)RC_LOC_CAMFN)();
    if (ov && !s_rh_known) { /* Haendigkeit aus der eben gebauten Projektion [0x307360 + P*64] (Element [11]) */
        float p11 = rc_rdf(RC_LOC_PROJ + (rc_rd(RC_LOC_BUF) & 1u) * 64u + 44u);
        s_rh = p11 < 0.0f;
        s_rh_known = 1;
        HLOG_I("RCAM: LoC-Projektion [11]=%.2f -> %s", p11, s_rh ? "rechtshaendig" : "linkshaendig");
    }
    if (ov) {
        rc_wr(RC_LOC_ZOOM, zsave);
        s_zn = rc_rdf(RC_LOC_NEAR);
        s_zf = rc_rdf(RC_LOC_FAR);
        s_fovy = (float)(s_cam.shown.fov * RCAM_PI / 180.0);
    }
}

void sb_rcam_init(void)
{
    QueryPerformanceFrequency(&s_qpf);
    if (!g_cfg.replay_freecam || s_hooked) return;
    s_unit = g_sba_loc ? 100.0 : 1.0;
    rc_params();
    if (g_sba_loc) {
        int a = rc_patch_call(RC_LOC_SITE0, RC_LOC_CAMFN, (void *)rc_loc_cam, "LoC-Kamera Replay (0x2F16F)");
        int b = rc_patch_call(RC_LOC_SITE1, RC_LOC_CAMFN, (void *)rc_loc_cam, "LoC-Kamera Takt (0x2F210)");
        s_hooked = a || b;
    } else {
        s_hooked = rc_patch_call(SBA(RC_SB_SITE), SBA(RC_SB_FOVLH), (void *)rc_sb_proj, "SB-Wiedergabe Projektion (0x420F7)");
    }
    HLOG_I("RCAM: freie Replay-Kamera %s (%s, Tempo %d m/s, Daempfung %d ms, Sichtfeld %d..%d Grad, Tiefenschaerfe %d)",
           s_hooked ? "bereit" : "NICHT verfuegbar (Haken fehlt)", g_sba_loc ? "LoC" : "SB", g_cfg.replay_freecam_speed,
           g_cfg.replay_freecam_damp, (int)s_par.fov_min, (int)s_par.fov_max, g_cfg.replay_dof);
}

/* ------------------------------------------------------------------ an/aus */
static void rc_on(void)
{
    rc_params();
    memset(&s_in, 0, sizeof s_in);
    s_tlast.QuadPart = 0;
    s_dof_mode = rc_clampi(g_cfg.replay_dof, 0, 2);
    s_dof_focus = (float)(rc_clampi(g_cfg.replay_dof_focus, 1, 2000) * s_unit);
    s_dof_auto = s_dof_focus;
    s_clean = 0;
    if (g_sba_loc) {
        s_rh = 0; /* bis zur ersten Projektion: LoC-Pose ist die Spielgroesse selbst (kein Matrix-Lesen) */
        s_rh_known = 0;
        s_saved[0] = rc_rd(RC_LOC_CAMSEL);
        s_saved[1] = rc_rd(RC_LOC_CAMSEL2);
        rc_wr(RC_LOC_CAMSEL, 0x10u);
        rc_wr(RC_LOC_CAMSEL2, 0x10u);
        s_pending_init = 1;
        s_cam.valid = 0;
    } else {
        float v[16], pm[16];
        rcam_pose_t gp;
        int ok = 0;
        __try {
            memcpy(v, (const void *)(uintptr_t)SBA(RC_SB_VIEW), sizeof v);
            memcpy(pm, (const void *)(uintptr_t)SBA(RC_SB_PROJ), sizeof pm);
            ok = 1;
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        s_rh = pm[11] < 0.0f;
        if (!ok || !(s_rh ? rcam_pose_from_view_rh(v, &gp) : rcam_pose_from_view(v, &gp))) {
            HLOG_W("RCAM: Spielkamera nicht lesbar - freie Kamera bleibt aus");
            return;
        }
        gp.fov = rcam_fov_from_proj(pm);
        HLOG_I("RCAM: Spielsicht %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f | %.1f %.1f %.1f; Projektion [5]=%.3f [10]=%.4f "
               "[11]=%.1f [14]=%.4f; oben %.2f %.2f %.2f", v[0], v[1], v[2], v[4], v[5], v[6], v[8], v[9], v[10], v[12], v[13], v[14],
               pm[5], pm[10], pm[11], pm[14], rc_rdf(SBA(0x2A4C08u)), rc_rdf(SBA(0x2A4C0Cu)), rc_rdf(SBA(0x2A4C10u)));
        rcam_start(&s_cam, &gp, &s_par);
        s_saved[0] = rc_rd(SBA(RC_SB_CAM));
        HLOG_I("RCAM: Startpose SB ort=%.1f,%.1f,%.1f gier=%.3f nick=%.3f sichtfeld=%.1f (Ansicht %u)", gp.pos[0], gp.pos[1],
               gp.pos[2], gp.yaw, gp.pitch, gp.fov, s_saved[0]);
    }
    s_on_f = hooks_frame_count();
    s_n_apply = 0;
    InterlockedExchange(&s_active, 1);
    HLOG_I("RCAM: freie Kamera AN (f=%u, Tiefenschaerfe %ld)", s_on_f, s_dof_mode);
}

static void rc_clean_set(int on)
{
    if (on && !s_clean) {
        s_saved_label = g_cfg.replay_label;
        s_saved_logo = g_cfg.replay_logo;
        g_cfg.replay_label = 0;
        g_cfg.replay_logo = 0;
    } else if (!on && s_clean) {
        g_cfg.replay_label = s_saved_label;
        g_cfg.replay_logo = s_saved_logo;
    }
    InterlockedExchange(&s_clean, on ? 1 : 0);
}

static void rc_off(const char *why)
{
    if (!s_active) return;
    rc_clean_set(0);
    InterlockedExchange(&s_active, 0);
    if (g_sba_loc) {
        rc_wr(RC_LOC_CAMSEL, s_saved[0]);
        rc_wr(RC_LOC_CAMSEL2, s_saved[1]);
    } else {
        rc_wr(SBA(RC_SB_CAM), s_saved[0]);
        sb_viewmap_freecam(0, 0.0, 0.0, 0.0, 0.0);
    }
    s_cam.valid = 0;
    s_pending_init = 0;
    HLOG_I("RCAM: freie Kamera AUS (%s, f=%u, %u Bilder uebersteuert)", why, hooks_frame_count(), s_n_apply);
}

/* ------------------------------------------------------------------ Eingabe */
static double rc_axis(int v, double dz)
{
    double a = (double)v / 32767.0;
    if (a > 1.0) a = 1.0;
    if (a < -1.0) a = -1.0;
    if (fabs(a) < dz) return 0.0;
    return (a > 0 ? a - dz : a + dz) / (1.0 - dz);
}

int sb_rcam_input(const imap_profile_t *prof, const imap_snap_t *snap)
{
    int lv[IMAP_LRP_N], i, rep;
    if (!g_cfg.replay_freecam || !s_hooked || !prof || !snap) return 0;
    rep = rc_replay();
    { /* Aktionen nur im bedienbaren Viewer (LoC: nicht bei offenem Pausenmenue) */
        const int act = rep && (!g_sba_loc || loc_rpc_viewer());
        for (i = 0; i < IMAP_LRP_N; i++) lv[i] = (act && i >= IMAP_LRP_RCAM0) ? imap_action_lrp(prof, snap, i) : 0;
    }
    if (!rep) {
        rc_off("Wiedergabe beendet");
        memset(s_prev, 0, sizeof s_prev);
        return 0;
    }
    if (lv[IMAP_LRP_FREECAM] && !s_prev[IMAP_LRP_FREECAM]) {
        if (s_active) rc_off("Aktion replay_freecam");
        else if (rc_ready()) rc_on();
        else HLOG_I("RCAM: freie Kamera hier noch nicht moeglich (VT-Startsequenz, f=%u)", hooks_frame_count());
    }
    if (s_active && !rc_ready()) rc_off("VT-Startsequenz");
    if (s_active) {
        double m;
        if (lv[IMAP_LRP_CAM_RESET] && !s_prev[IMAP_LRP_CAM_RESET]) {
            s_reset_req = 1; /* im Kamera-Haken: Ziel = aktuelle Spielkamera (SB) bzw. Spiel-Freikamera am VT (LoC) */
            HLOG_I("RCAM: zurueck zur Spielkamera (f=%u)", hooks_frame_count());
        }
        if (lv[IMAP_LRP_CAM_DOF] && !s_prev[IMAP_LRP_CAM_DOF]) {
            InterlockedExchange(&s_dof_mode, (s_dof_mode + 1) % 3);
            if (s_dof_mode == 2) s_dof_auto = s_dof_focus;
            HLOG_I("RCAM: Tiefenschaerfe %s (f=%u)", s_dof_mode == 0 ? "aus" : s_dof_mode == 1 ? "fest" : "Auto-Fokus",
                   hooks_frame_count());
        }
        if (lv[IMAP_LRP_CAM_CLEAN] && !s_prev[IMAP_LRP_CAM_CLEAN]) {
            rc_clean_set(!s_clean);
            HLOG_I("RCAM: saubere Aufnahme %s (f=%u)", s_clean ? "an" : "aus", hooks_frame_count());
        }
        s_in.move[0] = (double)(lv[IMAP_LRP_CAM_RIGHT] - lv[IMAP_LRP_CAM_LEFT]);
        s_in.move[1] = (double)(lv[IMAP_LRP_CAM_UP] - lv[IMAP_LRP_CAM_DOWN]);
        s_in.move[2] = (double)(lv[IMAP_LRP_CAM_FWD] - lv[IMAP_LRP_CAM_BACK]);
        s_in.look[0] = (double)(lv[IMAP_LRP_CAM_TURN_R] - lv[IMAP_LRP_CAM_TURN_L]);
        s_in.look[1] = (double)(lv[IMAP_LRP_CAM_LOOK_UP] - lv[IMAP_LRP_CAM_LOOK_DN]);
        s_in.zoom = (double)(lv[IMAP_LRP_CAM_ZOOM_IN] - lv[IMAP_LRP_CAM_ZOOM_OUT]);
        s_in.roll = (double)(lv[IMAP_LRP_CAM_ROLL_R] - lv[IMAP_LRP_CAM_ROLL_L]);
        s_in.focus = (double)(lv[IMAP_LRP_CAM_FOCUS_F] - lv[IMAP_LRP_CAM_FOCUS_N]);
        s_in.mult = lv[IMAP_LRP_CAM_FAST] ? 4.0 : lv[IMAP_LRP_CAM_SLOW] ? 0.25 : 1.0;
        if (snap->pad_present) { /* feste Pad-Achsen: linker Stick fahren, rechter schwenken, Trigger runter/hoch */
            const double dz = 0.2;
            double lx = rc_axis(snap->pad.lx, dz), ly = rc_axis(snap->pad.ly, dz);
            double rx = rc_axis(snap->pad.rx, dz), ry = rc_axis(snap->pad.ry, dz);
            double lt = snap->pad.lt / 255.0, rt = snap->pad.rt / 255.0;
            s_in.move[0] = rcam_clampd(s_in.move[0] + lx, -1.0, 1.0);
            s_in.move[2] = rcam_clampd(s_in.move[2] + ly, -1.0, 1.0);
            s_in.move[1] = rcam_clampd(s_in.move[1] + (rt > 0.1 ? rt : 0.0) - (lt > 0.1 ? lt : 0.0), -1.0, 1.0);
            s_in.look[0] = rcam_clampd(s_in.look[0] + rx, -1.0, 1.0);
            s_in.look[1] = rcam_clampd(s_in.look[1] + ry, -1.0, 1.0);
        }
        /* Maus: rechte Taste gehalten -> schwenken (Raw-Deltas, nur bei freier echter Maus) */
        m = (double)rc_clampi(g_cfg.replay_freecam_mouse, 10, 400) / 100.0 * 0.0025;
        if (!snap->real_blocked && snap->mouse_raw &&
            (snap->real_vk ? snap->real_vk(VK_RBUTTON) : (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0)) {
            s_in.mouse[0] += (double)snap->raw_dx * m;
            s_in.mouse[1] -= (double)snap->raw_dy * m;
        }
    }
    memcpy(s_prev, lv, sizeof s_prev);
    return s_active != 0;
}

/* ------------------------------------------------------------------ Bild-Takt, TEST */
typedef struct { unsigned at; int vk, len; const char *shot; } rc_test_step_t;
static const rc_test_step_t k_test[] = {
    /* Tiefenschaerfe an der Startpose (Spielkamera der Wiedergabe): fest 30 m, naeher, weiter, Auto-Fokus, aus */
    {0, 0, 0, "w882_00_spielkamera"},
    {30, VK_F7, 4, NULL},
    {70, 0, 0, "w882_01_frei_start"},
    {80, 'B', 4, NULL},
    {110, 0, 0, "w882_02_dof_30m"},
    {120, 'N', 60, NULL},
    {200, 0, 0, "w882_03_dof_nah"},
    {210, 'M', 130, NULL},
    {360, 0, 0, "w882_04_dof_fern"},
    {370, 'B', 4, NULL},
    {420, 0, 0, "w882_05_dof_auto"},
    {430, 'B', 4, NULL},
    /* Schwenk, Fahrt, Zoom, Rollen */
    {460, 0, 0, "w882_06_ohne_dof"},
    {470, VK_RIGHT, 90, NULL},
    {515, 0, 0, "w882_07_schwenk_mitte"},
    {600, 0, 0, "w882_08_schwenk_ende"},
    {610, 'W', 90, NULL},
    {610, 'E', 40, NULL},
    {660, 0, 0, "w882_09_fahrt"},
    {760, 0, 0, "w882_10_fahrt_ende"},
    {770, 'R', 40, NULL},
    {850, 0, 0, "w882_11_zoom"},
    {860, 'C', 30, NULL},
    {930, 0, 0, "w882_12_gerollt"},
    {940, VK_HOME, 4, NULL},
    {1060, 0, 0, "w882_13_zurueck"},
    {1070, 'H', 4, NULL},
    {1100, 0, 0, "w882_14_sauber"},
    {1110, 'H', 4, NULL},
    {1140, VK_F7, 4, NULL},
    {1190, 0, 0, "w882_15_aus"},
};

/* TEST 4 (LoC): Pause und Zeitlupe des Viewers bei laufender freier Kamera (P = replay_pause, Bild runter = replay_speed) */
static const rc_test_step_t k_test_ps[] = {
    {0, VK_F7, 4, NULL},
    {60, 0, 0, "w882_p0_frei"},
    {80, 'P', 4, NULL},
    {120, VK_RIGHT, 90, NULL},
    {240, 0, 0, "w882_p1_pause_schwenk"},
    {250, 'W', 60, NULL},
    {340, 0, 0, "w882_p2_pause_fahrt"},
    {350, 'P', 4, NULL},
    {400, VK_NEXT, 4, NULL},
    {430, VK_NEXT, 4, NULL},
    {480, VK_LEFT, 90, NULL},
    {600, 0, 0, "w882_p3_zeitlupe_schwenk"},
    {620, VK_F7, 4, NULL},
};

/* TEST 5 (Nachtrag 1): Profil mit umbelegter Taste (replay_freecam = KEY:F9, rcam_forward = KEY:I) - die Bedienhilfe
 * zeigt die Belegung aus dem Profil, F9 schaltet ein und aus */
static const rc_test_step_t k_test_rb[] = {
    {0, 0, 0, "w882_r0_spielkamera"},
    {30, VK_F9, 4, NULL},
    {90, 0, 0, "w882_r1_umbelegt_hilfe"},
    {100, 'I', 60, NULL},
    {180, 0, 0, "w882_r2_umbelegt_fahrt"},
    {190, VK_F9, 4, NULL},
    {240, 0, 0, "w882_r3_aus"},
};

static void rc_shot(const char *nm)
{
    strncpy_s(s_shot_name, sizeof s_shot_name, nm, _TRUNCATE);
    InterlockedExchange(&s_shot_req, 1);
}

void sb_rcam_frame(unsigned f)
{
    static unsigned t0;
    static int si, demo_done;
    if (!g_cfg.replay_freecam || !s_hooked) return;
    if (g_cfg.replay_freecam_test && g_sba_loc && !demo_done && rc_rd(RC_LOC_GMODE) == 2u && rc_rd(RC_LOC_DEMO) != 0u) {
        rc_wr(RC_LOC_DEMO, 0); /* TEST: Titel-Demo als bedienbarer Viewer (wie W457 loc_replay_ctrl_test) */
        demo_done = 1;
        HLOG_I("RCAM: TEST Titel-Demo -> Viewer (f=%u)", f);
    }
    if (s_active) {
        if (g_sba_loc) {
            if (rc_rd(RC_LOC_CAMSEL) != 0x10u) { rc_wr(RC_LOC_CAMSEL, 0x10u); rc_wr(RC_LOC_CAMSEL2, 0x10u); }
        } else {
            /* die Wiedergabe setzt ihre Ansicht je Bild neu (W254/W290): Aussenkamera halten */
            rc_wr(SBA(RC_SB_CAM), RC_SB_VIEWMODE);
            __try { *(volatile unsigned short *)(uintptr_t)SBA(RC_SB_FLAT) = 1; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
    }
    if (g_cfg.replay_freecam_test && g_cfg.input_test_hook) {
        int rep = rc_replay();
        if (rep && rc_ready() && !t0) {
            t0 = f + (g_sba_loc ? 120u : 1200u); /* Wiedergabe anlaufen lassen (SB: ab VT-Start; Hangarausfahrt vorbei) */
            HLOG_I("RCAM: TEST Folge ab f=%u", t0);
        }
        const int tsel = g_cfg.replay_freecam_test;
        const rc_test_step_t *tt = tsel == 4 ? k_test_ps : tsel == 5 ? k_test_rb : k_test;
        const int tn = tsel == 4   ? (int)(sizeof k_test_ps / sizeof k_test_ps[0])
                       : tsel == 5 ? (int)(sizeof k_test_rb / sizeof k_test_rb[0])
                                   : (int)(sizeof k_test / sizeof k_test[0]);
        while (t0 && f >= t0 && si < tn && f >= t0 + tt[si].at) {
            if (tt[si].vk) { /* LoC: Test-Slots im 20-Hz-Takt -> Haltezeit / 3 (gleiche Wirkdauer wie SB) */
                int len = g_sba_loc ? (tt[si].len + 2) / 3 : tt[si].len;
                replay_inject(tt[si].vk, len < 1 ? 1 : len);
            }
            if (tt[si].shot) rc_shot(tt[si].shot);
            HLOG_I("RCAM: TEST Schritt %d (f=%u)", si + 1, f);
            si++;
        }
    }
}

int sb_rcam_shot_due(char *name, unsigned cap)
{
    if (!s_shot_req || !name || cap < 16u || s_shot_n >= 64) return 0;
    InterlockedExchange(&s_shot_req, 0);
    InterlockedIncrement(&s_shot_n);
    strncpy_s(name, cap, s_shot_name, _TRUNCATE);
    return 1;
}

/* ------------------------------------------------------------------ Tiefenschaerfe */
int sb_rcam_dof(sb_rcam_dof_t *o)
{
    if (!o || !s_active || s_dof_mode == 0 || !s_cam.valid) return 0;
    o->mode = (int)s_dof_mode;
    o->focus = s_dof_mode == 2 ? s_dof_auto : s_dof_focus;
    o->strength = (float)rc_clampi(g_cfg.replay_dof_strength, 0, 100) / 100.0f;
    o->zn = s_zn;
    o->zf = s_zf;
    o->fovy = s_fovy;
    return o->strength > 0.0f && o->zf > o->zn;
}

void sb_rcam_dof_autofocus(float depth)
{
    if (!(depth > 0.0f) || depth != depth) return;
    /* weich nachfuehren (ca. 0,3 s bei 60 Bildern/s) */
    s_dof_auto += (depth - s_dof_auto) * 0.08f;
}

/* ------------------------------------------------------------------ Bedienhilfe */
static void rc_lw(const char *key, wchar_t *o, int cap)
{
    if (sb_lang_w(key, o, cap) != 0) o[0] = 0;
}

int sb_rcam_help_rows(const imap_profile_t *p, wchar_t (*row)[112], unsigned *col, int cap, int help)
{
    wchar_t fmt[112], k[8][32];
    int n = 0, i;
    if (!s_active || !p || cap < 8) return 0;
    if (s_clean) return 0;
    loc_rpc_bind_name(&p->lrp[IMAP_LRP_FREECAM], k[0], 32);
    loc_rpc_bind_name(&p->lrp[IMAP_LRP_HELP], k[7], 32);
    if (!help) {
        rc_lw("ovl.rcam_hint", fmt, 112);
        _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[7]);
        col[n++] = OVS_RGB_DIM;
        return n;
    }
    rc_lw("ovl.rcam_title", fmt, 112);
    _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[0]);
    col[n++] = OVS_RGB_ACCENT;
    for (i = 0; i < 6; i++) loc_rpc_bind_name(&p->lrp[IMAP_LRP_CAM_FWD + i], k[i], 32);
    rc_lw("ovl.rcam_move", fmt, 112);
    _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[0], k[2], k[1], k[3], k[4], k[5]);
    col[n++] = OVS_RGB_TEXT;
    for (i = 0; i < 4; i++) loc_rpc_bind_name(&p->lrp[IMAP_LRP_CAM_TURN_L + i], k[i], 32);
    rc_lw("ovl.rcam_look", fmt, 112);
    _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[0], k[1], k[2], k[3]);
    col[n++] = OVS_RGB_TEXT;
    for (i = 0; i < 4; i++) loc_rpc_bind_name(&p->lrp[IMAP_LRP_CAM_ZOOM_IN + i], k[i], 32);
    rc_lw("ovl.rcam_zoom", fmt, 112);
    _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[0], k[1], (int)(s_cam.shown.fov + 0.5), k[2], k[3]);
    col[n++] = OVS_RGB_TEXT;
    for (i = 0; i < 3; i++) loc_rpc_bind_name(&p->lrp[IMAP_LRP_CAM_FAST + i], k[i], 32);
    rc_lw("ovl.rcam_speed", fmt, 112);
    _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[0], k[1], k[2]);
    col[n++] = OVS_RGB_TEXT;
    for (i = 0; i < 3; i++) loc_rpc_bind_name(&p->lrp[IMAP_LRP_CAM_DOF + i], k[i], 32);
    {
        wchar_t st[32];
        rc_lw(s_dof_mode == 0 ? "ovl.rcam_dof_off" : s_dof_mode == 1 ? "ovl.rcam_dof_fix" : "ovl.rcam_dof_auto", st, 32);
        rc_lw("ovl.rcam_dof", fmt, 112);
        _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[0], st,
                     (int)((s_dof_mode == 2 ? s_dof_auto : s_dof_focus) / (float)s_unit + 0.5f), k[1], k[2]);
        col[n++] = s_dof_mode ? OVS_RGB_MID : OVS_RGB_TEXT;
    }
    loc_rpc_bind_name(&p->lrp[IMAP_LRP_CAM_CLEAN], k[0], 32);
    rc_lw("ovl.rcam_clean", fmt, 112);
    _snwprintf_s(row[n], 112, _TRUNCATE, fmt, k[0], k[7]);
    col[n++] = OVS_RGB_TEXT;
    rc_lw("ovl.rcam_pad", row[n], 112);
    col[n++] = OVS_RGB_DIM;
    return n;
}
