/* sbc_bridge_selftest.c - W706 SBC-BRIDGE: packet format of the Linux/Wine controller bridge.
 *
 * Checks the pure parts of input_sbc_usb.c (no network, no device, buffers only):
 *   1. sbc_bridge_build  - "SBC1" + type + payload, length limits
 *   2. sbc_bridge_parse  - magic, types I/W/N, lengths, foreign datagrams, synthetic fuzz
 *   3. sbc_bridge_target_parse - STEELBOUND_SBC_BRIDGE values, loopback only
 *   4. sbc_bridge_diag   - Windows without the variable: "bridge=off", nothing opened
 * Exit 0 = all PASS. ASCII output only.
 */
#include "input_sbc_usb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static int g_pass, g_fail;

static void check(int ok, const char *what)
{
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        printf("FAIL %s\n", what);
    }
}

static int mk(uint8_t *p, const char *magic, char type, const uint8_t *data, int len)
{
    memcpy(p, magic, 4);
    p[4] = (uint8_t)type;
    if (len > 0) {
        memcpy(p + 5, data, (size_t)len);
    }
    return 5 + len;
}

static void test_build(void)
{
    uint8_t pkt[64], out[SBC_USB_OUT_LEN];
    int i, n;
    for (i = 0; i < SBC_USB_OUT_LEN; i++) {
        out[i] = (uint8_t)(0xA0 + i);
    }
    n = sbc_bridge_build('H', NULL, 0, pkt, sizeof pkt);
    check(n == 5 && memcmp(pkt, "SBC1H", 5) == 0, "build H = \"SBC1H\" (5 bytes)");
    n = sbc_bridge_build('O', out, SBC_USB_OUT_LEN, pkt, sizeof pkt);
    check(n == 5 + SBC_USB_OUT_LEN && memcmp(pkt, "SBC1O", 5) == 0 &&
              memcmp(pkt + 5, out, SBC_USB_OUT_LEN) == 0,
          "build O + 22-byte LED report unchanged");
    check(sbc_bridge_build('O', out, SBC_USB_RAW_MAX + 1, pkt, sizeof pkt) == SBC_ERR_ARG,
          "build: payload > 32 refused");
    check(sbc_bridge_build('O', out, SBC_USB_OUT_LEN, pkt, 5 + SBC_USB_OUT_LEN - 1) == SBC_ERR_ARG,
          "build: buffer too small refused");
    check(sbc_bridge_build('O', NULL, 4, pkt, sizeof pkt) == SBC_ERR_ARG, "build: NULL data with length refused");
    check(sbc_bridge_build('H', NULL, 0, NULL, 64) == SBC_ERR_ARG, "build: NULL packet refused");
    printf("PASS-BLOCK build (%d/%d)\n", g_pass, g_pass + g_fail);
}

static void test_parse(void)
{
    uint8_t pkt[128], rep[SBC_USB_RAW_MAX + 8], last[SBC_USB_RAW_MAX], ref[SBC_USB_RAW_MAX];
    unsigned last_len = 99;
    int i, n, rc, len;
    int p0 = g_pass, f0 = g_fail;

    for (i = 0; i < (int)sizeof rep; i++) {
        rep[i] = (uint8_t)(i + 1);
    }
    rep[0] = 0x00;
    rep[1] = SBC_USB_IN_LEN; /* header ID + length like a real IN report */

    /* 'I' with a full 26-byte report */
    memset(last, 0xEE, sizeof last);
    n = mk(pkt, "SBC1", 'I', rep, SBC_USB_IN_LEN);
    rc = sbc_bridge_parse(pkt, n, last, &last_len);
    check(rc == SBC_OK && last_len == SBC_USB_IN_LEN && memcmp(last, rep, SBC_USB_IN_LEN) == 0,
          "parse I 26 bytes -> OK, copied");
    for (i = SBC_USB_IN_LEN; i < SBC_USB_RAW_MAX; i++) {
        if (last[i] != 0) {
            break;
        }
    }
    check(i == SBC_USB_RAW_MAX, "parse I: rest of last zeroed");

    /* length limits of 'I' */
    n = mk(pkt, "SBC1", 'I', rep, SBC_USB_RAW_MAX);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_OK && last_len == SBC_USB_RAW_MAX,
          "parse I 32 bytes (maximum) -> OK");
    n = mk(pkt, "SBC1", 'I', rep, 2);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_OK && last_len == 2,
          "parse I 2 bytes (header only) -> OK");

    memcpy(ref, last, sizeof ref);
    len = (int)last_len;
    n = mk(pkt, "SBC1", 'I', rep, SBC_USB_RAW_MAX + 1);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse I 33 bytes -> ignored");
    n = mk(pkt, "SBC1", 'I', rep, 1);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse I 1 byte -> ignored");
    n = mk(pkt, "SBC1", 'I', rep, 0);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse I 0 bytes -> ignored");
    check(memcmp(last, ref, sizeof ref) == 0 && (int)last_len == len, "ignored datagrams leave last unchanged");

    /* 'W' and 'N' (exactly 5 bytes) */
    n = mk(pkt, "SBC1", 'W', NULL, 0);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_BRIDGE_PKT_WAIT, "parse W -> WAIT");
    n = mk(pkt, "SBC1", 'N', NULL, 0);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_NODEVICE, "parse N -> NODEVICE");
    n = mk(pkt, "SBC1", 'W', rep, 3);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse W with payload -> ignored");
    n = mk(pkt, "SBC1", 'N', rep, 1);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse N with payload -> ignored");

    /* foreign datagrams */
    n = mk(pkt, "SBC2", 'I', rep, SBC_USB_IN_LEN);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse wrong magic SBC2 -> ignored");
    n = mk(pkt, "sbc1", 'N', NULL, 0);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse lower-case magic -> ignored");
    n = mk(pkt, "SBC1", 'H', NULL, 0);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse own H (echo) -> ignored");
    n = mk(pkt, "SBC1", 'O', rep, SBC_USB_OUT_LEN);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse own O (echo) -> ignored");
    n = mk(pkt, "SBC1", 'X', rep, 4);
    check(sbc_bridge_parse(pkt, n, last, &last_len) == SBC_ERR_TIMEOUT, "parse unknown type X -> ignored");
    mk(pkt, "SBC1", 'N', NULL, 0);
    for (i = -1; i < 5; i++) {
        if (sbc_bridge_parse(pkt, i, last, &last_len) != SBC_ERR_TIMEOUT) {
            break;
        }
    }
    check(i == 5, "parse short datagrams (n = -1..4) -> ignored");
    check(sbc_bridge_parse(NULL, 5, last, &last_len) == SBC_ERR_TIMEOUT, "parse NULL packet -> ignored");
    check(sbc_bridge_parse(pkt, 5, NULL, &last_len) == SBC_ERR_TIMEOUT, "parse NULL last -> ignored");
    check(memcmp(last, ref, sizeof ref) == 0 && (int)last_len == len, "last still unchanged after foreign datagrams");

    /* build -> parse round trip of an 'I' report */
    rc = sbc_bridge_build('I', rep, SBC_USB_IN_LEN, pkt, sizeof pkt);
    check(rc > 0 && sbc_bridge_parse(pkt, rc, last, &last_len) == SBC_OK && last_len == SBC_USB_IN_LEN &&
              memcmp(last, rep, SBC_USB_IN_LEN) == 0,
          "round trip build I -> parse I");

    /* synthetic fuzz (fixed LCG seed): random datagrams 0..64 bytes, half with the magic */
    {
        uint32_t s = 0x5BC1u;
        int bad = 0, ok_seen = 0, k;
        for (k = 0; k < 200000; k++) {
            int expect_ok;
            s = s * 1664525u + 1013904223u;
            n = (int)((s >> 8) % 65u);
            for (i = 0; i < n; i++) {
                s = s * 1664525u + 1013904223u;
                pkt[i] = (uint8_t)(s >> 24);
            }
            if ((k & 1) && n >= 5) {
                memcpy(pkt, "SBC1", 4);
                pkt[4] = "IWNHOX"[(s >> 4) % 6u];
            }
            memset(last, 0xEE, sizeof last);
            last_len = 999;
            rc = sbc_bridge_parse(pkt, n, last, &last_len);
            expect_ok = n >= 7 && n <= 5 + SBC_USB_RAW_MAX && memcmp(pkt, "SBC1I", 5) == 0;
            if (rc == SBC_OK) {
                ok_seen++;
                if (!expect_ok || last_len != (unsigned)(n - 5) || memcmp(last, pkt + 5, last_len) != 0) {
                    bad++;
                }
            } else if (expect_ok) {
                bad++;
            } else if (last_len != 999 || last[0] != 0xEE) {
                bad++; /* a non-OK result must not touch last */
            }
            if (rc != SBC_OK && rc != SBC_BRIDGE_PKT_WAIT && rc != SBC_ERR_NODEVICE && rc != SBC_ERR_TIMEOUT) {
                bad++;
            }
        }
        check(bad == 0 && ok_seen > 0, "fuzz 200000 synthetic datagrams: only valid I accepted, last never overrun");
        printf("  fuzz: %d accepted as I, %d mismatches\n", ok_seen, bad);
    }
    printf("PASS-BLOCK parse (%d/%d)\n", g_pass - p0, g_pass - p0 + g_fail - f0);
}

static void tgt(const char *v, int wine, int want_mode, uint32_t want_ip, unsigned want_port)
{
    char what[160];
    uint32_t ip = 0;
    unsigned port = 0;
    int mode = sbc_bridge_target_parse(v, wine, &ip, &port);
    _snprintf_s(what, sizeof what, _TRUNCATE, "target \"%s\" wine=%d -> mode %d %08X:%u (got %d %08X:%u)",
                v ? v : "(unset)", wine, want_mode, want_ip, want_port, mode, ip, port);
    check(mode == want_mode && ip == want_ip && port == want_port, what);
}

static void test_target(void)
{
    const uint32_t LO = 0x7F000001u;
    const unsigned P = SBC_BRIDGE_PORT;
    int p0 = g_pass, f0 = g_fail;
    tgt(NULL, 0, SBC_BRIDGE_OFF, LO, P);    /* Windows default: unchanged behaviour */
    tgt(NULL, 1, SBC_BRIDGE_AUTO, LO, P);   /* Wine default */
    tgt("0", 1, SBC_BRIDGE_OFF, LO, P);
    tgt("off", 1, SBC_BRIDGE_OFF, LO, P);
    tgt("OFF", 0, SBC_BRIDGE_OFF, LO, P);
    tgt("1", 0, SBC_BRIDGE_FORCED, LO, P);
    tgt("on", 0, SBC_BRIDGE_FORCED, LO, P);
    tgt("47400", 0, SBC_BRIDGE_FORCED, LO, 47400);
    tgt("127.0.0.1:5000", 0, SBC_BRIDGE_FORCED, LO, 5000);
    tgt("127.0.0.2:47321", 1, SBC_BRIDGE_FORCED, 0x7F000002u, 47321);
    /* refused: non-loopback, malformed, out of range (defaults kept, bridge stays off) */
    tgt("192.168.1.5:47321", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("10.0.0.1:47321", 1, SBC_BRIDGE_REFUSED, LO, P);
    tgt("0.0.0.0:47321", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("255.255.255.255:47321", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("383.0.0.1:47321", 0, SBC_BRIDGE_REFUSED, LO, P); /* 383 mod 256 = 127: no wrap */
    tgt("127.256.0.1:5000", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("127.0.0.1:0", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("127.0.0.1:65536", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("127.0.0.1:5000x", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("127.0.0.1", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("65536", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("-1", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("5000x", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("abc", 1, SBC_BRIDGE_REFUSED, LO, P);
    tgt("", 0, SBC_BRIDGE_REFUSED, LO, P);
    tgt("example.org:47321", 0, SBC_BRIDGE_REFUSED, LO, P);
    printf("PASS-BLOCK target (%d/%d)\n", g_pass - p0, g_pass - p0 + g_fail - f0);
}

static void test_diag(void)
{
    char d[256];
    int p0 = g_pass, f0 = g_fail;
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    int wine = nt && GetProcAddress(nt, "wine_get_version") != NULL;
    if (wine) {
        printf("SKIP diag (running under Wine)\n");
        return;
    }
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", NULL);
    sbc_bridge_diag(d, sizeof d);
    check(strcmp(d, "bridge=off") == 0, "diag Windows without variable -> \"bridge=off\"");
    check(!sbc_bridge_active(), "no bridge active without open");
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", "on");
    sbc_bridge_diag(d, sizeof d);
    check(strstr(d, "bridge=on") && strstr(d, "target=127.0.0.1:47321") && strstr(d, "state=not tried yet"),
          "diag forced -> target 127.0.0.1:47321, not tried yet");
    printf("  diag: %s\n", d);
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", "192.168.1.5:47321");
    sbc_bridge_diag(d, sizeof d);
    check(strncmp(d, "bridge=refused", 14) == 0 && strstr(d, "192.168") == NULL,
          "diag refused -> value not echoed");
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", NULL);
    sbc_bridge_diag(d, 8);
    check(strlen(d) < 8, "diag truncates to the buffer");
    printf("PASS-BLOCK diag (%d/%d)\n", g_pass - p0, g_pass - p0 + g_fail - f0);
}

int main(void)
{
    test_build();
    test_parse();
    test_target();
    test_diag();
    printf("sbc_bridge_selftest: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
