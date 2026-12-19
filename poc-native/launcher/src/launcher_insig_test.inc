/* launcher_insig_test.inc - Selbsttest Insignien (insig_selftest, insig_import_selftest) und Testbilder.
 * W939 V9: mechanisch aus launcher_insig.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_insig.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* SaveMeta.xbx: UTF-16LE (mit/ohne BOM), Zeile "Name=..." -> 1 = Name passt. */
static int meta_name_is(const wchar_t *meta_path, const wchar_t *want)
{
    uint8_t raw[2048 + 2];
    long n = read_small(meta_path, raw, 2048);
    wchar_t w[1026], *p, *e;
    size_t k, nw;
    if (n < 2) {
        return 0;
    }
    nw = (size_t)n / 2;
    for (k = 0; k < nw && k < 1024; k++) {
        w[k] = (wchar_t)(raw[k * 2] | (raw[k * 2 + 1] << 8));
    }
    w[k] = 0;
    p = w;
    if (*p == 0xFEFF) {
        p++;
    }
    while (p && *p) {
        while (*p == L'\r' || *p == L'\n') {
            p++;
        }
        e = p;
        while (*e && *e != L'\r' && *e != L'\n') {
            e++;
        }
        if (e - p > 5 && wcsncmp(p, L"Name=", 5) == 0) {
            size_t ln = (size_t)(e - p - 5);
            return ln == wcslen(want) && wcsncmp(p + 5, want, ln) == 0;
        }
        p = *e ? e : NULL;
    }
    return 0;
}
#define IMP_FAIL(...)                                   \
    do {                                                \
        _snprintf_s(msg, cap, _TRUNCATE, __VA_ARGS__);  \
        goto done;                                      \
    } while (0)

/* 1 = Farben je Kanal hoechstens tol auseinander */
static int imp_close(uint32_t a, uint32_t b, int tol)
{
    return abs((int)((a >> 16) & 0xFF) - (int)((b >> 16) & 0xFF)) <= tol &&
           abs((int)((a >> 8) & 0xFF) - (int)((b >> 8) & 0xFF)) <= tol && abs((int)(a & 0xFF) - (int)(b & 0xFF)) <= tol;
}

static int imp_distinct(const insig_t *in)
{
    int used[INSIG_NCOL] = { 0 }, i, n = 0;
    for (i = 0; i < INSIG_PX; i++) used[in->idx[i]] = 1;
    for (i = 1; i < INSIG_NCOL; i++) n += used[i];
    return n;
}

/* W560: Import-Faelle ohne Fenster (Logo transparent, Logo auf Weiss, Foto, kleines Bild, Regler). 0 = ok. */
int insig_import_selftest(int which, char *msg, size_t cap)
{
    static uint32_t img[200 * 120];
    insig_imp_opt_t o;
    insig_imp_info_t inf;
    insig_t a, b;
    memset(&o, 0, sizeof o);
    o.own_pal = o.crop = o.bg = 1;
    msg[0] = 0;
    if (which == 0) { /* Logo mit transparentem Grund */
        uint32_t bg0;
        insig_test_logo(img, 0);
        insig_default(&a);
        bg0 = a.pal[0];
        if (insig_import_ex(img, 200, 120, &o, &a, &inf) != 0) IMP_FAIL("logo: rc");
        if (inf.bg != INSIG_BG_ALPHA) IMP_FAIL("logo: bg %d", inf.bg);
        if (inf.cx != 60 || inf.cy != 30 || inf.cw != 80 || inf.ch != 60)
            IMP_FAIL("logo: crop %d,%d %dx%d", inf.cx, inf.cy, inf.cw, inf.ch);
        if (inf.mode != INSIG_MODE_LOGO) IMP_FAIL("logo: mode %d (colours %d)", inf.mode, inf.colors);
        if (a.pal[0] != bg0) IMP_FAIL("logo: BG colour changed");
        /* 80x60 -> 64x48, Rand oben/unten 8 Zeilen Grund, Schild bis an den linken/rechten Rand */
        if (a.idx[3 * 64 + 32] != 0 || a.idx[60 * 64 + 32] != 0) IMP_FAIL("logo: letterbox");
        if (a.idx[10 * 64 + 0] == 0 || a.idx[10 * 64 + 63] == 0) IMP_FAIL("logo: not cropped to content");
        if (!imp_close(a.pal[a.idx[10 * 64 + 2]], 0xFFD81818u, 8)) IMP_FAIL("logo: red %08X", a.pal[a.idx[10 * 64 + 2]]);
        if (!imp_close(a.pal[a.idx[32 * 64 + 22]], 0xFF2040E8u, 8)) IMP_FAIL("logo: blue %08X", a.pal[a.idx[32 * 64 + 22]]);
        if (a.idx[32 * 64 + 32] == 0 || !imp_close(a.pal[a.idx[32 * 64 + 32]], 0xFFFFFFFFu, 8)) IMP_FAIL("logo: window");
        if (imp_distinct(&a) > 3) IMP_FAIL("logo: %d colours used (want sharp, <= 3)", imp_distinct(&a));
        if (!insig_valid(&a)) IMP_FAIL("logo: limits");
        /* gleiches Logo auf deckendem Weiss: Randfarbe -> Grund (Palette[0] weiss), eingeschlossenes Weiss bleibt */
        insig_test_logo(img, 1);
        insig_default(&b);
        if (insig_import_ex(img, 200, 120, &o, &b, &inf) != 0 || inf.bg != INSIG_BG_EDGE ||
            inf.bg_rgb != 0xFFFFFFFFu)
            IMP_FAIL("white: bg %d %08X", inf.bg, inf.bg_rgb);
        if (inf.cw != 80 || inf.ch != 60 || b.pal[0] != 0xFFFFFFFFu) IMP_FAIL("white: crop/BG");
        if (memcmp(a.idx, b.idx, sizeof a.idx) != 0) {
            int i, d = 0;
            for (i = 0; i < INSIG_PX; i++) d += (a.idx[i] == 0) != (b.idx[i] == 0);
            if (d) IMP_FAIL("white: %d pixels differ in background/content", d);
        }
        if (b.idx[32 * 64 + 32] == 0) IMP_FAIL("white: enclosed window became background");
        if (!insig_valid(&b)) IMP_FAIL("white: limits");
        /* Modus erzwingen */
        o.mode = INSIG_MODE_PHOTO;
        insig_test_logo(img, 0);
        if (insig_import_ex(img, 200, 120, &o, &b, &inf) != 0 || inf.mode != INSIG_MODE_PHOTO) IMP_FAIL("forced photo");
    } else { /* Foto, kleines Bild, Regler */
        static uint32_t sm[16 * 16];
        long s0 = 0, s1 = 0;
        int i, x, y;
        insig_test_photo(img);
        insig_default(&a);
        if (insig_import_ex(img, 160, 120, &o, &a, &inf) != 0) IMP_FAIL("photo: rc");
        if (inf.bg != INSIG_BG_NONE || inf.cw != 160 || inf.ch != 120) IMP_FAIL("photo: bg %d crop %dx%d", inf.bg, inf.cw, inf.ch);
        if (inf.mode != INSIG_MODE_PHOTO) IMP_FAIL("photo: mode %d (colours %d)", inf.mode, inf.colors);
        if (a.idx[2 * 64 + 5] != 0 || a.idx[30 * 64 + 5] == 0) IMP_FAIL("photo: letterbox");
        if (imp_distinct(&a) < 12) IMP_FAIL("photo: only %d colours", imp_distinct(&a));
        if (!insig_valid(&a)) IMP_FAIL("photo: limits");
        for (i = 8 * 64; i < 56 * 64; i++) {
            uint32_t c = a.pal[a.idx[i]];
            s0 += ((c >> 16) & 0xFF) + ((c >> 8) & 0xFF) + (c & 0xFF);
        }
        o.bright = 40;
        o.contrast = 20;
        insig_default(&b);
        if (insig_import_ex(img, 160, 120, &o, &b, &inf) != 0 || !insig_valid(&b)) IMP_FAIL("photo: bright rc");
        for (i = 8 * 64; i < 56 * 64; i++) {
            uint32_t c = b.pal[b.idx[i]];
            s1 += ((c >> 16) & 0xFF) + ((c >> 8) & 0xFF) + (c & 0xFF);
        }
        if (s1 <= s0 + 3072L * 60) IMP_FAIL("photo: brightness %ld -> %ld", s0, s1);
        /* kleines Bild 16x16 (zwei Farben, Kacheln 8x8): hochskaliert ohne Luecken */
        o.bright = o.contrast = 0;
        o.mode = INSIG_MODE_AUTO;
        for (y = 0; y < 16; y++) {
            for (x = 0; x < 16; x++) sm[y * 16 + x] = ((x / 8) ^ (y / 8)) ? 0xFF10C010u : 0xFFC01010u;
        }
        insig_default(&b);
        if (insig_import_ex(sm, 16, 16, &o, &b, &inf) != 0 || inf.bg != INSIG_BG_NONE) IMP_FAIL("small: rc/bg %d", inf.bg);
        for (i = 0; i < INSIG_PX; i++) {
            if (b.idx[i] == 0) IMP_FAIL("small: gap at %d,%d", i % 64, i / 64);
        }
        if (b.pal[b.idx[0]] != insig_color_snap(0xFFC01010u) || b.pal[b.idx[63]] != insig_color_snap(0xFF10C010u) ||
            imp_distinct(&b) != 2)
            IMP_FAIL("small: colours (%d used)", imp_distinct(&b));
        /* Fehleingaben */
        if (insig_import_ex(NULL, 16, 16, &o, &b, &inf) == 0 || insig_import_ex(sm, 0, 16, &o, &b, &inf) == 0 ||
            insig_import_ex(sm, 16, 16, NULL, &b, &inf) == 0)
            IMP_FAIL("bad input accepted");
    }
    return 0;
done:
    return 1;
}

/* ---- Selbsttest ------------------------------------------------------------------------------------ */

#define ST_FAIL(...)                                    \
    do {                                                \
        _snprintf_s(msg, cap, _TRUNCATE, __VA_ARGS__);  \
        goto done;                                      \
    } while (0)

static void rm_tree(const wchar_t *dir)
{
    wchar_t pat[1000], p[1100];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf_s(pat, 1000, _TRUNCATE, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
                continue;
            }
            _snwprintf_s(p, 1100, _TRUNCATE, L"%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                rm_tree(p);
            } else {
                SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(p);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

static int count_files(const wchar_t *dir, const wchar_t *suffix)
{
    wchar_t pat[1000], p[1100];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    _snwprintf_s(pat, 1000, _TRUNCATE, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        size_t l = wcslen(fd.cFileName), ls = wcslen(suffix);
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
            continue;
        }
        _snwprintf_s(p, 1100, _TRUNCATE, L"%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            n += count_files(p, suffix);
        } else if (l >= ls && !_wcsicmp(fd.cFileName + l - ls, suffix)) {
            n++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

int insig_selftest(const wchar_t *tmp_dir, char *msg, size_t cap)
{
    static insig_t a, b;
    static uint8_t f[INSIG_FILE], g[INSIG_FILE + 8];
    static uint32_t argb[INSIG_PX], img[128 * 64];
    wchar_t root[800], hdd[820], dir[900], dir2[900], bk[900], p[1000], bk2[900];
    char err[64];
    unsigned char pres[INSIG_SLOTS];
    int i, rc = 1;
    unsigned v;
    msg[0] = 0;
    _snwprintf_s(root, 800, _TRUNCATE, L"%s\\sb_insig_selftest_%lu", tmp_dir, GetCurrentProcessId());
    rm_tree(root);
    _snwprintf_s(hdd, 820, _TRUNCATE, L"%s\\hdd_LOC \x00e4\x00f6", root); /* Umlaut-Pfad */
    if (mkdirs_w(hdd) != 0) ST_FAIL("mkdir");
    /* 1 Grenzen: legale Kanalwerte, Rastung, Grundpalette */
    for (v = 0; v < 256; v++) {
        unsigned s = insig_chan_snap(v), d = s > v ? s - v : v - s;
        if (insig_chan_legal(v) != ((v % 8) == 0 || (v % 8) == 7)) ST_FAIL("legal %u", v);
        if (!insig_chan_legal(s) || d > 4) ST_FAIL("snap %u -> %u", v, s);
    }
    insig_default(&a);
    if (!insig_valid(&a)) ST_FAIL("default palette illegal");
    /* 2 Anzeige-Regel des Spiels */
    a.pal[0] = 0xFF007070u;
    a.pal[3] = 0x12345678u; /* Alpha wird bei Index != 0 zu 0xFF */
    a.idx[0] = 0;
    a.idx[1] = 3;
    insig_argb(&a, argb);
    if (argb[0] != 0xFF007070u || argb[1] != 0xFF345678u) ST_FAIL("argb rule %08X %08X", argb[0], argb[1]);
    /* 3 Bauen/Lesen bitgleich, Groesse, Signatur 0 */
    insig_default(&a);
    for (i = 0; i < INSIG_PX; i++) a.idx[i] = (uint8_t)((i * 7 + i / 64) % 16);
    insig_build(&a, f);
    if (get32(f) != 0x5058u) ST_FAIL("size field");
    for (i = 4; i < 24; i++) if (f[i]) ST_FAIL("signature not 0");
    if (insig_parse(f, INSIG_FILE, &b, 1) != INSIG_OK || memcmp(&a, &b, sizeof a) != 0) ST_FAIL("roundtrip");
    /* 4 Fehlerfaelle */
    memcpy(g, f, INSIG_FILE);
    g[10] = 0x5A;
    if (insig_parse(g, INSIG_FILE, &b, 0) != INSIG_E_SIG) ST_FAIL("foreign sig");
    if (insig_parse(f, INSIG_FILE - 1, &b, 0) != INSIG_E_SIZE) ST_FAIL("short");
    if (insig_parse(f, 0, &b, 0) != INSIG_E_SIZE || insig_parse(NULL, INSIG_FILE, &b, 0) != INSIG_E_SIZE)
        ST_FAIL("empty");
    memcpy(g, f, INSIG_FILE);
    put32(g, 0x5040u);
    if (insig_parse(g, INSIG_FILE, &b, 0) != INSIG_E_SIZE) ST_FAIL("size field wrong");
    memcpy(g, f, INSIG_FILE);
    g[INSIG_HDR + 0x4040 + 100] = 16;
    if (insig_parse(g, INSIG_FILE, &b, 0) != INSIG_E_INDEX) ST_FAIL("index 16");
    memcpy(g, f, INSIG_FILE);
    g[INSIG_HDR + 5] ^= 1;
    if (insig_parse(g, INSIG_FILE, &b, 1) != INSIG_E_ARGB || insig_parse(g, INSIG_FILE, &b, 0) != INSIG_OK)
        ST_FAIL("argb strict");
    { /* Fuzz: zufaellige Bytes/Laengen ohne Absturz, nie OK bei falscher Laenge */
        unsigned s = 12345u;
        int t;
        for (t = 0; t < 3000; t++) {
            size_t n = (t % 3 == 0) ? INSIG_FILE : (size_t)(s % (INSIG_FILE + 8));
            int j;
            memcpy(g, f, INSIG_FILE);
            for (j = 0; j < 1 + (t % 40); j++) {
                s = s * 1103515245u + 12345u;
                g[(s >> 8) % (INSIG_FILE + 8)] = (uint8_t)(s >> 3);
            }
            if (insig_parse(g, n, &b, t & 1) == INSIG_OK && n != INSIG_FILE) ST_FAIL("fuzz ok with n=%u", (unsigned)n);
        }
    }
    /* 5 Schreiben ins Spiel (frische HDD): Ordner + SaveMeta, Lesen bitgleich, keine Sicherung noetig */
    if (insig_save(hdd, 7, &a, bk, 900, err, sizeof err) != 0) ST_FAIL("save new: %s", err);
    if (bk[0]) ST_FAIL("backup without old file");
    if (!insig_find_dir(hdd, 7, dir, 900)) ST_FAIL("find dir");
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\SaveMeta.xbx", dir);
    if (!meta_name_is(p, L"INSIGNIA07(EMBLEM)")) ST_FAIL("SaveMeta name");
    {
        wchar_t dn[13];
        insig_dir_name_w(0, dn); /* vom Spiel angelegter Ordner fuer INSIGNIA00(EMBLEM) (Lauf W554_F) */
        if (wcscmp(dn, L"2D1B22C553E7") != 0) ST_FAIL("dir hash slot 0");
        insig_dir_name_w(7, dn);
        if (wcscmp(wcsrchr(dir, L'\\') + 1, dn) != 0) ST_FAIL("dir name != hash");
    }
    if (insig_load(hdd, 7, &b) != INSIG_OK || memcmp(&a, &b, sizeof a) != 0) ST_FAIL("load after save");
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\INSIGNIA07(EMBLEM)", dir);
    if (read_small(p, g, sizeof g) != (long)INSIG_FILE || memcmp(g, f, INSIG_FILE) != 0) ST_FAIL("file bytes");
    if (insig_scan(hdd, pres) != 1 || !pres[7]) ST_FAIL("scan");
    /* 6 Ueberschreiben: Sicherung mit alter Datei, gleicher Ordner, keine .sbtmp-Reste */
    a.idx[5] = 9;
    if (insig_save(hdd, 7, &a, bk, 900, err, sizeof err) != 0) ST_FAIL("save 2: %s", err);
    if (!bk[0]) ST_FAIL("no backup");
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\INSIGNIA07(EMBLEM)", bk);
    if (read_small(p, g, sizeof g) != (long)INSIG_FILE || memcmp(g, f, INSIG_FILE) != 0) ST_FAIL("backup bytes");
    if (!insig_find_dir(hdd, 7, dir2, 900) || wcscmp(dir, dir2) != 0) ST_FAIL("dir changed");
    if (count_files(hdd, L".sbtmp") != 0) ST_FAIL("temp left");
    if (insig_load(hdd, 7, &b) != INSIG_OK || b.idx[5] != 9) ST_FAIL("load 2");
    /* 7 Ordner mit anderem Namen (findet das Spiel nicht) wird ignoriert; Speichern legt den Hash-Ordner an */
    {
        wchar_t ud[700], gd[800], mp[900], dn[13];
        insig_udata_w(hdd, ud, 700);
        _snwprintf_s(gd, 800, _TRUNCATE, L"%s\\ABCDEF012345", ud);
        CreateDirectoryW(gd, NULL);
        _snwprintf_s(mp, 900, _TRUNCATE, L"%s\\INSIGNIA42(EMBLEM)", gd);
        if (insig_write_raw(mp, &a) != 0) ST_FAIL("foreign dir write");
        _snwprintf_s(mp, 900, _TRUNCATE, L"%s\\SaveMeta.xbx", gd);
        if (write_all(mp, "N\0a\0m\0e\0=\0", 10) != 0) ST_FAIL("meta write");
        if (insig_scan(hdd, pres) != 1 || pres[42] || insig_find_dir(hdd, 42, dir2, 900)) ST_FAIL("foreign dir seen");
        if (insig_save(hdd, 42, &a, bk2, 900, err, sizeof err) != 0) ST_FAIL("save 42: %s", err);
        insig_dir_name_w(42, dn);
        if (!insig_find_dir(hdd, 42, dir2, 900) || wcscmp(wcsrchr(dir2, L'\\') + 1, dn) != 0) ST_FAIL("hash dir 42");
        _snwprintf_s(mp, 900, _TRUNCATE, L"%s\\SaveMeta.xbx", dir2);
        if (!meta_name_is(mp, L"INSIGNIA42(EMBLEM)") || read_small(mp, g, sizeof g) != 52) ST_FAIL("SaveMeta 42");
    }
    /* 8 ungueltige Daten werden nie geschrieben */
    b = a;
    b.idx[0] = 20;
    if (insig_save(hdd, 8, &b, bk, 900, err, sizeof err) == 0) ST_FAIL("index 20 written");
    b = a;
    b.pal[2] = 0xFF010203u;
    if (insig_save(hdd, 8, &b, bk, 900, err, sizeof err) == 0) ST_FAIL("illegal colour written");
    /* 9 Import: 128x64 (2:1) -> Rand oben/unten Index 0, linke Haelfte rot, rechte weiss, eigene Palette */
    for (i = 0; i < 128 * 64; i++) img[i] = (i % 128) < 64 ? 0xFFE00000u : 0xFFFFFFFFu;
    insig_default(&b);
    if (insig_import_bgra(img, 128, 64, 1, 0, &b) != 0 || !insig_valid(&b)) ST_FAIL("import");
    if (b.idx[0] != 0 || b.idx[15 * 64 + 10] != 0 || b.idx[63 * 64 + 10] != 0) ST_FAIL("letterbox");
    if (b.idx[16 * 64 + 10] == 0 || b.idx[16 * 64 + 50] == 0 || b.idx[16 * 64 + 10] == b.idx[16 * 64 + 50])
        ST_FAIL("import colours");
    if (b.pal[b.idx[30 * 64 + 5]] != 0xFFE00000u || b.pal[b.idx[30 * 64 + 60]] != 0xFFFFFFFFu)
        ST_FAIL("import palette %08X %08X", b.pal[b.idx[30 * 64 + 5]], b.pal[b.idx[30 * 64 + 60]]);
    /* transparente Pixel -> Grund, aktuelle Palette, Dithering */
    for (i = 0; i < 64 * 64; i++) img[i] = (i % 64) < 32 ? 0x00000000u : 0xFF808080u;
    insig_default(&b);
    if (insig_import_bgra(img, 64, 64, 0, 1, &b) != 0 || b.idx[32 * 64 + 1] != 0 || b.pal[b.idx[32 * 64 + 40]] != 0xFF808080u)
        ST_FAIL("import alpha/own palette");
    if (insig_import_bgra(img, 0, 64, 0, 0, &b) == 0 || insig_import_bgra(img, 9000, 1, 0, 0, &b) == 0)
        ST_FAIL("import limits");
    rc = 0;
done:
    rm_tree(root);
    return rc;
}
