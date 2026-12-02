/* overlay_authentic.c - W612 SKIN-AUTHENTIC: Zeichenweg und Bausteine des Overlay-Stils "Original game"
 * (Beschreibung in overlay_authentic.h, Vermessung in BERICHT_M2 "W612").
 *
 * Fundstellen (zur Laufzeit gelesen, nie gespeichert):
 *  - LoC media\bin\TEXTURE.bin (BIN0): Zeichensatz 256x256 DXT3 (Menue-/Hilfeschrift, Pad-Symbole A/B/X/Y, Dreiecke,
 *    Pfeile; World-Disc Eintrag 318) und Menue-Hintergrund 128x64 DXT1 (Streifenrauschen; Eintrag 109). Andere Fassungen:
 *    Suche ueber die XPR-Koepfe nach Groesse/Format, Zeichensatz zusaetzlich an Glyphe 'A' und gruenem Pad-Symbol erkannt.
 *  - Menuetoene SNK_00n: SB Media\Title\SNK_00n.WAV (Xbox-ADPCM), LoC Cue "SNK_00n" der geladenen Bank.xsb.
 *    Zuordnung (SB-Menue-Handler 0xD53C0, statisch): Cursor 1, Wert 2, Bestaetigen 8, Zurueck (Lock-On) 3. */
#include "render_int.h"
#include "overlay_style.h"
#include "overlay_authentic.h"
#include "ovs_gameart.h"
#include "audio_out.h"
#include "loc_audio.h"
#include "sb_profile.h" /* g_sba_loc */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

extern int krnl_read_d(const char *rel, unsigned char **buf, unsigned *len);                                 /* krnl_file.c */
extern int krnl_read_d_range(const char *rel, unsigned long long off, void *buf, unsigned len, unsigned *got); /* krnl_file.c */

#define AU_K (540.0f / 480.0f) /* u480 -> SB-UI-Einheiten */

int ovs_au_mode(void)
{
    return OVS_TH->authentic;
}

/* ------------------------------------------------------------------ Bausteine (LoC TEXTURE.bin) */
static SRWLOCK s_art_lk = SRWLOCK_INIT;
static volatile LONG s_art_state; /* 0 offen, 1 da, -1 nicht da */
static unsigned *s_sheet, *s_noise;
static int s_sheet_w, s_sheet_h, s_noise_w, s_noise_h;

#define TEXBIN "media\\bin\\TEXTURE.bin"

/* Textur des BIN0-Eintrags idx lesen (nur DXT, w/h/fmt wie erwartet; 0 = beliebig). Rueckgabe BGRA per malloc. */
static unsigned *art_entry(const unsigned char *hdr, unsigned hlen, int idx, int ew, int eh, int efmt, int *ow, int *oh)
{
    unsigned off = 0, size = 0, got = 0, doff = 0, nb;
    unsigned char xh[256], *raw;
    unsigned *px;
    int w = 0, h = 0, fmt = 0;
    if (ovs_bin0_entry(hdr, hlen, idx, &off, &size, NULL) || size < 64) return NULL;
    if (krnl_read_d_range(TEXBIN, off, xh, sizeof xh, &got) || got < 32) return NULL;
    if (ovs_xpr_tex(xh, got, &w, &h, &fmt, &doff)) return NULL;
    if ((ew && w != ew) || (eh && h != eh) || (efmt && fmt != efmt)) return NULL;
    nb = ovs_dxt_bytes(w, h, fmt);
    if (!nb || doff + nb > size || nb > 4u * 1024u * 1024u) return NULL;
    raw = (unsigned char *)malloc(nb);
    px = (unsigned *)malloc((size_t)w * (size_t)h * 4u);
    if (!raw || !px || krnl_read_d_range(TEXBIN, (unsigned long long)off + doff, raw, nb, &got) || got != nb ||
        ovs_dxt_decode(raw, nb, w, h, fmt, px)) {
        free(raw);
        free(px);
        return NULL;
    }
    free(raw);
    *ow = w;
    *oh = h;
    return px;
}

/* Zeichensatz erkennen: Glyphe 'A' (Zeile 2, Spalte 1) hat 30..140 deckende Pixel, Pad-Symbol A (Zeile 9, Spalte 0) ist gruen */
static int art_is_sheet(const unsigned *p)
{
    int x, y, n = 0;
    unsigned c;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++)
            if ((p[(size_t)(32 + y) * 256u + (size_t)(16 + x)] >> 24) >= 96u) n++;
    c = p[(size_t)(9 * 16 + 4) * 256u + 2u]; /* gruener Kreis (Pad A), World-Disc (90,174,74) */
    return n >= 30 && n <= 140 && (((c >> 8) & 255u) > ((c >> 16) & 255u) + 20u) && (c >> 24) >= 128u;
}

static int art_load(void)
{
    unsigned char h8[8], *hdr;
    unsigned got = 0, cnt, hlen;
    int i, w = 0, h = 0;
    if (!g_sba_loc) return 0;
    if (krnl_read_d_range(TEXBIN, 0, h8, 8, &got) || got != 8 || memcmp(h8, "BIN0", 4) != 0) {
        HLOG_I("OVSKIN: %s nicht lesbar - Bausteine nachgezeichnet", TEXBIN);
        return 0;
    }
    cnt = (unsigned)h8[4] | ((unsigned)h8[5] << 8) | ((unsigned)h8[6] << 16) | ((unsigned)h8[7] << 24);
    if (cnt == 0 || cnt > 100000u) return 0;
    hlen = 8u + 8u * cnt;
    hdr = (unsigned char *)malloc(hlen);
    if (!hdr || krnl_read_d_range(TEXBIN, 0, hdr, hlen, &got) || got != hlen) { free(hdr); return 0; }
    /* World-Disc: Eintraege 318 (Zeichensatz) und 109 (Hintergrund); sonst Suche nach Groesse/Format */
    s_sheet = art_entry(hdr, hlen, 318, 256, 256, 0x0E, &w, &h);
    if (s_sheet && !art_is_sheet(s_sheet)) { free(s_sheet); s_sheet = NULL; }
    for (i = 0; !s_sheet && i < (int)cnt; i++) {
        s_sheet = art_entry(hdr, hlen, i, 256, 256, 0x0E, &w, &h);
        if (s_sheet && !art_is_sheet(s_sheet)) { free(s_sheet); s_sheet = NULL; }
        if (s_sheet) HLOG_I("OVSKIN: LoC-Zeichensatz in Eintrag %d gefunden (Suche)", i);
    }
    if (s_sheet) { s_sheet_w = w; s_sheet_h = h; }
    s_noise = art_entry(hdr, hlen, 109, 128, 64, 0x0C, &w, &h);
    for (i = 0; !s_noise && i < (int)cnt; i++) s_noise = art_entry(hdr, hlen, i, 128, 64, 0x0C, &w, &h);
    if (s_noise) { s_noise_w = w; s_noise_h = h; }
    free(hdr);
    HLOG_I("OVSKIN: LoC-Bausteine von der Disc: Zeichensatz %s, Hintergrund %s (%u Eintraege)", s_sheet ? "ja" : "nein (Ersatzschrift)",
           s_noise ? "ja" : "nein (nachgezeichnet)", cnt);
    return s_sheet || s_noise;
}

static int art_ensure(void)
{
    LONG st = s_art_state;
    if (st) return st > 0;
    AcquireSRWLockExclusive(&s_art_lk);
    if (!s_art_state) InterlockedExchange(&s_art_state, art_load() ? 1 : -1);
    ReleaseSRWLockExclusive(&s_art_lk);
    return s_art_state > 0;
}

const unsigned *ovs_au_sheet(int *w, int *h)
{
    if (!art_ensure() || !s_sheet) return NULL;
    if (w) *w = s_sheet_w;
    if (h) *h = s_sheet_h;
    return s_sheet;
}

/* ------------------------------------------------------------------ Menuetoene */
static SRWLOCK s_sfx_lk = SRWLOCK_INIT;
static struct {
    int tried;
    unsigned char *buf;  /* Dateipuffer (SB) bzw. Wellenkopie (LoC) */
    const unsigned char *wfx, *data;
    unsigned char wfxc[20];
    unsigned len;
    int db100;
} s_sfx[OVS_SFX_N];
static int s_sfx_loc = -1; /* Spiel der geladenen Toene */

static int sfx_load(int kind)
{
    int id = ovs_sfx_snk(kind), ok = 0;
    char nm[48];
    if (id < 0) return 0;
    if (s_sfx[kind].tried) return s_sfx[kind].data != NULL;
    if (g_sba_loc) {
        unsigned char *d = NULL;
        unsigned n = 0;
        int db = 0;
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "SNK_%03d", id);
        if (loc_audio_ui_wave(nm, s_sfx[kind].wfxc, &d, &n, &db) == 0) {
            s_sfx[kind].buf = d;
            s_sfx[kind].data = d;
            s_sfx[kind].len = n;
            s_sfx[kind].wfx = s_sfx[kind].wfxc;
            s_sfx[kind].db100 = db;
            ok = 1;
        } else {
            return 0; /* Bank noch nicht geladen: spaeter erneut */
        }
    } else {
        unsigned char *b = NULL;
        unsigned n = 0, fl = 0, dl = 0;
        const unsigned char *pf = NULL, *pd = NULL;
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "Media\\Title\\SNK_%03d.WAV", id);
        if (krnl_read_d(nm, &b, &n) == 0 && b && ovs_wav_parse(b, n, &pf, &fl, &pd, &dl) == 0 && fl >= 16u && dl) {
            s_sfx[kind].buf = b;
            s_sfx[kind].wfx = pf;
            s_sfx[kind].data = pd;
            s_sfx[kind].len = dl;
            s_sfx[kind].db100 = 0; /* W258: Menuetoene 0 dB */
            ok = 1;
        } else {
            free(b);
        }
    }
    s_sfx[kind].tried = 1;
    HLOG_I("OVSKIN: Menueton %s SNK_%03d %s (%u Bytes)", kind == OVS_SFX_MOVE ? "Bewegen" : kind == OVS_SFX_CHANGE ? "Wert" :
           kind == OVS_SFX_DECIDE ? "Bestaetigen" : kind == OVS_SFX_ROW ? "Zeile" : "Zurueck", id,
           ok ? "von der Disc" : "nicht lesbar (stumm)", s_sfx[kind].len);
    return ok;
}

static void sfx_reset_if_game_changed(void)
{
    int k, loc = g_sba_loc ? 1 : 0;
    if (s_sfx_loc == loc) return;
    for (k = 0; k < OVS_SFX_N; k++) {
        free(s_sfx[k].buf);
        memset(&s_sfx[k], 0, sizeof s_sfx[k]);
    }
    s_sfx_loc = loc;
}

static volatile LONG s_sfx_played; /* W680: Zaehler fuer info.txt */
unsigned ovs_au_sfx_count(void) { return (unsigned)s_sfx_played; }

void ovs_au_sfx(int kind)
{
    static LONG logged;
    int ok;
    if (kind < 0 || kind >= OVS_SFX_N || !OVS_TH->authentic || !g_cfg.overlay_sfx) return;
    AcquireSRWLockExclusive(&s_sfx_lk);
    sfx_reset_if_game_changed();
    ok = sfx_load(kind);
    if (ok) audio_ui_play(10u + (unsigned)kind, s_sfx[kind].wfx, s_sfx[kind].data, s_sfx[kind].len, s_sfx[kind].db100);
    ReleaseSRWLockExclusive(&s_sfx_lk);
    if (ok) InterlockedIncrement(&s_sfx_played);
    if (ok && InterlockedIncrement(&logged) <= 12)
        HLOG_I("OVSKIN: Menueton %d (SNK_%03d) gespielt", kind, ovs_sfx_snk(kind));
}

void ovs_au_preload(void)
{
    int k;
    if (g_sba_loc) art_ensure();
    AcquireSRWLockExclusive(&s_sfx_lk);
    sfx_reset_if_game_changed();
    for (k = 0; k < OVS_SFX_N; k++) sfx_load(k);
    ReleaseSRWLockExclusive(&s_sfx_lk);
}

/* ------------------------------------------------------------------ Zeichenhilfen */
static unsigned cref_rgb(COLORREF c) { return ((unsigned)GetRValue(c) << 16) | ((unsigned)GetGValue(c) << 8) | GetBValue(c); }
static unsigned mix_rgb(unsigned a, unsigned b, float t)
{
    unsigned r = 0, k;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    for (k = 0; k < 24; k += 8) r |= (unsigned)((float)((a >> k) & 255u) * (1.0f - t) + (float)((b >> k) & 255u) * t + 0.5f) << k;
    return r;
}
static COLORREF rgb_cref(unsigned c) { return RGB((c >> 16) & 255u, (c >> 8) & 255u, c & 255u); }
static COLORREF mix_cref(COLORREF a, COLORREF b, float t) { return rgb_cref(mix_rgb(cref_rgb(a), cref_rgb(b), t)); }

/* DIB-Bits der in dc gewaehlten 32-Bit-Bitmap (0x00RRGGBB); td = von oben nach unten */
static unsigned *dc_bits(HDC dc, int *w, int *h, int *td)
{
    DIBSECTION ds;
    HGDIOBJ bm = GetCurrentObject(dc, OBJ_BITMAP);
    if (!bm || GetObject(bm, sizeof ds, &ds) != sizeof ds || !ds.dsBm.bmBits || ds.dsBm.bmBitsPixel != 32) return NULL;
    *w = ds.dsBm.bmWidth;
    *h = ds.dsBm.bmHeight;
    *td = 1; /* alle Overlay-Leinwaende sind von oben nach unten angelegt (ovs_canvas_size, biHeight < 0); GetObject meldet
              * dsBmih.biHeight dabei positiv (Lauf W612_loc2: Pad-Symbole landeten gespiegelt am Fuss) */
    return (unsigned *)ds.dsBm.bmBits;
}
#define AU_ROW(b, W, H, td, y) ((b) + (size_t)((td) ? (y) : ((H) - 1 - (y))) * (size_t)(W))

static int AUpx(float f, float u480) { return ovs_px(f * AU_K, u480); }

unsigned ovs_au_bg_rgb(int x, int y, int W, int H, float s)
{
    unsigned bg = cref_rgb(OVS_C_BG);
    if (OVS_TH->authentic == 1) { /* SB: diagonaler Verlauf zum Rand hin heller */
        float t = (W > 1 ? (float)x / (float)(W - 1) : 0.0f) * 0.5f + (H > 1 ? (float)y / (float)(H - 1) : 0.0f) * 0.5f;
        return mix_rgb(bg, cref_rgb(OVS_C_LINE), t * t);
    }
    if (s_noise && s > 0.0f) { /* LoC: Streifenrauschen der Disc wie im Menue, abgedunkelt mit Blaustich */
        int tx = (int)((float)x / s) % s_noise_w, ty = (int)((float)y / s) % s_noise_h;
        unsigned c = s_noise[(size_t)ty * (size_t)s_noise_w + (size_t)tx];
        unsigned r = ((c >> 16) & 255u) * 55u / 100u, g = ((c >> 8) & 255u) * 55u / 100u, b = (c & 255u) * 55u / 100u + 4u;
        return (r << 16) | (g << 8) | (b > 255u ? 255u : b);
    }
    return ((int)((float)y / (s > 0.0f ? s : 1.0f)) & 1) ? mix_rgb(bg, 0, 0.45f) : bg; /* Ersatz: Zeilen */
}

/* Flaeche x0..x1, y0..y1 (Pixel) der Bitmap in dc mit dem Stil-Hintergrund fuellen */
static void fill_bg(HDC dc, float f, int x0, int y0, int x1, int y1, int W, int H)
{
    int bw, bh, td, x, y;
    unsigned *b = dc_bits(dc, &bw, &bh, &td);
    float s = f * AU_K;
    if (!b) { ovs_fill(dc, x0, y0, x1, y1, OVS_C_BG); return; }
    GdiFlush();
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > bw) x1 = bw;
    if (y1 > bh) y1 = bh;
    for (y = y0; y < y1; y++) {
        unsigned *row = AU_ROW(b, bw, bh, td, y);
        for (x = x0; x < x1; x++) row[x] = ovs_au_bg_rgb(x - x0, y - y0, W > 0 ? W : x1 - x0, H > 0 ? H : y1 - y0, s);
    }
}

/* Pad-Symbol (Zeile 9 des Zeichensatzes, Spalte btn) bei x/y in sz x sz Pixeln einblenden; ohne Disc gezeichneter Kreis */
static void blit_btn(HDC dc, int x0, int y0, int sz, int btn)
{
    static const COLORREF kCol[4] = { RGB(40, 150, 40), RGB(170, 30, 30), RGB(40, 70, 170), RGB(190, 140, 30) };
    int bw, bh, td, x, y;
    unsigned *b;
    if (sz < 2) return;
    if (!s_sheet) { /* nachgezeichnet: Kreis in Symbolfarbe mit Buchstabe */
        HBRUSH br = CreateSolidBrush(kCol[btn & 3]);
        HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, GetStockObject(NULL_PEN));
        wchar_t ch[2] = { (wchar_t)L"ABXY"[btn & 3], 0 };
        Ellipse(dc, x0, y0, x0 + sz, y0 + sz);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(br);
        SetTextColor(dc, RGB(10, 10, 10));
        SetTextAlign(dc, TA_CENTER | TA_TOP);
        TextOutW(dc, x0 + sz / 2, y0 + sz / 8, ch, 1);
        return;
    }
    b = dc_bits(dc, &bw, &bh, &td);
    if (!b) return;
    GdiFlush();
    for (y = 0; y < sz; y++) {
        int py = y0 + y;
        unsigned *row;
        if (py < 0 || py >= bh) continue;
        row = AU_ROW(b, bw, bh, td, py);
        for (x = 0; x < sz; x++) {
            int px = x0 + x, sxp, syp;
            unsigned c, a, d;
            if (px < 0 || px >= bw) continue;
            /* Symbol belegt 12 x 12 Punkte ab (1, 1) der Zelle; naechster Nachbar genuegt (klein) */
            sxp = btn * 16 + 1 + x * 11 / (sz > 1 ? sz - 1 : 1);
            syp = 9 * 16 + 1 + y * 11 / (sz > 1 ? sz - 1 : 1);
            c = s_sheet[(size_t)syp * (size_t)s_sheet_w + (size_t)sxp];
            a = c >> 24;
            if (!a) continue;
            d = row[px];
            row[px] = (((((c >> 16) & 255u) * a + ((d >> 16) & 255u) * (255u - a)) / 255u) << 16) |
                      (((((c >> 8) & 255u) * a + ((d >> 8) & 255u) * (255u - a)) / 255u) << 8) |
                      (((c & 255u) * a + (d & 255u) * (255u - a)) / 255u);
        }
    }
}

static __declspec(thread) ovs_font_t t_fh[6];
static HFONT au_font(int slot, ovs_face face, int weight, int px) { return ovs_font_get(&t_fh[slot], face, weight, px); }

/* Text in Rechteck (DrawText, eine Zeile); Rueckgabe Breite */
static int au_text(HDC dc, HFONT f, const wchar_t *s, int x0, int y0, int x1, int y1, COLORREF c, UINT fmt)
{
    RECT r;
    HGDIOBJ o;
    SIZE sz = { 0, 0 };
    if (!s || !s[0] || !f) return 0;
    o = SelectObject(dc, f);
    r.left = x0; r.top = y0; r.right = x1; r.bottom = y1;
    SetTextColor(dc, c);
    SetTextAlign(dc, TA_LEFT | TA_TOP);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, fmt | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, o);
    return sz.cx;
}

static int au_width(HDC dc, HFONT f, const wchar_t *s)
{
    SIZE sz = { 0, 0 };
    HGDIOBJ o;
    if (!s || !s[0] || !f) return 0;
    o = SelectObject(dc, f);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, o);
    return sz.cx;
}

static void au_rect(HDC dc, int x0, int y0, int x1, int y1, int t, COLORREF c)
{
    ovs_fill(dc, x0, y0, x1, y0 + t, c);
    ovs_fill(dc, x0, y1 - t, x1, y1, c);
    ovs_fill(dc, x0, y0, x0 + t, y1, c);
    ovs_fill(dc, x1 - t, y0, x1, y1, c);
}

/* Titel ohne fuehrendes Quadrat (LoC-Titel haben keins; SB zeichnet es als Kaestchen) */
static const wchar_t *au_strip(const wchar_t *t)
{
    if (t && t[0] == 0x25A0) { t++; while (*t == L' ') t++; }
    return t;
}

COLORREF ovs_au_pulse(void)
{
    /* Spiel uebergibt pulsierendes Orange an FUN_000ECF10 (gemessen f4803 0,91/0,49/0,24, f5106 0,87/0,56/0,36): Pendeln
     * zwischen der Auswahlfarbe und einer helleren, weniger satten Stufe; Periode 1 s geschaetzt (nicht vermessen). */
    ULONGLONG t = GetTickCount64() % 1000ull;
    float k = 0.5f - 0.5f * cosf((float)t * (6.2831853f / 1000.0f));
    return mix_cref(OVS_C_MARK, RGB(236, 186, 150), 0.6f * k);
}

int ovs_au_pulse_due(void)
{
    static ULONGLONG last;
    ULONGLONG st;
    if (OVS_TH->authentic != 2) return 0;
    st = GetTickCount64() / 66ull; /* ~15 Stufen je Sekunde */
    if (st == last) return 0;
    last = st;
    return 1;
}

/* Aufbau eines LoC-Menues: die Zeilen erscheinen nacheinander, je Zeile ein Ton SNK_004 (Lauf W612_loc1: 67-100 ms
 * Abstand, Mittel 83 ms). SB-Menues erscheinen sofort. */
#define AU_REVEAL_MS 83ull
static ULONGLONG s_rev_t0;
static int s_rev_n, s_rev_total;

void ovs_au_menu_open(int nrows)
{
    if (OVS_TH->authentic != 2 || nrows <= 0) {
        s_rev_total = 0;
        return;
    }
    s_rev_t0 = GetTickCount64();
    s_rev_n = 0;
    s_rev_total = nrows;
}

int ovs_au_reveal_tick(void)
{
    ULONGLONG dt;
    int k;
    if (OVS_TH->authentic != 2 || s_rev_total <= 0 || s_rev_n >= s_rev_total) return 0;
    dt = GetTickCount64() - s_rev_t0;
    k = (int)(dt / AU_REVEAL_MS) + 1;
    if (k > s_rev_total) k = s_rev_total;
    if (k <= s_rev_n) return 0;
    s_rev_n = k;
    ovs_au_sfx(OVS_SFX_ROW);
    return 1;
}

static int au_rows_visible(int nr)
{
    if (OVS_TH->authentic != 2 || s_rev_total <= 0) return nr;
    return s_rev_n < nr ? s_rev_n : nr;
}

/* ------------------------------------------------------------------ Panel, Kopf, Auswahl (gemeinsamer Rahmen) */
void ovs_au_panel(HDC dc, float f, int W, int H)
{
    int b = ovs_px(f, OVS_BORDER);
    fill_bg(dc, f, 0, 0, W, H, W, H);
    if (OVS_TH->authentic == 1) { /* SB: hellere Kante rechts/unten wie das Eintragsfeld der Spielmenues */
        COLORREF e = mix_cref(OVS_C_LINE, RGB(255, 255, 255), 0.08f);
        ovs_fill(dc, W - b, 0, W, H, e);
        ovs_fill(dc, 0, H - b, W, H, e);
    } else {
        au_rect(dc, 0, 0, W, H, b, OVS_C_LINE); /* LoC: duenner hellgelber Rahmen */
    }
}

int ovs_au_head(HDC dc, float f, int W, int font_px, const ovs_frame_t *fr, const wchar_t *title, const wchar_t *tag)
{
    int b = ovs_px(f, OVS_BORDER), head = ovs_px(f, fr->head), pad = ovs_px(f, fr->pad), in = ovs_px(f, fr->inset);
    int i2 = ovs_px(f, 2.0f), hh = head - b - i2;
    if (OVS_TH->authentic == 2) { /* LoC: gelber Balken ueber die volle Breite, dunkle Titelschrift */
        HFONT ft = au_font(0, OVS_FACE_MENU, FW_BOLD, font_px + ovs_px(f, 1.0f));
        ovs_fill(dc, b, b + i2, W - b, head, OVS_C_HEAD);
        au_text(dc, ft, au_strip(title), pad + in + ovs_px(f, 4.0f), b + i2, W - pad, head, OVS_C_HEAD_TXT, DT_LEFT | DT_VCENTER);
        if (tag && tag[0]) au_text(dc, ft, tag, pad, b + i2, W - pad - in, head, OVS_C_HEAD_TXT, DT_RIGHT | DT_VCENTER);
        return head;
    }
    { /* SB: Titelkasten (Rahmen, graues Quadrat, Text) wie "CAMPAIGN" */
        HFONT ft = au_font(0, OVS_FACE_MENU, FW_NORMAL, font_px);
        const wchar_t *t = au_strip(title);
        int sq = hh * 9 / 19, tw = au_width(dc, ft, t), x0 = pad, x1, sy = b + i2 + (hh - sq) / 2;
        x1 = x0 + ovs_px(f, 4.0f) + sq + ovs_px(f, 5.0f) + tw + ovs_px(f, 6.0f);
        if (x1 > W - pad) x1 = W - pad;
        au_rect(dc, x0, b + i2, x1, head, b, OVS_C_LINE);
        ovs_fill(dc, x0 + ovs_px(f, 4.0f), sy, x0 + ovs_px(f, 4.0f) + sq, sy + sq, OVS_TH->c_bracket);
        au_text(dc, ft, t, x0 + ovs_px(f, 4.0f) + sq + ovs_px(f, 5.0f), b + i2, x1, head, OVS_C_TXT, DT_LEFT | DT_VCENTER);
        if (tag && tag[0]) au_text(dc, ft, tag, x1, b + i2, W - pad - in, head, OVS_C_DIM, DT_RIGHT | DT_VCENTER);
    }
    return head;
}

void ovs_au_sel(HDC dc, float f, int x0, int y0, int x1, int y1)
{
    if (OVS_TH->authentic != 2) return; /* SB: Auswahl nur ueber die Textfarbe (Lavendel) */
    ovs_fill(dc, x0, y0, x1, y1, OVS_C_SEL);
    au_rect(dc, x0, y0, x1, y1, ovs_px(f, OVS_BORDER), ovs_au_pulse());
}

/* ------------------------------------------------------------------ ESC-Menue-Bildschirme */
/* LoC (u480, nach dem MatchMaking-Menue): Rahmen oben 0, Titelbalken 8..30, Tastenhilfe 33..46, Infozeilen ab 50 (14),
 * Zeilenfelder 22 hoch im Abstand 28 ab 48 (nach Infozeilen +4), Rahmen 18 unter dem letzten Feld, Fusszeile 3 darunter
 * 26 hoch. Titel Reporter 17, Zeilen grosse Menueschrift 16 (Text ab x 25), Hilfe kleine Schrift 16, Fuss DFPHS 14.
 * SB (u480, nach CAMPAIGN/Pilotenmenue): Titelkasten 4..23, zwei Hilfezeilen rechts (ARI26 12, Abstand 11), Infozeilen
 * ab 32 (ARI16 15, Abstand 14), Eintragsfeld rechts (Breite 200/260) mit Eintraegen rechtsbuendig in Versalien
 * (ARI26 19, Abstand 24, Rand 8), Beschreibung 6 darunter mittig (ARI16 16). */
static void loc_geom(int nl, int nr, int wide, float *W, float *info0, float *rows0, float *frame_h, float *H)
{
    float ie = 50.0f + 14.0f * (float)nl + (nl ? 4.0f : 0.0f);
    *W = wide ? 420.0f : 340.0f; /* Rahmen 20 eingerueckt: Zeilenfelder und Fusszeile ragen wie im Spiel darueber hinaus */
    *info0 = 50.0f;
    *rows0 = nl ? ie : 48.0f;
    *frame_h = nr ? *rows0 + 28.0f * (float)(nr - 1) + 22.0f + 18.0f : ie + 10.0f;
    *H = *frame_h + 3.0f + 26.0f;
}

static void sb_geom(int nl, int nr, int wide, float *W, float *info0, float *panel0, float *panel_h, float *H)
{
    float ie = 32.0f + 14.0f * (float)nl + (nl ? 4.0f : 0.0f);
    *W = wide ? 380.0f : 330.0f;
    *info0 = 32.0f;
    *panel0 = nl ? ie : 32.0f;
    *panel_h = nr ? 8.0f + 24.0f * (float)nr + 4.0f : 0.0f;
    *H = *panel0 + *panel_h + 6.0f + 16.0f + 4.0f;
}

void ovs_au_menu_size(float f, int nl, int nr, int wide, unsigned *w, unsigned *h)
{
    float W, a, b, c, H;
    if (OVS_TH->authentic == 1) sb_geom(nl, nr, wide, &W, &a, &b, &c, &H);
    else loc_geom(nl, nr, wide, &W, &a, &b, &c, &H);
    *w = (unsigned)AUpx(f, W);
    *h = (unsigned)AUpx(f, H);
}

static void menu_loc(HDC dc, float f, int W, int H, const ovs_au_menu_t *m, int *rows_y, int *rowh)
{
    float fw, info0, rows0, frame_h, fh;
    /* Session-Menue 1600x1200 (W612_loc1): Rahmen 50..589, Zeilenfelder 29..202 (21 vor dem Rahmen), Fusszeile 29..611 */
    int b = ovs_px(f, OVS_BORDER), k, fy, fi = AUpx(f, 20.0f), tx = fi + AUpx(f, 25.0f);
    int rx1 = fi + (W - 2 * fi) * 62 / 100;
    HFONT ft = au_font(0, OVS_FACE_MENU, FW_BOLD, AUpx(f, 17.0f)), fr = au_font(1, OVS_FACE_MENU, FW_NORMAL, AUpx(f, 16.0f));
    HFONT fhp = au_font(2, OVS_FACE_HELP, FW_NORMAL, AUpx(f, 16.0f)), ff = au_font(3, OVS_FACE_UI, FW_NORMAL, AUpx(f, 14.0f));
    COLORREF off = mix_cref(OVS_C_TXT, RGB(0, 0, 0), 0.4f);
    loc_geom(m->nl, m->nr, m->wide, &fw, &info0, &rows0, &frame_h, &fh);
    fy = AUpx(f, frame_h);
    (void)H;
    ovs_fill(dc, 0, 0, W, H, OVS_C_BG);
    fill_bg(dc, f, fi, 0, W - fi, fy, W - 2 * fi, fy);
    /* Titelbalken + Titel/Marke */
    ovs_fill(dc, fi + b, AUpx(f, 8.0f), W - fi - b, AUpx(f, 30.0f), OVS_C_HEAD);
    { /* Marke (z. B. PAUSED) rechts kleiner, Titel endet davor */
        HFONT fg = au_font(4, OVS_FACE_MENU, FW_BOLD, AUpx(f, 13.0f));
        int tr = W - fi - AUpx(f, 13.0f), tw = (m->tag && m->tag[0]) ? au_width(dc, fg, m->tag) : 0;
        if (tw) au_text(dc, fg, m->tag, tr - tw - AUpx(f, 2.0f), AUpx(f, 8.0f), tr, AUpx(f, 30.0f), OVS_C_HEAD_TXT, DT_RIGHT | DT_VCENTER);
        au_text(dc, ft, au_strip(m->title), tx, AUpx(f, 8.0f), tw ? tr - tw - AUpx(f, 10.0f) : tr, AUpx(f, 30.0f), OVS_C_HEAD_TXT,
                DT_LEFT | DT_VCENTER);
    }
    /* Tastenhilfe rechts: "<help1> - (B)  <help2> - (A)" */
    {
        int y0 = AUpx(f, 33.0f), y1 = AUpx(f, 46.0f), sz = AUpx(f, 12.0f), x = W - fi - AUpx(f, 13.0f), gy = y0 + (y1 - y0 - sz) / 2;
        wchar_t t[64];
        COLORREF hc = RGB(210, 210, 214);
        if (m->help2 && m->help2[0]) {
            x -= sz;
            blit_btn(dc, x, gy, sz, 0);
            _snwprintf_s(t, 64, _TRUNCATE, L"%s - ", m->help2);
            x -= au_width(dc, fhp, t);
            au_text(dc, fhp, t, x, y0, x + au_width(dc, fhp, t) + 2, y1, hc, DT_LEFT | DT_VCENTER);
            x -= AUpx(f, 8.0f);
        }
        if (m->help1 && m->help1[0]) {
            x -= sz;
            blit_btn(dc, x, gy, sz, 1);
            _snwprintf_s(t, 64, _TRUNCATE, L"%s - ", m->help1);
            x -= au_width(dc, fhp, t);
            au_text(dc, fhp, t, x, y0, x + au_width(dc, fhp, t) + 2, y1, hc, DT_LEFT | DT_VCENTER);
        }
    }
    /* Infozeilen (kleine Schrift) */
    for (k = 0; k < m->nl; k++) {
        int y0 = AUpx(f, info0 + 14.0f * (float)k), y1 = AUpx(f, info0 + 14.0f * (float)(k + 1));
        if (k == m->input_line) ovs_au_sel(dc, f, tx - AUpx(f, 4.0f), y0, rx1, y1);
        au_text(dc, fhp, m->ln[k], tx, y0, W - fi - AUpx(f, 13.0f), y1, m->lc ? m->lc[k] : OVS_C_TXT, DT_LEFT | DT_VCENTER);
    }
    /* Zeilenfelder */
    *rows_y = AUpx(f, rows0);
    *rowh = AUpx(f, rows0 + 28.0f) - *rows_y;
    for (k = 0; k < au_rows_visible(m->nr); k++) {
        int y0 = AUpx(f, rows0 + 28.0f * (float)k), y1 = AUpx(f, rows0 + 28.0f * (float)k + 22.0f), sel = k == m->sel;
        int dis = m->dis && m->dis[k];
        if (sel) ovs_au_sel(dc, f, 0, y0, rx1, y1);
        else ovs_fill(dc, 0, y0, rx1, y1, OVS_C_SEL);
        au_text(dc, fr, m->row[k], tx, y0, rx1 - AUpx(f, 4.0f), y1, dis ? OVS_C_DIM : (sel ? OVS_C_SELTXT : off), DT_LEFT | DT_VCENTER);
        if (m->val && m->val[k] && m->val[k][0])
            au_text(dc, fhp, m->val[k], tx, y0, rx1 - AUpx(f, 8.0f), y1, OVS_C_DIM, DT_RIGHT | DT_VCENTER);
    }
    au_rect(dc, fi, 0, W - fi, fy, b, OVS_C_LINE);
    /* Fusszeile (volle Breite, wie im Spiel breiter als der Rahmen) */
    {
        int y0 = fy + AUpx(f, 3.0f);
        ovs_fill(dc, 0, y0, W, H, RGB(2, 2, 2));
        au_text(dc, ff, m->foot, AUpx(f, 8.0f), y0, W - AUpx(f, 8.0f), H, RGB(204, 204, 204), DT_CENTER | DT_VCENTER);
    }
}

static void menu_sb(HDC dc, float f, int W, int H, const ovs_au_menu_t *m, int *rows_y, int *rowh)
{
    float fw, info0, panel0, panel_h, fh;
    int b = ovs_px(f, OVS_BORDER), k, px0, px1, py0, py1;
    HFONT fi = au_font(0, OVS_FACE_MENU, FW_NORMAL, AUpx(f, 19.0f)), fhp = au_font(2, OVS_FACE_MENU, FW_NORMAL, AUpx(f, 12.0f));
    HFONT fd = au_font(3, OVS_FACE_HELP, FW_NORMAL, AUpx(f, 16.0f)), fl = au_font(4, OVS_FACE_HELP, FW_NORMAL, AUpx(f, 15.0f));
    COLORREF off = mix_cref(OVS_C_TXT, RGB(0, 0, 0), 0.66f);
    sb_geom(m->nl, m->nr, m->wide, &fw, &info0, &panel0, &panel_h, &fh);
    ovs_fill(dc, 0, 0, W, H, OVS_C_BG);
    /* Titelkasten links oben */
    {
        int y0 = AUpx(f, 4.0f), y1 = AUpx(f, 23.0f), sq = AUpx(f, 9.0f), x0 = AUpx(f, 4.0f), x1;
        const wchar_t *t = au_strip(m->title);
        int tw = au_width(dc, fi, t);
        x1 = x0 + AUpx(f, 5.0f) + sq + AUpx(f, 6.0f) + tw + AUpx(f, 6.0f);
        if (x1 > W / 2 + AUpx(f, 20.0f)) x1 = W / 2 + AUpx(f, 20.0f);
        au_rect(dc, x0, y0, x1, y1, b, OVS_C_LINE);
        ovs_fill(dc, x0 + AUpx(f, 5.0f), y0 + (y1 - y0 - sq) / 2, x0 + AUpx(f, 5.0f) + sq, y0 + (y1 - y0 - sq) / 2 + sq, OVS_TH->c_bracket);
        au_text(dc, fi, t, x0 + AUpx(f, 5.0f) + sq + AUpx(f, 6.0f), y0, x1, y1, OVS_C_TXT, DT_LEFT | DT_VCENTER);
        if (m->tag && m->tag[0]) au_text(dc, fhp, m->tag, x0, y1 + AUpx(f, 1.0f), x1, y1 + AUpx(f, 12.0f), OVS_C_DIM, DT_LEFT | DT_TOP);
    }
    /* zwei Hilfezeilen rechts oben (Versalien) */
    {
        wchar_t t[96];
        int k2;
        const wchar_t *hl[2] = { m->help2, m->help1 };
        for (k2 = 0; k2 < 2; k2++) {
            if (!hl[k2] || !hl[k2][0]) continue;
            wcsncpy_s(t, 96, hl[k2], _TRUNCATE);
            CharUpperBuffW(t, (DWORD)wcslen(t));
            au_text(dc, fhp, t, W / 2, AUpx(f, 4.0f + 11.0f * (float)k2), W - AUpx(f, 4.0f), AUpx(f, 15.0f + 11.0f * (float)k2), OVS_C_TXT,
                    DT_RIGHT | DT_TOP);
        }
    }
    /* Infozeilen */
    for (k = 0; k < m->nl; k++) {
        int y0 = AUpx(f, info0 + 14.0f * (float)k), y1 = AUpx(f, info0 + 14.0f * (float)(k + 1));
        if (k == m->input_line) {
            ovs_fill(dc, AUpx(f, 4.0f), y0, W - AUpx(f, 4.0f), y1, OVS_C_SEL);
            ovs_fill(dc, AUpx(f, 4.0f), y1 - b, W - AUpx(f, 4.0f), y1, OVS_C_MARK);
        }
        au_text(dc, fl, m->ln[k], AUpx(f, 8.0f), y0, W - AUpx(f, 8.0f), y1, m->lc ? m->lc[k] : OVS_C_TXT, DT_LEFT | DT_VCENTER);
    }
    /* Eintragsfeld rechts mit Verlauf, Eintraege rechtsbuendig in Versalien */
    px1 = W - AUpx(f, 4.0f);
    px0 = px1 - AUpx(f, m->wide ? 300.0f : 250.0f); /* Spiel: 163 breit; eigene Eintraege sind laenger (z. B. RETURN TO MAIN MENU) */
    py0 = AUpx(f, panel0);
    py1 = AUpx(f, panel0 + panel_h);
    *rows_y = AUpx(f, panel0 + 8.0f);
    *rowh = AUpx(f, panel0 + 32.0f) - *rows_y;
    if (m->nr) {
        COLORREF e = mix_cref(OVS_C_LINE, RGB(255, 255, 255), 0.08f);
        fill_bg(dc, f, px0, py0, px1, py1, px1 - px0, py1 - py0);
        ovs_fill(dc, px1 - b, py0, px1, py1, e);
        ovs_fill(dc, px0, py1 - b, px1, py1, e);
    }
    for (k = 0; k < m->nr; k++) {
        int y0 = AUpx(f, panel0 + 8.0f + 24.0f * (float)k), y1 = AUpx(f, panel0 + 8.0f + 24.0f * (float)(k + 1)), sel = k == m->sel;
        int dis = m->dis && m->dis[k];
        wchar_t t[96];
        int lx0 = px0 + AUpx(f, 8.0f);
        /* nicht gewaehlte Eintraege werden nach unten heller wie das Feld (Golden: 54 / 63 / 76 bei Grund ~25) */
        off = mix_cref(OVS_C_TXT, RGB(0, 0, 0), 0.70f - 0.15f * (m->nr > 1 ? (float)k / (float)(m->nr - 1) : 0.0f));
        wcsncpy_s(t, 96, m->row[k] ? m->row[k] : L"", _TRUNCATE);
        CharUpperBuffW(t, (DWORD)wcslen(t));
        if (m->val && m->val[k] && m->val[k][0]) { /* Zusatz (Taste, Grund) links im Feld, Eintrag rechts daneben */
            lx0 += au_text(dc, fl, m->val[k], px0 + AUpx(f, 6.0f), y0, px1 - AUpx(f, 8.0f), y1, OVS_C_DIM, DT_LEFT | DT_VCENTER) +
                   AUpx(f, 6.0f);
        }
        au_text(dc, fi, t, lx0, y0, px1 - AUpx(f, 8.0f), y1, dis ? mix_cref(off, RGB(0, 0, 0), 0.4f) : (sel ? OVS_C_SELTXT : off),
                DT_RIGHT | DT_VCENTER);
    }
    /* Beschreibung mittig darunter */
    au_text(dc, fd, m->foot, AUpx(f, 4.0f), py1 + AUpx(f, 6.0f), W - AUpx(f, 4.0f), py1 + AUpx(f, 22.0f), OVS_C_TXT, DT_CENTER | DT_VCENTER);
}

void ovs_au_menu_paint(HDC dc, float f, int W, int H, const ovs_au_menu_t *m, int *rows_y, int *rowh)
{
    int ry = 0, rh = 1;
    if (!m) return;
    if (OVS_TH->authentic == 2) art_ensure();
    if (OVS_TH->authentic == 1) menu_sb(dc, f, W, H, m, &ry, &rh);
    else menu_loc(dc, f, W, H, m, &ry, &rh);
    if (rows_y) *rows_y = ry;
    if (rowh) *rowh = rh;
}
