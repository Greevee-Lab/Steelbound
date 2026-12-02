/* ovs_gamefont.c - W564 OVERLAY-SKIN: Schriften des Spiels zur Laufzeit fuer den Skin "Steel Battalion".
 *
 * Steel Battalion: Menue-Bitmapschrift Media/fonts/ARI26NML.BMF (XFONT, 1 Bit, die fette breite Schrift der SB-Menues)
 * -> TrueType im Speicher (ovs_ttf.c), Familie "SBG Ari26". Die Schrift hat nur ASCII; Umlaute ÄÖÜäöü werden aus der
 * Grundglyphe plus zwei Punkten gebaut, alles Weitere (ß, Typografie, Pfeile, Symbole) kommt gerastert aus Arial Bold
 * (bzw. Segoe UI Symbol) in gleicher Versalhoehe, damit kein Kaestchen erscheint.
 * Line of Contact: die Disc bringt TrueType mit - media/font/MLSBY.TTF (Familie "Reporter", Titel der LoC-Menues) und
 * media/font/FONT01.TTF ("DFPHSGothic-W5", Textschrift).
 * W612 (Stil "Original game"): SB zusaetzlich ARI16NML.BMF (Beschreibungszeilen), LoC die Menue- und Hilfeschrift aus dem
 * Zeichensatz in media\bin\TEXTURE.bin (overlay_authentic.c liest ihn, ovs_gameart.c macht daraus Bitmap-Glyphen).
 *
 * Alles nur aus den Spieldaten des Nutzers (krnl_read_d: Abbild bzw. Ordner), prozess-privat registriert
 * (AddFontMemResourceEx, fuer andere Programme unsichtbar), nichts wird gespeichert. Fehlt etwas, nimmt
 * ovs_face_resolve die naechstbeste eingebaute Schrift (Farben und Rahmen bleiben im Spielstil). */
#include "render_int.h"
#include "overlay_style.h"
#include "ovs_ttf.h"
#include "ovs_gameart.h"       /* W612: Zeichensatz -> Bitmap-Schrift */
#include "overlay_authentic.h" /* W612: ovs_au_sheet */
#include <stdlib.h>
#include <string.h>

extern int krnl_read_d(const char *rel, unsigned char **buf, unsigned *len); /* krnl_file.c */

static SRWLOCK s_gf_lk = SRWLOCK_INIT;
static volatile LONG s_gf_state[OVS_GF_N]; /* 0 offen, 1 verfuegbar, -1 nicht verfuegbar */

/* 1 = GDI liefert die Familie nm (privat registriert) */
static int gf_face_ok(const wchar_t *nm)
{
    HDC dc = CreateCompatibleDC(NULL);
    HFONT f, o;
    wchar_t got[64] = L"";
    if (!dc) return 0;
    f = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                    ANTIALIASED_QUALITY, DEFAULT_PITCH, nm);
    if (f) {
        o = (HFONT)SelectObject(dc, f);
        GetTextFaceW(dc, 64, got);
        SelectObject(dc, o);
        DeleteObject(f);
    }
    DeleteDC(dc);
    return _wcsicmp(got, nm) == 0;
}

static int gf_register(const unsigned char *p, size_t n, const wchar_t *nm, const char *what)
{
    DWORD cnt = 0;
    HANDLE h = AddFontMemResourceEx((void *)p, (DWORD)n, NULL, &cnt);
    int ok = h && cnt && gf_face_ok(nm);
    HLOG_I("OVSKIN: Spielschrift %s %s (%u Byte, %lu Schnitt(e))", what, ok ? "bereit" : "nicht verwendbar", (unsigned)n,
           (unsigned long)cnt);
    return ok;
}

/* ------------------------------------------------------------------ SB: Ersatzglyphen */
static int gf_glyph_gdi(HDC dc, unsigned cp, ovs_bglyph *g)
{
    static const MAT2 id = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    GLYPHMETRICS gm;
    WORD gi = 0xFFFF;
    wchar_t ch = (wchar_t)cp;
    DWORD sz;
    unsigned char *buf;
    int x, y, stride;
    memset(g, 0, sizeof *g);
    if (GetGlyphIndicesW(dc, &ch, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR || gi == 0xFFFF) return 0;
    sz = GetGlyphOutlineW(dc, cp, GGO_BITMAP, &gm, 0, NULL, &id);
    if (sz == GDI_ERROR) return 0;
    g->adv = gm.gmCellIncX;
    if (sz == 0) { /* Leerraum */
        g->px = (unsigned char *)calloc(1, 1);
        return g->px != NULL;
    }
    buf = (unsigned char *)malloc(sz);
    if (!buf) return 0;
    if (GetGlyphOutlineW(dc, cp, GGO_BITMAP, &gm, sz, buf, &id) == GDI_ERROR) { free(buf); return 0; }
    g->w = (int)gm.gmBlackBoxX;
    g->h = (int)gm.gmBlackBoxY;
    g->xo = gm.gmptGlyphOrigin.x;
    g->yo = gm.gmptGlyphOrigin.y;
    stride = ((g->w + 31) / 32) * 4;
    g->px = (unsigned char *)calloc((size_t)(g->w * g->h ? g->w * g->h : 1), 1);
    if (!g->px || (size_t)stride * (size_t)g->h > sz) { free(buf); free(g->px); g->px = NULL; return 0; }
    for (y = 0; y < g->h; y++)
        for (x = 0; x < g->w; x++) g->px[y * g->w + x] = (unsigned char)((buf[y * stride + x / 8] >> (7 - x % 8)) & 1);
    free(buf);
    return 1;
}

/* Grundglyphe b plus zwei Punkte (Umlaut) in d */
static int gf_umlaut(const ovs_bglyph *b, int cap_h, ovs_bglyph *d)
{
    int sc = cap_h >= 24 ? cap_h / 12 : 1; /* W612: ueberabgetastete Schriften (LoC-Zeichensatz) - Punkte mitwachsen */
    int dot = cap_h >= 24 ? cap_h / 6 : cap_h >= 14 ? 3 : 2, gap = (b->yo >= cap_h ? 1 : 2) * sc, top = b->yo + gap + dot, x, y, k, cx[2];
    memset(d, 0, sizeof *d);
    if (!b->px || b->w < 2 * dot + 1) return 0;
    d->w = b->w;
    d->h = b->h + (top - b->yo);
    d->xo = b->xo;
    d->yo = top;
    d->adv = b->adv;
    d->px = (unsigned char *)calloc((size_t)(d->w * d->h), 1);
    if (!d->px) return 0;
    for (y = 0; y < b->h; y++)
        for (x = 0; x < b->w; x++) d->px[(y + top - b->yo) * d->w + x] = b->px[y * b->w + x];
    cx[0] = b->w * 3 / 10 - dot / 2;
    cx[1] = b->w * 7 / 10 - (dot + 1) / 2;
    if (cx[0] < 0) cx[0] = 0;
    if (cx[1] + dot > b->w) cx[1] = b->w - dot;
    for (k = 0; k < 2; k++)
        for (y = 0; y < dot; y++)
            for (x = 0; x < dot; x++) d->px[y * d->w + cx[k] + x] = 1;
    return 1;
}

static int cmp_entry(const void *a, const void *b)
{
    unsigned x = ((const ovs_bentry *)a)->cp, y = ((const ovs_bentry *)b)->cp;
    return x < y ? -1 : x > y;
}

/* W612: TrueType aus einer Bitmap-Schrift f (95 ASCII-Glyphen; f wird geleert) bauen und registrieren. ex/nex = weitere
 * Glyphen (z. B. Pfeile aus dem LoC-Zeichensatz; px gehen an den Bau ueber). Fehlende Latin-1/Symbol-Glyphen kommen aus
 * Arial (fb_weight) bzw. Segoe UI Symbol in gleicher Versalhoehe, Umlaute aus Grundglyphe + zwei Punkten. */
static int gf_build(ovs_bmf_t *f, const wchar_t *family, const char *what, int fb_weight, ovs_bentry *ex, int nex);

static int gf_load_sb(void)
{
    unsigned char *bmf = NULL;
    unsigned blen = 0;
    ovs_bmf_t f;
    int rc;
    if (krnl_read_d("Media\\fonts\\ARI26NML.BMF", &bmf, &blen) != 0 || !bmf) {
        HLOG_I("OVSKIN: Spielschrift SB nicht lesbar (Media\\fonts\\ARI26NML.BMF) - Ersatz Arial");
        return 0;
    }
    rc = ovs_bmf_parse(bmf, blen, &f);
    free(bmf);
    if (rc) {
        HLOG_W("OVSKIN: ARI26NML.BMF unbekanntes Format (%d) - Ersatz Arial", rc);
        return 0;
    }
    return gf_build(&f, OVS_GF_NAME_SB, "SB ARI26NML", FW_BOLD, NULL, 0);
}

/* W612: ARI16NML.BMF (gleiches Format, Beschreibungszeilen der SB-Menues) */
static int gf_load_sb16(void)
{
    unsigned char *bmf = NULL;
    unsigned blen = 0;
    ovs_bmf_t f;
    int rc;
    if (krnl_read_d("Media\\fonts\\ARI16NML.BMF", &bmf, &blen) != 0 || !bmf) {
        HLOG_I("OVSKIN: Spielschrift SB16 nicht lesbar (Media\\fonts\\ARI16NML.BMF) - Ersatz Arial");
        return 0;
    }
    rc = ovs_bmf_parse(bmf, blen, &f);
    free(bmf);
    if (rc) {
        HLOG_W("OVSKIN: ARI16NML.BMF unbekanntes Format (%d) - Ersatz Arial", rc);
        return 0;
    }
    return gf_build(&f, OVS_GF_NAME_SB16, "SB ARI16NML", FW_NORMAL, NULL, 0);
}

/* W612: LoC-Zeichensatz (TEXTURE.bin, overlay_authentic.c) -> grosse bzw. kleine Menueschrift. Vermessen am
 * MatchMaking-Menue (640x480): grosse Schrift 0,82 breit, 2 Punkte Abstand, Leerzeichen 5; kleine 1:1, 1 Punkt, 4.
 * Pfeile/Dreiecke aus Zeile 9 (U+25B2 25BC 25C4 25BA 2191 2193 2190 2192). 4-fach ueberabgetastet. */
static int gf_load_loc_sheet(int sml) /* "small" ist ein Makro der Windows-Header */
{
    static const unsigned short kArrow[8] = { 0x25B2, 0x25BC, 0x25C4, 0x25BA, 0x2191, 0x2193, 0x2190, 0x2192 };
    const float sx = sml ? 1.0f : 0.82f;
    const int ss = 4, gap = sml ? 1 : 2, space = sml ? 4 : 5;
    int sw = 0, sh = 0, rc, k, nex = 0;
    const unsigned *sheet = ovs_au_sheet(&sw, &sh);
    ovs_bmf_t f;
    ovs_bentry ex[8];
    if (!sheet) {
        HLOG_I("OVSKIN: LoC-Zeichensatz nicht lesbar (media\\bin\\TEXTURE.bin) - Ersatz");
        return 0;
    }
    rc = ovs_sheet_font(sheet, sw, sh, 16, sml ? 10 : 0, 12, sx, ss, 96, gap, space, &f);
    if (rc) {
        HLOG_W("OVSKIN: LoC-Zeichensatz unbekannter Aufbau (%d) - Ersatz", rc);
        return 0;
    }
    for (k = 0; k < 8; k++)
        if (ovs_sheet_glyph(sheet, sw, 16, 6 + k, 9, 12, 1.0f, ss, 96, sml ? 1 : 2, 0, &ex[nex].g) == 0) {
            ex[nex].cp = kArrow[k];
            nex++;
        } else {
            free(ex[nex].g.px);
        }
    return gf_build(&f, sml ? OVS_GF_NAME_LOC_SMALL : OVS_GF_NAME_LOC_MENU, sml ? "LoC Zeichensatz klein" : "LoC Zeichensatz gross",
                    FW_NORMAL, ex, nex);
}

static int gf_build(ovs_bmf_t *fp, const wchar_t *family, const char *what, int fb_weight, ovs_bentry *ex, int nex)
{
    static const unsigned short kExtra[] = {
        0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2022, 0x2026, 0x2039, 0x203A, 0x20AC,
        0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x2195, 0x21E7, 0x2713, 0x25A0, 0x25A1, 0x25AA, 0x25B2, 0x25BA, 0x25BC,
        0x25C4, 0x25CF, 0x0152, 0x0153, 0x0160, 0x0161, 0x0178, 0x017D, 0x017E,
    };
    static const struct { unsigned short cp; char base; } kUml[] = {
        { 0xC4, 'A' }, { 0xD6, 'O' }, { 0xDC, 'U' }, { 0xE4, 'a' }, { 0xF6, 'o' }, { 0xFC, 'u' },
    };
    unsigned char *ttf = NULL;
    size_t tlen = 0;
    ovs_bmf_t f = *fp;
    ovs_bentry *e;
    int ne = 0, i, rc, cap_h, ok = 0, nfb = 0;
    HDC dc = NULL;
    HFONT fa = NULL, fs = NULL, fold = NULL;
    memset(fp, 0, sizeof *fp);
    e = (ovs_bentry *)calloc(400, sizeof *e);
    if (!e) {
        ovs_bmf_free(&f);
        for (i = 0; i < nex; i++) free(ex[i].g.px);
        return 0;
    }
    for (i = 0; i < 95; i++)
        if (f.g[i].px) { e[ne].cp = 0x20u + (unsigned)i; e[ne].g = f.g[i]; f.g[i].px = NULL; ne++; }
    for (i = 0; i < nex && ne < 400; i++) { e[ne] = ex[i]; ex[i].g.px = NULL; ne++; } /* W612: Zusatzglyphen */
    for (i = 0; i < nex; i++) free(ex[i].g.px);
    cap_h = 0;
    for (i = 0; i < ne; i++) if (e[i].cp == 'H') cap_h = e[i].g.h;
    if (cap_h < 4) cap_h = f.base * 3 / 4;
    for (i = 0; i < (int)(sizeof kUml / sizeof kUml[0]); i++) {
        int k;
        for (k = 0; k < ne; k++)
            if (e[k].cp == (unsigned)kUml[i].base) break;
        if (k < ne && gf_umlaut(&e[k].g, cap_h, &e[ne].g)) { e[ne].cp = kUml[i].cp; ne++; }
    }
    /* Ersatz aus Arial Bold in gleicher Versalhoehe (Latin-1 + Typografie + Symbole) */
    dc = CreateCompatibleDC(NULL);
    if (dc) {
        int px = f.cell;
        GLYPHMETRICS gm;
        static const MAT2 id = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
        fa = CreateFontW(-px, 0, 0, 0, fb_weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                         NONANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, L"Arial");
        if (fa) {
            fold = (HFONT)SelectObject(dc, fa);
            if (GetGlyphOutlineW(dc, 'H', GGO_METRICS, &gm, 0, NULL, &id) != GDI_ERROR && gm.gmBlackBoxY > 0) {
                px = (int)((float)px * (float)cap_h / (float)gm.gmBlackBoxY + 0.5f);
                SelectObject(dc, fold);
                DeleteObject(fa);
                fa = CreateFontW(-px, 0, 0, 0, fb_weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, L"Arial");
                fold = (HFONT)SelectObject(dc, fa);
            }
            fs = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI Symbol");
            for (i = 0; i < 96 + (int)(sizeof kExtra / sizeof kExtra[0]) && ne < 400; i++) {
                unsigned cp = i < 96 ? 0xA0u + (unsigned)i : kExtra[i - 96];
                int k, got;
                for (k = 0; k < ne; k++)
                    if (e[k].cp == cp) break;
                if (k < ne) continue;
                SelectObject(dc, fa);
                got = gf_glyph_gdi(dc, cp, &e[ne].g);
                if (!got && fs) {
                    SelectObject(dc, fs);
                    got = gf_glyph_gdi(dc, cp, &e[ne].g);
                }
                if (got) { e[ne].cp = cp; ne++; nfb++; }
            }
            SelectObject(dc, fold);
        }
    }
    qsort(e, (size_t)ne, sizeof *e, cmp_entry);
    rc = ovs_ttf_build(family, f.cell, f.base, FW_NORMAL, e, ne, &ttf, &tlen);
    if (!rc) ok = gf_register(ttf, tlen, family, what);
    else HLOG_W("OVSKIN: TrueType-Bau gescheitert (%d)", rc);
    HLOG_I("OVSKIN: %s %d Glyphen (%d Ersatz, Versalhoehe %d px, Zelle %d)", wcscmp(family, OVS_GF_NAME_SB) ? what : "SB-Schrift",
           ne, nfb, cap_h, f.cell);
    free(ttf);
    for (i = 0; i < ne; i++) free(e[i].g.px);
    free(e);
    ovs_bmf_free(&f);
    if (fa) DeleteObject(fa);
    if (fs) DeleteObject(fs);
    if (dc) DeleteDC(dc);
    return ok;
}

static int gf_load_ttf(const char *rel, const wchar_t *nm)
{
    unsigned char *p = NULL;
    unsigned n = 0;
    int ok;
    if (krnl_read_d(rel, &p, &n) != 0 || !p || n < 1024) {
        HLOG_I("OVSKIN: Spielschrift %s nicht lesbar - Ersatz", rel);
        free(p);
        return 0;
    }
    ok = gf_register(p, n, nm, rel);
    free(p);
    return ok;
}

int ovs_gamefont_ensure(int which)
{
    LONG st;
    int ok;
    if ((unsigned)which >= OVS_GF_N) return 0;
    st = s_gf_state[which];
    if (st) return st > 0;
    AcquireSRWLockExclusive(&s_gf_lk);
    st = s_gf_state[which];
    if (!st) {
        LARGE_INTEGER q0, q1, qf;
        QueryPerformanceCounter(&q0);
        if (which == OVS_GF_SB) ok = gf_load_sb();
        else if (which == OVS_GF_SB16) ok = gf_load_sb16();             /* W612 */
        else if (which == OVS_GF_LOC_MENU) ok = gf_load_loc_sheet(0);   /* W612 */
        else if (which == OVS_GF_LOC_SMALL) ok = gf_load_loc_sheet(1);  /* W612 */
        else if (which == OVS_GF_LOC_HEAD) ok = gf_load_ttf("media\\font\\MLSBY.TTF", OVS_GF_NAME_LOC_HEAD);
        else ok = gf_load_ttf("media\\font\\FONT01.TTF", OVS_GF_NAME_LOC_BODY);
        st = ok ? 1 : -1;
        QueryPerformanceCounter(&q1);
        QueryPerformanceFrequency(&qf);
        HLOG_I("OVSKIN: Spielschrift %d %s in %.1f ms", which, ok ? "geladen" : "nicht verfuegbar",
               (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart);
        InterlockedExchange(&s_gf_state[which], st);
    }
    ReleaseSRWLockExclusive(&s_gf_lk);
    return st > 0;
}

int ovs_gamefont_selftest(char *msg, size_t cap)
{
    return ovs_ttf_selftest(msg, cap);
}
