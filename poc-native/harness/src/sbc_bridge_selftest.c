/* sbc_bridge_selftest.c - W706 SBC-BRIDGE: packet format of the Linux/Wine controller bridge.
 *
 * Checks the pure parts of input_sbc_usb.c (no network, no device, buffers only):
 *   1. sbc_bridge_build  - "SBC1" + type + payload, length limits
 *   2. sbc_bridge_parse  - magic, types I/W/N, lengths, foreign datagrams, synthetic fuzz
 *   3. sbc_bridge_target_parse - STEELBOUND_SBC_BRIDGE values, loopback only
 *   4. sbc_bridge_diag   - Windows without the variable: "bridge=off", nothing opened
 *   5. loopback (W748)   - real sbc_usb_open/poll_raw against an in-process fake helper on
 *                          127.0.0.1 (no device): open/state, launcher + game at the same time,
 *                          backlog drained to the newest report (slow "Test & calibrate" timer),
 *                          'W' keeps a report, foreign/oversized datagrams ignored, 'N' = unplugged,
 *                          no helper -> NO_ANSWER, helper without controller -> NO_CTRL
 *   --live <port>        - additionally against a running sbc-bridge.py --fake on that port:
 *                          two clients (launcher + game) both get reports, LED report accepted
 * Exit 0 = all PASS. ASCII output only.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>

#include "input_sbc_usb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* ---- 5. loopback against an in-process fake helper (W748) ---- */

typedef struct {
    SOCKET s;
    volatile LONG stop;
    volatile LONG answer;   /* 'W', 'I' or 'N': reply to 'H' */
    volatile LONG hellos;
    CRITICAL_SECTION cs;
    struct sockaddr_in cl[8];
    int ncl;
    uint8_t last[SBC_USB_IN_LEN];
} fake_helper_t;

static fake_helper_t g_fh;

static void fh_report(uint8_t *r, int k)
{
    memset(r, 0, SBC_USB_IN_LEN);
    r[1] = SBC_USB_IN_LEN;
    r[9] = r[11] = 0x80;
    r[2] = (uint8_t)k;
    r[3] = (uint8_t)(k >> 8);
    r[25] = 8;
}

static DWORD WINAPI fh_thread(LPVOID p)
{
    (void)p;
    while (!g_fh.stop) {
        char b[128];
        struct sockaddr_in from;
        int fl = sizeof from, n, i, known = 0;
        n = recvfrom(g_fh.s, b, sizeof b, 0, (struct sockaddr *)&from, &fl);
        if (n == 5 && memcmp(b, "SBC1H", 5) == 0) {
            uint8_t pkt[5 + SBC_USB_IN_LEN];
            int len = 5;
            InterlockedIncrement(&g_fh.hellos);
            EnterCriticalSection(&g_fh.cs);
            for (i = 0; i < g_fh.ncl; i++) {
                known |= g_fh.cl[i].sin_port == from.sin_port;
            }
            if (!known && g_fh.ncl < 8) {
                g_fh.cl[g_fh.ncl++] = from;
            }
            memcpy(pkt, "SBC1", 4);
            pkt[4] = (uint8_t)g_fh.answer;
            if (g_fh.answer == 'I') {
                memcpy(pkt + 5, g_fh.last, SBC_USB_IN_LEN);
                len += SBC_USB_IN_LEN;
            }
            LeaveCriticalSection(&g_fh.cs);
            sendto(g_fh.s, (const char *)pkt, len, 0, (struct sockaddr *)&from, sizeof from);
        }
    }
    return 0;
}

/* Send one raw datagram to client i (all clients if i < 0). */
static void fh_send(int i, const void *pkt, int len)
{
    int k;
    EnterCriticalSection(&g_fh.cs);
    for (k = 0; k < g_fh.ncl; k++) {
        if (i < 0 || i == k) {
            sendto(g_fh.s, (const char *)pkt, len, 0, (struct sockaddr *)&g_fh.cl[k], sizeof g_fh.cl[k]);
        }
    }
    LeaveCriticalSection(&g_fh.cs);
}

static void fh_send_report(int i, int k)
{
    uint8_t pkt[5 + SBC_USB_IN_LEN];
    memcpy(pkt, "SBC1I", 5);
    fh_report(pkt + 5, k);
    EnterCriticalSection(&g_fh.cs);
    memcpy(g_fh.last, pkt + 5, SBC_USB_IN_LEN);
    LeaveCriticalSection(&g_fh.cs);
    fh_send(i, pkt, sizeof pkt);
}

static int report_k(const uint8_t *raw)
{
    return raw[2] | (raw[3] << 8);
}

/* Poll until a report arrives (or ms pass). -> report number, -1 timeout, -2 error */
static int poll_k(sbc_usb_dev_t *d, int ms)
{
    ULONGLONG t0 = GetTickCount64();
    do {
        uint8_t raw[SBC_USB_RAW_MAX];
        unsigned len = 0;
        int rc = sbc_usb_poll_raw(d, raw, &len);
        if (rc == SBC_OK) {
            return len == SBC_USB_IN_LEN ? report_k(raw) : -3;
        }
        if (rc != SBC_ERR_TIMEOUT) {
            return -2;
        }
    } while (GetTickCount64() - t0 < (ULONGLONG)ms);
    return -1;
}

static void test_loopback(void)
{
    int p0 = g_pass, f0 = g_fail, k, got;
    struct sockaddr_in a;
    int al = sizeof a;
    char env[64];
    HANDLE th;
    sbc_usb_dev_t *launcher = NULL, *game = NULL, *probe = NULL;
    DWORD to = 50;

    memset(&g_fh, 0, sizeof g_fh);
    InitializeCriticalSection(&g_fh.cs);
    g_fh.s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (g_fh.s == INVALID_SOCKET || bind(g_fh.s, (struct sockaddr *)&a, sizeof a) != 0 ||
        getsockname(g_fh.s, (struct sockaddr *)&a, &al) != 0) {
        check(0, "loopback: fake helper socket on 127.0.0.1");
        return;
    }
    setsockopt(g_fh.s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
    _snprintf_s(env, sizeof env, _TRUNCATE, "127.0.0.1:%u", (unsigned)ntohs(a.sin_port));
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", env);
    check(sbc_bridge_mode() == SBC_BRIDGE_FORCED, "loopback: mode forced by STEELBOUND_SBC_BRIDGE");
    g_fh.answer = 'W';
    th = CreateThread(NULL, 0, fh_thread, NULL, 0, NULL);

    /* open: launcher ("Test & calibrate") and game at the same time */
    check(sbc_usb_open(&launcher) == SBC_OK && launcher, "loopback: launcher opens (helper answers 'W')");
    check(sbc_bridge_state() == SBC_BST_CONNECTED && sbc_bridge_active(), "loopback: state connected");
    check(sbc_usb_open(&game) == SBC_OK && game, "loopback: game opens alongside");
    check(g_fh.ncl == 2, "loopback: helper sees two clients");
    if (!launcher || !game) {
        goto done;
    }
    check(poll_k(launcher, 150) == -1, "loopback: open and quiet -> timeout (no report yet)");

    fh_send_report(-1, 1);
    check(poll_k(launcher, 500) == 1 && poll_k(game, 500) == 1, "loopback: launcher and game both get report 1");

    /* Backlog: 150 changes arrive while the launcher's 100 ms timer sleeps. One poll must
     * deliver the newest state (old behaviour: the oldest, then one per tick = seconds behind). */
    for (k = 2; k <= 151; k++) {
        fh_send_report(-1, k); /* to both: the game must drain its own queue too */
    }
    Sleep(100);
    got = poll_k(launcher, 300);
    check(got == 151, "loopback: backlog of 150 drained in one poll -> newest report");
    if (got != 151) {
        printf("  got report %d\n", got);
    }
    check(poll_k(launcher, 150) == -1, "loopback: nothing stale left after the drain");

    /* 'W' after a report keeps the report; foreign and oversized datagrams are skipped */
    {
        static const char foreign[] = "XXXX-not-a-bridge-packet";
        uint8_t big[100];
        memset(big, 0, sizeof big);
        memcpy(big, "SBC1I", 5);
        fh_send_report(-1, 200);
        fh_send(0, "SBC1W", 5);
        fh_send(0, foreign, (int)sizeof foreign);
        fh_send(0, big, (int)sizeof big);
        Sleep(50);
        check(poll_k(launcher, 300) == 200, "loopback: 'W', foreign and oversized datagrams do not replace the report");
        check(poll_k(launcher, 150) == -1, "loopback: queue empty afterwards");
    }

    /* game drains its own queue independently (151 reports it never read, then 200) */
    check(poll_k(game, 300) == 200, "loopback: game drained to the newest report too");

    /* 'N' = controller unplugged -> IO (the link searches again) */
    fh_send_report(0, 300);
    fh_send(0, "SBC1N", 5);
    Sleep(50);
    check(poll_k(launcher, 300) == -2, "loopback: report followed by 'N' -> unplugged");
    sbc_usb_close(launcher);
    launcher = NULL;
    check(sbc_bridge_state() == SBC_BST_CLOSED, "loopback: state closed after close");

    g_fh.answer = 'N';
    check(sbc_usb_open(&probe) == SBC_ERR_NODEVICE && !probe, "loopback: helper without controller -> no device");
    check(sbc_bridge_state() == SBC_BST_NO_CTRL, "loopback: state 'helper running, no controller'");
    g_fh.answer = 'I';
    check(sbc_usb_open(&probe) == SBC_OK && probe, "loopback: helper with report -> opens");
    check(probe && poll_k(probe, 100) == -1, "loopback: hello answer consumed by open");
    {
        uint8_t raw[SBC_USB_RAW_MAX];
        unsigned len = 0;
        check(probe && sbc_usb_get_report(probe, raw, &len) == SBC_OK && len == SBC_USB_IN_LEN &&
                  report_k(raw) == 300, "loopback: get_report = state from the hello answer");
    }
    sbc_usb_close(probe);
    probe = NULL;

done:
    sbc_usb_close(launcher);
    sbc_usb_close(game);
    InterlockedExchange(&g_fh.stop, 1);
    WaitForSingleObject(th, 2000);
    CloseHandle(th);
    closesocket(g_fh.s);

    /* no helper at all: nothing listens on that port any more */
    check(sbc_usb_open(&probe) == SBC_ERR_NODEVICE && !probe, "loopback: no helper -> no device");
    check(sbc_bridge_state() == SBC_BST_NO_ANSWER, "loopback: state 'no answer'");
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", NULL);
    DeleteCriticalSection(&g_fh.cs);
    printf("PASS-BLOCK loopback (%d/%d)\n", g_pass - p0, g_pass - p0 + g_fail - f0);
}

/* ---- --live <port>: against a running sbc-bridge.py --fake ---- */
static void test_live(unsigned port)
{
    int p0 = g_pass, f0 = g_fail, nl = 0, ng = 0, same = 0;
    char env[64];
    sbc_usb_dev_t *launcher = NULL, *game = NULL;
    ULONGLONG t0;
    _snprintf_s(env, sizeof env, _TRUNCATE, "127.0.0.1:%u", port);
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", env);
    check(sbc_usb_open(&launcher) == SBC_OK, "live: launcher connects to sbc-bridge.py");
    check(sbc_usb_open(&game) == SBC_OK, "live: game connects alongside");
    if (launcher && game) {
        sbc_leds_t led;
        t0 = GetTickCount64();
        while (GetTickCount64() - t0 < 3000) { /* the fake controller changes every 0.5 s */
            uint8_t a[SBC_USB_RAW_MAX], b[SBC_USB_RAW_MAX];
            unsigned la = 0, lb = 0;
            int ra = sbc_usb_poll_raw(launcher, a, &la);
            int rb = sbc_usb_poll_raw(game, b, &lb);
            nl += ra == SBC_OK;
            ng += rb == SBC_OK;
            same += ra == SBC_OK && rb == SBC_OK && la == lb && memcmp(a, b, la) == 0;
            check(ra == SBC_OK || ra == SBC_ERR_TIMEOUT, "live: launcher poll ok");
            check(rb == SBC_OK || rb == SBC_ERR_TIMEOUT, "live: game poll ok");
        }
        printf("  live: launcher %d reports, game %d reports, %d identical pairs\n", nl, ng, same);
        check(nl >= 4 && ng >= 4, "live: launcher and game both keep receiving (> 1 s, hello keepalive)");
        memset(&led, 0, sizeof led);
        led.level[SBC_LED_EJECT] = 0xF;
        check(sbc_usb_set_leds(game, &led) == SBC_OK, "live: LED report sent by the game");
    }
    sbc_usb_close(launcher);
    sbc_usb_close(game);
    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", NULL);
    printf("PASS-BLOCK live (%d/%d)\n", g_pass - p0, g_pass - p0 + g_fail - f0);
}

int main(int argc, char **argv)
{
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    test_build();
    test_parse();
    test_target();
    test_diag();
    test_loopback();
    if (argc == 3 && strcmp(argv[1], "--live") == 0) {
        test_live((unsigned)atoi(argv[2]));
    }
    printf("sbc_bridge_selftest: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
