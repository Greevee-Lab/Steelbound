/* launcher_saves_test.inc - Selbsttests Spielstaende/Replays (ls_selftest, ls_replay_selftest).
 * W939 V9: mechanisch aus launcher_saves.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_saves.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

int ls_selftest(void)
{
    wchar_t tmp[PATHN], root[PATHN], src[PATHN], dst[PATHN], file[PATHN], zip[PATHN], dest2[PATHN];
    const wchar_t *layouts[] = {L"TDATA\\43430002\\user01.sav", L"43430002\\user01.sav",
                                L"43430002\\TDATA\\user01.sav", L"user01.sav"};
    unsigned char data[0xAE8 + 20] = {0};
    const char *err;
    ls_counts c;
    ls_plan *p = NULL;
    int ok = 1, i;
    unsigned n;
    unsigned char *read;
#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            printf("save-import: check %d failed\n", __LINE__);                                    \
            ok = 0;                                                                                \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)
    GetTempPathW(PATHN, tmp);
    _snwprintf_s(root, PATHN, _TRUNCATE, L"%sSB-W199-%lu-%llu", tmp, GetCurrentProcessId(),
                 GetTickCount64());
    CHECK(mkdirs(root));
    join(src, root, L"source_\u00fc");
    join(dst, root, L"hdd_\u00fc");
    join(zip, root, L"roundtrip.zip");
    join(dest2, root, L"roundtrip");
    for (i = 0; i < 4; i++)
    {
        join(file, src, layouts[i]);
        data[0] = (unsigned char)(i + 1);
        CHECK(writebytes(file, data, sizeof data));
        p = ls_open(i == 3 ? file : src, dst, &c, &err);
        CHECK(p && c.pilots == 1 && c.saves == 1);
        CHECK(ls_import(p, 0, &err) == 0);
        CHECK(!exists(dst));
        CHECK(ls_import(p, 1, &err) == 1);
        ls_close(p);
        p = NULL;
        join(file, dst, L"TDATA\\43430002\\user01.sav");
        read = readbytes(file, &n);
        CHECK(read && n == sizeof data && read[0] == i + 1);
        free(read);
        remove_tree(src);
        remove_tree(dst);
    }
    join(file, src, L"43430002\\TDATA\\user01.sav");
    CHECK(writebytes(file, data, sizeof data));
    join(file, src, L"43430002\\UDATA\\43430002\\ABCDEF123456\\st00_0.rep");
    CHECK(writebytes(file, "replay", 6));
    p = ls_open(src, dst, &c, &err);
    CHECK(p && c.replays == 1 && c.files == 2);
    CHECK(ls_import(p, 1, &err) == 1);
    ls_close(p);
    p = NULL;
    join(file, src, L"43430002\\TDATA\\user01.sav");
    data[0] = 99;
    CHECK(writebytes(file, data, sizeof data));
    p = ls_open(src, dst, &c, &err);
    CHECK(p && c.conflicts == 2);
    CHECK(ls_import(p, 2, &err) == 1);
    join(file, dst, L"TDATA\\43430002\\user01.sav");
    read = readbytes(file, &n);
    CHECK(read && read[0] == 4);
    free(read);
    CHECK(ls_import(p, 1, &err) == 1);
    ls_close(p);
    p = NULL;
    read = readbytes(file, &n);
    CHECK(read && read[0] == 99);
    free(read);
    {
        WIN32_FIND_DATAW fd;
        HANDLE h;
        wchar_t pat[PATHN], b[PATHN];
        int found = 0;
        join(pat, dst, L"_backup\\import-*");
        h = FindFirstFileW(pat, &fd);
        CHECK(h != INVALID_HANDLE_VALUE);
        do
        {
            join(b, dst, L"_backup");
            join(pat, b, fd.cFileName);
            join(b, pat, L"TDATA\\43430002\\user01.sav");
            read = readbytes(b, &n);
            if (read)
            {
                if (read[0] == 4)
                    found = 1;
                free(read);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        CHECK(found);
    }
    /* Neither another title nor cache/backup/protected working copies belong in exports. */
    join(file, dst, L"_savelock\\TDATA\\43430002\\user02.sav");
    CHECK(writebytes(file, data, sizeof data));
    join(file, dst, L"TDATA\\12345678\\user02.sav");
    CHECK(writebytes(file, data, sizeof data));
    join(file, dst, L"ZCACHE\\user02.sav");
    CHECK(writebytes(file, data, sizeof data));
    CHECK(ls_export(dst, zip, &err) == 1);
    p = ls_open(zip, dest2, &c, &err);
    CHECK(p && c.pilots == 1 && c.replays == 1 && c.files == 2);
    CHECK(ls_import(p, 1, &err) == 1);
    ls_close(p);
    p = NULL;
    join(file, dest2, L"TDATA\\43430002\\user01.sav");
    read = readbytes(file, &n);
    CHECK(read && n == sizeof data && !memcmp(read, data, n));
    free(read);
    remove_tree(src);
    join(file, src, L"TDATA\\12345678\\user01.sav");
    CHECK(writebytes(file, data, sizeof data));
    p = ls_open(src, dst, &c, &err);
    CHECK(!p);
    join(file, src, L"TDATA\\12345678");
    p = ls_open(file, dst, &c, &err);
    CHECK(!p);
    {
        wchar_t m[240];
        CHECK(mapname(L"../TDATA/43430002/user01.sav", m) < 0);
        CHECK(mapname(L"C:/user01.sav", m) < 0);
        CHECK(mapname(L"TDATA/43430002/user01.sav:stream", m) < 0);
    }

    /* Short files cannot be confused with another game's loose .sav files. */
    remove_tree(src);
    join(file, src, L"user01.sav");
    CHECK(writebytes(file, "bad", 3));
    p = ls_open(file, dst, &c, &err);
    CHECK(!p);
    /* All known record types, real-size synthetic fixtures, preserved signatures. */
    {
        const wchar_t *names[] = {L"config.sav", L"death00.sav", L"mslog00.sav", L"sasen00.sav",
                                  L"user99.sav"};
        remove_tree(src);
        for (i = 0; i < 5; i++)
        {
            unsigned size = sb_save_data_size(names[i]) + 20;
            unsigned char *b = calloc(1, size);
            CHECK(b);
            b[size - 1] = 0x73;
            join(file, src, names[i]);
            CHECK(writebytes(file, b, size));
            free(b);
        }
        p = ls_open(src, dst, &c, &err);
        CHECK(p && c.saves == 5 && c.pilots == 0);
        CHECK(ls_import(p, 1, &err) == 1);
        ls_close(p);
        p = NULL;
        join(file, dst, L"TDATA\\43430002\\config.sav");
        read = readbytes(file, &n);
        CHECK(read && read[n - 1] == 0x73);
        free(read);
    }
    /* Locked existing file: no partial mutation, no loss of old bytes. */
    p = ls_open(src, dst, &c, &err);
    CHECK(p);
    {
        HANDLE lock = CreateFileW(file, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(lock != INVALID_HANDLE_VALUE);
        i = ls_import(p, 1, &err);
        CloseHandle(lock);
        CHECK(i == -1);
        read = readbytes(file, &n);
        CHECK(read && read[n - 1] == 0x73);
        free(read);
    }
    ls_close(p);
    p = NULL;
    /* Force the second rename to fail: the already replaced TDATA must roll back. */
    p = ls_open(src, dst, &c, &err);
    CHECK(p);
    {
        wchar_t udir[PATHN];
        HANDLE lock;
        join(udir, dst, L"UDATA\\43430002");
        lock = CreateFileW(udir, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        CHECK(lock != INVALID_HANDLE_VALUE);
        for (i = 0; i < p->n; i++)
            p->v[i].data[0] = 77;
        i = ls_import(p, 1, &err);
        CloseHandle(lock);
        CHECK(i == -1);
        join(file, dst, L"TDATA\\43430002\\config.sav");
        read = readbytes(file, &n);
        CHECK(read && read[0] == 0 && read[n - 1] == 0x73);
        free(read);
    }
    ls_close(p);
    p = NULL;
    /* Ambiguous duplicate destinations reject the entire selection. */
    join(file, src, L"TDATA\\43430002\\config.sav");
    CHECK(writebytes(file, data, 0x2c + 20));
    p = ls_open(src, dst, &c, &err);
    CHECK(!p);
    /* Existing export destination is never truncated. */
    CHECK(ls_export(dst, zip, &err) == -1);
    /* Independently generated deflate fixture (Python zlib), no game data. */
    {
        static const unsigned char deflated[] = {
            80,  75,  3,   4,   20,  0,   0,   0,  8,   0,  198, 185, 103, 93,  156, 36,  22,
            188, 19,  0,   0,   0,   252, 10,  0,  0,   25, 0,   0,   0,   84,  68,  65,  84,
            65,  47,  52,  51,  52,  51,  48,  48, 48,  50, 47,  117, 115, 101, 114, 48,  49,
            46,  115, 97,  118, 237, 193, 1,   1,  0,   0,  0,   130, 32,  255, 175, 110, 72,
            64,  1,   0,   192, 135, 1,   80,  75, 1,   2,  20,  0,   20,  0,   0,   0,   8,
            0,   198, 185, 103, 93,  156, 36,  22, 188, 19, 0,   0,   0,   252, 10,  0,   0,
            25,  0,   0,   0,   0,   0,   0,   0,  0,   0,  0,   0,   128, 1,   0,   0,   0,
            0,   84,  68,  65,  84,  65,  47,  52, 51,  52, 51,  48,  48,  48,  50,  47,  117,
            115, 101, 114, 48,  49,  46,  115, 97, 118, 80, 75,  5,   6,   0,   0,   0,   0,
            1,   0,   1,   0,   71,  0,   0,   0,  74,  0,  0,   0,   0,   0};
        wchar_t z[PATHN];
        join(z, root, L"deflate.zip");
        CHECK(writebytes(z, deflated, sizeof deflated));
        p = ls_open(z, dest2, &c, &err);
        CHECK(p && c.pilots == 1);
        ls_close(p);
        p = NULL;
    }
    /* Malicious ZIP names and duplicate normalized names never reach disk. */
    {
        wchar_t z[PATHN];
        ls_plan *evil = calloc(1, sizeof *evil);
        CHECK(evil);
        evil->v = calloc(MAXFILES, sizeof(item));
        CHECK(evil->v);
        CHECK(add(evil, L"user01.sav", data, sizeof data));
        join(z, root, L"unsafe.zip");
        wcscpy_s(evil->v[0].name, 240, L"..\\TDATA\\43430002\\user01.sav");
        CHECK(zipwrite(evil, z));
        p = ls_open(z, dst, &c, &err);
        CHECK(!p);
        DeleteFileW(z);
        wcscpy_s(evil->v[0].name, 240, L"TDATA\\12345678\\user01.sav");
        CHECK(zipwrite(evil, z));
        p = ls_open(z, dst, &c, &err);
        CHECK(!p);
        DeleteFileW(z);
        wcscpy_s(evil->v[0].name, 240, L"user01.sav");
        CHECK(add(evil, L"user01.sav", data, sizeof data));
        CHECK(zipwrite(evil, z));
        p = ls_open(z, dst, &c, &err);
        CHECK(!p);
        ls_close(evil);
    }
    /* CRC corruption must fail before creating a destination. */
    read = readbytes(zip, &n);
    CHECK(read && n > 60);
    read[60] ^= 1;
    DeleteFileW(zip);
    CHECK(writebytes(zip, read, n));
    free(read);
    p = ls_open(zip, dest2, &c, &err);
    CHECK(!p);
    /* W248 REPSIG: Xbox replay (synthetic, real size 0xF61EC + 20-byte foreign
     * signature) next to an own replay (signature 0). The import keeps both
     * bit-identical like saves; the start check (sb_savecheck_run, save_check=1)
     * then backs up the Xbox original and zeroes its signature only. */
    {
        wchar_t s3[PATHN], d3[PATHN], f[PATHN];
        const unsigned rn = SB_REPLAY_DATA_SIZE + 20;
        unsigned char *rx = calloc(1, rn), *ro = calloc(1, rn);
        sb_savecheck_t r;
        unsigned k;
        CHECK(rx && ro);
        for (k = 0; k < SB_REPLAY_DATA_SIZE; k++)
        {
            rx[k] = (unsigned char)(k * 7 + 1);
            ro[k] = (unsigned char)(k * 5 + 3);
        }
        memset(rx + SB_REPLAY_DATA_SIZE, 0x5c, 20);
        join(s3, root, L"xbox_rep");
        join(d3, root, L"hdd_rep");
        join(f, s3, L"UDATA\\43430002\\0A0B0C0D0E01\\st00_0.rep");
        CHECK(writebytes(f, rx, rn));
        join(f, s3, L"UDATA\\43430002\\0A0B0C0D0E01\\SaveMeta.xbx");
        CHECK(writebytes(f, "meta", 4));
        join(f, s3, L"UDATA\\43430002\\0A0B0C0D0E02\\st00_0.rep");
        CHECK(writebytes(f, ro, rn));
        p = ls_open(s3, d3, &c, &err);
        CHECK(p && c.replays == 2 && c.files == 3);
        CHECK(ls_import(p, 1, &err) == 1);
        ls_close(p);
        p = NULL;
        join(f, d3, L"UDATA\\43430002\\0A0B0C0D0E01\\st00_0.rep");
        read = readbytes(f, &n);
        CHECK(read && n == rn && !memcmp(read, rx, rn)); /* import: signature preserved */
        free(read);
        CHECK(sb_savecheck_run(d3, 1, &r, NULL, NULL) == 1 && r.replays == 2 && r.repaired == 1 &&
              r.failed == 0 && r.backup[0]);
        read = readbytes(f, &n);
        CHECK(read && n == rn && !memcmp(read, rx, SB_REPLAY_DATA_SIZE) && read[SB_REPLAY_DATA_SIZE] == 0 &&
              read[rn - 1] == 0);
        free(read);
        join(f, d3, L"UDATA\\43430002\\0A0B0C0D0E02\\st00_0.rep");
        read = readbytes(f, &n);
        CHECK(read && n == rn && !memcmp(read, ro, rn)); /* own replay bit-identical */
        free(read);
        join(f, r.backup, L"UDATA\\43430002\\0A0B0C0D0E01\\st00_0.rep");
        read = readbytes(f, &n);
        CHECK(read && n == rn && !memcmp(read, rx, rn)); /* Xbox original in _backup/repair-* */
        free(read);
        CHECK(sb_savecheck_run(d3, 1, &r, NULL, NULL) == 0 && r.replays == 2);
        free(rx);
        free(ro);
    }
done:
    ls_close(p);
    remove_tree(root);
    return ok ? 0 : 1;
#undef CHECK
}
int ls_replay_selftest(void)
{
    static const unsigned char meta[] = {0xFF, 0xFE, 'N', 0, 'a', 0, 'm', 0, 'e', 0, '=', 0, 'M', 0, 'I', 0,
                                         'S',  0,    '0', 0, '3', 0, ' ', 0, '0', 0, '1', 0, '\r', 0, '\n', 0};
    static const wchar_t *const ids[3] = {L"0A0B0C0D0E01", L"0A0B0C0D0E02", L"0A0B0C0D0E03"};
    wchar_t tmp[PATHN], root[PATHN], f[PATHN];
    unsigned rn = SB_REPLAY_DATA_SIZE + 20u;
    unsigned char *rd = (unsigned char *)calloc(1, rn);
    ls_replay v[8];
    char args[80];
    int ok = 1, n, k;
#define RCHECK(x)                                                                                  \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            printf("replay-list: check %d failed\n", __LINE__);                                    \
            ok = 0;                                                                                \
            goto rdone;                                                                            \
        }                                                                                          \
    } while (0)
    GetTempPathW(PATHN, tmp);
    _snwprintf_s(root, PATHN, _TRUNCATE, L"%sSB-W254-%lu-%llu-\u00fc", tmp, GetCurrentProcessId(), GetTickCount64());
    RCHECK(rd && mkdirs(root));
    RCHECK(ls_replays(root, v, 8) == 0); /* ohne UDATA: leer */
    /* A: eigenes Replay (Signatur 0) mit Name */
    join(f, root, L"UDATA\\43430002\\0A0B0C0D0E01\\st00_0.rep");
    RCHECK(writebytes(f, rd, rn));
    join(f, root, L"UDATA\\43430002\\0A0B0C0D0E01\\SaveMeta.xbx");
    RCHECK(writebytes(f, meta, sizeof meta));
    /* B: fremde Signatur, ohne SaveMeta */
    rd[rn - 1] = 0x5A;
    join(f, root, L"UDATA\\43430002\\0A0B0C0D0E02\\st00_0.rep");
    RCHECK(writebytes(f, rd, rn));
    /* C: unbekannte Groesse */
    join(f, root, L"UDATA\\43430002\\0A0B0C0D0E03\\st00_0.rep");
    RCHECK(writebytes(f, rd, 100));
    /* ignoriert: kein Hex-Name, Ordner ohne .rep, Datei im Titelordner */
    join(f, root, L"UDATA\\43430002\\notes\\st00_0.rep");
    RCHECK(writebytes(f, rd, rn));
    join(f, root, L"UDATA\\43430002\\0A0B0C0D0E04\\SaveMeta.xbx");
    RCHECK(writebytes(f, meta, sizeof meta));
    join(f, root, L"UDATA\\43430002\\TitleMeta.xbx");
    RCHECK(writebytes(f, meta, sizeof meta));
    for (k = 0; k < 3; k++) /* Zeiten: A 2026-01, B 2026-02 (neuestes), C 2025-01 */
    {
        SYSTEMTIME st = {2026, 1, 4, 1, 12, 0, 0, 0};
        FILETIME t;
        HANDLE fh;
        st.wYear = (WORD)(k == 2 ? 2025 : 2026);
        st.wMonth = (WORD)(k == 1 ? 2 : 1);
        SystemTimeToFileTime(&st, &t);
        _snwprintf_s(f, PATHN, _TRUNCATE, L"%s\\UDATA\\43430002\\%s\\st00_0.rep", root, ids[k]);
        fh = CreateFileW(f, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        RCHECK(fh != INVALID_HANDLE_VALUE);
        SetFileTime(fh, NULL, NULL, &t);
        CloseHandle(fh);
    }
    n = ls_replays(root, v, 8);
    RCHECK(n == 3);
    RCHECK(!wcscmp(v[0].id, L"0A0B0C0D0E02") && v[0].state == 1 && v[0].name[0] == 0 && v[0].mission == 0);
    RCHECK(!wcscmp(v[1].id, L"0A0B0C0D0E01") && v[1].state == 0 && !strcmp(v[1].name, "MIS03 01") &&
           v[1].mission == 4);
    RCHECK(!wcscmp(v[2].id, L"0A0B0C0D0E03") && v[2].state == 2 && v[2].size == 100);
    RCHECK(ls_replays(root, v, 2) == 2); /* Deckel */
    RCHECK(ls_replay_exists(root, L"0A0B0C0D0E01") && !ls_replay_exists(root, L"0A0B0C0D0E04") &&
           !ls_replay_exists(root, L"..\\x") && !ls_replay_exists(root, L"notes"));
    ls_replay_set_args(L"0A0B0C0D0E01", -1, args, sizeof args);
    RCHECK(!strcmp(args, "replay_autoplay=0A0B0C0D0E01"));
    ls_replay_set_args(L"0A0B0C0D0E01", 2, args, sizeof args);
    RCHECK(!strcmp(args, "replay_autoplay=0A0B0C0D0E01;replay_camera=2"));
    ls_replay_set_args(L"0A0B0C0D0E01", 9, args, sizeof args);
    RCHECK(!strcmp(args, "replay_autoplay=0A0B0C0D0E01"));
    { /* W255 VIDEO-EXPORT: Presets, Kurzform, Set-Kette (Ordner mit Umlaut in ANSI, Trenner, verbotene Zeichen) */
        char va[300];
        int r = -1, f = 0;
        RCHECK(!ls_video_set_args("", 0, 30, va, sizeof va) &&
               !strcmp(va, "video_export=auto;video_width=1920;video_height=1080;video_fps=30"));
        RCHECK(!ls_video_set_args("C:\\Vid\xFC" "eos", 1, 60, va, sizeof va) &&
               !strcmp(va, "video_export=C:\\Vid\xFC" "eos\\;video_width=2560;video_height=1440;video_fps=60"));
        RCHECK(!ls_video_set_args("D:\\V\\", 2, 45, va, sizeof va) &&
               !strcmp(va, "video_export=D:\\V\\;video_width=3840;video_height=2160;video_fps=30"));
        RCHECK(ls_video_set_args("C:\\a;b", 0, 30, va, sizeof va) == 1 && ls_video_set_args("C:\\a\"b", 0, 30, va, sizeof va) == 1);
        RCHECK(ls_video_parse("1440p60", &r, &f) && r == 1 && f == 60);
        RCHECK(ls_video_parse("2160p", &r, &f) && r == 2 && f == 30);
        RCHECK(!ls_video_parse("720p30", &r, &f) && !ls_video_parse("1080p50", &r, &f) && !ls_video_parse(NULL, &r, &f));
    }
rdone:
    free(rd);
    remove_tree(root);
    return ok ? 0 : 1;
#undef RCHECK
}
