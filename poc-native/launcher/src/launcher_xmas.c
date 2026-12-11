/* launcher_xmas.c - W792 LAUNCHER-XMAS: dezenter Weihnachts-Skin des Launchers vom 10. bis 24.12. (lokales Datum).
 *
 * Nutzer 9.12.: "Im Zeitraum 10.12.-24.12. soll jedes Mal ein kleiner Weihnachts-Skin fuer den Launcher da sein
 * (deaktivierbar in den Optionen). Was Dezentes, aber Weihnachtliches, als kleines Easter Egg, Standard an."
 *
 * Inhalt (alles selbst gezeichnet, prozedural, keine Bilder/Schriften von aussen):
 *  - Lichterkette an der Unterkante der Kopfzeile: duenner Draht in flachen Boegen ueber die ganze Breite, kleine
 *    Birnchen in Rot/Gold/Tannengruen mit weichem Schein, die langsam (je Birne eigener Takt) atmen; an den
 *    Aufhaengepunkten je ein Stechpalmen-Akzent (zwei Blaetter, drei Beeren).
 *  - Leiser Schneefall ueber dem Hintergrund der Inhaltsflaeche (rechts der Seitenleiste, zwischen Kopf und
 *    Fussleiste): wenige, kleine, halbtransparente Flocken in drei Tiefen (ferne Punkte, nahe Punkte, wenige
 *    sechsarmige Kristalle), ruhig fallend mit leichtem Pendeln.
 *  - Gruss "Happy holidays" / "Frohe Feiertage" klein und gesperrt rechts in der Projektzeile (wie deren Stil), davor
 *    ein kleiner Stern - nur, wenn er neben die Projektzeile passt.
 *
 * Technik: Der Skin ist eine reine Ueberlagerung beim Ausgeben des fertigen Seitenbilds (g_bb): WM_PAINT und
 * WM_PRINTCLIENT gehen ueber xmas_blit; aktiv wird das Bild des Ausschnitts in g_xf kopiert, der Skin darauf
 * gezeichnet und g_xf ausgegeben. g_bb (und damit alles, was Seiten/Selbsttests daraus lesen) bleibt unveraendert;
 * ausserhalb des Zeitraums oder mit Schalter aus ist xmas_blit genau das bisherige BitBlt (bitgleich).
 * Der Skin zeichnet nur auf freien Hintergrund: Pixel, an denen das Seitenbild noch gleich dem Grundbild (g_base)
 * ist (keine Karte, kein Text, kein Feld) und die in keinem sichtbaren Kindfenster (Bedienelement) liegen - so
 * liegen Flocken und Lichter immer hinter Karten und Bedienelementen, Lesbarkeit und Kontrast bleiben unveraendert.
 *
 * Bewegung: eigener Takt XMAS_TICK_MS (20 Hz), nur bei sichtbarem, nicht minimiertem Fenster ohne Startanimation,
 * nicht waehrend ein Spiel laeuft, nicht bei Windows-"Animationseffekte aus" bzw. Launcher-Schalter Animations aus
 * (dann steht der Schnee still). Je Takt werden nur die kleinen Rechtecke der bewegten Flocken und der Birnchen neu
 * ausgegeben (GetDC, Kindfenster ausgespart durch WS_CLIPCHILDREN) - kein Neuaufbau der Seite.
 *
 * Datum: einmal beim Start (xmas_init); Shots und Selbsttest nutzen nie das echte Datum, sondern nur --sim-date
 * (Test-Launcher) bzw. xmas_test_force - so bleiben Belegbilder und Pixelvergleiche im Dezember gleich.
 * Schalter: Optionen > Karte Launcher "Seasonal theme" (launcher_ui.cfg seasonal=0, Standard an = Zeile fehlt). */
#include "launcher_gui_int.h"
#include <math.h>

#define XMAS_TIMER 0x792
#define XMAS_TICK_MS 50 /* 20 Hz */
#define XMAS_FLAKES_MAX 96
#define XMAS_EX_MAX 160 /* sichtbare Kindfenster (Ausschluss) */
#define XMAS_DIRTY_MAX (XMAS_FLAKES_MAX + 96)

int g_xmas_on = 1;   /* Schalter (launcher_ui.cfg seasonal) */
int g_xmas_sim = 0;  /* --sim-date JJJJMMTT (nur Test-Launcher), 0 = echtes Datum */
int g_xmas_test = -1; /* Selbsttest: Zeitraum erzwingen (1/0), -1 = wie bestimmt */

static int s_season = 0; /* 1 = Zeitraum (beim Start bestimmt) */
static canvas_t g_xf;    /* Ausgabebild des Ausschnitts (Seitenbild + Skin) */

typedef struct {
    float bx, y;     /* Grundlage x (ohne Pendeln), y = Mitte (Pixel) */
    float cx;        /* x mit Pendeln (je Bild einmal gerechnet) */
    float vis;       /* 0..1: Abstand zu Inhalt/Bedienelementen (nahe Inhalt blendet die Flocke aus) */
    float vy, vx;    /* Pixel/s */
    float amp, frq, ph; /* Pendeln (Pixel, rad/s, rad) */
    float r;         /* Radius (Pixel) */
    float rot, spin; /* Kristall: Winkel, rad/s */
    int a;           /* Deckkraft 0..255 */
    int kind;        /* 0 Punkt, 1 Kristall */
} xflake_t;

static xflake_t s_fl[XMAS_FLAKES_MAX];
static int s_nfl;
static int s_w, s_h, s_dpi, s_tw, s_th, s_nav; /* Geometrie, fuer die die Flocken gesaet sind */
static double s_t;        /* Zeit der Bewegung (s); Shots/Selbsttest 0 */
static ULONGLONG s_last;  /* letzter Takt (ms) */
static int s_timer, s_tick_n;
static unsigned s_rng = 0x792u;

#define XMAS_CARDS_MAX 40
static RECT s_card[XMAS_CARDS_MAX]; /* Karten des aktuellen Seitenbilds (Pixel, aus card()) */
static int s_ncard;

#define XMAS_BULBS_MAX 160
static float s_bx[XMAS_BULBS_MAX], s_by[XMAS_BULBS_MAX], s_bb[XMAS_BULBS_MAX]; /* Birnchen je Bild (Lage, Helligkeit) */
static int s_nb;
static void bulbs_update(void);

static RECT s_ex[XMAS_EX_MAX]; /* sichtbare Kindfenster (Client-Pixel) */
static int s_nex;
static RECT s_clip;            /* aktueller Ausgabe-Ausschnitt */
static RECT s_greet;           /* Gruss (Pixel), je Ausgabe in prepare bestimmt */
static int s_greet_ok;

/* ------------------------------------------------------------------ */
/* Datum                                                               */
/* ------------------------------------------------------------------ */
int xmas_in_season(int month, int day)
{
    return month == 12 && day >= 10 && day <= 24;
}

/* "JJJJ-MM-TT" -> JJJJMMTT (0 = ungueltig; Tag gegen die Monatslaenge geprueft). */
int xmas_parse_date(const char *s)
{
    static const int kDays[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int y, m, d, i;
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') {
        return 0;
    }
    for (i = 0; i < 10; i++) {
        if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) {
            return 0;
        }
    }
    y = atoi(s);
    m = atoi(s + 5);
    d = atoi(s + 8);
    if (y < 1900 || m < 1 || m > 12 || d < 1 || d > kDays[m - 1]) {
        return 0;
    }
    if (m == 2 && d == 29 && !((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) {
        return 0;
    }
    return y * 10000 + m * 100 + d;
}

/* Zeitraum fuer ein Datum JJJJMMTT. */
int xmas_season_for(int ymd)
{
    return ymd > 0 && xmas_in_season((ymd / 100) % 100, ymd % 100);
}

/* Einmal beim Start: Zeitraum bestimmen (Shots/Selbsttest nur mit --sim-date). */
void xmas_init(void)
{
    if (g_xmas_sim) {
        s_season = xmas_season_for(g_xmas_sim);
    } else if (g_o.shot != 0 || g_in_gui_selftest) {
        s_season = 0;
    } else {
        SYSTEMTIME st;
        GetLocalTime(&st);
        s_season = xmas_in_season(st.wMonth, st.wDay);
    }
    s_nfl = 0;
    s_w = s_h = 0; /* naechste Ausgabe saet neu */
    s_t = 0.0;
    s_last = 0;
}

int xmas_season(void)
{
    return g_xmas_test >= 0 ? g_xmas_test : s_season;
}

int xmas_active(void)
{
    return xmas_season() && g_xmas_on && g_bb.px && g_base.px && g_bb.w == g_base.w && g_bb.h == g_base.h;
}

/* ------------------------------------------------------------------ */
/* Saat, Bewegung                                                      */
/* ------------------------------------------------------------------ */
static float frand(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)((s_rng >> 8) & 0xFFFF) / 65535.0f;
}

static float fr(float a, float b)
{
    return a + (b - a) * frand();
}

static int lnav(void)
{
    return lay_b() ? g_lay.nav : NAV_W;
}

/* Schneeflaeche (Pixel): rechts der Seitenleiste, zwischen Kopf und Fussleiste. */
static void snow_area(RECT *r)
{
    r->left = SX(lnav());
    r->top = SX(TITLE_H);
    r->right = g_bb.w;
    r->bottom = g_bb.h - SX(BOT_H);
}

static void flake_new(xflake_t *f, const RECT *a, int top)
{
    float s = (float)g_dpi / 96.0f, k = frand();
    f->bx = fr((float)a->left, (float)a->right);
    f->y = top ? (float)a->top - fr(2.0f, 24.0f) * s : fr((float)a->top, (float)a->bottom);
    f->amp = fr(3.0f, 11.0f) * s;
    f->frq = fr(0.35f, 0.85f);
    f->ph = fr(0.0f, 6.2832f);
    f->vx = fr(-1.0f, 3.0f) * s; /* kaum Wind */
    f->rot = fr(0.0f, 1.0472f);
    f->spin = fr(-0.25f, 0.25f);
    if (k < 0.55f) { /* fern: kleine, blasse, langsame Punkte */
        f->kind = 0;
        f->r = fr(0.9f, 1.3f) * s;
        f->a = (int)fr(85.0f, 125.0f);
        f->vy = fr(8.0f, 13.0f) * s;
    } else if (k < 0.86f) { /* mittel */
        f->kind = 0;
        f->r = fr(1.4f, 2.0f) * s;
        f->a = (int)fr(125.0f, 170.0f);
        f->vy = fr(14.0f, 20.0f) * s;
    } else { /* nah: wenige Kristalle */
        f->kind = 1;
        f->r = fr(3.0f, 4.3f) * s;
        f->a = (int)fr(140.0f, 185.0f);
        f->vy = fr(18.0f, 26.0f) * s;
    }
}

static void flakes_seed(void)
{
    RECT a;
    int i, n;
    long area;
    snow_area(&a);
    s_rng = 0x792u; /* fest: Shots/Selbsttest zeigen immer dasselbe Bild */
    area = (long)((double)(a.right - a.left) * (a.bottom - a.top) * 9216.0 / ((double)g_dpi * g_dpi)); /* logisch */
    n = area > 0 ? (int)(area / 7000) : 0;
    if (n < 30) n = 30;
    if (n > 96) n = 96;
    if (a.right - a.left < SX(40) || a.bottom - a.top < SX(40)) n = 0;
    s_t = 0.0;
    for (i = 0; i < n; i++) {
        flake_new(&s_fl[i], &a, 0);
        s_fl[i].cx = s_fl[i].bx + s_fl[i].amp * sinf(s_fl[i].ph); /* Pendeln bei t = 0 */
    }
    s_nfl = n;
    s_w = g_bb.w;
    s_h = g_bb.h;
    s_dpi = g_dpi;
    s_tw = lay_tw();
    s_th = lay_th();
    s_nav = lnav();
    s_t = 0.0;
}

static void ensure_seed(void)
{
    if (s_w != g_bb.w || s_h != g_bb.h || s_dpi != g_dpi || s_tw != lay_tw() || s_th != lay_th() || s_nav != lnav()) {
        flakes_seed();
    }
}

static void flake_upd(xflake_t *f)
{
    f->cx = f->bx + f->amp * sinf((float)(f->ph + s_t * f->frq));
}

static float flake_x(const xflake_t *f)
{
    return f->cx;
}

static void flake_box(const xflake_t *f, RECT *r)
{
    float x = flake_x(f), e = f->r + 2.0f;
    r->left = (int)floorf(x - e);
    r->top = (int)floorf(f->y - e);
    r->right = (int)ceilf(x + e) + 1;
    r->bottom = (int)ceilf(f->y + e) + 1;
}

/* Bewegung um dt Sekunden (Selbsttest ruft das direkt). */
void xmas_step(double dt)
{
    RECT a;
    int i;
    snow_area(&a);
    s_t += dt;
    for (i = 0; i < s_nfl; i++) {
        xflake_t *f = &s_fl[i];
        f->y += f->vy * (float)dt;
        f->bx += f->vx * (float)dt;
        f->rot += f->spin * (float)dt;
        if (f->bx < (float)a.left - f->amp - f->r) f->bx += (float)(a.right - a.left);
        if (f->bx > (float)a.right + f->amp + f->r) f->bx -= (float)(a.right - a.left);
        if (f->y - f->r > (float)a.bottom + 2.0f) {
            flake_new(f, &a, 1);
        }
        flake_upd(f);
    }
    bulbs_update();
}

/* ------------------------------------------------------------------ */
/* Zeichnen auf g_xf (nur freier Hintergrund)                          */
/* ------------------------------------------------------------------ */
static void ex_build(void)
{
    HWND c;
    s_nex = 0;
    if (!g_hwnd) {
        return;
    }
    for (c = GetWindow(g_hwnd, GW_CHILD); c && s_nex < XMAS_EX_MAX; c = GetWindow(c, GW_HWNDNEXT)) {
        RECT r;
        if (!IsWindowVisible(c) || !GetWindowRect(c, &r)) {
            continue;
        }
        MapWindowPoints(NULL, g_hwnd, (POINT *)&r, 2);
        if (r.right > r.left && r.bottom > r.top) {
            s_ex[s_nex++] = r;
        }
    }
}

typedef struct {
    int x0, y0, x1, y1; /* Pixel-Rechteck (geschnitten) */
    const RECT *ex[XMAS_EX_MAX];
    int nex;
} xspan_t;

/* Rechteck auf Ausschnitt und Bild schneiden, passende Ausschluesse sammeln; 0 = nichts zu tun. */
static int span_begin(xspan_t *s, float l, float t, float r, float b)
{
    int k;
    s->x0 = (int)floorf(l);
    s->y0 = (int)floorf(t);
    s->x1 = (int)ceilf(r);
    s->y1 = (int)ceilf(b);
    if (s->x0 < s_clip.left) s->x0 = s_clip.left;
    if (s->y0 < s_clip.top) s->y0 = s_clip.top;
    if (s->x1 > s_clip.right) s->x1 = s_clip.right;
    if (s->y1 > s_clip.bottom) s->y1 = s_clip.bottom;
    if (s->x0 < 0) s->x0 = 0;
    if (s->y0 < 0) s->y0 = 0;
    if (s->x1 > g_xf.w) s->x1 = g_xf.w;
    if (s->y1 > g_xf.h) s->y1 = g_xf.h;
    if (s->x0 >= s->x1 || s->y0 >= s->y1) {
        return 0;
    }
    s->nex = 0;
    for (k = 0; k < s_nex; k++) {
        const RECT *e = &s_ex[k];
        if (e->left < s->x1 && s->x0 < e->right && e->top < s->y1 && s->y0 < e->bottom) {
            s->ex[s->nex++] = e;
        }
    }
    return 1;
}

static int span_free(const xspan_t *s, int x, int y)
{
    size_t i = (size_t)y * (size_t)g_bb.w + (size_t)x;
    int k;
    if (g_bb.px[i] != g_base.px[i]) {
        return 0; /* Seiteninhalt (Karte, Text, Feld) */
    }
    for (k = 0; k < s->nex; k++) {
        const RECT *e = s->ex[k];
        if (x >= e->left && x < e->right && y >= e->top && y < e->bottom) {
            return 0; /* Bedienelement */
        }
    }
    return 1;
}

static void put(int x, int y, int r, int g, int b, float a)
{
    uint32_t *p = &g_xf.px[(size_t)y * (size_t)g_xf.w + (size_t)x];
    uint32_t d = *p;
    int ai = (int)(a + 0.5f), dr, dg, db;
    if (ai <= 0) {
        return;
    }
    if (ai > 255) ai = 255;
    dr = (int)((d >> 16) & 255);
    dg = (int)((d >> 8) & 255);
    db = (int)(d & 255);
    dr += ((r - dr) * ai) / 255;
    dg += ((g - dg) * ai) / 255;
    db += ((b - db) * ai) / 255;
    *p = ((uint32_t)dr << 16) | ((uint32_t)dg << 8) | (uint32_t)db;
}

static float clampf(float v, float a, float b)
{
    return v < a ? a : (v > b ? b : v);
}

/* Abstand Punkt - Strecke */
static float seg_d(float px, float py, float ax, float ay, float bx, float by)
{
    float vx = bx - ax, vy = by - ay, wx = px - ax, wy = py - ay, l = vx * vx + vy * vy, t;
    t = l > 0.0f ? clampf((wx * vx + wy * vy) / l, 0.0f, 1.0f) : 0.0f;
    wx -= vx * t;
    wy -= vy * t;
    return sqrtf(wx * wx + wy * wy);
}

/* weicher Punkt (Flocke, Beere, Schein): Kern deckend, Rand weich */
static void soft_disc(float cx, float cy, float rad, float soft, int r, int g, int b, float a)
{
    xspan_t s;
    int x, y;
    float e = rad + soft + 1.0f;
    if (a <= 0.0f || !span_begin(&s, cx - e, cy - e, cx + e, cy + e)) {
        return;
    }
    for (y = s.y0; y < s.y1; y++) {
        for (x = s.x0; x < s.x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy), c;
            c = clampf((rad + soft - d) / (soft > 0.01f ? soft : 0.01f), 0.0f, 1.0f);
            c = c * c * (3.0f - 2.0f * c);
            if (c > 0.0f && span_free(&s, x, y)) {
                put(x, y, r, g, b, a * c);
            }
        }
    }
}

/* Schein: quadratischer Abfall bis rad */
static void glow(float cx, float cy, float rad, int r, int g, int b, float a)
{
    xspan_t s;
    int x, y;
    if (a <= 0.0f || !span_begin(&s, cx - rad - 1, cy - rad - 1, cx + rad + 1, cy + rad + 1)) {
        return;
    }
    for (y = s.y0; y < s.y1; y++) {
        for (x = s.x0; x < s.x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, u = 1.0f - sqrtf(dx * dx + dy * dy) / rad;
            if (u > 0.0f && span_free(&s, x, y)) {
                put(x, y, r, g, b, a * u * u);
            }
        }
    }
}

/* gedrehte Ellipse (Birne, Blatt) */
static void ellipse(float cx, float cy, float rx, float ry, float ang, int r, int g, int b, float a)
{
    xspan_t s;
    int x, y;
    float e = (rx > ry ? rx : ry) + 1.5f, cs = cosf(ang), sn = sinf(ang);
    if (!span_begin(&s, cx - e, cy - e, cx + e, cy + e)) {
        return;
    }
    for (y = s.y0; y < s.y1; y++) {
        for (x = s.x0; x < s.x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, u = dx * cs + dy * sn, v = -dx * sn + dy * cs;
            float q = sqrtf((u * u) / (rx * rx) + (v * v) / (ry * ry)), c;
            /* Randbreite ~1 Pixel: (1 - q) * kleinere Halbachse */
            c = clampf((1.0f - q) * (rx < ry ? rx : ry) + 0.5f, 0.0f, 1.0f);
            if (c > 0.0f && span_free(&s, x, y)) {
                put(x, y, r, g, b, a * c);
            }
        }
    }
}

/* sechsarmiger Kristall */
static void crystal(float cx, float cy, float rad, float rot, int a)
{
    xspan_t s;
    int x, y, k;
    float ax[6], ay[6], bx[12], by[12], ex[12], ey[12], th = (float)g_dpi / 96.0f * 0.55f;
    float e = rad + 2.0f;
    if (!span_begin(&s, cx - e, cy - e, cx + e, cy + e)) {
        return;
    }
    for (k = 0; k < 6; k++) {
        float an = rot + (float)k * 1.0472f, c = cosf(an), sn = sinf(an), mx = cx + c * rad * 0.55f,
              my = cy + sn * rad * 0.55f;
        ax[k] = cx + c * rad;
        ay[k] = cy + sn * rad;
        bx[2 * k] = mx;
        by[2 * k] = my;
        ex[2 * k] = mx + cosf(an + 0.8f) * rad * 0.32f;
        ey[2 * k] = my + sinf(an + 0.8f) * rad * 0.32f;
        bx[2 * k + 1] = mx;
        by[2 * k + 1] = my;
        ex[2 * k + 1] = mx + cosf(an - 0.8f) * rad * 0.32f;
        ey[2 * k + 1] = my + sinf(an - 0.8f) * rad * 0.32f;
    }
    for (y = s.y0; y < s.y1; y++) {
        for (x = s.x0; x < s.x1; x++) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f, d, q, c, an;
            /* nur der naechste Arm (Zweige bleiben in seinem 60-Grad-Sektor) */
            an = atan2f(py - cy, px - cx) - rot;
            k = (int)floorf(an / 1.0472f + 0.5f);
            k %= 6;
            if (k < 0) k += 6;
            d = seg_d(px, py, cx, cy, ax[k], ay[k]);
            q = seg_d(px, py, bx[2 * k], by[2 * k], ex[2 * k], ey[2 * k]);
            if (q < d) d = q;
            q = seg_d(px, py, bx[2 * k + 1], by[2 * k + 1], ex[2 * k + 1], ey[2 * k + 1]);
            if (q < d) d = q;
            c = clampf(th + 0.5f - d, 0.0f, 1.0f);
            if (c > 0.0f && span_free(&s, x, y)) {
                put(x, y, 236, 242, 250, (float)a * c);
            }
        }
    }
}

/* --- Lichterkette ---------------------------------------------------- */
#define XG_SWAG 150 /* logische Bogenbreite (ungefaehr) */
#define XG_PER 5    /* Birnchen je Bogen */

typedef struct {
    float y0, sag, sw; /* Draht oben (Pixel), Durchhang, Bogenbreite */
    int n;             /* Boegen */
} xgar_t;

static void gar_geo(xgar_t *g)
{
    g->n = (lay_tw() + XG_SWAG / 2) / XG_SWAG;
    if (g->n < 2) g->n = 2;
    g->sw = (float)g_bb.w / (float)g->n;
    g->y0 = (float)SX(TITLE_H) - 1.5f;
    g->sag = (float)g_dpi / 96.0f * 7.0f;
}

static float gar_y(const xgar_t *g, float x)
{
    float u = x / g->sw;
    u -= floorf(u);
    return g->y0 + g->sag * 4.0f * u * (1.0f - u);
}

static const int kBulb[3][3] = { { 226, 58, 52 }, { 244, 188, 78 }, { 64, 182, 98 } }; /* Rot, Gold, Tannengruen */

/* Birne i: Lage und Helligkeit (0.56..1) */
static void bulb_calc(const xgar_t *g, int i, float *bx, float *by, float *br)
{
    int k = i / XG_PER, j = i % XG_PER;
    float x = ((float)k + ((float)j + 0.5f) / (float)XG_PER) * g->sw, s = (float)g_dpi / 96.0f;
    float w = 0.55f + 0.09f * (float)((i * 7) % 5), ph = (float)((i * 2654435761u) % 6283u) / 1000.0f;
    *bx = x;
    *by = gar_y(g, x) + 3.6f * s;
    *br = 0.78f + 0.22f * sinf((float)(s_t * w) + ph);
}

static void bulbs_update(void)
{
    xgar_t g;
    int i;
    gar_geo(&g);
    s_nb = g.n * XG_PER;
    if (s_nb > XMAS_BULBS_MAX) s_nb = XMAS_BULBS_MAX;
    for (i = 0; i < s_nb; i++) {
        bulb_calc(&g, i, &s_bx[i], &s_by[i], &s_bb[i]);
    }
}

static void bulb_at(const xgar_t *g, int i, float *bx, float *by, float *br)
{
    (void)g;
    *bx = s_bx[i];
    *by = s_by[i];
    *br = s_bb[i];
}

static void bulb_box(const xgar_t *g, int i, RECT *r)
{
    float x, y, b, e = (float)g_dpi / 96.0f * 8.0f + 2.0f;
    bulb_at(g, i, &x, &y, &b);
    r->left = (int)floorf(x - e);
    r->top = (int)floorf(y - e);
    r->right = (int)ceilf(x + e) + 1;
    r->bottom = (int)ceilf(y + e) + 1;
}

static void holly(float cx, float cy, float s)
{
    /* zwei Blaetter (dunkel tannengruen, leicht heller Rand) und drei Beeren */
    ellipse(cx - 4.2f * s, cy + 1.2f * s, 4.6f * s, 1.9f * s, 0.38f, 28, 92, 52, 235.0f);
    ellipse(cx + 4.2f * s, cy + 1.2f * s, 4.6f * s, 1.9f * s, -0.38f, 28, 92, 52, 235.0f);
    ellipse(cx - 4.2f * s, cy + 1.0f * s, 3.4f * s, 0.55f * s, 0.38f, 70, 140, 86, 120.0f);
    ellipse(cx + 4.2f * s, cy + 1.0f * s, 3.4f * s, 0.55f * s, -0.38f, 70, 140, 86, 120.0f);
    soft_disc(cx - 1.4f * s, cy + 2.6f * s, 1.45f * s, 0.8f, 192, 34, 40, 245.0f);
    soft_disc(cx + 1.4f * s, cy + 2.6f * s, 1.45f * s, 0.8f, 192, 34, 40, 245.0f);
    soft_disc(cx, cy + 0.6f * s, 1.45f * s, 0.8f, 206, 42, 46, 245.0f);
    soft_disc(cx - 0.5f * s, cy + 0.1f * s, 0.45f * s, 0.6f, 255, 210, 200, 150.0f); /* Glanz */
}

static void paint_garland(void)
{
    xgar_t g;
    xspan_t s;
    int x, y, i, nb;
    float sc = (float)g_dpi / 96.0f, th = 0.65f * sc;
    gar_geo(&g);
    /* Draht */
    if (span_begin(&s, (float)s_clip.left, g.y0 - 2.0f, (float)s_clip.right, g.y0 + g.sag + 3.0f)) {
        for (x = s.x0; x < s.x1; x++) {
            float wy = gar_y(&g, (float)x + 0.5f);
            for (y = s.y0; y < s.y1; y++) {
                float c = clampf(th + 0.5f - fabsf((float)y + 0.5f - wy), 0.0f, 1.0f);
                if (c > 0.0f && span_free(&s, x, y)) {
                    put(x, y, 58, 92, 66, 220.0f * c);
                }
            }
        }
    }
    /* Birnchen: Schein, Fassung, Birne, Glanzpunkt */
    nb = s_nb;
    for (i = 0; i < nb; i++) {
        float bx, by, br;
        const int *c = kBulb[i % 3];
        RECT bb;
        bulb_box(&g, i, &bb);
        if (bb.right <= s_clip.left || bb.left >= s_clip.right || bb.bottom <= s_clip.top || bb.top >= s_clip.bottom) {
            continue;
        }
        bulb_at(&g, i, &bx, &by, &br);
        glow(bx, by, 7.5f * sc, c[0], c[1], c[2], 64.0f * br);
        ellipse(bx, by - 2.6f * sc, 0.95f * sc, 0.9f * sc, 0.0f, 40, 52, 44, 240.0f);
        ellipse(bx, by, 1.75f * sc, 2.55f * sc, 0.0f, (int)(c[0] * (0.55f + 0.45f * br)),
                (int)(c[1] * (0.55f + 0.45f * br)), (int)(c[2] * (0.55f + 0.45f * br)), 250.0f);
        soft_disc(bx - 0.5f * sc, by - 0.8f * sc, 0.45f * sc, 0.6f, 255, 250, 235, 150.0f * br);
    }
    /* Stechpalme an den inneren Aufhaengepunkten */
    for (i = 1; i < g.n; i++) {
        float hx = (float)i * g.sw;
        if (hx + 13.0f * sc < (float)s_clip.left || hx - 13.0f * sc > (float)s_clip.right) {
            continue;
        }
        holly(hx, g.y0 + 0.5f * sc, sc * 1.3f);
    }
}

/* --- Gruss in der Projektzeile -------------------------------------- */
/* logisches Rechteck des Grusses (Stern + Text); 0 = passt nicht neben die Projektzeile */
int xmas_greet_rect(RECT *r)
{
    const char *txt[3];
    COLORREF col[3];
    int w[3], sub = hdr_sub_parts(txt, col, w), tw = hdr_text_w(F_TINY, LT("gui.xmas_greet"), 1);
    int right = (lay_b() ? lay_tw() - 2 * HDR_WB_W : HDR_WB_X) - 16, left = right - tw - 16;
    r->left = left;
    r->top = HDR_SUB_Y;
    r->right = right;
    r->bottom = HDR_SUB_Y + HDR_SUB_H;
    return left >= HDR_GAME_X + HDR_GAME_PAD + sub + 24;
}

static void paint_greet(void)
{
    RECT pr = s_greet;
    int x, y, ok = 1;
    float sc = (float)g_dpi / 96.0f;
    if (!s_greet_ok) {
        return;
    }
    if (pr.right <= s_clip.left || pr.left >= s_clip.right || pr.bottom <= s_clip.top || pr.top >= s_clip.bottom ||
        pr.right > g_bb.w || pr.bottom > g_bb.h) {
        return;
    }
    /* nur auf freiem Kopf: kein Chip, kein Kindfenster im Rechteck */
    for (y = pr.top; y < pr.bottom && ok; y++) {
        for (x = pr.left; x < pr.right; x++) {
            if (g_bb.px[(size_t)y * g_bb.w + x] != g_base.px[(size_t)y * g_bb.w + x]) {
                ok = 0;
                break;
            }
        }
    }
    for (x = 0; x < s_nex && ok; x++) {
        if (s_ex[x].left < pr.right && pr.left < s_ex[x].right && s_ex[x].top < pr.bottom && pr.top < s_ex[x].bottom) {
            ok = 0;
        }
    }
    if (!ok) {
        return;
    }
    {
        /* Stern (vier lange, vier kurze Zacken, Gold), Mitte auf Pixelmitte */
        float cx = floorf((float)pr.left + 5.0f * sc) + 0.5f, cy = floorf((float)(pr.top + pr.bottom) * 0.5f) + 0.5f;
        float rl = 5.2f * sc, rs = 2.8f * sc, wl = 0.30f, ws = 0.34f;
        xspan_t s;
        if (span_begin(&s, cx - rl - 1.0f, cy - rl - 1.0f, cx + rl + 1.0f, cy + rl + 1.0f)) {
            for (y = s.y0; y < s.y1; y++) {
                for (x = s.x0; x < s.x1; x++) {
                    float dx = fabsf((float)x + 0.5f - cx), dy = fabsf((float)y + 0.5f - cy), c, q;
                    float u = (dx + dy) * 0.70711f, v = fabsf(dx - dy) * 0.70711f;
                    /* Raute waagrecht/senkrecht (lang) und diagonal (kurz): Abstand ~ (1 - q) * Halbachse */
                    q = dx / rl + dy / (rl * wl);
                    c = (1.0f - q) * rl * wl;
                    q = dy / rl + dx / (rl * wl);
                    if ((1.0f - q) * rl * wl > c) c = (1.0f - q) * rl * wl;
                    q = u / rs + v / (rs * ws);
                    if ((1.0f - q) * rs * ws > c) c = (1.0f - q) * rs * ws;
                    q = v / rs + u / (rs * ws);
                    if ((1.0f - q) * rs * ws > c) c = (1.0f - q) * rs * ws;
                    c = clampf(c + 0.5f, 0.0f, 1.0f);
                    if (c > 0.0f && span_free(&s, x, y)) {
                        put(x, y, 246, 200, 104, 240.0f * c);
                    }
                }
            }
        }
        SelectObject(g_xf.dc, g_f[F_TINY]);
        SetTextCharacterExtra(g_xf.dc, SX(1));
        {
            HRGN rg = CreateRectRgn(s_clip.left, s_clip.top, s_clip.right, s_clip.bottom);
            SelectClipRgn(g_xf.dc, rg);
            cv_text(&g_xf, g_f[F_TINY], LT("gui.xmas_greet"), pr.left + SX(16), pr.top, pr.right - pr.left - SX(16),
                    pr.bottom - pr.top, RGB(214, 172, 98), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectClipRgn(g_xf.dc, NULL);
            DeleteObject(rg);
        }
        SetTextCharacterExtra(g_xf.dc, 0);
        GdiFlush(); /* Text fertig, bevor weitere Pixel direkt geschrieben werden */
    }
}

/* --- Schneekante auf den Karten ------------------------------------- */
void xmas_cards_reset(void)
{
    s_ncard = 0;
}

void xmas_card_note(const RECT *px)
{
    int k;
    for (k = 0; k < s_ncard; k++) {
        if (EqualRect(&s_card[k], px)) {
            return;
        }
    }
    if (s_ncard < XMAS_CARDS_MAX) {
        s_card[s_ncard++] = *px;
    }
}

/* duenne, unregelmaessige Schneeschicht AUF der Oberkante jeder Karte (nur ausserhalb der Karte, freier Hintergrund) */
static void paint_caps(void)
{
    float sc = (float)g_dpi / 96.0f;
    int k, x, y;
    for (k = 0; k < s_ncard; k++) {
        const RECT *q = &s_card[k];
        float x0 = (float)q->left + 6.0f * sc, x1 = (float)q->right - 6.0f * sc, top = (float)q->top;
        float ph = (float)((q->left * 37 + q->top * 11) % 628) / 100.0f;
        xspan_t s;
        if (x1 - x0 < 20.0f * sc || !span_begin(&s, x0, top - 4.5f * sc, x1, top)) {
            continue;
        }
        for (x = s.x0; x < s.x1; x++) {
            float fx = (float)x + 0.5f, e = fx - x0 < x1 - fx ? fx - x0 : x1 - fx, t, h;
            t = clampf(e / (14.0f * sc), 0.0f, 1.0f);
            t = t * t * (3.0f - 2.0f * t); /* Enden laufen aus */
            h = (1.1f + 1.3f * (0.5f + 0.5f * sinf(fx / (11.0f * sc) + ph)) +
                 0.7f * (0.5f + 0.5f * sinf(fx / (4.3f * sc) + 2.0f * ph))) * sc * t;
            for (y = s.y0; y < s.y1; y++) {
                float d = top - ((float)y + 0.5f), c = clampf(h - d + 0.5f, 0.0f, 1.0f); /* d = Hoehe ueber der Kante */
                if (c > 0.0f && span_free(&s, x, y)) {
                    put(x, y, 234, 239, 247, (165.0f + 45.0f * (1.0f - d / (4.5f * sc))) * c);
                }
            }
        }
    }
}

/* Sichtbarkeit je Flocke: Kasten um die Flocke (+ Rand) zaehlt Pixel, die nicht freier Hintergrund sind (Seiteninhalt,
 * Bedienelement, ausserhalb der Schneeflaeche). Schon wenige blenden die Flocke aus - sie scheint nie zwischen den
 * Buchstaben einer Textzeile durch und taucht weich hinter Karten ab bzw. oben weich auf. */
static void vis_update(void)
{
    RECT a;
    int i, k, x, y, m = SX(4);
    snow_area(&a);
    for (i = 0; i < s_nfl; i++) {
        xflake_t *f = &s_fl[i];
        int x0 = (int)floorf(f->cx - f->r) - m, x1 = (int)ceilf(f->cx + f->r) + m;
        int y0 = (int)floorf(f->y - f->r) - m, y1 = (int)ceilf(f->y + f->r) + m, bad = 0;
        int cx0 = x0 < a.left ? a.left : x0, cx1 = x1 > a.right ? a.right : x1;
        int cy0 = y0 < a.top ? a.top : y0, cy1 = y1 > a.bottom ? a.bottom : y1;
        if (cx0 >= cx1 || cy0 >= cy1) {
            f->vis = 0.0f;
            continue;
        }
        bad = (x1 - x0) * (y1 - y0) - (cx1 - cx0) * (cy1 - cy0); /* ausserhalb der Flaeche */
        for (k = 0; k < s_nex && bad < 8; k++) {
            const RECT *e = &s_ex[k];
            int ix0 = e->left > cx0 ? e->left : cx0, ix1 = e->right < cx1 ? e->right : cx1;
            int iy0 = e->top > cy0 ? e->top : cy0, iy1 = e->bottom < cy1 ? e->bottom : cy1;
            if (ix0 < ix1 && iy0 < iy1) {
                bad += (ix1 - ix0) * (iy1 - iy0);
            }
        }
        for (y = cy0; y < cy1 && bad < 8; y++) {
            const uint32_t *pb = &g_bb.px[(size_t)y * g_bb.w], *pg = &g_base.px[(size_t)y * g_bb.w];
            for (x = cx0; x < cx1; x++) {
                bad += pb[x] != pg[x];
            }
        }
        f->vis = clampf(1.0f - (float)bad / 8.0f, 0.0f, 1.0f);
    }
}

static void paint_snow(void)
{
    int i;
    for (i = 0; i < s_nfl; i++) {
        const xflake_t *f = &s_fl[i];
        float x = flake_x(f), a = (float)f->a * f->vis;
        if (a < 1.0f) {
            continue;
        }
        if (f->kind == 1) {
            crystal(x, f->y, f->r, f->rot, (int)(a + 0.5f));
            soft_disc(x, f->y, 0.7f * (float)g_dpi / 96.0f, 0.7f, 240, 245, 252, a);
        } else {
            soft_disc(x, f->y, f->r * 0.55f, f->r * 0.6f + 0.4f, 238, 243, 250, a);
        }
    }
}

/* Ausschnitt r (Client-Pixel) zusammensetzen: Seitenbild -> g_xf, Skin darauf. */
static void render_rect(const RECT *r)
{
    int y, x0 = r->left, x1 = r->right, y0 = r->top, y1 = r->bottom;
    RECT a;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_bb.w) x1 = g_bb.w;
    if (y1 > g_bb.h) y1 = g_bb.h;
    if (x0 >= x1 || y0 >= y1) {
        s_clip.left = s_clip.right = 0;
        return;
    }
    for (y = y0; y < y1; y++) {
        memcpy(&g_xf.px[(size_t)y * g_xf.w + x0], &g_bb.px[(size_t)y * g_bb.w + x0], (size_t)(x1 - x0) * 4);
    }
    s_clip.left = x0;
    s_clip.top = y0;
    s_clip.right = x1;
    s_clip.bottom = y1;
    snow_area(&a);
    if (a.left < s_clip.right && s_clip.left < a.right && a.top < s_clip.bottom && s_clip.top < a.bottom) {
        RECT keep = s_clip;
        if (s_clip.left < a.left) s_clip.left = a.left;
        if (s_clip.top < a.top) s_clip.top = a.top;
        if (s_clip.right > a.right) s_clip.right = a.right;
        if (s_clip.bottom > a.bottom) s_clip.bottom = a.bottom;
        paint_snow();
        s_clip = keep;
    }
    paint_caps();
    paint_garland();
    paint_greet();
}

/* Vorbereitung je Ausgabe: Bildgroesse, Saat, Ausschluesse. 0 = Skin nicht aktiv. */
static int prepare(void)
{
    RECT lr;
    if (!xmas_active() || !cv_make(&g_xf, g_bb.w, g_bb.h)) {
        return 0;
    }
    GdiFlush(); /* Seitenbild fertig gezeichnet, bevor es direkt gelesen wird */
    ensure_seed();
    bulbs_update();
    ex_build();
    vis_update();
    s_greet_ok = xmas_greet_rect(&lr);
    s_greet.left = SX(lr.left);
    s_greet.top = SX(lr.top);
    s_greet.right = SX(lr.right);
    s_greet.bottom = SX(lr.bottom);
    return 1;
}

/* Ersatz fuer das BitBlt des Seitenbilds in WM_PAINT/WM_PRINTCLIENT. */
void xmas_blit(HDC dc, int x, int y, int w, int h)
{
    RECT r;
    if (!g_bb.dc) {
        return;
    }
    if (!prepare()) {
        GdiFlush();
        BitBlt(dc, x, y, w, h, g_bb.dc, x, y, SRCCOPY); /* bitgleich zum bisherigen Weg */
        return;
    }
    r.left = x;
    r.top = y;
    r.right = x + w;
    r.bottom = y + h;
    render_rect(&r);
    BitBlt(dc, x, y, w, h, g_xf.dc, x, y, SRCCOPY);
}

/* Selbsttest: ganzes Bild mit Skin (out bekommt eine Kopie, Groesse wie g_bb). 1 = Skin gezeichnet. */
int xmas_render_full(uint32_t *out)
{
    RECT r;
    if (!g_bb.px) {
        return 0;
    }
    if (!prepare()) {
        GdiFlush();
        memcpy(out, g_bb.px, (size_t)g_bb.w * g_bb.h * 4);
        return 0;
    }
    r.left = 0;
    r.top = 0;
    r.right = g_bb.w;
    r.bottom = g_bb.h;
    render_rect(&r);
    memcpy(out, g_xf.px, (size_t)g_bb.w * g_bb.h * 4);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Takt                                                                */
/* ------------------------------------------------------------------ */
int nrq_ct_running(void); /* launcher_gui_netrep.c: LoC-Spiel laeuft */

/* Darf sich etwas bewegen? (sonst steht der Schnee still) */
int xmas_anim_ok(void)
{
    if (!xmas_active() || g_o.shot != 0 || g_in_gui_selftest || !g_hwnd || !g_motion_on || intro_reduced_motion()) {
        return 0;
    }
    if (!IsWindowVisible(g_hwnd) || IsIconic(g_hwnd) || intro_active() || ui_batch_busy()) {
        return 0;
    }
    return !g_client_proc && !nrq_ct_running(); /* waehrend ein Spiel laeuft: nichts */
}

void xmas_sync_timer(void)
{
    int want = g_hwnd && xmas_active() && g_o.shot == 0 && !g_in_gui_selftest;
    if (want && !s_timer) {
        s_timer = SetTimer(g_hwnd, XMAS_TIMER, XMAS_TICK_MS, NULL) != 0;
        s_last = 0;
    } else if (!want && s_timer) {
        KillTimer(g_hwnd, XMAS_TIMER);
        s_timer = 0;
    }
}

static int rect_add(RECT *d, int n, const RECT *r)
{
    int k;
    for (k = 0; k < n; k++) { /* ueberlappende/benachbarte zusammenlegen */
        if (r->left <= d[k].right + 2 && d[k].left <= r->right + 2 && r->top <= d[k].bottom + 2 &&
            d[k].top <= r->bottom + 2) {
            UnionRect(&d[k], &d[k], r);
            return n;
        }
    }
    if (n < XMAS_DIRTY_MAX) {
        d[n++] = *r;
    } else {
        UnionRect(&d[n - 1], &d[n - 1], r);
    }
    return n;
}

/* Ein Bild der Bewegung: alte und neue Flockenrechtecke (+ jedes vierte Mal die Birnchen) neu ausgeben. */
static void tick_frame(double dt)
{
    static RECT d[XMAS_DIRTY_MAX];
    int i, n = 0, bulbs;
    HDC dc;
    for (i = 0; i < s_nfl; i++) { /* bisher gezeigte Flocken wegnehmen ... */
        RECT r;
        if (s_fl[i].vis > 0.0f) {
            flake_box(&s_fl[i], &r);
            n = rect_add(d, n, &r);
        }
    }
    xmas_step(dt);
    vis_update();
    for (i = 0; i < s_nfl; i++) { /* ... und an der neuen Stelle zeigen (verdeckte Flocken kosten nichts) */
        RECT r;
        if (s_fl[i].vis > 0.0f) {
            flake_box(&s_fl[i], &r);
            n = rect_add(d, n, &r);
        }
    }
    bulbs = (++s_tick_n % 4) == 0; /* Birnchen atmen langsam (Takt 7-11 s): 5 Hz genuegt */
    if (bulbs) {
        xgar_t g;
        gar_geo(&g);
        for (i = 0; i < s_nb; i++) {
            RECT r;
            bulb_box(&g, i, &r);
            n = rect_add(d, n, &r);
        }
    }
    /* alle Rechtecke zusammensetzen, dann EIN BitBlt ueber ihre Huelle mit den Rechtecken als Clip-Region
     * (ein Kernel-Aufruf statt einer Ausgabe je Flocke; ausserhalb der Rechtecke wird nichts ausgegeben) */
    {
        struct {
            RGNDATAHEADER h;
            RECT r[XMAS_DIRTY_MAX];
        } rd;
        RECT u;
        int m = 0;
        HRGN rg;
        SetRectEmpty(&u);
        for (i = 0; i < n; i++) {
            RECT r = d[i];
            if (r.left < 0) r.left = 0;
            if (r.top < 0) r.top = 0;
            if (r.right > g_bb.w) r.right = g_bb.w;
            if (r.bottom > g_bb.h) r.bottom = g_bb.h;
            if (r.left >= r.right || r.top >= r.bottom) {
                continue;
            }
            render_rect(&r);
            rd.r[m++] = r;
            UnionRect(&u, &u, &r);
        }
        if (!m) {
            return;
        }
        GdiFlush();
        memset(&rd.h, 0, sizeof rd.h);
        rd.h.dwSize = sizeof rd.h;
        rd.h.iType = RDH_RECTANGLES;
        rd.h.nCount = (DWORD)m;
        rd.h.nRgnSize = (DWORD)(m * sizeof(RECT));
        rd.h.rcBound = u;
        rg = ExtCreateRegion(NULL, (DWORD)(sizeof rd.h + m * sizeof(RECT)), (const RGNDATA *)&rd);
        dc = GetDC(g_hwnd); /* WS_CLIPCHILDREN: Kindfenster bleiben unberuehrt */
        if (dc) {
            if (rg) {
                SelectClipRgn(dc, rg); /* mit dem sichtbaren Bereich des Fensters geschnitten */
            }
            BitBlt(dc, u.left, u.top, u.right - u.left, u.bottom - u.top, g_xf.dc, u.left, u.top, SRCCOPY);
            ReleaseDC(g_hwnd, dc);
        }
        if (rg) {
            DeleteObject(rg);
        }
    }
}

static void tick(void)
{
    ULONGLONG now = GetTickCount64();
    double dt;
    if (!xmas_anim_ok() || !prepare()) {
        s_last = 0;
        return;
    }
    dt = s_last ? (double)(now - s_last) / 1000.0 : 0.0;
    s_last = now;
    if (dt <= 0.0) {
        return;
    }
    if (dt > 0.25) dt = 0.25; /* nach Pause nicht springen */
    tick_frame(dt);
}

/* Selbsttest: n Bilder wie der Takt (ohne Sichtbarkeitsbedingung, Fenster liegt ausserhalb des Bildschirms);
 * Rueckgabe = mittlere Zeit je Bild in Mikrosekunden (-1 = Skin nicht aktiv). */
double xmas_test_ticks(int n)
{
    LARGE_INTEGER f, a, b;
    int i;
    if (!g_hwnd || !prepare()) {
        return -1.0;
    }
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    for (i = 0; i < n; i++) {
        prepare();
        tick_frame((double)XMAS_TICK_MS / 1000.0);
    }
    QueryPerformanceCounter(&b);
    return n > 0 ? (double)(b.QuadPart - a.QuadPart) * 1e6 / (double)f.QuadPart / n : 0.0;
}

int xmas_timer(WPARAM id)
{
    if (id != XMAS_TIMER) {
        return 0;
    }
    tick();
    return 1;
}

/* Schalter: sofort wirksam (ganzes Fensterbild neu ausgeben, Seite selbst bleibt). */
void xmas_set(int on)
{
    g_xmas_on = on ? 1 : 0;
    xmas_sync_timer();
    if (g_hwnd) {
        RedrawWindow(g_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

void xmas_free(void)
{
    if (s_timer && g_hwnd) {
        KillTimer(g_hwnd, XMAS_TIMER);
    }
    s_timer = 0;
    cv_free(&g_xf);
    s_w = s_h = 0;
    s_nfl = 0;
}

/* Selbsttest: Anzahl Flocken, Flocke i (Mitte, Pixel), Schneeflaeche. */
int xmas_test_flakes(void)
{
    return s_nfl;
}

void xmas_test_flake(int i, float *x, float *y)
{
    *x = flake_x(&s_fl[i]);
    *y = s_fl[i].y;
}

void xmas_test_area(RECT *r)
{
    snow_area(r);
}
