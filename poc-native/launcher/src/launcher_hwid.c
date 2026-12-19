/* launcher_hwid.c - W826 HW-BIND (K41): PC-Hash mit Domaenentrennung (s. launcher_hwid.h, PROTOKOLL.md W826, SECURITY.md Abschnitt 79).
 *
 * Rohwerte (MachineGuid, SMBIOS-UUID) leben nur kurz auf dem Stapel und werden nach der Ableitung geloescht; sie
 * werden nie ausgegeben, geloggt oder gespeichert. Ausgabe nur der Hash (und im Entwickler-CLI die Quellen-Maske).
 * Quelltext ASCII. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_hwid.h"
#include "launcher_account.h" /* lacc_hmac, lacc_hex */
#include "sb_sha256.h"

#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif

/* steelnet-eigene Ableitungskonstante (Domaenentrennung): ohne genau diese Zeichenkette ergibt derselbe Rechner
 * einen anderen Wert - der Hash taugt fuer keinen anderen Dienst als Kennung. */
static const char kDomain[] = "steelnet-pc-bind-v1|Steelbound";

static int hexd(char c)
{
    if (c >= '0' && c <= '9') return 1;
    if (c >= 'a' && c <= 'f') return 1;
    if (c >= 'A' && c <= 'F') return 1;
    return 0;
}

int lhw_norm_guid(const char *in, char out[37])
{
    const char *p, *e;
    size_t n, i;
    out[0] = '\0';
    if (!in) return 0;
    p = in;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    e = p + strlen(p);
    while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
    if (e - p == 38 && p[0] == '{' && e[-1] == '}') {
        p++;
        e--;
    }
    n = (size_t)(e - p);
    if (n != 36) return 0;
    for (i = 0; i < 36; i++) { /* erst pruefen, dann schreiben: bei Ablehnung bleibt out leer */
        char c = p[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return 0;
        } else if (!hexd(c)) {
            return 0;
        }
    }
    {   /* lauter Nullen = kein Merkmal */
        int nz = 0;
        for (i = 0; i < 36; i++) nz |= p[i] != '0' && p[i] != '-';
        if (!nz) return 0;
    }
    for (i = 0; i < 36; i++) out[i] = (p[i] >= 'A' && p[i] <= 'F') ? (char)(p[i] - 'A' + 'a') : p[i];
    out[36] = '\0';
    return 1;
}

int lhw_uuid_plausible(const uint8_t u[16])
{
    /* bekannter Platzhalter vieler Boards (03000200-0400-0500-0006-000700080009), roh in beiden Byte-Reihenfolgen */
    static const uint8_t ph1[16] = {0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05,
                                    0x00, 0x06, 0x00, 0x07, 0x00, 0x08, 0x00, 0x09};
    static const uint8_t ph2[16] = {0x03, 0x00, 0x02, 0x00, 0x04, 0x00, 0x05, 0x00,
                                    0x00, 0x06, 0x00, 0x07, 0x00, 0x08, 0x00, 0x09};
    int i, same = 1;
    for (i = 1; i < 16; i++) same &= u[i] == u[0];
    if (same) return 0; /* 00..00, FF..FF, ... */
    if (memcmp(u, ph1, 16) == 0 || memcmp(u, ph2, 16) == 0) return 0;
    return 1;
}

int lhw_smbios_uuid(const uint8_t *raw, size_t n, uint8_t uuid[16])
{
    size_t off, end, len;
    uint32_t tl;
    if (!raw || n < 8) return 0;
    tl = (uint32_t)raw[4] | ((uint32_t)raw[5] << 8) | ((uint32_t)raw[6] << 16) | ((uint32_t)raw[7] << 24);
    if (raw[1] < 2 || (raw[1] == 2 && raw[2] < 1)) return 0; /* UUID-Feld gibt es ab SMBIOS 2.1 */
    end = 8 + (size_t)tl;
    if (tl > n - 8) end = n; /* Laengenfeld groesser als der Puffer: nur bis zum Ende lesen */
    off = 8;
    while (off + 4 <= end) {
        uint8_t type = raw[off];
        len = raw[off + 1];
        if (len < 4 || off + len > end) return 0;
        if (type == 1 && len >= 0x19) {
            memcpy(uuid, raw + off + 8, 16);
            if (lhw_uuid_plausible(uuid)) return 1;
            memset(uuid, 0, 16);
            return 0;
        }
        if (type == 127) return 0; /* Tabellenende */
        /* Zeichenkettenbereich: endet mit zwei NUL */
        off += len;
        while (off + 1 < end && !(raw[off] == 0 && raw[off + 1] == 0)) off++;
        if (off + 1 >= end) return 0;
        off += 2;
    }
    return 0;
}

int lhw_derive(const char *guid, const uint8_t *uuid, char out[65])
{
    uint8_t key[32], d[32];
    char msg[128], uh[33];
    int n;
    out[0] = '\0';
    if ((!guid || !guid[0]) && !uuid) return 0;
    if (uuid) lacc_hex(uuid, 16, uh);
    else strcpy_s(uh, sizeof uh, "-");
    n = _snprintf_s(msg, sizeof msg, _TRUNCATE, "v1|mg=%s|su=%s", guid && guid[0] ? guid : "-", uh);
    if (n <= 0) return 0;
    sb_sha256(kDomain, sizeof kDomain - 1, key);
    lacc_hmac(key, sizeof key, msg, (size_t)n, d);
    lacc_hex(d, 32, out);
    SecureZeroMemory(msg, sizeof msg);
    SecureZeroMemory(uh, sizeof uh);
    SecureZeroMemory(d, sizeof d);
    SecureZeroMemory(key, sizeof key);
    return 1;
}

/* MachineGuid aus der 64-Bit-Sicht (der Launcher ist 32 Bit; in der WOW64-Sicht fehlt der Wert). */
static int read_machine_guid(char out[37])
{
    HKEY k;
    char buf[80];
    DWORD type = 0, cb = sizeof buf - 1;
    LONG r;
    int ok = 0;
    out[0] = '\0';
    r = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY,
                      &k);
    if (r != ERROR_SUCCESS) return 0;
    memset(buf, 0, sizeof buf);
    r = RegQueryValueExA(k, "MachineGuid", NULL, &type, (LPBYTE)buf, &cb);
    RegCloseKey(k);
    if (r == ERROR_SUCCESS && type == REG_SZ && cb < sizeof buf) {
        buf[cb] = '\0';
        ok = lhw_norm_guid(buf, out);
    }
    SecureZeroMemory(buf, sizeof buf);
    return ok;
}

typedef UINT(WINAPI *gsft_fn)(DWORD, DWORD, PVOID, DWORD);

static int read_smbios_uuid(uint8_t uuid[16])
{
    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    gsft_fn gsft = k32 ? (gsft_fn)(void *)GetProcAddress(k32, "GetSystemFirmwareTable") : NULL;
    UINT need;
    uint8_t *buf;
    int ok = 0;
    if (!gsft) return 0;
    need = gsft('RSMB', 0, NULL, 0);
    if (need < 8 || need > (1u << 20)) return 0;
    buf = (uint8_t *)calloc(1, need);
    if (!buf) return 0;
    if (gsft('RSMB', 0, buf, need) == need) ok = lhw_smbios_uuid(buf, need, uuid);
    SecureZeroMemory(buf, need);
    free(buf);
    return ok;
}

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static char g_hash[65];
static int g_src, g_ok;

static BOOL CALLBACK compute_once(PINIT_ONCE o, PVOID p, PVOID *ctx)
{
    char guid[37] = "";
    uint8_t uuid[16];
    int hg, hu;
    (void)o;
    (void)p;
    (void)ctx;
#ifdef SB_TEST_HOOKS
    {   /* Entwickler-Builds: zweiter "PC" fuer Ende-zu-Ende-Tests gegen den lokalen devserver */
        char seed[64];
        DWORD gl = GetEnvironmentVariableA("SB_TEST_PC_SEED", seed, sizeof seed);
        if (gl > 0 && gl < sizeof seed) {
            char g2[37];
            _snprintf_s(g2, sizeof g2, _TRUNCATE, "%08x-0000-4000-8000-000000000000", (unsigned)strtoul(seed, NULL, 10));
            g_ok = lhw_derive(g2, NULL, g_hash);
            g_src = LHW_SRC_TEST;
            return TRUE;
        }
    }
#endif
    hg = read_machine_guid(guid);
    hu = read_smbios_uuid(uuid);
    g_ok = lhw_derive(hg ? guid : "", hu ? uuid : NULL, g_hash);
    g_src = (hg ? LHW_SRC_GUID : 0) | (hu ? LHW_SRC_SMBIOS : 0);
    SecureZeroMemory(guid, sizeof guid);
    SecureZeroMemory(uuid, sizeof uuid);
    return TRUE;
}

int lhw_pc_hash(char out[65], int *src)
{
    InitOnceExecuteOnce(&g_once, compute_once, NULL, NULL);
    if (src) *src = g_src;
    if (!g_ok) {
        out[0] = '\0';
        return 0;
    }
    memcpy(out, g_hash, 65);
    return 1;
}

int lhw_ref_from_hash(const char *hw, char out[20])
{
    static const char kRef[] = "steelnet-pc-ref-v1|Steelbound";
    uint8_t key[32], d[32];
    char hex[17];
    int i, o = 0;
    strcpy_s(out, 20, "-");
    if (!hw || strlen(hw) != 64) return 0;
    for (i = 0; i < 64; i++) {
        if (!((hw[i] >= '0' && hw[i] <= '9') || (hw[i] >= 'a' && hw[i] <= 'f'))) return 0;
    }
    sb_sha256(kRef, sizeof kRef - 1, key);
    lacc_hmac(key, sizeof key, hw, 64, d);
    lacc_hex(d, 8, hex);
    for (i = 0; i < 16; i++) {
        if (i && i % 4 == 0) out[o++] = '-';
        out[o++] = (hex[i] >= 'a' && hex[i] <= 'f') ? (char)(hex[i] - 'a' + 'A') : hex[i];
    }
    out[o] = '\0';
    SecureZeroMemory(d, sizeof d);
    return 1;
}

void lhw_fill_ref(const char *tmpl, const char *ref, char *out, size_t cap)
{
    const char *q;
    if (!out || !cap) return;
    if (!tmpl) tmpl = "";
    if (!ref) ref = "-";
    q = strstr(tmpl, "{ref}");
    if (q) _snprintf_s(out, cap, _TRUNCATE, "%.*s%s%s", (int)(q - tmpl), tmpl, ref, q + 5);
    else _snprintf_s(out, cap, _TRUNCATE, "%s (%s)", tmpl, ref);
}

int lhw_pc_ref(char out[20])
{
    char hw[65];
    int ok = lhw_pc_hash(hw, NULL) && lhw_ref_from_hash(hw, out);
    if (!ok) strcpy_s(out, 20, "-");
    SecureZeroMemory(hw, sizeof hw);
    return ok;
}
