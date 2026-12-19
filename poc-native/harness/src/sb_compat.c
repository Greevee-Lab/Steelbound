/* sb_compat.c - W713 PROTON-DIAG: Laufzeitumgebung erkennen (Beschreibung sb_compat.h). */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "sb_compat.h"

static const char *const k_gpu[SB_CG_N] = {"unknown", "nvidia", "amd", "intel", "radv", "nvk", "nouveau",
                                           "llvmpipe", "warp", "virt", "apple", "other"};
static const char *const k_mod[SB_CM_N] = {"not loaded", "native", "wine builtin", "wine placeholder"};
static const char *const k_ren[SB_CR_N] = {"unknown", "native", "dxvk", "wined3d"};
static const char *const k_dcs[SB_CS_N] = {"untested", "ok", "missing", "no D3DCompile export", "compile failed",
                                           "too old"};

const char *sb_compat_gpu_name(int f) { return f >= 0 && f < SB_CG_N ? k_gpu[f] : k_gpu[0]; }
const char *sb_compat_mod_name(int k) { return k >= 0 && k < SB_CM_N ? k_mod[k] : k_mod[0]; }
const char *sb_compat_renderer_name(int r) { return r >= 0 && r < SB_CR_N ? k_ren[r] : k_ren[0]; }
const char *sb_compat_dcomp_name(int s) { return s >= 0 && s < SB_CS_N ? k_dcs[s] : k_dcs[0]; }

static sb_compat_t g_compat;
sb_compat_t *sb_compat_global(void) { return &g_compat; }

/* nur [0-9A-Za-z.+_-], bis zum ersten anderen Zeichen, gekuerzt */
static void clean_tok(const char *in, char *out, size_t cap)
{
    size_t n = 0;
    if (!cap) return;
    for (; in && *in && n + 1 < cap; in++) {
        char ch = *in;
        if (!(isalnum((unsigned char)ch) || ch == '.' || ch == '+' || ch == '_' || ch == '-')) break;
        out[n++] = ch;
    }
    out[n] = 0;
}

static int ci_has(const char *s, const char *sub)
{
    size_t n = strlen(sub), i, j;
    if (!s || !n) return 0;
    for (i = 0; s[i]; i++) {
        for (j = 0; j < n && s[i + j]; j++) {
            if (tolower((unsigned char)s[i + j]) != tolower((unsigned char)sub[j])) break;
        }
        if (j == n) return 1;
    }
    return 0;
}

static const char *envv(const sb_compat_in_t *in, const char *name)
{
    return in && in->env ? in->env(in->env_ctx, name) : NULL;
}

static int env_on(const sb_compat_in_t *in, const char *name)
{
    const char *v = envv(in, name);
    return v && v[0] && strcmp(v, "0") != 0;
}

static int env_set(const sb_compat_in_t *in, const char *name)
{
    const char *v = envv(in, name);
    return v && v[0];
}

/* "M.m" (Ziffern '.' Ziffern) ab s */
static int mm_at(const char *s, char *out, size_t cap)
{
    const char *p = s;
    size_t a = 0, b = 0;
    while (isdigit((unsigned char)p[a])) a++;
    if (!a || a > 3 || p[a] != '.') return 0;
    while (isdigit((unsigned char)p[a + 1 + b])) b++;
    if (!b || b > 3 || a + 1 + b + 1 > cap) return 0;
    memcpy(out, p, a + 1 + b);
    out[a + 1 + b] = 0;
    return 1;
}

int sb_compat_proton_ver(const char *s, char *out, size_t cap, int *ge)
{
    const char *p;
    if (ge) *ge = 0;
    if (cap) out[0] = 0;
    if (!s || cap < 4) return 0;
    p = strstr(s, "GE-Proton");
    if (p) { /* "GE-Proton9-20" -> 9.20 */
        size_t a = 0, b = 0;
        p += 9;
        while (isdigit((unsigned char)p[a])) a++;
        if (a && a <= 3 && (p[a] == '-' || p[a] == '.')) {
            while (isdigit((unsigned char)p[a + 1 + b])) b++;
            if (b && b <= 3 && a + 1 + b + 1 <= cap) {
                memcpy(out, p, a);
                out[a] = '.';
                memcpy(out + a + 1, p + a + 1, b);
                out[a + 1 + b] = 0;
                if (ge) *ge = 1;
                return 1;
            }
        }
        if (ge) *ge = 1;
        return 0;
    }
    for (p = s; *p; p++) { /* erstes "M.m" (z. B. "9.0-203", "UMU-Proton-9.0-3.2", "Proton 8.0") */
        if (isdigit((unsigned char)*p) && (p == s || !isdigit((unsigned char)p[-1])) && mm_at(p, out, cap)) return 1;
    }
    return 0;
}

static const char *base_name(const char *p)
{
    const char *b = p, *s;
    size_t n;
    if (!p) return NULL;
    for (s = p; *s; s++) {
        if (*s == '/' || *s == '\\') b = s + 1;
    }
    n = strlen(b);
    if (!n && s > p) { /* abschliessender Trenner: davor suchen */
        const char *e = s - 1;
        while (e > p && (*e == '/' || *e == '\\')) e--;
        b = e;
        while (b > p && b[-1] != '/' && b[-1] != '\\') b--;
    }
    return b;
}

void sb_compat_eval(sb_compat_t *c, const sb_compat_in_t *in)
{
    const char *pp, *ovr;
    memset(c, 0, sizeof *c);
    c->dxvk = -1;
    if (!in || !in->wine_ver) return; /* Windows */
    c->wine = 1;
    clean_tok(in->wine_ver, c->wine_ver, sizeof c->wine_ver);
    c->staging = in->wine_build && ci_has(in->wine_build, "staging");
    if (in->host_sys) clean_tok(in->host_sys, c->host_sys, sizeof c->host_sys);
    if (in->host_rel) clean_tok(in->host_rel, c->host_rel, sizeof c->host_rel);
    c->steam = env_set(in, "SteamAppId") || env_set(in, "SteamGameId") || env_set(in, "STEAM_COMPAT_APP_ID");
    c->umu = env_set(in, "UMU_ID") || (env_set(in, "GAMEID") && env_set(in, "PROTONPATH"));
    c->slr = env_set(in, "PRESSURE_VESSEL_RUNTIME") || env_set(in, "STEAM_RUNTIME") ||
             env_set(in, "PRESSURE_VESSEL_PREFIX");
    c->deck = env_on(in, "SteamDeck");
    pp = envv(in, "PROTONPATH");
    c->proton = env_set(in, "STEAM_COMPAT_DATA_PATH") || env_set(in, "STEAM_COMPAT_CLIENT_INSTALL_PATH") ||
                (pp && pp[0]) || c->umu || (in->wine_build && ci_has(in->wine_build, "proton"));
    if (c->proton) {
        int ge = 0;
        if (in->prefix_version && sb_compat_proton_ver(in->prefix_version, c->proton_ver, sizeof c->proton_ver, &ge)) {
            c->ge = ge;
        } else if (pp && pp[0] && sb_compat_proton_ver(base_name(pp), c->proton_ver, sizeof c->proton_ver, &ge)) {
            c->ge = ge;
        } else {
            c->ge = ge || (in->prefix_version && strstr(in->prefix_version, "GE-Proton")) ||
                    (pp && strstr(base_name(pp), "GE-Proton"));
            c->proton_ver[0] = 0;
        }
    }
    if (env_on(in, "PROTON_USE_WINED3D")) c->flags |= SB_CF_WINED3D;
    if (env_on(in, "PROTON_NO_ESYNC")) c->flags |= SB_CF_NOESYNC;
    if (env_on(in, "PROTON_NO_FSYNC")) c->flags |= SB_CF_NOFSYNC;
    if (env_on(in, "PROTON_ENABLE_WAYLAND")) c->flags |= SB_CF_WAYLAND;
    if (env_on(in, "PROTON_LOG")) c->flags |= SB_CF_LOG;
    ovr = envv(in, "WINEDLLOVERRIDES");
    if (ovr && (ci_has(ovr, "d3d11") || ci_has(ovr, "dxgi"))) c->flags |= SB_CF_OVR_D3D;
    if (ovr && ci_has(ovr, "d3dcompiler")) c->flags |= SB_CF_OVR_DCOMP;
}

/* ------------------------------------------------------------------ echte Umgebung */
static const char *real_env(void *ctx, const char *name)
{
    static char buf[8][300];
    static int k;
    char *b = buf[k++ & 7];
    DWORD n;
    (void)ctx;
    n = GetEnvironmentVariableA(name, b, sizeof buf[0]);
    if (n == 0 || n >= sizeof buf[0]) return (n >= sizeof buf[0]) ? "1" : NULL; /* zu lang: nur "gesetzt" */
    return b;
}

/* Erste Zeile von <STEAM_COMPAT_DATA_PATH>/version (Unix-Pfad -> DOS-Pfad ueber Wine, sonst Z:). Nur die
 * Versionszeile wird behalten, der Pfad nie. */
static int prefix_version(char *out, size_t cap)
{
    char up[600];
    wchar_t wp[700];
    DWORD n = GetEnvironmentVariableA("STEAM_COMPAT_DATA_PATH", up, sizeof up);
    HANDLE f;
    DWORD got = 0;
    char buf[64];
    typedef WCHAR *(CDECL * dos_fn)(const char *);
    dos_fn dos;
    if (cap) out[0] = 0;
    if (n == 0 || n >= sizeof up || cap < 2) return 0;
    dos = (dos_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "wine_get_dos_file_name");
    wp[0] = 0;
    if (dos && up[0] == '/') {
        WCHAR *w = dos(up);
        if (w) {
            _snwprintf_s(wp, 700, _TRUNCATE, L"%s\\version", w);
            HeapFree(GetProcessHeap(), 0, w);
        }
    }
    if (!wp[0]) {
        wchar_t wu[600];
        size_t i;
        if (!MultiByteToWideChar(CP_UTF8, 0, up, -1, wu, 600)) return 0;
        for (i = 0; wu[i]; i++) {
            if (wu[i] == L'/') wu[i] = L'\\';
        }
        _snwprintf_s(wp, 700, _TRUNCATE, L"%s%s\\version", up[0] == '/' ? L"Z:" : L"", wu);
    }
    f = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!ReadFile(f, buf, sizeof buf - 1, &got, NULL)) got = 0;
    CloseHandle(f);
    buf[got] = 0;
    buf[strcspn(buf, "\r\n")] = 0;
    clean_tok(buf, out, cap);
    return out[0] != 0;
}

void sb_compat_detect(sb_compat_t *c)
{
    typedef const char *(CDECL * str_fn)(void);
    typedef void(CDECL * host_fn)(const char **, const char **);
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    str_fn wv = nt ? (str_fn)(void *)GetProcAddress(nt, "wine_get_version") : NULL;
    str_fn wb = nt ? (str_fn)(void *)GetProcAddress(nt, "wine_get_build_id") : NULL;
    host_fn wh = nt ? (host_fn)(void *)GetProcAddress(nt, "wine_get_host_version") : NULL;
    sb_compat_in_t in;
    char pv[32];
    memset(&in, 0, sizeof in);
    if (wv) {
        const char *sys = NULL, *rel = NULL;
        in.wine_ver = wv();
        in.wine_build = wb ? wb() : NULL;
        if (wh) wh(&sys, &rel);
        in.host_sys = sys;
        in.host_rel = rel;
        in.env = real_env;
        if (prefix_version(pv, sizeof pv)) in.prefix_version = pv;
    }
    sb_compat_eval(c, &in);
    sb_compat_vaprobe(c);
}

/* ------------------------------------------------------------------ Module */
int sb_compat_mod_kind(const void *base)
{
    int k = SB_CM_NATIVE;
    if (!base) return SB_CM_NONE;
    __try {
        const char *s = (const char *)base + 0x40; /* Wine schreibt die Kennung hinter den DOS-Kopf */
        if (memcmp(s, "Wine builtin DLL", 16) == 0) k = SB_CM_WINE_BUILTIN;
        else if (memcmp(s, "Wine placeholder DLL", 20) == 0) k = SB_CM_WINE_FAKE;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        k = SB_CM_NATIVE;
    }
    return k;
}

int sb_compat_module(const char *name)
{
    return sb_compat_mod_kind(GetModuleHandleA(name));
}

int sb_compat_mod_version(const char *name, char *out, size_t cap)
{
    HMODULE m = GetModuleHandleA(name);
    HRSRC r;
    HGLOBAL g;
    const unsigned char *p;
    DWORD n, i;
    if (cap) out[0] = 0;
    if (!m || cap < 6) return 0;
    r = FindResourceA(m, MAKEINTRESOURCEA(1), (LPCSTR)RT_VERSION);
    if (!r || (n = SizeofResource(m, r)) < 52 || !(g = LoadResource(m, r)) || !(p = (const unsigned char *)LockResource(g)))
        return 0;
    for (i = 0; i + 52 <= n; i += 4) { /* VS_FIXEDFILEINFO (Signatur 0xFEEF04BD, DWORD-ausgerichtet) */
        const VS_FIXEDFILEINFO *fi = (const VS_FIXEDFILEINFO *)(p + i);
        if (fi->dwSignature == 0xFEEF04BDu) {
            _snprintf_s(out, cap, _TRUNCATE, "%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
                        HIWORD(fi->dwFileVersionLS));
            return 1;
        }
    }
    return 0;
}

int sb_compat_gpu_family(unsigned vendor, const char *d)
{
    if (d && (ci_has(d, "llvmpipe") || ci_has(d, "lavapipe") || ci_has(d, "softpipe"))) return SB_CG_LLVMPIPE;
    if (d && ci_has(d, "microsoft basic render")) return SB_CG_WARP;
    if (d && ci_has(d, "radv")) return SB_CG_RADV;
    if (d && (ci_has(d, "(nvk") || ci_has(d, " nvk "))) return SB_CG_NVK;
    if (d && ci_has(d, "nouveau")) return SB_CG_NOUVEAU;
    if (d && (ci_has(d, "virtio") || ci_has(d, "venus") || ci_has(d, "vmware") || ci_has(d, "virgl")))
        return SB_CG_VIRT;
    switch (vendor) {
    case 0x10DEu: return SB_CG_NVIDIA;
    case 0x1002u: case 0x1022u: return SB_CG_AMD;
    case 0x8086u: return SB_CG_INTEL;
    case 0x1414u: return SB_CG_WARP;
    case 0x106Bu: return SB_CG_APPLE;
    case 0x15ADu: case 0x1AF4u: return SB_CG_VIRT;
    case 0: return SB_CG_UNKNOWN;
    default: return SB_CG_OTHER;
    }
}

void sb_compat_set_gpu(sb_compat_t *c, unsigned vendor, const char *desc, unsigned fl, int dxvk_iface)
{
    c->gfx = 1;
    c->gpu_vendor = vendor;
    c->gpu_fam = sb_compat_gpu_family(vendor, desc);
    c->fl = fl;
    c->d3d11_mod = sb_compat_module("d3d11.dll");
    c->dxgi_mod = sb_compat_module("dxgi.dll");
    if (!c->dcomp_mod) c->dcomp_mod = sb_compat_module("d3dcompiler_47.dll");
    c->dxvk = dxvk_iface;
    if (!c->wine) {
        c->renderer = SB_CR_NATIVE;
        if (c->dxvk < 0) c->dxvk = 0;
    } else if (dxvk_iface == 1) {
        c->renderer = SB_CR_DXVK;
    } else if (c->d3d11_mod == SB_CM_WINE_BUILTIN) {
        c->renderer = SB_CR_WINED3D;
        if (c->dxvk < 0) c->dxvk = 0;
    } else {
        c->renderer = SB_CR_UNKNOWN;
    }
    c->dxvk_ver[0] = 0;
    if (c->renderer == SB_CR_DXVK) sb_compat_mod_version("d3d11.dll", c->dxvk_ver, sizeof c->dxvk_ver);
}

int sb_compat_dcomp_probe(sb_compat_t *c)
{
    static const char vs[] = "float4 main(float4 p : POSITION) : SV_Position { return p; }";
    static const char ps[] = "float4 main() : SV_Target { return float4(1, 0, 0, 1); }";
    /* W857 (#253): Sprachmerkmale, die die Spiel-Shader brauchen. Wine 8.0 (vkd3d-HLSL) kennt den Ternary-Operator und
     * Attribute wie [unroll]/[branch] nicht und scheiterte sonst erst an den echten Shadern; Wine 9.0 und Windows
     * uebersetzen ihn (Wine 9 mit Warnungen). */
    static const char pf[] =
        "cbuffer CB : register(b0) { row_major float4x4 m; uint f; };\n"
        "Texture2D t : register(t0);\n"
        "SamplerState s : register(s0);\n"
        "struct PSIN { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "float4 main(PSIN i) : SV_Target {\n"
        "  float4 c = i.col * t.Sample(s, i.uv);\n"
        "  uint a = (f >> 8) & 15u;\n"
        "  [unroll] for (int k = 0; k < 2; k++) { c.rgb *= 0.5; }\n"
        "  [branch] if (a != 0u) { c.a = (a == 2u) ? 1.0 : 0.0; }\n"
        "  if (c.a < 0.001) { discard; }\n"
        "  return mul(c, m);\n"
        "}\n";
    typedef HRESULT(WINAPI * comp_fn)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, void **,
                                      void **);
    HMODULE m = LoadLibraryExA("d3dcompiler_47.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    comp_fn comp;
    void *code = NULL, *err = NULL;
    HRESULT hr;
    int i;
    c->dcomp_hr = 0;
    if (!m) {
        c->dcomp_hr = (unsigned)HRESULT_FROM_WIN32(GetLastError());
        c->dcomp_mod = SB_CM_NONE;
        return c->dcomp = SB_CS_MISSING;
    }
    c->dcomp_mod = sb_compat_mod_kind(m);
    comp = (comp_fn)(void *)GetProcAddress(m, "D3DCompile");
    if (!comp) {
        c->dcomp_hr = (unsigned)HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
        return c->dcomp = SB_CS_NOENTRY; /* Modul bleibt geladen (wie im Renderer) */
    }
    for (i = 0; i < 3; i++) {
        const char *src = i == 2 ? pf : i ? ps : vs;
        code = err = NULL;
        hr = comp(src, strlen(src), NULL, NULL, NULL, "main", i ? "ps_4_0" : "vs_4_0", 0, 0, &code, &err);
        if (code) ((IUnknown *)code)->lpVtbl->Release((IUnknown *)code);
        if (err) ((IUnknown *)err)->lpVtbl->Release((IUnknown *)err);
        if (FAILED(hr) || !code) {
            c->dcomp_hr = (unsigned)(FAILED(hr) ? hr : E_FAIL);
            return c->dcomp = i == 2 ? SB_CS_OLD : SB_CS_FAILED;
        }
    }
    return c->dcomp = SB_CS_OK;
}

int sb_compat_timer_us(void)
{
    LARGE_INTEGER f, a, b;
    int i;
    if (!QueryPerformanceFrequency(&f) || !f.QuadPart) return 0;
    QueryPerformanceCounter(&a);
    for (i = 0; i < 8; i++) Sleep(1);
    QueryPerformanceCounter(&b);
    return (int)(((b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart) / 8);
}

/* ------------------------------------------------------------------ Adressraum */
static unsigned long long ov(unsigned long long b, unsigned long long s, unsigned long long lo, unsigned long long hi)
{
    unsigned long long a = b > lo ? b : lo, e = b + s < hi ? b + s : hi;
    return e > a ? e - a : 0;
}

void sb_compat_va_eval(sb_compat_t *c, const unsigned long long *base, const unsigned long long *size, int n,
                       unsigned long long max_addr)
{
    unsigned long long lo = 0, big = 0, m80 = 0, mf0 = 0;
    int i;
    for (i = 0; i < n; i++) {
        unsigned long long l = ov(base[i], size[i], 0x10000ull, 0x10000000ull);
        lo += l;
        if (l > big) big = l;
        m80 += ov(base[i], size[i], 0x80000000ull, 0x90000000ull);
        mf0 += ov(base[i], size[i], 0xF0000000ull, 0xFFFF0000ull);
    }
    c->va = 1;
    c->va_max_mb = (unsigned)((max_addr + 1ull) >> 20);
    c->va_lo_free_mb = (unsigned)(lo >> 20);
    c->va_lo_big_mb = (unsigned)(big >> 20);
    c->va_80_free_mb = (unsigned)(m80 >> 20);
    c->va_f0_free_mb = (unsigned)(mf0 >> 20);
}

void sb_compat_vaprobe(sb_compat_t *c)
{
    static unsigned long long b[4096], s[4096];
    SYSTEM_INFO si;
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t p, top;
    int n = 0;
    GetSystemInfo(&si);
    p = (uintptr_t)si.lpMinimumApplicationAddress;
    top = (uintptr_t)si.lpMaximumApplicationAddress;
    while (p < top && n < 4096 && VirtualQuery((void *)p, &mbi, sizeof mbi) == sizeof mbi) {
        uintptr_t next = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if (mbi.State == MEM_FREE) {
            b[n] = (unsigned long long)(uintptr_t)mbi.BaseAddress;
            s[n] = (unsigned long long)mbi.RegionSize;
            n++;
        }
        if (next <= p) break;
        p = next;
    }
    sb_compat_va_eval(c, b, s, n, (unsigned long long)top);
    { /* Probe-Reservierung (nur reservieren, sofort freigeben) - entscheidet wie loc_mem_slot_search per Versuch */
        static const uintptr_t at[2] = {0x88000000u, 0xF8000000u};
        int i;
        for (i = 0; i < 2; i++) {
            int r = 0;
            if (at[i] + (16u << 20) - 1u <= top) {
                void *v = VirtualAlloc((void *)at[i], 16u << 20, MEM_RESERVE, PAGE_NOACCESS);
                r = v ? 1 : 2;
                if (v) VirtualFree(v, 0, MEM_RELEASE);
            }
            if (i == 0) c->va_80_try = r;
            else c->va_f0_try = r;
        }
    }
}

/* ------------------------------------------------------------------ Ausgabe */
int sb_compat_token(const sb_compat_t *c, char *out, size_t cap)
{
    char mm[12] = "";
    size_t i;
    if (!cap) return 0;
    if (!c->wine) {
        strcpy_s(out, cap, "win");
        return 3;
    }
    if (c->proton) {
        _snprintf_s(out, cap, _TRUNCATE, "%s%s%s", c->umu ? "umu-" : "", c->ge ? "protonge" : "proton", c->proton_ver);
    } else {
        mm_at(c->wine_ver, mm, sizeof mm);
        _snprintf_s(out, cap, _TRUNCATE, "wine%s", mm);
    }
    if (strlen(out) > 20) out[20] = 0;
    for (i = 0; out[i]; i++) out[i] = (char)tolower((unsigned char)out[i]);
    return (int)strlen(out);
}

static void flags_txt(unsigned f, char *o, size_t cap)
{
    static const struct { unsigned b; const char *n; } k[] = {
        {SB_CF_WINED3D, "use_wined3d"}, {SB_CF_NOESYNC, "no_esync"}, {SB_CF_NOFSYNC, "no_fsync"},
        {SB_CF_WAYLAND, "wayland"},     {SB_CF_LOG, "proton_log"},   {SB_CF_OVR_D3D, "override_d3d"},
        {SB_CF_OVR_DCOMP, "override_d3dcompiler"}};
    size_t i;
    o[0] = 0;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        if (f & k[i].b) {
            if (o[0]) strcat_s(o, cap, ",");
            strcat_s(o, cap, k[i].n);
        }
    }
    if (!o[0]) strcpy_s(o, cap, "-");
}

static void va_txt(const sb_compat_t *c, char *o, size_t cap)
{
    if (!c->va) {
        strcpy_s(o, cap, "-");
        return;
    }
    static const char *const tr[3] = {"", "+try", "-try"};
    _snprintf_s(o, cap, _TRUNCATE, "max%u/lo%u(big%u)/m80_%u%s/mf0_%u%s", c->va_max_mb, c->va_lo_free_mb, c->va_lo_big_mb,
                c->va_80_free_mb, tr[c->va_80_try >= 0 && c->va_80_try <= 2 ? c->va_80_try : 0], c->va_f0_free_mb,
                tr[c->va_f0_try >= 0 && c->va_f0_try <= 2 ? c->va_f0_try : 0]);
}

int sb_compat_line(const sb_compat_t *c, char *out, size_t cap)
{
    char tok[24], fl[160], va[96];
    size_t u;
    sb_compat_token(c, tok, sizeof tok);
    va_txt(c, va, sizeof va);
    if (!c->wine) {
        _snprintf_s(out, cap, _TRUNCATE, "env=windows wine=0 token=%s", tok);
    } else {
        flags_txt(c->flags, fl, sizeof fl);
        _snprintf_s(out, cap, _TRUNCATE,
                    "env=%s wine=%s%s host=%s/%s proton=%s%s%s steam=%d umu=%d slr=%d deck=%d flags=%s token=%s",
                    c->proton ? "proton" : "wine", c->wine_ver[0] ? c->wine_ver : "?", c->staging ? "(staging)" : "",
                    c->host_sys[0] ? c->host_sys : "?", c->host_rel[0] ? c->host_rel : "?",
                    c->proton ? (c->ge ? "ge-" : "") : "-", c->proton ? (c->proton_ver[0] ? c->proton_ver : "?") : "",
                    "", c->steam, c->umu, c->slr, c->deck, fl, tok);
    }
    u = strlen(out);
    if (u < cap) _snprintf_s(out + u, cap - u, _TRUNCATE, " va_mb=%s", va);
    return (int)strlen(out);
}

int sb_compat_gfx_line(const sb_compat_t *c, char *out, size_t cap)
{
    char va[96];
    va_txt(c, va, sizeof va);
    _snprintf_s(out, cap, _TRUNCATE,
                "renderer=%s dxvk=%d%s%s d3d11=%s dxgi=%s d3dcompiler_47=%s(%s hr=0x%08X) gpu=0x%04X family=%s fl=0x%X "
                "timer_us=%d va_mb=%s",
                sb_compat_renderer_name(c->renderer), c->dxvk, c->dxvk_ver[0] ? " dxvk_file=" : "", c->dxvk_ver,
                sb_compat_mod_name(c->d3d11_mod), sb_compat_mod_name(c->dxgi_mod), sb_compat_mod_name(c->dcomp_mod),
                sb_compat_dcomp_name(c->dcomp), c->dcomp_hr, c->gpu_vendor & 0xFFFFu, sb_compat_gpu_name(c->gpu_fam),
                c->fl, c->timer_us, va);
    return (int)strlen(out);
}

int sb_compat_section(const sb_compat_t *c, char *out, size_t cap)
{
    char tok[24], fl[160], env[200];
    size_t u;
    sb_compat_token(c, tok, sizeof tok);
    if (!c->wine) {
        strcpy_s(env, sizeof env, "Windows");
    } else {
        _snprintf_s(env, sizeof env, _TRUNCATE, "%s%s%s %s (Wine %s%s)%s%s%s", c->umu ? "umu, " : "",
                    c->proton ? (c->ge ? "GE-Proton" : "Proton") : "Wine",
                    "", c->proton ? (c->proton_ver[0] ? c->proton_ver : "version unknown") : (c->wine_ver[0] ? c->wine_ver : "?"),
                    c->wine_ver[0] ? c->wine_ver : "?", c->staging ? ", staging" : "", c->steam ? ", Steam" : ", without Steam",
                    c->slr ? ", Steam Linux Runtime" : "", c->deck ? ", Steam Deck" : "");
    }
    flags_txt(c->flags, fl, sizeof fl);
    _snprintf_s(out, cap, _TRUNCATE, "[compat]\r\nenvironment: %s\r\ntoken: %s\r\n", env, tok);
    u = strlen(out);
    if (c->wine && u < cap) {
        _snprintf_s(out + u, cap - u, _TRUNCATE, "host: %s %s\r\nwine flags: %s\r\n", c->host_sys[0] ? c->host_sys : "?",
                    c->host_rel[0] ? c->host_rel : "?", fl);
        u = strlen(out);
    }
    if (c->gfx && u < cap) {
        _snprintf_s(out + u, cap - u, _TRUNCATE,
                    "renderer: %s%s%s (d3d11.dll %s, dxgi.dll %s)\r\ngpu family: %s (vendor 0x%04X), feature level 0x%X\r\n",
                    sb_compat_renderer_name(c->renderer), c->dxvk_ver[0] ? " file version " : "", c->dxvk_ver,
                    sb_compat_mod_name(c->d3d11_mod), sb_compat_mod_name(c->dxgi_mod), sb_compat_gpu_name(c->gpu_fam),
                    c->gpu_vendor & 0xFFFFu, c->fl);
        u = strlen(out);
    }
    if (c->dcomp != SB_CS_UNTESTED && u < cap) {
        _snprintf_s(out + u, cap - u, _TRUNCATE, "shader compiler: d3dcompiler_47 %s, %s (hr 0x%08X)\r\n",
                    sb_compat_mod_name(c->dcomp_mod), sb_compat_dcomp_name(c->dcomp), c->dcomp_hr);
        u = strlen(out);
    }
    if (c->timer_us && u < cap) {
        _snprintf_s(out + u, cap - u, _TRUNCATE, "timer: Sleep(1) = %d.%02d ms\r\n", c->timer_us / 1000,
                    (c->timer_us % 1000) / 10);
        u = strlen(out);
    }
    if (c->va && u < cap) {
        _snprintf_s(out + u, cap - u, _TRUNCATE,
                    "address space: max %u MB, free below 256 MB %u MB (largest %u MB), free 0x80000000+256 MB %u MB, "
                    "free 0xF0000000+ %u MB; test reservation 0x88000000 %s, 0xF8000000 %s\r\n",
                    c->va_max_mb, c->va_lo_free_mb, c->va_lo_big_mb, c->va_80_free_mb, c->va_f0_free_mb,
                    c->va_80_try == 1 ? "ok" : c->va_80_try == 2 ? "failed" : "-",
                    c->va_f0_try == 1 ? "ok" : c->va_f0_try == 2 ? "failed" : "-");
    }
    return (int)strlen(out);
}
