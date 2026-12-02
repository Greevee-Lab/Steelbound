/* overlay_theme.c - W564 OVERLAY-SKIN: alle Farb- und Schriftwerte der Overlay-Skins an einer Stelle.
 *
 * Anpassen: nur die Tabellen unten aendern. Masse (Abstaende, Zeilenhoehen, Schriftgroessen) stehen als Konstanten in
 * overlay_style.h und gelten fuer alle Skins. Reihenfolge der Felder wie ovs_theme_t (overlay_style.h).
 *
 *  - Chromatic: SB-UI-Werte = gruenes ESC-Menue/F2 bis 0.6.x (pixelgleich), LoC-Panels gruen dazu passend.
 *  - Steelbound (Standard): LoC-Panel-Werte = Widgets bis 0.6.x (pixelgleich), ESC-Menue/Toast im selben Look
 *    (dunkle Flaeche, Akzentlinie links, gelb-orange Akzente, Segoe UI wie der Launcher).
 *  - Steel Battalion: in SB nach den SB-Menues (schwarz, grau, Lavendel-Blau als Auswahl, Spielschrift ARI26), in LoC
 *    nach den LoC-Menues (gelbe Titelbalken mit dunkler Schrift, gelbe Linien, dunkelblaue Auswahl mit orangem Rand,
 *    Titelschrift "Reporter" und Textschrift "DFP HS Gothic W5" der Disc). */
#include "render_int.h"
#include "overlay_style.h"
#include "sb_profile.h" /* g_sba_loc */
#include <wchar.h>
#include "overlay_theme_tab.h" /* W573: Tabellen, Schemata, scheme_apply (gemeinsam mit dem Launcher) */
#include "overlay_authentic.h" /* W612: ovs_au_preload */

/* ------------------------------------------------------------------ Auswahl */
const ovs_theme_t *g_ovs_cur = &kSteelbound;
__declspec(thread) const ovs_theme_t *t_ovs_scope;
static volatile LONG s_serial = 1;
static int s_sk = -1, s_loc = -1;

int ovs_skin_clamp(int v)
{
    return (v >= 0 && v < OVS_SKIN_N) ? v : OVS_SKIN_STEELBOUND;
}

const ovs_theme_t *ovs_theme_get(int sk, int loc)
{
    switch (ovs_skin_clamp(sk)) {
    case OVS_SKIN_SB: return loc ? &kSbLoc : &kSbSb;
    case OVS_SKIN_CHROMA: return &kChroma;
    default: return &kSteelbound;
    }
}

/* Spielschriften im Hintergrund vorladen (Disc lesen, TrueType bauen), damit das erste Zeichnen nicht wartet */
static DWORD WINAPI gf_preload(void *arg)
{
    int which = (int)(INT_PTR)arg;
    if (which < 0) {
        ovs_gamefont_ensure(OVS_GF_LOC_HEAD);
        ovs_gamefont_ensure(OVS_GF_LOC_BODY);
        ovs_gamefont_ensure(OVS_GF_LOC_MENU);  /* W612: Zeichensatz aus TEXTURE.bin */
        ovs_gamefont_ensure(OVS_GF_LOC_SMALL);
    } else {
        ovs_gamefont_ensure(which);
        ovs_gamefont_ensure(OVS_GF_SB16); /* W612 */
    }
    ovs_au_preload(); /* W612: Menuetoene/Bausteine von der Disc */
    InterlockedIncrement(&s_serial); /* W612: zwischengespeicherte Overlays mit den nun geladenen Schriften neu bauen */
    return 0;
}

#define LOC_PAL_PTR_VA 0x726768u
#define LOC_PAL_BASE_VA 0x27DD30u
static int s_sch = -1, s_game_s = -1;
static ovs_theme_t s_derived[2];
static int s_derived_i;

int ovs_scheme_clamp(int v)
{
    return (v >= 0 && v <= OVS_SCHEME_AUTO) ? v : OVS_SCHEME_DEFAULT;
}

/* Spielschema (0..4) aus dem LoC-Palettenzeiger; -1 = unbekannt (SB, noch kein Menue) */
int ovs_scheme_game(void)
{
    unsigned p;
    if (!g_sba_loc) return -1;
    p = *(volatile unsigned *)(uintptr_t)LOC_PAL_PTR_VA;
    if (p < LOC_PAL_BASE_VA || p >= LOC_PAL_BASE_VA + 5u * 0x80u || ((p - LOC_PAL_BASE_VA) & 0x7Fu)) return -1;
    return (int)((p - LOC_PAL_BASE_VA) >> 7);
}

/* Auswahl overlay_scheme -> Spielschema (1..4) bzw. 0 = Default */
static int scheme_resolve(int v)
{
    static const int map[5] = OVS_TAB_SCHEME_MAP; /* Default, PRF, HSD, RB, JAR (W573: overlay_theme_tab.h) */
    int g;
    v = ovs_scheme_clamp(v);
    if (v != OVS_SCHEME_AUTO) return map[v];
    g = ovs_scheme_game();
    return g > 0 ? g : 0;
}


const ovs_theme_t *ovs_theme_get_scheme(int sk, int loc, int game_s, ovs_theme_t *buf)
{
    const ovs_theme_t *b = ovs_theme_get(sk, loc);
    if (game_s <= 0 || game_s > 4) return b;
    scheme_apply(buf, b, &kScheme[game_s], ovs_skin_clamp(sk));
    return buf;
}

void ovs_theme_sync(void)
{
    int sk = ovs_skin_clamp(g_cfg.overlay_skin), loc = g_sba_loc ? 1 : 0, sch = ovs_scheme_clamp(g_cfg.overlay_scheme);
    int gs = scheme_resolve(sch), sk0 = s_sk;
    if (sk == s_sk && loc == s_loc && sch == s_sch && gs == s_game_s) return;
    if (gs > 0) { /* in den freien Puffer bauen, dann umschalten (andere Threads lesen den alten weiter) */
        s_derived_i ^= 1;
        g_ovs_cur = ovs_theme_get_scheme(sk, loc, gs, &s_derived[s_derived_i]);
    } else {
        g_ovs_cur = ovs_theme_get(sk, loc);
    }
    if (sk != s_sk || loc != s_loc) {
        if (s_sk >= 0) HLOG_I("OVSKIN: Skin %d -> %d (%s)", s_sk, sk, ovs_theme_get(sk, loc)->id);
        else HLOG_I("OVSKIN: Skin %d (%s)", sk, ovs_theme_get(sk, loc)->id);
    }
    if (sch != s_sch || gs != s_game_s)
        HLOG_I("OVSKIN: Farbschema %d -> %s%s", sch, gs > 0 ? kScheme[gs].id : "default",
               sch == OVS_SCHEME_AUTO ? " (Auto, Spielpalette)" : "");
    s_sk = sk;
    s_loc = loc;
    s_sch = sch;
    s_game_s = gs;
    InterlockedIncrement(&s_serial);
    if (sk == sk0) return;
    if (sk == OVS_SKIN_SB) {
        HANDLE h = CreateThread(NULL, 0, gf_preload, (void *)(INT_PTR)(loc ? -1 : OVS_GF_SB), 0, NULL);
        if (h) CloseHandle(h);
    }
}

unsigned ovs_theme_serial(void)
{
    return (unsigned)s_serial;
}

const ovs_theme_t *ovs_theme_scope(int sk)
{
    const ovs_theme_t *prev = t_ovs_scope;
    t_ovs_scope = ovs_theme_get(sk, g_sba_loc ? 1 : 0);
    return prev;
}

void ovs_theme_unscope(const ovs_theme_t *prev)
{
    t_ovs_scope = prev;
}

/* Ersatz, wenn eine Spielschrift nicht von der Disc kommt (nachste eingebaute Schrift, Farben bleiben) */
static const wchar_t *gf_fallback(const wchar_t *nm, int *w)
{
    if (!wcscmp(nm, OVS_GF_NAME_SB)) { *w = FW_BOLD; return L"Arial"; }                       /* ARI = Arial, Menues fett */
    if (!wcscmp(nm, OVS_GF_NAME_SB16)) { *w = FW_NORMAL; return L"Arial"; }                   /* W612: ARI16 normal */
    if (!wcscmp(nm, OVS_GF_NAME_LOC_HEAD)) { *w = FW_BOLD; return L"Bahnschrift SemiCondensed"; } /* schmale Titelschrift */
    if (!wcscmp(nm, OVS_GF_NAME_LOC_MENU) || !wcscmp(nm, OVS_GF_NAME_LOC_SMALL)) { /* W612: technische Menueschrift */
        *w = FW_NORMAL;
        return L"Bahnschrift SemiCondensed";
    }
    *w = FW_NORMAL;
    return L"Bahnschrift";
}

const wchar_t *ovs_face_resolve(ovs_face face, int weight, int *weight_out, BYTE *pitch_out)
{
    const ovs_face_def *d;
    const wchar_t *nm;
    int w, bold, gf = -1;
    if ((unsigned)face >= OVS_FACE_N) face = OVS_FACE_MONO;
    d = &OVS_TH->face[face];
    if (!d->name) d = &OVS_TH->face[OVS_FACE_MENU]; /* W612: Rolle ohne eigenen Eintrag (OVS_FACE_HELP) */
    bold = d->bold && weight >= d->bold_from;
    nm = bold ? d->bold : d->name;
    w = bold ? d->weight_bold : d->weight;
    if (w <= 0) w = weight;
    if (!wcscmp(nm, OVS_GF_NAME_SB)) gf = OVS_GF_SB;
    else if (!wcscmp(nm, OVS_GF_NAME_LOC_HEAD)) gf = OVS_GF_LOC_HEAD;
    else if (!wcscmp(nm, OVS_GF_NAME_LOC_BODY)) gf = OVS_GF_LOC_BODY;
    else if (!wcscmp(nm, OVS_GF_NAME_SB16)) gf = OVS_GF_SB16;          /* W612 */
    else if (!wcscmp(nm, OVS_GF_NAME_LOC_MENU)) gf = OVS_GF_LOC_MENU;  /* W612 */
    else if (!wcscmp(nm, OVS_GF_NAME_LOC_SMALL)) gf = OVS_GF_LOC_SMALL; /* W612 */
    if (gf >= 0 && !ovs_gamefont_ensure(gf)) nm = gf_fallback(nm, &w);
    if (weight_out) *weight_out = w;
    if (pitch_out) *pitch_out = d->pitch;
    return nm;
}
