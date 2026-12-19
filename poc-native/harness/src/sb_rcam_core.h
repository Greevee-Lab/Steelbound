/* sb_rcam_core.h - W882 REPLAY-KAMERA: reine Mathematik der freien Live-Kamera (ohne Windows/D3D, auch im
 * Selbsttest rcam_selftest). Beschreibung und Einbindung: sb_rcam.h.
 *
 * Pose: Ort (Spiel-Einheiten, Y oben), Gier (rad, um +Y, 0 = Blick +Z), Nick (rad, + = nach oben), Rollen (rad),
 * senkrechtes Sichtfeld (Grad). Blickrichtung f = (sin g * cos n, sin n, cos g * cos n) - dieselbe Zerlegung wie
 * die LoC-Kamera (FUN_00045AC0: Ziel = Ort + Richtung) und wie D3DXMatrixLookAtLH der SB-Wiedergabe.
 *
 * Steuerung: Eingaben (Bewegung/Drehen/Zoom/Rollen je Sekunde, Maus-Deltas direkt) wirken auf die ZIEL-Pose; die
 * gezeigte Pose folgt ihr exponentiell gedaempft (Zeitkonstante damp_s, 0 = sofort). So beginnen und enden
 * Schwenks und Fahrten weich, unabhaengig von der Bildrate (dt in Sekunden, Echtzeit). */
#ifndef SB_RCAM_CORE_H
#define SB_RCAM_CORE_H
#include <math.h>
#include <string.h>

#define RCAM_PI 3.14159265358979323846
#define RCAM_PITCH_MAX (89.0 * RCAM_PI / 180.0)
#define RCAM_ROLL_MAX (90.0 * RCAM_PI / 180.0)

typedef struct {
    double pos[3];
    double yaw, pitch, roll; /* rad */
    double fov;              /* Grad, senkrecht */
} rcam_pose_t;

typedef struct {
    double speed;    /* Einheiten je Sekunde bei voller Auslenkung (Tempo 1x) */
    double turn;     /* rad je Sekunde bei voller Auslenkung (Tasten/Stick) */
    double zoom;     /* Faktor-Exponent je Sekunde (Sichtfeld *= exp(-zoom * z * dt)) */
    double roll;     /* rad je Sekunde */
    double damp_s;   /* Zeitkonstante der Daempfung in Sekunden (0 = ungedaempft) */
    double fov_min, fov_max; /* Grad */
} rcam_param_t;

/* Eingaben eines Schritts. move: x = rechts, y = hoch, z = vor (-1..1); look: x = Gier (+ rechts), y = Nick (+ hoch)
 * (-1..1, je Sekunde); mouse: direkte Winkel (rad) seit dem letzten Schritt; zoom: + = hinein (-1..1); roll: + = rechts;
 * mult: Tempo-Faktor (schnell/langsam). */
typedef struct {
    double move[3];
    double look[2];
    double mouse[2];
    double zoom, roll, mult;
} rcam_input_t;

typedef struct {
    rcam_pose_t target, shown;
    rcam_pose_t home; /* Pose beim Einschalten (Zuruecksetzen) */
    int valid;
} rcam_state_t;

static double rcam_clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Winkel auf (-pi, pi] */
static double rcam_wrap(double a)
{
    while (a > RCAM_PI) a -= 2.0 * RCAM_PI;
    while (a <= -RCAM_PI) a += 2.0 * RCAM_PI;
    return a;
}

static void rcam_basis(double yaw, double pitch, double f[3], double r[3])
{
    double cy = cos(yaw), sy = sin(yaw), cp = cos(pitch), sp = sin(pitch);
    f[0] = sy * cp;
    f[1] = sp;
    f[2] = cy * cp;
    r[0] = cy; /* rechts = waagerecht (Fahrt seitlich bleibt auf gleicher Hoehe) */
    r[1] = 0.0;
    r[2] = -sy;
}

/* Gewicht der Daempfung fuer dt: 1 - exp(-dt/tau). */
static double rcam_alpha(double dt, double tau)
{
    if (tau <= 1e-6) return 1.0;
    if (dt <= 0.0) return 0.0;
    return 1.0 - exp(-dt / tau);
}

static void rcam_pose_sane(rcam_pose_t *p, const rcam_param_t *pr)
{
    p->yaw = rcam_wrap(p->yaw);
    p->pitch = rcam_clampd(p->pitch, -RCAM_PITCH_MAX, RCAM_PITCH_MAX);
    p->roll = rcam_clampd(p->roll, -RCAM_ROLL_MAX, RCAM_ROLL_MAX);
    p->fov = rcam_clampd(p->fov, pr->fov_min, pr->fov_max);
}

/* Start: Ziel = gezeigt = home = Pose der Spielkamera. */
static void rcam_start(rcam_state_t *s, const rcam_pose_t *game, const rcam_param_t *pr)
{
    memset(s, 0, sizeof *s);
    s->target = *game;
    rcam_pose_sane(&s->target, pr);
    s->shown = s->target;
    s->home = s->target;
    s->valid = 1;
}

/* Zuruecksetzen: das Ziel faehrt gedaempft zur Startpose zurueck. */
static void rcam_reset(rcam_state_t *s) { if (s->valid) s->target = s->home; }

/* Ein Schritt (dt Sekunden, Echtzeit; > 0,25 s wird begrenzt, z. B. nach einer Pause des Spiels). */
static void rcam_step(rcam_state_t *s, const rcam_input_t *in, const rcam_param_t *pr, double dt)
{
    double f[3], r[3], v, a;
    int k;
    if (!s->valid) return;
    if (dt < 0.0) dt = 0.0;
    if (dt > 0.25) dt = 0.25;
    /* Ziel: Drehen zuerst (Fahrt in die neue Richtung) */
    s->target.yaw += (in->look[0] * pr->turn * dt) + in->mouse[0];
    s->target.pitch += (in->look[1] * pr->turn * dt) + in->mouse[1];
    s->target.roll += in->roll * pr->roll * dt;
    if (in->zoom != 0.0) s->target.fov *= exp(-in->zoom * pr->zoom * dt);
    rcam_pose_sane(&s->target, pr);
    rcam_basis(s->target.yaw, s->target.pitch, f, r);
    v = pr->speed * (in->mult > 0.0 ? in->mult : 1.0) * dt;
    for (k = 0; k < 3; k++)
        s->target.pos[k] += (f[k] * in->move[2] + r[k] * in->move[0]) * v + (k == 1 ? in->move[1] * v : 0.0);
    /* gezeigt: gedaempft zum Ziel (Winkel ueber den kuerzesten Weg) */
    a = rcam_alpha(dt, pr->damp_s);
    for (k = 0; k < 3; k++) s->shown.pos[k] += (s->target.pos[k] - s->shown.pos[k]) * a;
    s->shown.yaw = rcam_wrap(s->shown.yaw + rcam_wrap(s->target.yaw - s->shown.yaw) * a);
    s->shown.pitch += (s->target.pitch - s->shown.pitch) * a;
    s->shown.roll += (s->target.roll - s->shown.roll) * a;
    s->shown.fov += (s->target.fov - s->shown.fov) * a;
}

/* ---------------- Matrizen (D3DX-Konvention: Zeilenvektoren, linkshaendig) ---------------- */

/* Sichtmatrix aus Pose (wie D3DXMatrixLookAtLH(Auge, Auge + f, oben gerollt)). */
static void rcam_view_lh(const rcam_pose_t *p, float out[16])
{
    double f[3], r[3], u[3], rr[3], uu[3], cr = cos(p->roll), sr = sin(p->roll), e[3];
    int k;
    rcam_basis(p->yaw, p->pitch, f, r);
    /* oben = f x r (LH: r x f = oben? r=(1,0,0), f=(0,0,1): f x r = (0*0-1*0, 1*1-0*0, 0) = (0,1,0)) */
    u[0] = f[1] * r[2] - f[2] * r[1];
    u[1] = f[2] * r[0] - f[0] * r[2];
    u[2] = f[0] * r[1] - f[1] * r[0];
    { /* r ist waagerecht; bei Nick != 0 ist u schon senkrecht zu f und r, normieren */
        double n = sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        if (n > 1e-12) for (k = 0; k < 3; k++) u[k] /= n;
    }
    for (k = 0; k < 3; k++) { /* Rollen um f (+ = im Uhrzeigersinn gesehen, rechts runter) */
        rr[k] = r[k] * cr - u[k] * sr;
        uu[k] = u[k] * cr + r[k] * sr;
    }
    for (k = 0; k < 3; k++) e[k] = p->pos[k];
    out[0] = (float)rr[0]; out[1] = (float)uu[0]; out[2] = (float)f[0]; out[3] = 0.0f;
    out[4] = (float)rr[1]; out[5] = (float)uu[1]; out[6] = (float)f[1]; out[7] = 0.0f;
    out[8] = (float)rr[2]; out[9] = (float)uu[2]; out[10] = (float)f[2]; out[11] = 0.0f;
    out[12] = (float)-(rr[0] * e[0] + rr[1] * e[1] + rr[2] * e[2]);
    out[13] = (float)-(uu[0] * e[0] + uu[1] * e[1] + uu[2] * e[2]);
    out[14] = (float)-(f[0] * e[0] + f[1] * e[1] + f[2] * e[2]);
    out[15] = 1.0f;
}

/* Projektion wie D3DXMatrixPerspectiveFovLH (fovy rad). */
static void rcam_proj_lh(float out[16], double fovy, double aspect, double zn, double zf)
{
    double ys = 1.0 / tan(fovy * 0.5), xs = ys / (aspect > 1e-6 ? aspect : 1.0), q = zf / (zf - zn);
    memset(out, 0, 16 * sizeof(float));
    out[0] = (float)xs;
    out[5] = (float)ys;
    out[10] = (float)q;
    out[11] = 1.0f;
    out[14] = (float)(-zn * q);
}

/* Pose aus einer Sichtmatrix (LH, Zeilenvektoren) zurueckgewinnen: f = 3. Spalte, Auge = -(t * R^T).
 * Rollen aus der Lage der Rechtsachse gegen die Waagerechte. 1 = ok. */
static int rcam_pose_from_view(const float v[16], rcam_pose_t *p)
{
    double f[3], r[3], u[3], t[3], n, hr[3], hu[3], fb[3];
    int k;
    for (k = 0; k < 3; k++) {
        r[k] = v[k * 4 + 0];
        u[k] = v[k * 4 + 1];
        f[k] = v[k * 4 + 2];
    }
    t[0] = v[12]; t[1] = v[13]; t[2] = v[14];
    n = sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (!(n > 1e-6) || n != n) return 0;
    for (k = 0; k < 3; k++) f[k] /= n;
    for (k = 0; k < 3; k++) p->pos[k] = -(t[0] * r[k] + t[1] * u[k] + t[2] * f[k]);
    p->pitch = asin(rcam_clampd(f[1], -1.0, 1.0));
    p->yaw = atan2(f[0], f[2]);
    rcam_basis(p->yaw, p->pitch, fb, hr);
    hu[0] = fb[1] * hr[2] - fb[2] * hr[1];
    hu[1] = fb[2] * hr[0] - fb[0] * hr[2];
    hu[2] = fb[0] * hr[1] - fb[1] * hr[0];
    p->roll = atan2(-(r[0] * hu[0] + r[1] * hu[1] + r[2] * hu[2]), r[0] * hr[0] + r[1] * hr[1] + r[2] * hr[2]);
    return 1;
}

/* Rechtshaendig (D3DXMatrixLookAtRH/PerspectiveFovRH, wie SB1: Projektion [11] = -1): z-Achse = Auge - Ziel, x-Achse =
 * oben x z. Fuer dieselbe Pose ist die RH-Sicht die LH-Sicht mit negierter Spalte 0 und 2 (inkl. Verschiebung). */
static void rcam_lh_rh_swap(float m[16])
{
    static const int k[8] = { 0, 4, 8, 12, 2, 6, 10, 14 };
    int i;
    for (i = 0; i < 8; i++) m[k[i]] = -m[k[i]];
}
static void rcam_view_rh(const rcam_pose_t *p, float out[16])
{
    rcam_view_lh(p, out);
    rcam_lh_rh_swap(out);
}
static int rcam_pose_from_view_rh(const float v[16], rcam_pose_t *p)
{
    float t[16];
    memcpy(t, v, sizeof t);
    rcam_lh_rh_swap(t);
    return rcam_pose_from_view(t, p);
}
static void rcam_proj_rh(float out[16], double fovy, double aspect, double zn, double zf)
{
    double ys = 1.0 / tan(fovy * 0.5), xs = ys / (aspect > 1e-6 ? aspect : 1.0), q = zf / (zn - zf);
    memset(out, 0, 16 * sizeof(float));
    out[0] = (float)xs;
    out[5] = (float)ys;
    out[10] = (float)q;
    out[11] = -1.0f;
    out[14] = (float)(zn * q);
}

/* Sichtfeld (Grad, senkrecht) aus einer Projektion (Element [5] = 1/tan(fovy/2)). */
static double rcam_fov_from_proj(const float pm[16])
{
    double ys = pm[5];
    if (!(ys > 1e-6)) return 60.0;
    return 2.0 * atan(1.0 / ys) * 180.0 / RCAM_PI;
}

/* ---------------- Tiefenschaerfe: Unschaerfekreis (rein, fuer Selbsttest und Shader-Konstanten) ----------------
 * Dicke Linse, Fokusentfernung s (Einheiten), Objektentfernung d: CoC ~ |d - s| / d * k (k = Staerke). In Pixel
 * begrenzt auf max_px. Ergebnis 0 im Fokus, waechst vor und hinter der Schaerfeebene. */
static double rcam_coc_px(double d, double s, double strength, double max_px)
{
    double c;
    if (!(d > 1e-6) || !(s > 1e-6)) return 0.0;
    c = fabs(d - s) / d * strength;
    return c > max_px ? max_px : c;
}

/* Blicktiefe aus D3D-Tiefe z (0..1) und Projektion (zn, zf): w = zn*zf / (zf - z*(zf-zn)). */
static double rcam_depth_lin(double z, double zn, double zf)
{
    double den = zf - z * (zf - zn);
    if (!(den > 1e-12)) return zf;
    return zn * zf / den;
}

#endif
