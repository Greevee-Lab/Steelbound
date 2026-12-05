/* compat_selftest.c - W713 PROTON-DIAG: Umgebungs-Erkennung mit simulierten Werten, Meilenstein-Kette, Bericht-Format.
 * Kein Spiel, kein Fenster, kein Netz; Dateien nur im Temp-Ordner. Exit 0 = alles PASS. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "sb_compat.h"
#include "sb_mstone.h"
#include "sb_crashtel.h"

static int g_pass, g_fail;

static void check(int ok, const char *what, const char *detail)
{
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        printf("FAIL %s%s%s\n", what, detail && detail[0] ? ": " : "", detail ? detail : "");
    }
}

/* simulierte Umgebung: "NAME=wert"-Liste */
typedef struct { const char *const *kv; } fake_env;
static const char *fenv(void *ctx, const char *name)
{
    const fake_env *e = (const fake_env *)ctx;
    size_t n = strlen(name);
    int i;
    for (i = 0; e && e->kv && e->kv[i]; i++) {
        if (strncmp(e->kv[i], name, n) == 0 && e->kv[i][n] == '=') return e->kv[i] + n + 1;
    }
    return NULL;
}

static void eval(sb_compat_t *c, const char *wv, const char *wb, const char *sys, const char *rel,
                 const char *const *kv, const char *pv)
{
    sb_compat_in_t in;
    fake_env e;
    e.kv = kv;
    memset(&in, 0, sizeof in);
    in.wine_ver = wv;
    in.wine_build = wb;
    in.host_sys = sys;
    in.host_rel = rel;
    in.env = fenv;
    in.env_ctx = &e;
    in.prefix_version = pv;
    sb_compat_eval(c, &in);
}

static int no_personal(const sb_compat_t *c)
{
    char a[600], b[1500], g[600];
    sb_compat_line(c, a, sizeof a);
    sb_compat_section(c, b, sizeof b);
    sb_compat_gfx_line(c, g, sizeof g);
    return !strstr(a, "home") && !strstr(b, "home") && !strstr(a, "tester") && !strstr(b, "tester") &&
           !strstr(a, "compatdata") && !strstr(b, "compatdata") && !strstr(a, "steamapps") && !strstr(b, "Steam/") &&
           !strstr(g, "home");
}

static void test_env(void)
{
    sb_compat_t c;
    char tok[32], why[300], ln[600];
    int ge = 0;
    static const char *const k_none[] = {NULL};
    static const char *const k_steam[] = {"STEAM_COMPAT_DATA_PATH=~/.steam/steam/steamapps/compatdata/321",
                                          "STEAM_COMPAT_CLIENT_INSTALL_PATH=~/.steam/steam",
                                          "SteamAppId=321", "PRESSURE_VESSEL_RUNTIME=scout", "SteamDeck=1", NULL};
    static const char *const k_umu[] = {"UMU_ID=umu-default", "GAMEID=umu-default",
                                        "PROTONPATH=~/.local/share/Steam/compatibilitytools.d/GE-Proton9-20/",
                                        NULL};
    static const char *const k_flags[] = {"STEAM_COMPAT_DATA_PATH=/x", "PROTON_USE_WINED3D=1", "PROTON_NO_ESYNC=0",
                                          "PROTON_NO_FSYNC=1", "WINEDLLOVERRIDES=d3dcompiler_47=n,b;dxgi=b", NULL};

    eval(&c, NULL, NULL, NULL, NULL, k_steam, NULL); /* Windows: Umgebung zaehlt nicht */
    sb_compat_token(&c, tok, sizeof tok);
    sb_compat_line(&c, ln, sizeof ln);
    check(!c.wine && strcmp(tok, "win") == 0 && strstr(ln, "env=windows") && !c.steam, "W713 env windows", tok);

    eval(&c, "9.21", "wine-9.21 (Staging)", "Linux", "6.8.0-45-generic", k_none, NULL);
    sb_compat_token(&c, tok, sizeof tok);
    _snprintf_s(why, sizeof why, _TRUNCATE, "tok=%s ver=%s rel=%s", tok, c.wine_ver, c.host_rel);
    check(c.wine && !c.proton && c.staging && strcmp(tok, "wine9.21") == 0 && strcmp(c.host_sys, "Linux") == 0 &&
              strcmp(c.host_rel, "6.8.0-45-generic") == 0, "W713 env wine", why);

    eval(&c, "9.0", "wine-9.0 (Proton-9.0-3)", "Linux", "6.1.52-valve16-1-neptune-61", k_steam, "9.0-203");
    sb_compat_token(&c, tok, sizeof tok);
    _snprintf_s(why, sizeof why, _TRUNCATE, "tok=%s steam=%d slr=%d deck=%d", tok, c.steam, c.slr, c.deck);
    check(c.proton && !c.ge && c.steam && c.slr && c.deck && !c.umu && strcmp(tok, "proton9.0") == 0, "W713 env proton",
          why);
    check(no_personal(&c), "W713 env proton ohne Pfade", NULL);

    eval(&c, "9.20", "wine-9.20", "Linux", "6.9.7-arch1-1", k_umu, NULL);
    sb_compat_token(&c, tok, sizeof tok);
    _snprintf_s(why, sizeof why, _TRUNCATE, "tok=%s steam=%d umu=%d ge=%d ver=%s", tok, c.steam, c.umu, c.ge, c.proton_ver);
    check(c.proton && c.umu && c.ge && !c.steam && strcmp(tok, "umu-protonge9.20") == 0, "W713 env umu ge-proton", why);
    check(no_personal(&c), "W713 env umu ohne Pfade", NULL);

    eval(&c, "8.0", NULL, "Linux", "6.5", k_flags, NULL); /* Proton ohne Versionsangabe, Schalter */
    sb_compat_token(&c, tok, sizeof tok);
    _snprintf_s(why, sizeof why, _TRUNCATE, "tok=%s flags=0x%X", tok, c.flags);
    check(c.proton && strcmp(tok, "proton") == 0 &&
              c.flags == (SB_CF_WINED3D | SB_CF_NOFSYNC | SB_CF_OVR_D3D | SB_CF_OVR_DCOMP), "W713 env proton flags", why);

    eval(&c, "10.0-rc3 extra", NULL, "Darwin;x", "24.1.0 (root)", k_none, NULL); /* Bereinigung */
    check(strcmp(c.wine_ver, "10.0-rc3") == 0 && strcmp(c.host_sys, "Darwin") == 0 && strcmp(c.host_rel, "24.1.0") == 0,
          "W713 env bereinigt", c.wine_ver);

    check(sb_compat_proton_ver("GE-Proton10-3", tok, sizeof tok, &ge) && ge && strcmp(tok, "10.3") == 0 &&
              sb_compat_proton_ver("UMU-Proton-9.0-3.2", tok, sizeof tok, &ge) && !ge && strcmp(tok, "9.0") == 0 &&
              sb_compat_proton_ver("8.0-104", tok, sizeof tok, &ge) && strcmp(tok, "8.0") == 0 &&
              sb_compat_proton_ver("experimental-9.0-20240101", tok, sizeof tok, &ge) && strcmp(tok, "9.0") == 0 &&
              !sb_compat_proton_ver("abc", tok, sizeof tok, &ge),
          "W713 proton-Version", tok);
}

static void test_gpu(void)
{
    sb_compat_t c;
    unsigned char fake[0x80];
    check(sb_compat_gpu_family(0x1002, "AMD Radeon RX 6800 (RADV NAVI21)") == SB_CG_RADV &&
              sb_compat_gpu_family(0x10DE, "NVIDIA GeForce RTX 4090") == SB_CG_NVIDIA &&
              sb_compat_gpu_family(0x8086, "Intel(R) Arc A770 Graphics (DG2)") == SB_CG_INTEL &&
              sb_compat_gpu_family(0x10DE, "NVIDIA GeForce GTX 1060 (NVK GP106)") == SB_CG_NVK &&
              sb_compat_gpu_family(0x10005, "llvmpipe (LLVM 15.0.7, 256 bits)") == SB_CG_LLVMPIPE &&
              sb_compat_gpu_family(0x1414, "Microsoft Basic Render Driver") == SB_CG_WARP &&
              sb_compat_gpu_family(0x1002, "AMD Radeon RX 7900 XTX") == SB_CG_AMD &&
              sb_compat_gpu_family(0x106B, "Apple M2") == SB_CG_APPLE && sb_compat_gpu_family(0, NULL) == SB_CG_UNKNOWN &&
              sb_compat_gpu_family(0x1234, "x") == SB_CG_OTHER,
          "W713 gpu family", NULL);
    eval(&c, NULL, NULL, NULL, NULL, NULL, NULL);
    sb_compat_set_gpu(&c, 0x10DE, "NVIDIA", 0xB000, 0);
    check(c.renderer == SB_CR_NATIVE && c.dxvk == 0 && c.gpu_fam == SB_CG_NVIDIA, "W713 renderer windows", NULL);
    eval(&c, "9.0", NULL, "Linux", "6.8", NULL, NULL);
    sb_compat_set_gpu(&c, 0x1002, "AMD Radeon RX 6800 (RADV NAVI21)", 0xB100, 1);
    check(c.renderer == SB_CR_DXVK && c.dxvk == 1 && c.gpu_fam == SB_CG_RADV, "W713 renderer dxvk", NULL);
    memset(fake, 0, sizeof fake);
    check(sb_compat_mod_kind(NULL) == SB_CM_NONE && sb_compat_mod_kind(fake) == SB_CM_NATIVE, "W713 modul nativ", NULL);
    memcpy(fake + 0x40, "Wine builtin DLL", 16);
    check(sb_compat_mod_kind(fake) == SB_CM_WINE_BUILTIN, "W713 modul wine builtin", NULL);
    memcpy(fake + 0x40, "Wine placeholder DLL", 20);
    check(sb_compat_mod_kind(fake) == SB_CM_WINE_FAKE, "W713 modul wine placeholder", NULL);
}

static void test_va(void)
{
    /* simulierte freie Bereiche wie unter altem 32-bit-Wine: Unix-Bibliotheken ab 0xF7000000 */
    static const unsigned long long b[] = {0x01000000ull, 0x0A000000ull, 0x80000000ull, 0xF0000000ull, 0xF8000000ull};
    static const unsigned long long s[] = {0x08000000ull, 0x02000000ull, 0x10000000ull, 0x07000000ull, 0x00100000ull};
    sb_compat_t c;
    char sec[1500], ln[600];
    memset(&c, 0, sizeof c);
    sb_compat_va_eval(&c, b, s, 5, 0xFFFEFFFFull);
    sb_compat_section(&c, sec, sizeof sec);
    sb_compat_line(&c, ln, sizeof ln);
    check(c.va && c.va_max_mb == 4095 && c.va_lo_free_mb == 160 && c.va_lo_big_mb == 128 && c.va_80_free_mb == 256 &&
              c.va_f0_free_mb == 113 && strstr(sec, "free 0xF0000000+ 113 MB") && strstr(ln, "va_mb=max4095/lo160(big128)/m80_256/mf0_113"),
          "W713 Adressraum-Auswertung", ln);
    sb_compat_vaprobe(&c);
    check(c.va && c.va_max_mb >= 2047 && c.va_lo_free_mb > 0, "W713 Adressraum echt", NULL);
}

static void test_real(void)
{
    sb_compat_t c;
    char tok[32], ln[600], why[200];
    int st;
    sb_compat_detect(&c);
    sb_compat_token(&c, tok, sizeof tok);
    st = sb_compat_dcomp_probe(&c);
    c.timer_us = sb_compat_timer_us();
    sb_compat_gfx_line(&c, ln, sizeof ln);
    _snprintf_s(why, sizeof why, _TRUNCATE, "wine=%d tok=%s dcomp=%d hr=0x%X timer=%d", c.wine, tok, st, c.dcomp_hr,
                c.timer_us);
    printf("INFO echte Umgebung: %s\n", why);
    check(c.wine ? strncmp(tok, "win", 3) != 0 || strncmp(tok, "wine", 4) == 0 : strcmp(tok, "win") == 0,
          "W713 echte Umgebung", why);
    check(st == SB_CS_OK && c.dcomp_hr == 0 && c.timer_us > 0, "W713 d3dcompiler_47-Probe + Timer", why);
}

/* Zustaende fuer eine Kette bis vor 'stop' (stop 0 = alles bis menu) */
static void chain_until(sb_ms_state *l, sb_ms_state *g, int stop)
{
    int i;
    unsigned t = 10;
    sb_ms_init(l, SB_MSR_LAUNCHER);
    sb_ms_init(g, SB_MSR_GAME);
    l->pid = 100;
    l->child_pid = 200;
    g->pid = 200;
    for (i = SB_MS_LAUNCHER; i < SB_MS_N && i != stop; i++) {
        int st = (i == SB_MS_NET) ? SB_MSS_SKIP : SB_MSS_OK;
        sb_ms_set(i <= SB_MS_SPAWN ? l : g, i, st, 0, t);
        t += 37;
    }
}

static void test_mstone(void)
{
    sb_ms_state l, g, p;
    char buf[2048], cause[400], why[300], chain[2000];
    int k, ok = 1;
    /* Simulierte Abbrueche je Meilenstein: Schritt, Startabbruch je Exitcode, Ursache */
    for (k = SB_MS_LAUNCHER + 1; k <= SB_MS_MENU && ok; k++) {
        int stop;
        chain_until(&l, &g, k);
        stop = sb_ms_stop_step(&l, k <= SB_MS_SPAWN ? NULL : &g);
        if (stop != k) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Abbruch vor %s: Schritt %s", sb_ms_name(k), sb_ms_name(stop) ? sb_ms_name(stop) : "-");
        } else if (!sb_ms_exit_is_start_fail(&l, &g, 0xC0000005ul, 1) || sb_ms_exit_is_start_fail(&l, &g, 0, 1) ||
                   sb_ms_exit_is_start_fail(&l, &g, 5, 1) || !sb_ms_exit_is_start_fail(&l, &g, 1, 1) ||
                   !sb_ms_exit_is_start_fail(&l, &g, 0, 0)) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Startabbruch-Regel vor %s", sb_ms_name(k));
        } else {
            sb_ms_cause(stop, &l, &g, 0xC0000005ul, 1, cause, sizeof cause);
            if (!strstr(cause, "exit code 0xC0000005") || sb_ms_hang_limit_s(stop) < 30) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ursache %s: %s", sb_ms_name(k), cause);
            }
        }
    }
    check(ok, "W713 Meilensteine: simulierter Abbruch je Schritt", why);
    chain_until(&l, &g, 0); /* vollstaendig */
    check(sb_ms_stop_step(&l, &g) == 0 && !sb_ms_exit_is_start_fail(&l, &g, 0xC0000005ul, 1) &&
              !sb_ms_exit_is_start_fail(&l, &g, 0, 0),
          "W713 Meilensteine: Menue erreicht = kein Startabbruch", NULL);
    chain_until(&l, &g, SB_MS_SHADER); /* Fehler und begonnener Schritt */
    sb_ms_set(&g, SB_MS_D3D11, SB_MSS_FAIL, 0x887A0004u, 900);
    sb_ms_cause(sb_ms_stop_step(&l, &g), &l, &g, 7, 1, cause, sizeof cause);
    check(sb_ms_stop_step(&l, &g) == SB_MS_D3D11 && strstr(cause, "Direct3D 11") && strstr(cause, "887A0004"),
          "W713 Meilensteine: d3d11 fail", cause);
    chain_until(&l, &g, SB_MS_SHADER);
    sb_ms_set(&g, SB_MS_SHADER, SB_MSS_RUN, 0, 950);
    sb_ms_cause(sb_ms_stop_step(&l, &g), &l, &g, 0, 0, cause, sizeof cause);
    check(sb_ms_stop_step(&l, &g) == SB_MS_SHADER && strstr(cause, "d3dcompiler_47") && strstr(cause, "unknown"),
          "W713 Meilensteine: shader begonnen, Ende unbekannt", cause);
    chain_until(&l, &g, SB_MS_LOADER);
    sb_ms_cause(sb_ms_stop_step(&l, NULL), &l, NULL, 14, 1, cause, sizeof cause);
    check(strstr(cause, "sb_emu.dll") && strstr(cause, "Visual C++"), "W713 Meilensteine: Loader-Exitcode 14", cause);
    chain_until(&l, &g, SB_MS_FRAME); /* Ende unbekannt, geordnet gemeldet */
    g.end = 1;
    check(!sb_ms_exit_is_start_fail(&l, &g, 0, 0), "W713 Meilensteine: geordnetes Ende ohne Exitcode", NULL);
    sb_ms_set(&g, SB_MS_IMAGE, SB_MSS_FAIL, 4, 999);
    check(sb_ms_exit_is_start_fail(&l, &g, 0, 0), "W713 Meilensteine: Fehler trotz geordnetem Ende", NULL);
    /* Format <-> Lesen */
    chain_until(&l, &g, SB_MS_AUDIO);
    sb_ms_set(&g, SB_MS_AUDIO, SB_MSS_RUN, 0, 1200);
    g.ctime = 133800000000000000ull;
    g.t0 = 1764800000u;
    k = sb_ms_format(&g, buf, sizeof buf);
    check(k > 0 && sb_ms_parse(buf, &p) && memcmp(&p.e, &g.e, sizeof g.e) == 0 && p.pid == g.pid &&
              p.ctime == g.ctime && p.last == SB_MS_AUDIO && p.role == SB_MSR_GAME,
          "W713 Meilensteine: Format/Lesen", buf);
    l.child_ctime = 133800000000000001ull;
    k = sb_ms_format(&l, buf, sizeof buf);
    check(k > 0 && sb_ms_parse(buf, &p) && p.child_pid == 200 && p.child_ctime == l.child_ctime &&
              p.role == SB_MSR_LAUNCHER, "W713 Meilensteine: Launcher-Datei", buf);
    check(!sb_ms_parse("SBMS1 role=game pid=1\n", &p) &&
              !sb_ms_parse("SBMS1 role=game pid=1 ctime=0 t0=0 last=- end=0 exit=0 frames=0 game=0 x=1\n", &p) &&
              !sb_ms_parse("SBMS1 role=game pid=1 ctime=0 t0=0 last=- end=0 exit=0 frames=0 game=0\nms=menu st=ok t=1 d=1 c=0\n"
                           "ms=menu st=ok t=1 d=1 c=0\n", &p) &&
              !sb_ms_parse("SBMS1 role=game pid=1 ctime=0 t0=0 last=- end=0 exit=0 frames=0 game=0\nms=menu st=bad t=1 d=1 c=0\n", &p) &&
              !sb_ms_parse("SBMS2 role=game\n", &p) && !sb_ms_parse("", &p),
          "W713 Meilensteine: kaputte Dateien verworfen", NULL);
    sb_ms_chain_text(&l, &g, chain, sizeof chain);
    check(strstr(chain, "audio    run") && strstr(chain, "net      -") && strstr(chain, "spawn    ok"), "W713 Kette als Text",
          chain);
}

static void test_writer(void)
{
    wchar_t tmp[MAX_PATH], path[MAX_PATH];
    sb_ms_state s;
    int i, r;
    char why[200];
    GetTempPathW(MAX_PATH, tmp);
    _snwprintf_s(path, MAX_PATH, _TRUNCATE, L"%sw713_ms_%lu.txt", tmp, GetCurrentProcessId());
    r = sb_ms_open(path, SB_MSR_GAME, 1);
    sb_ms_mark(SB_MS_LOADER, SB_MSS_OK, 0);
    sb_ms_begin(SB_MS_D3D11);
    Sleep(15);
    sb_ms_mark(SB_MS_D3D11, SB_MSS_OK, 0xB000);
    sb_ms_mark(SB_MS_AUDIO, SB_MSS_WARN, 0x88890004u);
    sb_ms_mark(SB_MS_AUDIO, SB_MSS_WARN, 0x88890004u); /* gleich: kein neues Schreiben */
    for (i = 0; i < (int)SB_MS_MENU_FRAMES + 5; i++) sb_ms_frame();
    r = r && sb_ms_read(path, &s) == 1;
    _snprintf_s(why, sizeof why, _TRUNCATE, "r=%d d3d11 d=%u frames=%u last=%d game=%d", r, s.e[SB_MS_D3D11].d_ms, s.frames,
                s.last, s.game);
    check(r && s.pid == GetCurrentProcessId() && s.game == 1 && s.e[SB_MS_D3D11].st == SB_MSS_OK &&
              s.e[SB_MS_D3D11].d_ms >= 10 && s.e[SB_MS_AUDIO].st == SB_MSS_WARN && sb_ms_reached(&s, SB_MS_FRAME) &&
              sb_ms_reached(&s, SB_MS_MENU) && s.frames == SB_MS_MENU_FRAMES && s.last == SB_MS_MENU && s.ctime != 0,
          "W713 Meilenstein-Datei (Schreiber)", why);
    sb_ms_end(5, 1);
    check(sb_ms_read(path, &s) == 1 && s.end == 1 && s.exit_code == 5, "W713 Meilenstein-Datei Ende", NULL);
    sb_ms_close();
    {
        HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        DWORD w;
        WriteFile(f, "kaputt\n", 7, &w, NULL);
        CloseHandle(f);
    }
    check(sb_ms_read(path, &s) == -1, "W713 Meilenstein-Datei kaputt = verworfen", NULL);
    DeleteFileW(path);
    check(sb_ms_read(path, &s) == 0, "W713 Meilenstein-Datei fehlt", NULL);
}

static void test_crashtel(void)
{
    sbct_rec r, p;
    char line[400], js[400], dir[MAX_PATH], tmp[MAX_PATH];
    wchar_t cp[700];
    int n;
    memset(&r, 0, sizeof r);
    r.ts = 1764800000u;
    r.cls = SBCT_C_OTHER;
    r.game = SBCT_G_SB;
    strcpy_s(r.cmp, sizeof r.cmp, "proton9.0");
    r.dxvk = 2;
    r.ms = SB_MS_D3D11;
    n = sbct_format(line, sizeof line, &r);
    check(n > 0 && strstr(line, " cmp=proton9.0 dxvk=1 ms=d3d11\n") && sbct_parse(line, &p) && strcmp(p.cmp, "proton9.0") == 0 &&
              p.dxvk == 2 && p.ms == SB_MS_D3D11, "W713 Absturz-Datensatz compat/dxvk/ms", line);
    n = sbct_json(js, sizeof js, &r, r.ts + 10000u);
    check(n > 0 && strstr(js, ",\"compat\":\"proton9.0\"") && strstr(js, ",\"dxvk\":1") && strstr(js, ",\"ms\":\"d3d11\""),
          "W713 Absturz-Datensatz JSON", js);
    check(!sbct_parse("SBCT1 ts=1 cls=av cmp=Proton/9\n", &p) && !sbct_parse("SBCT1 ts=1 cls=av cmp=abcdefghijklmnopqrstu\n", &p) &&
              !sbct_parse("SBCT1 ts=1 cls=av dxvk=2\n", &p) && !sbct_parse("SBCT1 ts=1 cls=av ms=boot\n", &p) &&
              sbct_parse("SBCT1 ts=1 cls=av cmp=win dxvk=0 ms=menu\n", &p) && p.dxvk == 1 && p.ms == SB_MS_MENU,
          "W713 Absturz-Datensatz streng", NULL);
    check(sbct_exit_cls(12, 0) == SBCT_C_OTHER && sbct_exit_cls(14, 0) == SBCT_C_OTHER, "W713 Loader-Exitcodes", NULL);
    GetTempPathA(MAX_PATH, tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw713_ct_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    sbct_path(cp, 700, dir, 1, SBCT_FILE);
    DeleteFileW(cp);
    n = sbct_launcher_note_ex(dir, SBCT_C_HANG, 0, SBCT_G_LOC, 70, SB_MS_MEMORY, "wine9.21", 1);
    check(n == 1 && sbct_read(cp, &p) == 1 && p.cls == SBCT_C_HANG && p.ms == SB_MS_MEMORY && strcmp(p.cmp, "wine9.21") == 0 &&
              p.dxvk == 1 && p.game == SBCT_G_LOC, "W713 Launcher-Datensatz Haenger beim Start", NULL);
    memset(&r, 0, sizeof r); /* Datensatz des Clients: nur fehlende W713-Felder dazu */
    r.ts = sbct_now();
    r.cls = SBCT_C_AV;
    r.exc = 0xC0000005u;
    r.ms = SB_MS_MENU;
    sbct_write(cp, &r);
    n = sbct_launcher_note_ex(dir, -1, 1, SBCT_G_SB, 5, SB_MS_FRAME, "win", 1);
    check(n == 2 && sbct_read(cp, &p) == 1 && p.cls == SBCT_C_AV && p.ms == SB_MS_MENU && strcmp(p.cmp, "win") == 0,
          "W713 Client-Datensatz ergaenzt (ms bleibt)", NULL);
    check(sbct_launcher_note_ex(dir, -1, 1, SBCT_G_SB, 5, SB_MS_FRAME, "win", 1) == 0, "W713 Client-Datensatz einmal", NULL);
    DeleteFileW(cp);
    RemoveDirectoryA(dir);
}

int main(void)
{
    test_env();
    test_gpu();
    test_va();
    test_real();
    test_mstone();
    test_writer();
    test_crashtel();
    printf("compat_selftest: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
