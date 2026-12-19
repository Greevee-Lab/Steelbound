/* launcher_wpreset_test.inc - Selbsttest Waffen-Vorlagen (lwpl_selftest).
 * W939 V9: mechanisch aus launcher_wpreset.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_wpreset.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* ------------------------------------------------------------------ Selbsttest (synthetische Daten) */
/* Erfundene Saetze (nicht die Community-Tabelle): VT 0 A/B, VT 2 C, VT 11 A (feste Slots N1/N2), VT 11 C ungueltig
 * (fester Slot N1 leer), dazu eine kaputte Zeile. */
static const char kSynth[] = "# W873 synthetische Testtabelle (erfunden)\r\n"
                             "0 A 0D 0E FF 03 11 FF 00\r\n"
                             "0 B 10 FF FF 11 FF FF FF\r\n"
                             "2 C 12 0D FF 07 03 FF 01\r\n"
                             "11 A 07 13 FF 18 19 03 00\r\n"
                             "11 C 03 FF FF FF 19 FF 00\r\n"
                             "kaputt\r\n";

static void st_rmtree(const wchar_t *d)
{
    wchar_t pat[900], p[900];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf_s(pat, 900, _TRUNCATE, L"%s\\*", d);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", d, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) st_rmtree(p);
            else DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(d);
}

static void st_mkpath(const wchar_t *root, const wchar_t *rel)
{
    wchar_t p[900];
    size_t i, n;
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", root, rel);
    n = wcslen(p);
    for (i = wcslen(root) + 1; i < n; i++)
        if (p[i] == L'\\') {
            p[i] = 0;
            CreateDirectoryW(p, NULL);
            p[i] = L'\\';
        }
}

/* Pilotdatei wie der Client: Kopf (Groesse, Null-Signatur) + Block mit Muster; sig != 0: fremde Signatur. */
static void st_pilot(uint8_t *d, unsigned seed, int sig)
{
    uint32_t sz = LWPF_SIZE;
    size_t i;
    memset(d, 0, LWPF_HDR);
    memcpy(d, &sz, 4);
    if (sig) d[9] = 0x5A;
    for (i = LWPF_HDR; i < LWPF_SIZE; i++) d[i] = (uint8_t)((i * 7u + seed) & 0xFF);
}

/* Byte-Stelle gehoert zu einem gesetzten Feld (0..5, 10) eines gueltigen Eintrags? */
static int st_allowed(size_t off, const lwp_entry *e, int ne)
{
    int i, f;
    for (i = 0; i < ne; i++) {
        lwp_vt v;
        uint16_t idx[6], t;
        size_t b = LWPF_HDR + LWP_OFF + (size_t)e[i].vt * LWP_VT_BYTES + (size_t)e[i].type * LWP_SET_U16 * 2;
        if (!lwp_vt_from_rom(e[i].vt, &v) || !lwp_build(&e[i], &v, idx, &t, NULL, 0)) continue;
        for (f = 0; f < LWP_SET_U16; f++)
            if ((f <= 5 || f == LWP_TANK_FIELD) && off >= b + (size_t)f * 2 && off < b + (size_t)f * 2 + 2) return 1;
    }
    return 0;
}

#define ST_FAIL(m)                              \
    do {                                        \
        if (msg && cap) strcpy_s(msg, cap, m);  \
        goto done;                              \
    } while (0)

int lwpl_selftest(const wchar_t *tmp, char *msg, size_t cap)
{
    static uint8_t a0[LWPF_SIZE], b0[LWPF_SIZE], c0[LWPF_SIZE], x[LWPF_SIZE + 16];
    static const wchar_t *const kRel[3] = { LWPL_TITLE L"\\SYSTEMLINK\\LINKUSER", LWPL_TITLE L"\\TESTERFREE\\LIVEUSER",
                                            LWPL_TITLE L"\\TESTERCAMP\\CAMPUSER" };
    wchar_t root[700], hdd[760], p[900], bk[MAX_PATH + 100], bk2[MAX_PATH + 100], env0[600], rel[8][160];
    lwp_entry e[LWPL_MAXE];
    lwpl_res r;
    char err[120];
    size_t n, k;
    int ne, badl, rc = 1, i, hadenv;
    FILE *f = NULL;
    DWORD envn;
    if (msg && cap) msg[0] = 0;
    _snwprintf_s(root, 700, _TRUNCATE, L"%s\\sb_w873_lwpl_%lu", tmp, GetCurrentProcessId());
    st_rmtree(root);
    CreateDirectoryW(root, NULL);
    _snwprintf_s(hdd, 760, _TRUNCATE, L"%s\\hdd_LOC", root);
    CreateDirectoryW(hdd, NULL);
    /* 1 Tabelle */
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\table.txt", root);
    if (_wfopen_s(&f, p, L"wb") != 0 || !f) ST_FAIL("table write");
    fputs(kSynth, f);
    fclose(f);
    ne = lwpl_table_load(p, e, LWPL_MAXE, &badl);
    if (ne != 5 || badl != 1) ST_FAIL("table: 5 entries + 1 bad line expected");
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\missing.txt", root);
    if (lwpl_table_load(p, e + 10, 4, &badl) != -1) ST_FAIL("missing table must be -1");
    /* 2 ohne Pilotdateien: nichts zu tun, keine Sicherung */
    if (lwpl_apply(hdd, e, ne, bk, MAX_PATH + 100, &r, err, sizeof err) != 1 || r.files != 0 ||
        lwpl_undo_find(hdd, bk, MAX_PATH + 100))
        ST_FAIL("empty hdd: nothing to do");
    /* 3 drei Dateien: LINKUSER, LIVEUSER (Client), CAMPUSER mit fremder Signatur */
    st_pilot(a0, 1, 0);
    st_pilot(b0, 2, 0);
    st_pilot(c0, 3, 1);
    for (i = 0; i < 3; i++) {
        st_mkpath(hdd, kRel[i]);
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", hdd, kRel[i]);
        if (!wr_file(p, i == 0 ? a0 : i == 1 ? b0 : c0, LWPF_SIZE)) ST_FAIL("pilot write");
    }
    if (lwpl_find(hdd, rel, 8) != 3) ST_FAIL("find: 3 pilot files");
    if (lwpl_apply(hdd, e, ne, bk, MAX_PATH + 100, &r, err, sizeof err) != 0 || r.files != 3 || r.written != 2 ||
        r.foreign != 1 || r.set != 8 || r.bad != 2)
        ST_FAIL("apply: 2 written, 1 foreign, 8 sets, 2 invalid");
    /* 4 nur erwartete Bytes geaendert, Werte = Tabelle, fremde Datei unberuehrt */
    for (i = 0; i < 3; i++) {
        const uint8_t *o = i == 0 ? a0 : i == 1 ? b0 : c0;
        int diff = 0;
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", hdd, kRel[i]);
        if (!rd_file(p, x, sizeof x, &n) || n != LWPF_SIZE) ST_FAIL("read back");
        for (k = 0; k < LWPF_SIZE; k++)
            if (x[k] != o[k]) {
                diff++;
                if (i == 2 || !st_allowed(k, e, ne)) ST_FAIL("byte outside TYPE A/B/C fields changed");
            }
        if (i < 2 && diff == 0) ST_FAIL("no change");
        if (i < 2) { /* VT 0 TYPE A: Indizes in die Listen = Tabelle */
            lwp_vt v;
            uint16_t s[12];
            int w;
            lwp_vt_from_rom(0, &v);
            memcpy(s, x + LWPF_HDR + LWP_OFF, sizeof s);
            for (w = 0; w < 6; w++)
                if (s[w] >= v.n[w < 3 ? 0 : 1] || v.list[w < 3 ? 0 : 1][s[w]] != e[0].w[w]) ST_FAIL("VT 0 A weapon");
            if (s[10] >= v.n[2] || v.list[2][s[10]] != e[0].tank) ST_FAIL("VT 0 A tank");
            /* VT 11 TYPE C ungueltig: Satz unveraendert */
            if (memcmp(x + LWPF_HDR + LWP_OFF + 11 * LWP_VT_BYTES + 2 * 24, o + LWPF_HDR + LWP_OFF + 11 * LWP_VT_BYTES + 2 * 24,
                       24) != 0)
                ST_FAIL("invalid entry changed");
            { /* W892 SHARE: Export liest dieselben Saetze zurueck (lwpf_read, nur gueltige Saetze) */
                lwp_entry rd[LWPL_MAXE];
                int nr, bad, a, j, hit = 0;
                nr = lwpf_read(x, rd, LWPL_MAXE, &bad);
                for (a = 0; a < ne; a++) {
                    lwp_vt vv;
                    uint16_t ix[6], ti;
                    if (!lwp_vt_from_rom(e[a].vt, &vv) || !lwp_build(&e[a], &vv, ix, &ti, NULL, 0)) continue;
                    for (j = 0; j < nr; j++)
                        hit += rd[j].vt == e[a].vt && rd[j].type == e[a].type && !memcmp(rd[j].w, e[a].w, 6) &&
                               rd[j].tank == e[a].tank;
                }
                if (hit != 4) ST_FAIL("W892 export: pilot read gives the 4 applied sets");
            }
        }
    }
    /* 5 Sicherung bitgleich (Namen f<Fundindex>.bin; die fremde Datei wird nicht gesichert) */
    {
        int got = 0;
        for (i = 0; i < 8; i++) {
            _snwprintf_s(p, 900, _TRUNCATE, L"%s\\f%02d.bin", bk, i);
            if (rd_file(p, x, sizeof x, &n) && n == LWPF_SIZE && (!memcmp(x, a0, n) || !memcmp(x, b0, n))) got++;
        }
        if (got != 2) ST_FAIL("backup: 2 files bit-identical to the originals");
    }
    /* 6 zweites Uebernehmen: nichts zu tun */
    if (lwpl_apply(hdd, e, ne, bk2, MAX_PATH + 100, &r, err, sizeof err) != 1 || r.unchanged != 2) ST_FAIL("apply twice");
    /* 7 Rueckgaengig: bitgleich, danach keine offene Sicherung */
    if (lwpl_undo(hdd, bk2, MAX_PATH + 100, &r, err, sizeof err) != 0 || r.written != 2 || r.changed != 0) ST_FAIL("undo");
    for (i = 0; i < 3; i++) {
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", hdd, kRel[i]);
        if (!rd_file(p, x, sizeof x, &n) || n != LWPF_SIZE || memcmp(x, i == 0 ? a0 : i == 1 ? b0 : c0, n) != 0)
            ST_FAIL("undo not bit-identical");
    }
    if (lwpl_undo_find(hdd, bk2, MAX_PATH + 100) || lwpl_undo(hdd, bk2, MAX_PATH + 100, &r, err, sizeof err) != 1)
        ST_FAIL("undo twice");
    /* 8 Uebernehmen, dann "gespielt" (LINKUSER geaendert): Rueckgaengig laesst LINKUSER, stellt LIVEUSER her */
    Sleep(1100); /* neuer Sicherungsname (Sekunde) - sonst Zusatz -1 */
    if (lwpl_apply(hdd, e, ne, bk, MAX_PATH + 100, &r, err, sizeof err) != 0 || r.written != 2) ST_FAIL("apply 2");
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", hdd, kRel[0]);
    rd_file(p, x, sizeof x, &n);
    x[LWPF_HDR + 0x40] ^= 0xFF;
    if (!wr_file(p, x, LWPF_SIZE)) ST_FAIL("simulate play");
    if (lwpl_undo(hdd, bk2, MAX_PATH + 100, &r, err, sizeof err) != 0 || r.written != 1 || r.changed != 1 ||
        wcscmp(bk, bk2) != 0)
        ST_FAIL("undo after play: 1 restored, 1 kept (latest backup)");
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", hdd, kRel[1]);
    if (!rd_file(p, x, sizeof x, &n) || memcmp(x, b0, LWPF_SIZE) != 0) ST_FAIL("LIVEUSER not restored");
    /* 9 Ersatzordner (W434): Merkdatei zeigt auf orig -> Ersatzordner, sonst orig */
    envn = GetEnvironmentVariableW(L"LOCALAPPDATA", env0, 600);
    hadenv = envn > 0 && envn < 600;
    SetEnvironmentVariableW(L"LOCALAPPDATA", root);
    {
        wchar_t alt[800], out[800];
        char oa[700];
        _snwprintf_s(alt, 800, _TRUNCATE, L"%s\\Steelbound", root);
        CreateDirectoryW(alt, NULL);
        wcscat_s(alt, 800, L"\\loc_save");
        CreateDirectoryW(alt, NULL);
        lwpl_active_hdd(hdd, out, 800);
        if (wcscmp(out, hdd) != 0) rc = 2;
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\steelbound_loc_save.txt", alt);
        WideCharToMultiByte(CP_ACP, 0, hdd, -1, oa, (int)sizeof oa, NULL, NULL);
        if (_wfopen_s(&f, p, L"wb") == 0 && f) {
            fprintf(f, "%s\r\n", oa);
            fclose(f);
        }
        lwpl_active_hdd(hdd, out, 800);
        if (wcscmp(out, alt) != 0) rc = 2;
        /* W884: fremder Ordner unter dem eigenen Testordner (nie angelegt) statt eines festen Laufwerkspfads */
        _snwprintf_s(out, 800, _TRUNCATE, L"%s\\other\\hdd_LOC", root);
        WideCharToMultiByte(CP_ACP, 0, out, -1, oa, (int)sizeof oa, NULL, NULL);
        if (_wfopen_s(&f, p, L"wb") == 0 && f) {
            fprintf(f, "%s\r\n", oa);
            fclose(f);
        }
        lwpl_active_hdd(hdd, out, 800);
        if (wcscmp(out, hdd) != 0) rc = 2;
    }
    SetEnvironmentVariableW(L"LOCALAPPDATA", hadenv ? env0 : NULL);
    if (rc == 2) ST_FAIL("fallback folder (W434 mark)");
    rc = 0;
done:
    st_rmtree(root);
    return rc;
}
