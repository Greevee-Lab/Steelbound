/* rcam_selftest.c - W882 REPLAY-KAMERA: Selbsttest der Kamera-Mathematik (sb_rcam_core.h).
 * Faelle: Daempfung (Zeitkonstante, bildratenunabhaengig), Grenzen (Nick, Rollen, Sichtfeld), Zuruecksetzen,
 * Fahrt in Blickrichtung, Sichtmatrix <-> Pose (Hin- und Rueckweg, auch gerollt), Projektion wie D3DX,
 * Tiefenschaerfe (CoC 0 im Fokus, waechst vor/hinter, Grenze), Linearisierung der Tiefe. Exit 0 = alles gruen. */
#include <stdio.h>
#include "sb_rcam_core.h"

static int g_fail, g_n;
#define CHECK(c, ...) do { g_n++; if (!(c)) { g_fail++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static rcam_param_t par(void)
{
    rcam_param_t p;
    memset(&p, 0, sizeof p);
    p.speed = 10.0;
    p.turn = RCAM_PI / 2.0;
    p.zoom = 0.8;
    p.roll = RCAM_PI / 4.0;
    p.damp_s = 0.3;
    p.fov_min = 10.0;
    p.fov_max = 100.0;
    return p;
}

static rcam_pose_t pose0(void)
{
    rcam_pose_t g;
    memset(&g, 0, sizeof g);
    g.pos[0] = 100.0; g.pos[1] = 20.0; g.pos[2] = -50.0;
    g.yaw = 0.3; g.pitch = -0.1; g.roll = 0.0; g.fov = 45.0;
    return g;
}

static double dabs(double v) { return v < 0 ? -v : v; }

int main(void)
{
    rcam_param_t p = par();
    rcam_state_t s;
    rcam_input_t in;
    rcam_pose_t g = pose0(), b;
    float v[16], pm[16];
    int i, k;

    /* 1. Start: Ziel = gezeigt = home */
    rcam_start(&s, &g, &p);
    CHECK(s.valid && s.shown.yaw == g.yaw && s.home.pos[0] == 100.0, "Start uebernimmt die Spielkamera");

    /* 2. Daempfung: Sprung im Ziel, nach tau 63 %, bildratenunabhaengig (60 vs 240 Schritte/s) */
    {
        rcam_state_t a, c;
        rcam_start(&a, &g, &p);
        rcam_start(&c, &g, &p);
        a.target.pos[0] += 10.0;
        c.target.pos[0] += 10.0;
        memset(&in, 0, sizeof in);
        for (i = 0; i < 18; i++) rcam_step(&a, &in, &p, 1.0 / 60.0);  /* 0,3 s */
        for (i = 0; i < 72; i++) rcam_step(&c, &in, &p, 1.0 / 240.0); /* 0,3 s */
        CHECK(dabs((a.shown.pos[0] - 100.0) - 6.3212) < 0.01, "Daempfung 63 %% nach tau (%.4f)", a.shown.pos[0] - 100.0);
        CHECK(dabs(a.shown.pos[0] - c.shown.pos[0]) < 1e-6, "Daempfung bildratenunabhaengig (%.6f / %.6f)", a.shown.pos[0], c.shown.pos[0]);
        p.damp_s = 0.0;
        rcam_start(&a, &g, &p);
        a.target.pos[0] += 10.0;
        rcam_step(&a, &in, &p, 1.0 / 60.0);
        CHECK(dabs(a.shown.pos[0] - 110.0) < 1e-9, "Daempfung 0 = sofort");
        p.damp_s = 0.3;
    }

    /* 3. Fahrt vor: 1 s volle Auslenkung = speed Einheiten in Blickrichtung (Ziel) */
    rcam_start(&s, &g, &p);
    memset(&in, 0, sizeof in);
    in.move[2] = 1.0;
    in.mult = 1.0;
    for (i = 0; i < 60; i++) rcam_step(&s, &in, &p, 1.0 / 60.0);
    {
        double f[3], r[3], d = 0.0;
        rcam_basis(g.yaw, g.pitch, f, r);
        for (k = 0; k < 3; k++) d += (s.target.pos[k] - g.pos[k]) * f[k];
        CHECK(dabs(d - 10.0) < 1e-6, "Fahrt vor 10 Einheiten (%.6f)", d);
        CHECK(s.shown.pos[0] != s.target.pos[0], "gezeigt folgt gedaempft");
    }
    /* seitlich bleibt waagerecht, hoch = +Y; Tempo-Faktor */
    rcam_start(&s, &g, &p);
    memset(&in, 0, sizeof in);
    in.move[0] = 1.0; in.move[1] = 1.0; in.mult = 4.0;
    rcam_step(&s, &in, &p, 0.1);
    CHECK(dabs(s.target.pos[1] - (20.0 + 4.0)) < 1e-9, "hoch = +Y mit Faktor 4 (%.6f)", s.target.pos[1]);
    {
        double dx = s.target.pos[0] - g.pos[0], dz = s.target.pos[2] - g.pos[2];
        CHECK(dabs(dx * dx + dz * dz - 16.0) < 1e-6, "seitlich waagerecht 4 Einheiten");
    }

    /* 4. Grenzen: Nick +-89 Grad, Rollen +-90, Sichtfeld 10..100, dt-Begrenzung 0,25 s */
    rcam_start(&s, &g, &p);
    memset(&in, 0, sizeof in);
    in.look[1] = 1.0; in.roll = 1.0; in.zoom = -1.0;
    for (i = 0; i < 400; i++) rcam_step(&s, &in, &p, 1.0 / 60.0);
    CHECK(dabs(s.target.pitch - RCAM_PITCH_MAX) < 1e-9, "Nick-Grenze (%.4f)", s.target.pitch);
    CHECK(dabs(s.target.roll - RCAM_ROLL_MAX) < 1e-9, "Roll-Grenze (%.4f)", s.target.roll);
    CHECK(dabs(s.target.fov - 100.0) < 1e-9, "Sichtfeld-Grenze oben (%.3f)", s.target.fov);
    in.zoom = 1.0;
    for (i = 0; i < 600; i++) rcam_step(&s, &in, &p, 1.0 / 60.0);
    CHECK(dabs(s.target.fov - 10.0) < 1e-9, "Sichtfeld-Grenze unten (%.3f)", s.target.fov);
    rcam_start(&s, &g, &p);
    memset(&in, 0, sizeof in);
    in.move[2] = 1.0;
    rcam_step(&s, &in, &p, 5.0); /* Pause/Haenger: hoechstens 0,25 s */
    {
        double d = 0.0, f[3], r[3];
        rcam_basis(g.yaw, g.pitch, f, r);
        for (k = 0; k < 3; k++) d += (s.target.pos[k] - g.pos[k]) * f[k];
        CHECK(dabs(d - 2.5) < 1e-6, "dt begrenzt (%.4f)", d);
    }
    /* Gier ueber +-pi: kuerzester Weg */
    rcam_start(&s, &g, &p);
    s.shown.yaw = s.target.yaw = 3.10;
    s.target.yaw = rcam_wrap(3.10 + 0.1);
    memset(&in, 0, sizeof in);
    rcam_step(&s, &in, &p, 0.3);
    CHECK(s.shown.yaw > 3.10 || s.shown.yaw < -3.0, "Gier ueber pi auf kurzem Weg (%.4f)", s.shown.yaw);

    /* 5. Zuruecksetzen: Ziel = Startpose, gezeigt laeuft gedaempft hin */
    rcam_start(&s, &g, &p);
    memset(&in, 0, sizeof in);
    in.move[2] = 1.0; in.look[0] = 1.0;
    for (i = 0; i < 120; i++) rcam_step(&s, &in, &p, 1.0 / 60.0);
    rcam_reset(&s);
    CHECK(s.target.pos[0] == g.pos[0] && s.target.yaw == rcam_wrap(g.yaw), "Zuruecksetzen setzt das Ziel");
    memset(&in, 0, sizeof in);
    for (i = 0; i < 300; i++) rcam_step(&s, &in, &p, 1.0 / 60.0);
    CHECK(dabs(s.shown.pos[0] - g.pos[0]) < 1e-3 && dabs(s.shown.yaw - g.yaw) < 1e-4, "nach 5 s an der Startpose");

    /* 6. Sichtmatrix <-> Pose (D3DX LookAtLH-Konvention), auch gerollt */
    for (i = 0; i < 3; i++) {
        rcam_pose_t q = g;
        q.yaw = -2.0 + i * 1.7;
        q.pitch = -0.6 + i * 0.5;
        q.roll = i == 2 ? 0.35 : 0.0;
        rcam_view_lh(&q, v);
        CHECK(rcam_pose_from_view(v, &b), "Pose aus Sicht lesbar (%d)", i);
        CHECK(dabs(b.pos[0] - q.pos[0]) < 1e-3 && dabs(b.pos[1] - q.pos[1]) < 1e-3 && dabs(b.pos[2] - q.pos[2]) < 1e-3,
              "Ort zurueck (%d: %.4f %.4f %.4f)", i, b.pos[0], b.pos[1], b.pos[2]);
        CHECK(dabs(rcam_wrap(b.yaw - q.yaw)) < 1e-5 && dabs(b.pitch - q.pitch) < 1e-5 && dabs(b.roll - q.roll) < 1e-5,
              "Winkel zurueck (%d: %.5f %.5f %.5f)", i, b.yaw, b.pitch, b.roll);
    }
    { /* Auge auf (0,0,0) im Sichtraum, Punkt voraus auf +z */
        rcam_pose_t q = g;
        double f[3], r[3], pt[3], z;
        rcam_view_lh(&q, v);
        rcam_basis(q.yaw, q.pitch, f, r);
        for (k = 0; k < 3; k++) pt[k] = q.pos[k] + f[k] * 7.0;
        z = pt[0] * v[2] + pt[1] * v[6] + pt[2] * v[10] + v[14];
        CHECK(dabs(z - 7.0) < 1e-3, "Punkt 7 voraus hat Sicht-z 7 (%.4f)", z);
    }

    /* 6b. Rechtshaendig (SB1): Pose -> LookAtRH -> Pose; Punkt voraus hat Sicht-z < 0; Projektion RH wie D3DX */
    {
        rcam_pose_t q = g;
        double f[3], r[3], pt[3], z, x;
        q.yaw = 0.7; q.pitch = 0.3; q.roll = 0.2;
        rcam_view_rh(&q, v);
        CHECK(rcam_pose_from_view_rh(v, &b) && dabs(rcam_wrap(b.yaw - q.yaw)) < 1e-5 && dabs(b.pitch - q.pitch) < 1e-5 &&
              dabs(b.roll - q.roll) < 1e-5 && dabs(b.pos[1] - q.pos[1]) < 1e-3, "RH: Pose zurueck (%.5f %.5f %.5f)", b.yaw, b.pitch, b.roll);
        q.roll = 0.0;
        rcam_view_rh(&q, v);
        rcam_basis(q.yaw, q.pitch, f, r);
        for (k = 0; k < 3; k++) pt[k] = q.pos[k] + f[k] * 7.0 + r[k] * 2.0;
        z = pt[0] * v[2] + pt[1] * v[6] + pt[2] * v[10] + v[14];
        x = pt[0] * v[0] + pt[1] * v[4] + pt[2] * v[8] + v[12];
        CHECK(dabs(z + 7.0) < 1e-3 && dabs(x + 2.0) < 1e-3, "RH: voraus z=-7 (%.4f), rcam-rechts = RH-x negativ (%.4f)", z, x);
        rcam_proj_rh(pm, 60.0 * RCAM_PI / 180.0, 4.0 / 3.0, 0.1, 1000.0);
        CHECK(pm[11] == -1.0f && dabs(pm[10] - 1000.0 / (0.1 - 1000.0)) < 1e-5 && dabs(pm[14] - 0.1 * 1000.0 / (0.1 - 1000.0)) < 1e-5,
              "RH: Projektion wie PerspectiveFovRH");
    }

    /* 7. Projektion wie D3DXMatrixPerspectiveFovLH, Sichtfeld zurueck */
    rcam_proj_lh(pm, 60.0 * RCAM_PI / 180.0, 16.0 / 9.0, 0.1, 1000.0);
    CHECK(dabs(pm[5] - 1.7320508) < 1e-5 && dabs(pm[0] - 1.7320508 * 9.0 / 16.0) < 1e-5 && pm[11] == 1.0f,
          "Projektion (%.6f %.6f)", pm[5], pm[0]);
    CHECK(dabs(rcam_fov_from_proj(pm) - 60.0) < 1e-3, "Sichtfeld aus Projektion (%.4f)", rcam_fov_from_proj(pm));

    /* 8. Tiefenschaerfe */
    CHECK(rcam_coc_px(30.0, 30.0, 40.0, 20.0) == 0.0, "CoC 0 in der Schaerfeebene");
    CHECK(rcam_coc_px(15.0, 30.0, 40.0, 20.0) > 0.0 && rcam_coc_px(60.0, 30.0, 40.0, 20.0) > 0.0, "CoC vor und hinter > 0");
    CHECK(rcam_coc_px(300.0, 30.0, 10.0, 20.0) > rcam_coc_px(60.0, 30.0, 10.0, 20.0), "CoC waechst mit Abstand");
    CHECK(rcam_coc_px(1.0, 30.0, 40.0, 20.0) == 20.0, "CoC-Grenze");
    { /* Linearisierung: z aus Projektion fuer w=50 zurueck */
        double zn = 0.1, zf = 1000.0, w = 50.0, q = zf / (zf - zn), z = q - zn * q / w;
        CHECK(dabs(rcam_depth_lin(z, zn, zf) - 50.0) < 1e-6, "Tiefe linear (%.6f)", rcam_depth_lin(z, zn, zf));
    }

    printf("rcam_selftest: %d/%d ok\n", g_n - g_fail, g_n);
    return g_fail ? 1 : 0;
}
