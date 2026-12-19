/* launcher_insig_pack_test.inc - Selbsttest Insignien-Packs (ipk_selftest).
 * W939 V9: mechanisch aus launcher_insig_pack.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_insig_pack.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* ---------------------------------------------------------------- Selbsttest */

static int st_write(const wchar_t *p, const void *b, size_t n)
{
    FILE *f = NULL;
    if (_wfopen_s(&f, p, L"wb") != 0 || !f) return -1;
    if (fwrite(b, 1, n, f) != n) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static long st_read(const wchar_t *p, unsigned char *b, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return -1;
    n = fread(b, 1, cap, f);
    fclose(f);
    return (long)n;
}

/* Zip aus beliebigen Eintraegen (fuer boesartige Packs) */
static int st_zip(const wchar_t *p, const char *const *names, const unsigned char *const *data, const size_t *len, int n)
{
    static zw_ent_t ze[IPK_ZMAX + 40];
    static unsigned char z[(IPK_MAX + 40) * (INSIG_FILE + 200)];
    long zl;
    int i;
    if (n > IPK_ZMAX + 40) return -1;
    for (i = 0; i < n; i++) {
        strncpy_s(ze[i].name, sizeof ze[i].name, names[i], _TRUNCATE);
        ze[i].data = data[i];
        ze[i].n = len[i];
    }
    zl = zip_build(ze, n, z, sizeof z);
    return zl > 0 ? st_write(p, z, (size_t)zl) : -1;
}

#define ST_FAIL(...)                                                \
    do {                                                            \
        if (!msg[0]) _snprintf_s(msg, cap, _TRUNCATE, __VA_ARGS__); \
    } while (0)

int ipk_selftest(const wchar_t *tmp_dir, char *msg, size_t cap)
{
    static unsigned char a[IPK_ZIP_MAX + 1], b[IPK_ZIP_MAX + 1], f0[INSIG_FILE];
    static char man[4096];
    ipk_doc_t *d = (ipk_doc_t *)calloc(1, sizeof(ipk_doc_t)), *e = (ipk_doc_t *)calloc(1, sizeof(ipk_doc_t));
    wchar_t p1[900], p2[900], p3[900];
    unsigned char present[INSIG_SLOTS], sel[IPK_MAX];
    int out[IPK_MAX], i, rc;
    long la, lb;
    msg[0] = 0;
    if (!d || !e) {
        free(d);
        free(e);
        _snprintf_s(msg, cap, _TRUNCATE, "alloc");
        return 1;
    }
    _snwprintf_s(p1, 900, _TRUNCATE, L"%s\\sb_ipk_%lu_a.zip", tmp_dir, GetCurrentProcessId());
    _snwprintf_s(p2, 900, _TRUNCATE, L"%s\\sb_ipk_%lu_b.zip", tmp_dir, GetCurrentProcessId());
    _snwprintf_s(p3, 900, _TRUNCATE, L"%s\\sb_ipk_%lu_c.zip", tmp_dir, GetCurrentProcessId());
    /* 1 Rundreise: 12 Abzeichen -> Pack -> lesen -> Pack bytegleich, Abzeichen bytegleich */
    strcpy_s(d->name, sizeof d->name, "Test emblems \xC3\xA4");
    strcpy_s(d->author, sizeof d->author, "Tester");
    strcpy_s(d->desc, sizeof d->desc, "Round trip \"quoted\" \\ back");
    for (i = 0; i < 12; i++) {
        ipk_entry_t *x = &d->e[d->n++];
        int k;
        insig_default(&x->in);
        for (k = 0; k < INSIG_PX; k++) x->in.idx[k] = (uint8_t)((k * (i + 3) / 7 + i) & 15);
        x->in.pal[1 + i % 15] = insig_color_snap(0xFF000000u | (unsigned)(i * 0x112233));
        x->ok = 1;
        x->slot = i * 7 % 100;
        _snprintf_s(x->name, sizeof x->name, _TRUNCATE, "Emblem %d", i + 1);
    }
    if (ipk_write(d, "0.10.0", p1) != 0) ST_FAIL("write");
    rc = ipk_read(p1, e, NULL, 0);
    if (!msg[0] && (rc != IPK_OK || e->n != 12 || strcmp(e->name, d->name) || strcmp(e->author, d->author) ||
                    strcmp(e->desc, d->desc) || e->extra || e->unknown))
        ST_FAIL("read back rc %d n %d", rc, e->n);
    for (i = 0; i < 12 && !msg[0]; i++) {
        static uint8_t x1[INSIG_FILE], x2[INSIG_FILE];
        insig_build(&d->e[i].in, x1);
        insig_build(&e->e[i].in, x2);
        if (!e->e[i].ok || memcmp(x1, x2, INSIG_FILE) != 0 || e->e[i].slot != d->e[i].slot || strcmp(e->e[i].name, d->e[i].name))
            ST_FAIL("entry %d", i);
    }
    if (!msg[0] && ipk_write(e, "0.10.0", p2) != 0) ST_FAIL("write 2");
    la = st_read(p1, a, sizeof a);
    lb = st_read(p2, b, sizeof b);
    if (!msg[0] && (la <= 0 || la != lb || memcmp(a, b, (size_t)la) != 0)) ST_FAIL("pack not byte-identical (%ld/%ld)", la, lb);
    /* Nachtrag 1 (W931 KANN 2): Farbe, die das Spiel nicht einstellen kann (Kanal 0x01) -> ipk_check 6, kein Schreiben */
    if (!msg[0]) {
        const uint32_t keep = d->e[5].in.pal[3];
        d->e[5].in.pal[3] = 0xFF010101u;
        if (ipk_check(d) != 6 || ipk_write(d, "0.10.0", p3) == 0) ST_FAIL("illegal color exported");
        d->e[5].in.pal[3] = keep;
        if (!msg[0] && ipk_check(d) != 0) ST_FAIL("check after restore");
        DeleteFileW(p3);
    }
    /* 2 freie Plaetze: Hinweis zuerst, dann der Reihe nach; voll -> -1 */
    memset(present, 0, sizeof present);
    memset(sel, 1, sizeof sel);
    for (i = 0; i < INSIG_SLOTS; i++) present[i] = i < 90; /* frei: 90..99 */
    present[95] = 1;                                        /* 9 frei */
    e->e[0].slot = 97;
    rc = ipk_plan_free(e, sel, present, out);
    if (!msg[0] && (rc != 9 || out[0] != 97 || out[1] != 90 || out[8] != 99 || out[9] != -1 || out[11] != -1))
        ST_FAIL("free plan %d: %d %d %d %d", rc, out[0], out[1], out[8], out[9]);
    sel[1] = 0;
    rc = ipk_plan_free(e, sel, present, out);
    if (!msg[0] && (rc != 9 || out[1] != -1 || out[2] != 90)) ST_FAIL("free plan sel");
    if (!msg[0] && ipk_free_count(present) != 9) ST_FAIL("free count");
    /* 3 einzelne Eintraege ungueltig: Groesse, Signatur, Farbe, ARGB, Name, fehlt, doppelt -> markiert, Rest gut */
    if (!msg[0]) {
        static unsigned char bad[7][INSIG_FILE + 8];
        const char *names[16];
        const unsigned char *data[16];
        size_t len[16];
        int k, nn = 0;
        insig_build(&d->e[0].in, f0);
        for (k = 0; k < 6; k++) memcpy(bad[k], f0, INSIG_FILE);
        bad[1][4] = 0x5A;                       /* Signatur */
        bad[2][0x18 + 0x4000 + 4 * 3] = 0x03;   /* Palette 3: Blau 3 (nicht einstellbar) */
        bad[3][0x18 + 17] ^= 0x40;              /* ARGB passt nicht */
        bad[4][0x18 + 0x4040 + 9] = 0x20;       /* Index 32 */
        _snprintf_s(man, sizeof man, _TRUNCATE,
                    "{\"format\":\"" IPK_FORMAT "\",\"version\":1,\"name\":\"Bad\",\"insignia\":["
                    "{\"file\":\"insignia/01.insignia\",\"name\":\"size\"},{\"file\":\"insignia/02.insignia\",\"name\":\"sig\"},"
                    "{\"file\":\"insignia/03.insignia\",\"name\":\"pal\"},{\"file\":\"insignia/04.insignia\",\"name\":\"argb\"},"
                    "{\"file\":\"insignia/05.insignia\",\"name\":\"idx\"},{\"file\":\"insignia/06.insignia\",\"name\":\"ctl\\u0007\"},"
                    "{\"file\":\"insignia/07.insignia\",\"name\":\"missing\"},{\"file\":\"insignia/06.insignia\",\"name\":\"dup\"},"
                    "{\"file\":\"../x.insignia\",\"name\":\"path\"},{\"file\":\"insignia/08.insignia\",\"name\":\"good\",\"slot\":4}]}");
        names[nn] = "manifest.json", data[nn] = (const unsigned char *)man, len[nn++] = strlen(man);
        names[nn] = "insignia/01.insignia", data[nn] = bad[0], len[nn++] = INSIG_FILE - 1;
        names[nn] = "insignia/02.insignia", data[nn] = bad[1], len[nn++] = INSIG_FILE;
        names[nn] = "insignia/03.insignia", data[nn] = bad[2], len[nn++] = INSIG_FILE;
        names[nn] = "insignia/04.insignia", data[nn] = bad[3], len[nn++] = INSIG_FILE;
        names[nn] = "insignia/05.insignia", data[nn] = bad[4], len[nn++] = INSIG_FILE;
        names[nn] = "insignia/06.insignia", data[nn] = bad[5], len[nn++] = INSIG_FILE;
        names[nn] = "insignia/08.insignia", data[nn] = f0, len[nn++] = INSIG_FILE;
        names[nn] = "README.txt", data[nn] = (const unsigned char *)"x", len[nn++] = 1;
        if (st_zip(p3, names, data, len, nn) != 0) ST_FAIL("bad zip");
        rc = ipk_read(p3, e, NULL, 0);
        if (!msg[0] && (rc != IPK_OK || e->n != 10)) ST_FAIL("bad pack rc %d n %d", rc, e->n);
        if (!msg[0]) {
            static const int want[10] = { IPK_W_SIZE, IPK_W_SIG, IPK_W_COLORS, IPK_W_COLORS, IPK_W_COLORS, IPK_W_NAME,
                                          IPK_W_MISSING, IPK_W_DUP, IPK_W_FILE, IPK_W_OK };
            for (k = 0; k < 10; k++)
                if (e->e[k].why != want[k] || e->e[k].ok != (k == 9)) {
                    ST_FAIL("bad entry %d: why %d ok %d", k, e->e[k].why, e->e[k].ok);
                    break;
                }
            if (!msg[0] && e->e[9].slot != 4) ST_FAIL("slot hint");
        }
    }
    /* 4 ganze Packs abgelehnt: fremde Datei, Pfad-Trick, Unterordner, zu viele Eintraege, zu gross, kein Manifest,
     * falsches Format, kein Zip, kaputtes Zip */
    if (!msg[0]) {
        static const struct {
            const char *name;
            int want;
        } kDeny[] = { { "evil.exe", IPK_E_DENY },      { "../escape.txt", IPK_E_UNSAFE }, { "C:/x.txt", IPK_E_UNSAFE },
                      { "sub/README.txt", IPK_E_DENY }, { "insignia/1.insignia", IPK_E_DENY }, { "preview.png", IPK_E_DENY } };
        const char *names[4];
        const unsigned char *data[4];
        size_t len[4];
        char dt[200];
        int k;
        _snprintf_s(man, sizeof man, _TRUNCATE,
                    "{\"format\":\"" IPK_FORMAT "\",\"version\":1,\"name\":\"X\",\"insignia\":[{\"file\":\"insignia/01.insignia\"}]}");
        for (k = 0; k < (int)(sizeof kDeny / sizeof kDeny[0]) && !msg[0]; k++) {
            names[0] = "manifest.json", data[0] = (const unsigned char *)man, len[0] = strlen(man);
            names[1] = "insignia/01.insignia", data[1] = f0, len[1] = INSIG_FILE;
            names[2] = kDeny[k].name, data[2] = (const unsigned char *)"MZ", len[2] = 2;
            st_zip(p3, names, data, len, 3);
            rc = ipk_read(p3, e, dt, sizeof dt);
            if (rc != kDeny[k].want || e->n != 0) ST_FAIL("deny %s: rc %d", kDeny[k].name, rc);
        }
        /* Nachtrag 1 (W931 SOLL 1): Eintragsname mit Bidi-Umkehr (U+202E), Steuerzeichen, ungueltigem UTF-8 und
         * Ueberlaenge erscheint in der Fehlermeldung nur gefiltert ('?') und an einer Zeichengrenze gekuerzt */
        if (!msg[0]) {
            static const struct {
                const char *name, *want;
            } kBidi[] = { { "evil\xE2\x80\xAEgpj.exe", "evil?gpj.exe" },
                          { "a\x07" "b\xC2\x85" "c\xEF\xBB\xBF" "d.exe", "a?b?c?d.exe" },
                          { "x\xFF\xC3(y\xE2\x81\xA6.exe", "x??(y?.exe" } };
            char longn[200];
            int j;
            for (k = 0; k < (int)(sizeof kBidi / sizeof kBidi[0]) && !msg[0]; k++) {
                names[0] = "manifest.json", data[0] = (const unsigned char *)man, len[0] = strlen(man);
                names[1] = kBidi[k].name, data[1] = (const unsigned char *)"MZ", len[1] = 2;
                st_zip(p3, names, data, len, 2);
                rc = ipk_read(p3, e, dt, sizeof dt);
                if (rc == IPK_OK || strcmp(dt, kBidi[k].want) != 0) ST_FAIL("bidi name %d: rc %d detail '%s'", k, rc, dt);
            }
            /* Kuerzung direkt (der Test-Zip-Schreiber kennt nur kurze Namen): 61 x "\xC3\xA4" (2 Byte) + ".exe" -> 60
             * ganze Zeichen = LGB_DETAIL_MAX Byte; kleiner Puffer (6) -> "ab" + ein ganzes Zeichen, nie ein halbes */
            for (j = 0; j < 61; j++) longn[2 * j] = (char)0xC3, longn[2 * j + 1] = (char)0xA4;
            memcpy(longn + 122, ".exe", 5);
            if (!msg[0]) {
                char sm[6];
                size_t dl;
                lgb_safe_detail(dt, sizeof dt, longn);
                dl = strlen(dt);
                if (dl != LGB_DETAIL_MAX || (unsigned char)dt[dl - 1] != 0xA4) ST_FAIL("long name cut: len %u", (unsigned)dl);
                lgb_safe_detail(sm, sizeof sm, "ab\xC3\xA4\xC3\xA4");
                if (!msg[0] && strcmp(sm, "ab\xC3\xA4") != 0) ST_FAIL("small buffer cut");
                lgb_safe_detail(NULL, 0, longn); /* darf nichts tun */
            }
        }
        /* ohne Manifest / falsches Format / Version / leer */
        names[0] = "insignia/01.insignia", data[0] = f0, len[0] = INSIG_FILE;
        st_zip(p3, names, data, len, 1);
        if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_MANIFEST) ST_FAIL("no manifest");
        names[1] = "manifest.json", data[1] = (const unsigned char *)"{\"format\":\"steelbound-colors\",\"version\":1}", len[1] = 42;
        st_zip(p3, names, data, len, 2);
        if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_FORMAT) ST_FAIL("wrong format");
        data[1] = (const unsigned char *)"{\"format\":\"" IPK_FORMAT "\",\"version\":1,\"name\":\"X\",\"insignia\":[]}";
        len[1] = strlen((const char *)data[1]);
        st_zip(p3, names, data, len, 2);
        if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_EMPTY) ST_FAIL("empty");
        data[1] = (const unsigned char *)"{\"format\":\"" IPK_FORMAT "\",\"version\":1,\"name\":\"X\",\"name\":\"Y\",\"insignia\":[]}";
        len[1] = strlen((const char *)data[1]);
        st_zip(p3, names, data, len, 2);
        if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_MANIFEST) ST_FAIL("duplicate key");
        /* zu viele Eintraege (Zip) */
        {
            static const char *nm[IPK_MAX + 20];
            static const unsigned char *dd[IPK_MAX + 20];
            static size_t ll[IPK_MAX + 20];
            static char nb[IPK_MAX + 20][24];
            for (k = 0; k < IPK_MAX + 20; k++) {
                _snprintf_s(nb[k], sizeof nb[k], _TRUNCATE, "n%03d.txt", k);
                nm[k] = nb[k], dd[k] = (const unsigned char *)"x", ll[k] = 1;
            }
            st_zip(p3, nm, dd, ll, IPK_MAX + 20);
            if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_BIG) ST_FAIL("too many entries");
        }
        /* zu gross (Datei > 4 MB) */
        {
            unsigned char *big = (unsigned char *)calloc(1, (size_t)IPK_ZIP_MAX + 2);
            if (big) {
                memcpy(big, "PK\x03\x04", 4);
                st_write(p3, big, (size_t)IPK_ZIP_MAX + 1);
                free(big);
                if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_BIG) ST_FAIL("too big file");
            }
        }
        /* Manifest ueber 64 KB (Eintrag zu gross) */
        {
            unsigned char *m2 = (unsigned char *)malloc(IPK_MANIFEST_MAX + 10);
            if (m2) {
                memset(m2, ' ', IPK_MANIFEST_MAX + 10);
                names[0] = "manifest.json", data[0] = m2, len[0] = IPK_MANIFEST_MAX + 10;
                st_zip(p3, names, data, len, 1);
                free(m2);
                if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_BIG) ST_FAIL("big manifest");
            }
        }
        /* kein Zip, abgeschnitten, Muell */
        st_write(p3, "hello world, not a zip", 22);
        if (!msg[0] && ipk_read(p3, e, NULL, 0) != IPK_E_ZIP) ST_FAIL("not zip");
        if (la > 100) {
            unsigned s = 0x928u;
            for (k = 0; k < 300 && !msg[0]; k++) { /* Fuzz: abgeschnitten / Bytes gekippt -> nie Absturz, nie Unsinn */
                long l = la;
                memcpy(b, a, (size_t)la);
                if (k % 3 == 0) {
                    s = s * 1103515245u + 12345u;
                    l = 1 + (long)((s >> 8) % (unsigned)la);
                } else {
                    int j;
                    for (j = 0; j < 1 + k % 9; j++) {
                        s = s * 1103515245u + 12345u;
                        b[(s >> 8) % (unsigned)la] ^= (unsigned char)(1u << ((s >> 4) & 7));
                    }
                }
                st_write(p3, b, (size_t)l);
                rc = ipk_read(p3, e, NULL, 0);
                if (rc == IPK_OK) {
                    int j;
                    for (j = 0; j < e->n; j++)
                        if (e->e[j].ok && !insig_valid(&e->e[j].in)) ST_FAIL("fuzz %d: invalid accepted", k);
                } else if (e->n) {
                    ST_FAIL("fuzz %d: entries on error", k);
                }
            }
        }
    }
    DeleteFileW(p1);
    DeleteFileW(p2);
    DeleteFileW(p3);
    free(d);
    free(e);
    return msg[0] ? 1 : 0;
}
