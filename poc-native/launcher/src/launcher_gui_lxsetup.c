/* launcher_gui_lxsetup.c - W755 LINUX-SETUP: Einrichtungsassistent fuer den Original-Controller unter Linux.
 *
 * Nutzer 6.12.: "so weit helfen wie moeglich und auf die Doku verweisen, im Controller-Bereich". Der Knopf "Linux
 * setup" der Geraete-Karte (nur unter Wine/Proton, W748) oeffnet diesen Dialog statt direkt der HTML-Anleitung.
 * Unter Windows bleibt alles wie bisher (Knopf "Setup guide" -> Zadig-Anleitung).
 *
 * 1. Pruefen (Ampel je Zeile, nur lesen): Laufzeit (reines Wine / Proton im Steam-Laufzeit-Container, W713-
 *    Erkennung sb_compat + /run/host), mitgelieferte Bridge (linux/sbc-bridge.py, Groesse + SHA-256 gegen die beim
 *    Bau eingebettete Fassung, lx_bundle.h), Python 3, libusb-1.0, udev-Regel + Zugriff ohne root, Controller am USB
 *    (sysfs; als Eingabegeraet/xpad gebunden laut /proc/bus/input/devices), Bridge laeuft (UDP-Hallo wie der Spielclient). Unix-Pfade werden ueber Wines
 *    wine_get_dos_file_name abgebildet (Z: oder \\?\unix\); im Container liegt das Host-System unter /run/host.
 * 2. Bridge starten (nur reines Wine): CreateProcessW auf das ELF-Programm /usr/bin/python3 - Wine startet es per
 *    fork/exec als Linux-Prozess (W755-Beleg unter Wine 9), Argumente als Liste (Windows-Quoting, keine Shell),
 *    "-I" (isoliert: keine PYTHON*-Variablen, kein Skriptordner im Suchpfad), fester Pfad der mitgelieferten Datei,
 *    "--idle-exit". Vorher Hash-Pruefung und "laeuft schon?". Option "Start the SBC bridge with Steelbound"
 *    (launcher_ui.cfg lx_bridge_start, Standard aus, Zustimmung im Dialog).
 * 3. udev-Regel (nur reines Wine mit pkexec): pkexec /bin/sh -c <feste Zeile> - root schreibt die beim Bau
 *    eingebettete Regelzeile (nie eine vom Nutzer beschreibbare Datei), laedt die Regeln neu und stoesst nur Geraete
 *    des Herstellers 0a7b an. Das Passwort gibt der Nutzer im Systemdialog ein. Sonst: Befehl in die Zwischenablage.
 * 4. Steam/Proton: kein Start aus dem Container (Bericht W755), sondern die Steam-Startoption in die Zwischenablage.
 * Jede Zeile hat "?" -> passender Abschnitt "Setup assistant in the launcher" im README.
 *
 * Test/Shot (g_o.shot != 0, Selbsttest): nie ein Fenster, nie ein Prozess, nie die Zwischenablage, nie ein Browser -
 * Befehle/URLs werden nur gemerkt (g_lxs_last_exec, g_lxs_last_url). Das Dateisystem laesst sich auf einen Ordner
 * umlenken (g_lxs_sim_root), Laufzeit und Bridge-Zustand vortaeuschen. Kein Log mit Pfaden. ASCII only. */
#include "launcher_gui_int.h"
#include "launcher_start.h" /* lst_under_wine */
#include "sb_compat.h"
#include "sb_sha256.h"
#include "lx_bundle.h"
#include <ctype.h>

#define LXW_PAD 24
#define LXW_W 720
#define LXW_LBL_W 150
#define LXW_BTN_H 28
#define LXW_HELP 26
#define LXW_FOOT_BTN_H 32

#define LXS_RULE_FILE "/etc/udev/rules.d/60-steel-battalion-controller.rules"
/* Fester Ablauf als root (pkexec). Keine Eingabe des Nutzers, keine Datei aus dem Nutzerordner. */
#define LXS_UDEV_SCRIPT "printf '%s\\n' '" LX_UDEV_RULE "' > " LXS_RULE_FILE \
                        " && udevadm control --reload-rules && udevadm trigger --subsystem-match=usb " \
                        "--attr-match=idVendor=0a7b"

/* ------------------------------------------------------------------ */
/* Test-Haken                                                           */
/* ------------------------------------------------------------------ */
const wchar_t *g_lxs_sim_root;     /* Ordner, der "/" vertritt (NULL = echte Wine-Abbildung) */
int g_lxs_sim_proton = -1;         /* -1 echte Erkennung, 0 reines Wine, 1 Proton/Container */
const wchar_t *g_lxs_sim_bridge;   /* DOS-Pfad der Bridge-Datei (NULL = linux\sbc-bridge.py neben der Exe) */
const char *g_lxs_sim_bridge_unix; /* Unix-Pfad dazu */
const char *g_lxs_expect_sha;      /* erwarteter Hash (NULL = eingebauter) */
long g_lxs_expect_size = -1;       /* erwartete Groesse (-1 = eingebaute) */
int g_lxs_sim_br_rc = 99;          /* 99 = echt pruefen, sonst SBC_OK/Fehler */
int g_lxs_sim_br_state;            /* SBC_BST_* zu g_lxs_sim_br_rc */
char g_lxs_last_exec[2400];        /* Test/Shot: letzter Befehl (nie gestartet) */
int g_lxs_exec_count;
char g_lxs_last_url[300];
int g_lx_autostart;                /* launcher_ui.cfg lx_bridge_start */
char g_lxs_dlg_text[1600];         /* Test: Text der letzten Rueckfrage */

static int lxs_test_mode(void)
{
    return g_o.shot != 0 || g_in_gui_selftest;
}

/* ------------------------------------------------------------------ */
/* Dateisystem (Unix-Pfade ueber Wine)                                   */
/* ------------------------------------------------------------------ */
int lxs_map(const char *unix_path, wchar_t *out, size_t cap)
{
    out[0] = L'\0';
    if (!unix_path || unix_path[0] != '/') {
        return 0;
    }
    if (g_lxs_sim_root) {
        size_t n;
        wchar_t *p;
        _snwprintf_s(out, cap, _TRUNCATE, L"%ls%hs", g_lxs_sim_root, unix_path);
        for (p = out; *p; p++) {
            if (*p == L'/') {
                *p = L'\\';
            }
        }
        n = wcslen(out);
        while (n > 3 && out[n - 1] == L'\\') {
            out[--n] = L'\0';
        }
        return 1;
    } else {
        typedef WCHAR *(__cdecl *dos_name_fn)(const char *);
        dos_name_fn fn = (dos_name_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                             "wine_get_dos_file_name");
        WCHAR *d;
        if (!fn || (d = fn(unix_path)) == NULL) {
            return 0;
        }
        if (wcslen(d) < cap) {
            wcscpy_s(out, cap, d);
        }
        HeapFree(GetProcessHeap(), 0, d);
        return out[0] != L'\0';
    }
}

/* 1 Datei, 2 Ordner, 0 fehlt */
static int lxs_kind(const char *unix_path)
{
    wchar_t w[1200];
    DWORD a;
    if (!lxs_map(unix_path, w, 1200)) {
        return 0;
    }
    a = GetFileAttributesW(w);
    if (a == INVALID_FILE_ATTRIBUTES) {
        return 0;
    }
    return (a & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
}

/* kleine Textdatei (sysfs) lesen, Zeilenende abgeschnitten. 1 = ok */
static int lxs_read_small(const char *unix_path, char *out, size_t cap)
{
    wchar_t w[1200];
    HANDLE h;
    DWORD got = 0;
    out[0] = '\0';
    if (!lxs_map(unix_path, w, 1200)) {
        return 0;
    }
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    if (!ReadFile(h, out, (DWORD)(cap - 1), &got, NULL)) {
        got = 0;
    }
    CloseHandle(h);
    out[got] = '\0';
    while (got > 0 && (out[got - 1] == '\n' || out[got - 1] == '\r' || out[got - 1] == ' ')) {
        out[--got] = '\0';
    }
    return got > 0;
}

/* Geraeteknoten mit Lese-/Schreibrecht oeffnen und sofort schliessen (aendert nichts). 1 ok, 0 verweigert, -1 ? */
static int lxs_rw_ok(const char *unix_path)
{
    wchar_t w[1200];
    HANDLE h;
    DWORD e;
    if (!lxs_map(unix_path, w, 1200)) {
        return -1;
    }
    h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                    NULL);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return 1;
    }
    e = GetLastError();
    return e == ERROR_ACCESS_DENIED ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* Pruefung                                                             */
/* ------------------------------------------------------------------ */
static const char *const kLxsHelp[LXS_N] = {
    "#check-runtime", "#check-bridge-file", "#check-python-3", "#check-libusb", "#check-controller-access",
    "#check-controller-usb", "#check-sbc-bridge",
};

const char *lxs_help_anchor(int row)
{
    return row >= 0 && row < LXS_N ? kLxsHelp[row] : "#setup-assistant-in-the-launcher";
}

/* Groesse + SHA-256 der Datei gegen die eingebaute Fassung. 1 gleich, 2 anders, 0 fehlt/unlesbar */
int lxs_file_check(const wchar_t *path, const char *want_hex, long want_size)
{
    FILE *f = NULL;
    sb_sha256_t c;
    uint8_t d[32];
    char hex[65], buf[8192];
    size_t n;
    long total = 0;
    if (!path || !path[0] || _wfopen_s(&f, path, L"rb") != 0 || !f) {
        return 0;
    }
    sb_sha256_init(&c);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        total += (long)n;
        if (total > 1024 * 1024) { /* the bridge is ~40 KB; anything this big is not it */
            fclose(f);
            return 2;
        }
        sb_sha256_update(&c, buf, n);
    }
    fclose(f);
    sb_sha256_final(&c, d);
    sb_sha256_hex(d, hex);
    if (total != want_size || _stricmp(hex, want_hex) != 0) {
        return 2;
    }
    return 1;
}

/* Pfade der mitgelieferten Bridge (DOS fuer die Pruefung, Unix fuer den Start). 1 = Datei vorhanden */
static int lxs_bridge_paths(wchar_t *win, size_t wcap, char *unx, size_t ucap)
{
    wchar_t *s;
    DWORD n, a;
    win[0] = L'\0';
    unx[0] = '\0';
    if (g_lxs_sim_bridge) {
        wcscpy_s(win, wcap, g_lxs_sim_bridge);
        strncpy_s(unx, ucap, g_lxs_sim_bridge_unix ? g_lxs_sim_bridge_unix : "", _TRUNCATE);
    } else {
        n = GetModuleFileNameW(NULL, win, (DWORD)wcap);
        if (n == 0 || n >= wcap - 32 || (s = wcsrchr(win, L'\\')) == NULL) {
            win[0] = L'\0';
            return 0;
        }
        wcscpy_s(s + 1, wcap - (size_t)(s + 1 - win), L"linux\\sbc-bridge.py");
        if (!lx_bridge_unix_path(unx, ucap)) {
            unx[0] = '\0';
        }
    }
    a = GetFileAttributesW(win);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* Bridge-Zustand jetzt (UDP-Hallo an 127.0.0.1, <= 80 ms). */
static void lxs_bridge_now(int *rc, int *state)
{
    sbc_usb_dev_t *dev = NULL;
    if (g_lxs_sim_br_rc != 99) {
        *rc = g_lxs_sim_br_rc;
        *state = g_lxs_sim_br_state;
        return;
    }
    *rc = sbc_usb_open(&dev);
    if (*rc == SBC_OK) {
        sbc_usb_close(dev);
        *state = SBC_BST_CONNECTED;
        return;
    }
    *state = sbc_bridge_state();
}

static int lxs_is_proton(int *container)
{
    sb_compat_t c;
    *container = 0;
    if (g_lxs_sim_proton >= 0) {
        *container = g_lxs_sim_proton && lxs_kind("/run/host/usr") == 2;
        return g_lxs_sim_proton;
    }
    sb_compat_detect(&c);
    *container = c.slr || lxs_kind("/run/host/usr") == 2;
    return c.proton || *container;
}

static void lxs_find_usb(lxs_t *r)
{
    wchar_t pat[1200];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    r->dev_found = 0;
    r->dev_access = -1;
    r->xpad = 0;
    r->sysfs = lxs_kind("/sys/bus/usb/devices") == 2;
    if (!r->sysfs || !lxs_map("/sys/bus/usb/devices", pat, 1180)) {
        return;
    }
    wcscat_s(pat, 1200, L"\\*");
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        char name[64], p[160], v[16], pr[16];
        int k, ok = 1;
        if (fd.cFileName[0] == L'.' || wcschr(fd.cFileName, L':') || wcslen(fd.cFileName) >= 48) {
            continue; /* interfaces (1-2:1.0), . and .. */
        }
        for (k = 0; fd.cFileName[k]; k++) {
            wchar_t ch = fd.cFileName[k];
            if (!((ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'z') || ch == L'-' || ch == L'.')) {
                ok = 0;
                break;
            }
            name[k] = (char)ch;
        }
        name[k] = '\0';
        if (!ok) {
            continue;
        }
        _snprintf_s(p, sizeof p, _TRUNCATE, "/sys/bus/usb/devices/%s/idVendor", name);
        if (!lxs_read_small(p, v, sizeof v) || _stricmp(v, "0a7b") != 0) {
            continue;
        }
        _snprintf_s(p, sizeof p, _TRUNCATE, "/sys/bus/usb/devices/%s/idProduct", name);
        if (!lxs_read_small(p, pr, sizeof pr) || _stricmp(pr, "d000") != 0) {
            continue;
        }
        r->dev_found = 1;
        {
            char b[16], d[16];
            int bus, dev;
            _snprintf_s(p, sizeof p, _TRUNCATE, "/sys/bus/usb/devices/%s/busnum", name);
            if (lxs_read_small(p, b, sizeof b)) {
                _snprintf_s(p, sizeof p, _TRUNCATE, "/sys/bus/usb/devices/%s/devnum", name);
                if (lxs_read_small(p, d, sizeof d) && (bus = atoi(b)) > 0 && bus < 1000 && (dev = atoi(d)) > 0 &&
                    dev < 1000) {
                    _snprintf_s(p, sizeof p, _TRUNCATE, "/dev/bus/usb/%03d/%03d", bus, dev);
                    r->dev_access = lxs_rw_ok(p);
                }
            }
        }
        break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* Ist der Controller als Linux-Eingabegeraet gebunden (xpad -> Gamepad)? /proc/bus/input/devices listet jedes
 * Eingabegeraet mit "I: Bus=0003 Vendor=0a7b Product=d000 ..." (sysfs-Namen der Schnittstellen enthalten ':' und
 * sind ueber Wine nicht erreichbar). 1 = ja */
static int lxs_input_bound(void)
{
    wchar_t w[1200];
    HANDLE h;
    char *buf, *ln;
    DWORD got, total = 0;
    int found = 0;
    enum { CAP = 65536 };
    if (!lxs_map("/proc/bus/input/devices", w, 1200)) {
        return 0;
    }
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    buf = (char *)malloc(CAP);
    if (!buf) {
        CloseHandle(h);
        return 0;
    }
    while (total < CAP - 1 && ReadFile(h, buf + total, CAP - 1 - total, &got, NULL) && got > 0) {
        total += got; /* procfs files report size 0: read until the end */
    }
    CloseHandle(h);
    buf[total] = '\0';
    for (ln = buf; ln && *ln && !found; ln = strchr(ln, '\n') ? strchr(ln, '\n') + 1 : NULL) {
        if (ln[0] == 'I' && ln[1] == ':') {
            const char *v = strstr(ln, "Vendor="), *pr = strstr(ln, "Product="), *e = strchr(ln, '\n');
            found = v && pr && (!e || (v < e && pr < e)) && _strnicmp(v + 7, "0a7b", 4) == 0 &&
                    _strnicmp(pr + 8, "d000", 4) == 0;
        }
    }
    free(buf);
    return found;
}

static void lxs_set(lxs_t *r, int row, int st, const char *key)
{
    r->st[row] = st;
    r->key[row] = key;
}

void lxs_probe(lxs_t *r)
{
    static const char *const kPy[] = { "/usr/bin/python3", "/bin/python3", "/usr/local/bin/python3" };
    static const char *const kUsb[] = { "/usr/lib/x86_64-linux-gnu/libusb-1.0.so.0", "/usr/lib64/libusb-1.0.so.0",
                                        "/usr/lib/libusb-1.0.so.0", "/lib/x86_64-linux-gnu/libusb-1.0.so.0",
                                        "/usr/lib/aarch64-linux-gnu/libusb-1.0.so.0", "/lib64/libusb-1.0.so.0",
                                        "/usr/local/lib/libusb-1.0.so.0" };
    static const char *const kRule[] = { LXS_RULE_FILE, "/usr/lib/udev/rules.d/60-steel-battalion-controller.rules",
                                         "/lib/udev/rules.d/60-steel-battalion-controller.rules" };
    const char *host;
    char p[300];
    int i, have_file, hostok;
    memset(r, 0, sizeof *r);
    r->proton = lxs_is_proton(&r->container);
    /* Host-System: im Steam-Laufzeit-Container unter /run/host (pressure-vessel), sonst / */
    host = r->container ? "/run/host" : "";
    hostok = !r->container || lxs_kind("/run/host/usr") == 2;
    lxs_set(r, LXS_RUNTIME, LXS_OK, r->proton ? "gui.lxs_rt_proton" : "gui.lxs_rt_wine");

    have_file = lxs_bridge_paths(r->bridge_win, sizeof r->bridge_win / sizeof r->bridge_win[0], r->bridge_unix,
                                 sizeof r->bridge_unix);
    r->file = have_file ? lxs_file_check(r->bridge_win, g_lxs_expect_sha ? g_lxs_expect_sha : LX_BRIDGE_SHA256,
                                         g_lxs_expect_size >= 0 ? g_lxs_expect_size : (long)LX_BRIDGE_SIZE) : 0;
    if (r->file == 1 && r->bridge_unix[0] != '/') {
        r->file = 0; /* no Unix path - cannot be started or named */
    }
    lxs_set(r, LXS_FILE, r->file == 1 ? LXS_OK : LXS_BAD,
            r->file == 1 ? "gui.lxs_f_ok" : r->file == 2 ? "gui.lxs_f_changed" : "gui.lxs_f_missing");

    for (i = 0; hostok && i < (int)(sizeof kPy / sizeof kPy[0]) && !r->python[0]; i++) {
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s%s", host, kPy[i]);
        if (lxs_kind(p) == 1) {
            strcpy_s(r->python, sizeof r->python, kPy[i]);
        }
    }
    lxs_set(r, LXS_PYTHON, !hostok ? LXS_GREY : r->python[0] ? LXS_OK : LXS_BAD,
            !hostok ? "gui.lxs_unknown" : r->python[0] ? "gui.lxs_py_ok" : "gui.lxs_py_missing");

    for (i = 0; hostok && i < (int)(sizeof kUsb / sizeof kUsb[0]) && !r->libusb; i++) {
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s%s", host, kUsb[i]);
        r->libusb = lxs_kind(p) == 1;
    }
    lxs_set(r, LXS_LIBUSB, !hostok ? LXS_GREY : r->libusb ? LXS_OK : LXS_BAD,
            !hostok ? "gui.lxs_unknown" : r->libusb ? "gui.lxs_usb_ok" : "gui.lxs_usb_missing");

    for (i = 0; hostok && i < (int)(sizeof kRule / sizeof kRule[0]) && !r->rule; i++) {
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s%s", host, kRule[i]);
        r->rule = lxs_kind(p) == 1;
    }
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/usr/bin/pkexec", host);
    r->pkexec = !r->container && lxs_kind(p) == 1; /* only from plain Wine (host process) */

    lxs_find_usb(r);
    r->xpad = lxs_input_bound();
    if (r->xpad) {
        r->dev_found = 1; /* visible as an input device even where sysfs is not readable */
    }
    lxs_bridge_now(&r->br_rc, &r->br_state);
    r->running = r->br_rc == SBC_OK || r->br_state == SBC_BST_CONNECTED || r->br_state == SBC_BST_NO_CTRL;

    /* access: rule + can the controller node be opened without root */
    if (r->dev_access == 0) {
        lxs_set(r, LXS_ACCESS, LXS_BAD, r->rule ? "gui.lxs_acc_replug" : "gui.lxs_acc_denied");
    } else if (r->rule) {
        lxs_set(r, LXS_ACCESS, LXS_OK, "gui.lxs_acc_rule");
    } else if (r->dev_access == 1 || (r->running && r->br_rc == SBC_OK)) {
        lxs_set(r, LXS_ACCESS, LXS_OK, "gui.lxs_acc_works");
    } else if (!hostok) {
        lxs_set(r, LXS_ACCESS, LXS_GREY, "gui.lxs_unknown");
    } else {
        lxs_set(r, LXS_ACCESS, LXS_WARN, "gui.lxs_acc_norule");
    }

    /* controller on USB */
    if (r->br_rc == SBC_OK) {
        lxs_set(r, LXS_DEVICE, LXS_OK, "gui.lxs_dev_ok");
    } else if (r->dev_found) {
        lxs_set(r, LXS_DEVICE, r->xpad && !r->running ? LXS_WARN : LXS_OK,
                r->xpad && !r->running ? "gui.lxs_dev_xpad" : "gui.lxs_dev_ok");
    } else if (!r->sysfs) {
        lxs_set(r, LXS_DEVICE, LXS_GREY, "gui.lxs_unknown");
    } else {
        lxs_set(r, LXS_DEVICE, LXS_WARN, "gui.lxs_dev_none");
    }

    /* bridge */
    if (r->br_rc == SBC_OK) {
        lxs_set(r, LXS_BRIDGE, LXS_OK, "gui.lxs_br_ok");
    } else if (r->running) {
        lxs_set(r, LXS_BRIDGE, LXS_WARN, "gui.lxs_br_noctrl");
    } else {
        lxs_set(r, LXS_BRIDGE, LXS_BAD, r->proton ? "gui.lxs_br_none_steam" : "gui.lxs_br_none");
    }
    r->can_start = !r->proton && r->file == 1 && r->python[0] && !r->running;
}

/* Kurzform ohne Pfade (CLI --lx-probe, Bench). */
void lxs_summary(const lxs_t *r, char *out, size_t cap)
{
    static const char *const kSt[] = { "unknown", "ok", "warn", "bad" };
    static const char *const kRow[LXS_N] = { "runtime", "file", "python", "libusb", "access", "device", "bridge" };
    size_t o;
    int i;
    _snprintf_s(out, cap, _TRUNCATE, "LXS env=%s container=%d", r->proton ? "proton" : "wine", r->container);
    for (i = 0; i < LXS_N; i++) {
        o = strlen(out);
        _snprintf_s(out + o, cap - o, _TRUNCATE, " %s=%s", kRow[i], kSt[r->st[i] & 3]);
    }
    o = strlen(out);
    _snprintf_s(out + o, cap - o, _TRUNCATE,
                " file_state=%s rule=%d pkexec=%d sysfs=%d dev=%d access=%d xpad=%d running=%d can_start=%d",
                r->file == 1 ? "ok" : r->file == 2 ? "changed" : "missing", r->rule, r->pkexec, r->sysfs, r->dev_found,
                r->dev_access, r->xpad, r->running, r->can_start);
}

/* ------------------------------------------------------------------ */
/* Befehle                                                              */
/* ------------------------------------------------------------------ */
/* Ein Argument fuer die Windows-Kommandozeile (Regeln von CommandLineToArgvW, die Wine beim Start eines Linux-
 * Programms ebenso zerlegt). Steuerzeichen werden abgelehnt. 0 = ok */
int lxs_win_quote(const char *in, char *out, size_t cap)
{
    size_t o = 0, bs = 0;
    const unsigned char *p = (const unsigned char *)in;
    if (!in || cap < 3) {
        return -1;
    }
    out[o++] = '"';
    for (; *p; p++) {
        if (*p < 0x20 || *p == 0x7F) {
            out[0] = '\0';
            return -1;
        }
        if (o + 2 * bs + 4 >= cap) {
            out[0] = '\0';
            return -1;
        }
        if (*p == '\\') {
            bs++;
            out[o++] = '\\';
            continue;
        }
        if (*p == '"') {
            size_t k;
            for (k = 0; k < bs + 1; k++) {
                out[o++] = '\\'; /* double the backslashes before a quote, then escape the quote */
            }
        }
        bs = 0;
        out[o++] = (char)*p;
    }
    if (o + bs + 2 > cap) {
        out[0] = '\0';
        return -1;
    }
    while (bs--) {
        out[o++] = '\\'; /* backslashes before the closing quote */
    }
    out[o++] = '"';
    out[o] = '\0';
    return 0;
}

/* Kommandozeile aus Programm + Argumenten (fuer CreateProcessW) und lesbare sh-Form (Anzeige/Test). 0 = ok */
int lxs_build_cmd(const char *prog, const char *const *argv, int argc, char *win, size_t wcap, char *sh, size_t scap)
{
    char q[1800];
    int i;
    win[0] = '\0';
    sh[0] = '\0';
    if (!prog || prog[0] != '/') {
        return -1;
    }
    for (i = -1; i < argc; i++) {
        const char *a = i < 0 ? prog : argv[i];
        size_t wo = strlen(win), so = strlen(sh);
        if (lxs_win_quote(a, q, sizeof q) != 0 || wo + strlen(q) + 2 >= wcap) {
            win[0] = sh[0] = '\0';
            return -1;
        }
        _snprintf_s(win + wo, wcap - wo, _TRUNCATE, "%s%s", wo ? " " : "", q);
        if (i < 0 || (strpbrk(a, " '\"\\$`&|;<>()*?!#~{}[]") == NULL && a[0])) {
            if (so + strlen(a) + 2 >= scap) {
                win[0] = sh[0] = '\0';
                return -1;
            }
            _snprintf_s(sh + so, scap - so, _TRUNCATE, "%s%s", so ? " " : "", a);
        } else {
            if (lctrl_sh_quote(a, q, sizeof q) != 0 || so + strlen(q) + 2 >= scap) {
                win[0] = sh[0] = '\0';
                return -1;
            }
            _snprintf_s(sh + so, scap - so, _TRUNCATE, " %s", q);
        }
    }
    return 0;
}

/* Linux-Programm starten (nur unter echtem Wine; Wine startet ELF-Dateien per fork/exec, losgeloest). Test/Shot:
 * nur merken. 1 = gestartet (bzw. gemerkt) */
static int lxs_exec(const char *prog, const char *const *argv, int argc)
{
    char win[2400], sh[2400];
    wchar_t app[1200], *cmd;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    BOOL ok;
    if (lxs_build_cmd(prog, argv, argc, win, sizeof win, sh, sizeof sh) != 0) {
        return 0;
    }
    if (lxs_test_mode()) {
        strncpy_s(g_lxs_last_exec, sizeof g_lxs_last_exec, sh, _TRUNCATE);
        g_lxs_exec_count++;
        return 1;
    }
    if (!lst_under_wine() || g_lxs_sim_root || !lxs_map(prog, app, 1200) || (cmd = u8_wdup(win)) == NULL) {
        return 0; /* never on Windows */
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    ok = CreateProcessW(app, cmd, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &si, &pi);
    free(cmd);
    if (pi.hProcess) {
        CloseHandle(pi.hProcess);
    }
    if (pi.hThread) {
        CloseHandle(pi.hThread);
    }
    return ok != 0;
}

/* Bridge-Befehl (Anzeige) fuer die Rueckfrage. */
static void lxs_bridge_cmd_text(const lxs_t *r, char *out, size_t cap)
{
    const char *a[3];
    char win[2400];
    a[0] = "-I";
    a[1] = r->bridge_unix;
    a[2] = "--idle-exit";
    if (lxs_build_cmd(r->python[0] ? r->python : "/usr/bin/python3", a, 3, win, sizeof win, out, cap) != 0) {
        out[0] = '\0';
    }
}

/* Bridge starten, wenn alles passt (Datei geprueft, Python da, keine Bridge laeuft, reines Wine). Prueft den Hash
 * unmittelbar vor dem Start erneut. 1 gestartet, 0 nichts zu tun/nicht moeglich, -1 Start scheiterte */
int lxs_start_bridge(void)
{
    lxs_t r;
    const char *a[3];
    lxs_probe(&r);
    if (!r.can_start) {
        return 0;
    }
    a[0] = "-I";
    a[1] = r.bridge_unix;
    a[2] = "--idle-exit";
    return lxs_exec(r.python, a, 3) ? 1 : -1;
}

/* Beim Launcher-Start (Option an, reines Wine): Bridge mitstarten, falls keine laeuft. */
void lxs_autostart(void)
{
    int rc;
    if (!g_lx_autostart || !lx_under_wine() || lxs_test_mode()) {
        return;
    }
    rc = lxs_start_bridge();
    if (rc == 1) {
        set_status(LT("gui.lxs_s_auto_started"));
    } else if (rc < 0) {
        set_status_k(LT("gui.lxs_s_start_fail"), 2);
    }
}

/* ------------------------------------------------------------------ */
/* Dialog: Aufbau, Treffer, Tasten, Zeichnung                           */
/* ------------------------------------------------------------------ */
static int lxw_text_px(HFONT f, const char *u8, int wrap_w, int *out_w)
{
    HDC dc = GetDC(NULL);
    wchar_t *wt = u8_wdup(u8 ? u8 : "");
    RECT rc = { 0, 0, wrap_w > 0 ? wrap_w : 4000, 0 };
    HGDIOBJ o = SelectObject(dc, f);
    if (wt) {
        DrawTextW(dc, wt, -1, &rc, DT_CALCRECT | DT_NOPREFIX | (wrap_w > 0 ? DT_WORDBREAK : 0));
        free(wt);
    }
    SelectObject(dc, o);
    ReleaseDC(NULL, dc);
    if (out_w) {
        *out_w = rc.right - rc.left;
    }
    return rc.bottom - rc.top;
}

static void lxw_add(lxw_t *d, int id, int kind, const char *label, int x, int y, int w, int h)
{
    lxw_item_t *it;
    if (d->n >= LXW_MAXI) {
        return;
    }
    it = &d->it[d->n++];
    it->id = id;
    it->kind = kind;
    it->label = label;
    it->x = x;
    it->y = y;
    it->w = w;
    it->h = h;
}

static int lxw_btn_w(const char *label)
{
    int w = 0;
    lxw_text_px(g_f[F_SEMI], label, 0, &w);
    w += SX(28);
    return w < SX(96) ? SX(96) : w;
}

/* Aktion je Zeile (Knopftext, NULL = keine) */
static const char *lxw_row_action(const lxs_t *r, int row)
{
    if (row == LXS_ACCESS && r->st[LXS_ACCESS] != LXS_OK && r->st[LXS_ACCESS] != LXS_GREY) {
        return LT(r->pkexec ? "gui.lxs_b_setup" : "gui.lxs_b_copy_cmd");
    }
    if (row == LXS_BRIDGE && !r->running) {
        if (r->proton) {
            return LT("gui.lxs_b_copy_steam");
        }
        if (r->can_start) {
            return LT("gui.lxs_b_start");
        }
    }
    return NULL;
}

/* Detailtext je Zeile (mit Pfad bei Python). */
void lxw_detail(const lxs_t *r, int row, char *out, size_t cap)
{
    const char *k = r->key[row] ? r->key[row] : "gui.lxs_unknown";
    if (row == LXS_PYTHON && r->st[row] == LXS_OK) {
        _snprintf_s(out, cap, _TRUNCATE, LT(k), r->python);
    } else {
        strncpy_s(out, cap, LT(k), _TRUNCATE);
    }
    if (row == LXS_BRIDGE && !r->running && !r->proton && g_lx_autostart) {
        size_t o = strlen(out);
        _snprintf_s(out + o, cap - o, _TRUNCATE, " %s", LT("gui.lxs_br_auto_on"));
    }
}

/* Aufbau (Pixel bei der Launcher-DPI). 0 = ok */
int lxw_layout(lxw_t *d, int max_h)
{
    int i, y, x_det, w_det, foot_w = 0, bx;
    static const char *const kLbl[LXS_N] = { "gui.lxs_r0", "gui.lxs_r1", "gui.lxs_r2", "gui.lxs_r3", "gui.lxs_r4",
                                             "gui.lxs_r5", "gui.lxs_r6" };
    const char *foot[3];
    int foot_id[3] = { LXW_RECHECK, LXW_GUIDE, LXW_CLOSE };
    d->n = 0;
    d->clipped = 0;
    if (!g_f[F_BODY] || !g_f[F_CARD] || !g_f[F_SEMI]) {
        return -1;
    }
    d->w = SX(LXW_W);
    d->intro_h = lxw_text_px(g_f[F_BODY], LT("gui.lxs_intro"), d->w - 2 * SX(LXW_PAD), NULL);
    y = SX(20 + 26 + 12) + d->intro_h + SX(12);
    x_det = SX(LXW_PAD + 22 + LXW_LBL_W);
    for (i = 0; i < LXS_N; i++) {
        const char *act = lxw_row_action(&d->s, i);
        char det[600];
        int aw = act ? lxw_btn_w(act) : 0, th;
        int right = d->w - SX(LXW_PAD) - SX(LXW_HELP) - SX(8) - (act ? aw + SX(8) : 0);
        w_det = right - x_det;
        lxw_detail(&d->s, i, det, sizeof det);
        th = lxw_text_px(g_f[F_BODY], det, w_det, NULL);
        d->row_y[i] = y;
        d->row_h[i] = th + SX(14) < SX(44) ? SX(44) : th + SX(14);
        d->det_w[i] = w_det;
        d->lbl[i] = LT(kLbl[i]);
        if (act) {
            lxw_add(d, LXW_ACT0 + i, LXW_K_BTN, act, right + SX(8), y + (d->row_h[i] - SX(LXW_BTN_H)) / 2, aw,
                    SX(LXW_BTN_H));
        }
        lxw_add(d, LXW_HELP0 + i, LXW_K_HELP, "?", d->w - SX(LXW_PAD) - SX(LXW_HELP),
                y + (d->row_h[i] - SX(LXW_HELP)) / 2, SX(LXW_HELP), SX(LXW_HELP));
        y += d->row_h[i];
    }
    y += SX(10);
    /* option: start the bridge with Steelbound (plain Wine only) */
    d->opt_y = y;
    d->opt_on = !d->s.proton;
    {
        const char *t = LT(d->opt_on ? "gui.lxs_auto" : "gui.lxs_auto_na");
        int tw = 0;
        lxw_text_px(g_f[F_BODY], t, 0, &tw);
        if (tw > d->w - 2 * SX(LXW_PAD) - SX(26)) {
            tw = d->w - 2 * SX(LXW_PAD) - SX(26);
        }
        d->opt_lbl = t;
        lxw_add(d, LXW_CHECK, d->opt_on ? LXW_K_CHECK : LXW_K_NONE, t, SX(LXW_PAD), y, SX(26) + tw, SX(24));
    }
    y += SX(24) + SX(8);
    d->msg_y = y;
    d->msg_h = d->msg[0] ? lxw_text_px(g_f[F_BODY], d->msg, d->w - 2 * SX(LXW_PAD), NULL) : 0;
    y += d->msg_h + (d->msg[0] ? SX(10) : 0);
    foot[0] = LT("gui.lxs_b_recheck");
    foot[1] = LT("gui.lxs_b_guide");
    foot[2] = LT("gui.lxs_b_close");
    for (i = 0; i < 3; i++) {
        foot_w += lxw_btn_w(foot[i]) + (i ? SX(8) : 0);
    }
    d->foot_y = y;
    bx = d->w - SX(LXW_PAD) - foot_w;
    for (i = 0; i < 3; i++) {
        int w = lxw_btn_w(foot[i]);
        lxw_add(d, foot_id[i], i == 2 ? LXW_K_ACCENT : LXW_K_BTN, foot[i], bx, y, w, SX(LXW_FOOT_BTN_H));
        bx += w + SX(8);
    }
    d->h = y + SX(LXW_FOOT_BTN_H) + SX(20);
    d->fits = foot_w + 2 * SX(LXW_PAD) <= d->w;
    if (max_h > 0 && d->h > max_h) {
        d->clipped = 1;
    }
    if (d->focus < 0 || d->focus >= d->n || d->it[d->focus].kind == LXW_K_NONE) {
        d->focus = d->n - 1; /* Close */
    }
    return 0;
}

int lxw_find(const lxw_t *d, int id)
{
    int i;
    for (i = 0; i < d->n; i++) {
        if (d->it[i].id == id) {
            return i;
        }
    }
    return -1;
}

/* Element unter Pixel (x, y), -1 = keins */
int lxw_hit(const lxw_t *d, int x, int y)
{
    int i;
    for (i = 0; i < d->n; i++) {
        const lxw_item_t *it = &d->it[i];
        if (it->kind != LXW_K_NONE && x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) {
            return i;
        }
    }
    return -1;
}

/* Taste: Element-Id zum Ausloesen oder 0 (nur Fokus bewegt). */
int lxw_key(lxw_t *d, int vk, int shift)
{
    int k;
    switch (vk) {
    case VK_RETURN:
    case VK_SPACE:
        return d->focus >= 0 && d->focus < d->n ? d->it[d->focus].id : 0;
    case VK_ESCAPE:
        return LXW_CLOSE;
    case VK_TAB:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN: {
        int step = (vk == VK_TAB ? (shift ? -1 : 1) : (vk == VK_LEFT || vk == VK_UP) ? -1 : 1);
        for (k = 0; k < d->n; k++) {
            d->focus = (d->focus + step + d->n) % d->n;
            if (d->it[d->focus].kind != LXW_K_NONE) {
                break;
            }
        }
        return 0;
    }
    }
    return 0;
}

static COLORREF lxw_st_col(int st)
{
    return st == LXS_OK ? C_OK : st == LXS_WARN ? C_WARN : st == LXS_BAD ? C_ERR : C_FAINT;
}

void lxw_paint(canvas_t *c, const lxw_t *d, int ox, int oy)
{
    int i, t1 = SX(1) < 1 ? 1 : SX(1);
    cv_fill(c, ox, oy, d->w, d->h, C_DIALOG, 255, SX(8));
    cv_ring(c, ox, oy, d->w, d->h, C_ACCENT, 110, SX(8), t1);
    cv_fill(c, ox + SX(LXW_PAD) - SX(12), oy + SX(24), SX(3), SX(18), C_ACCENT, 255, SX(1));
    cv_text(c, g_f[F_CARD], LT("gui.lxs_title"), ox + SX(LXW_PAD), oy + SX(20), d->w - 2 * SX(LXW_PAD), SX(26), C_TEXT,
            DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    cv_text(c, g_f[F_BODY], LT("gui.lxs_intro"), ox + SX(LXW_PAD), oy + SX(58), d->w - 2 * SX(LXW_PAD), d->intro_h,
            C_DIM, DT_LEFT | DT_WORDBREAK);
    for (i = 0; i < LXS_N; i++) {
        char det[600];
        int y = oy + d->row_y[i], h = d->row_h[i], dot = SX(12);
        cv_fill(c, ox + SX(LXW_PAD), y, d->w - 2 * SX(LXW_PAD), t1, RGB(255, 255, 255), 18, 0);
        cv_fill(c, ox + SX(LXW_PAD), y + (h - dot) / 2, dot, dot, lxw_st_col(d->s.st[i]), 255, dot / 2);
        cv_text(c, g_f[F_SEMI], d->lbl[i], ox + SX(LXW_PAD + 22), y, SX(LXW_LBL_W) - SX(8), h, C_TEXT,
                DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        lxw_detail(&d->s, i, det, sizeof det);
        cv_text(c, g_f[F_BODY], det, ox + SX(LXW_PAD + 22 + LXW_LBL_W), y + SX(7), d->det_w[i], h - SX(14), C_TEXT,
                DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
    }
    for (i = 0; i < d->n; i++) {
        const lxw_item_t *it = &d->it[i];
        int x = ox + it->x, y = oy + it->y, foc = i == d->focus, hot = i == d->hot;
        if (it->kind == LXW_K_CHECK || it->kind == LXW_K_NONE) {
            int b = SX(16), by = y + (it->h - b) / 2;
            if (it->kind == LXW_K_CHECK) {
                cv_fill(c, x, by, b, b, g_lx_autostart ? C_ACCENT : C_INPUT, 255, SX(3));
                cv_ring(c, x, by, b, b, foc ? C_ACCENT : C_INPUT_BRD, 255, SX(3), foc ? SX(2) : t1);
                if (g_lx_autostart) {
                    cv_text(c, g_f[F_SEMI], "x", x, by, b, b, C_ON_ACCENT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
            }
            cv_text(c, g_f[F_BODY], it->label, x + (it->kind == LXW_K_CHECK ? SX(26) : 0), y,
                    it->w - (it->kind == LXW_K_CHECK ? SX(26) : 0), it->h, it->kind == LXW_K_CHECK ? C_TEXT : C_FAINT,
                    DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            continue;
        }
        {
            int acc = it->kind == LXW_K_ACCENT, help = it->kind == LXW_K_HELP;
            COLORREF bg = acc ? (hot ? C_ACCENT_HI : C_ACCENT) : (hot ? C_BTN_HI : C_BTN);
            int rad = help ? it->w / 2 : SX(6);
            cv_fill(c, x, y, it->w, it->h, bg, 255, rad);
            if (!acc) {
                cv_ring(c, x, y, it->w, it->h, RGB(255, 255, 255), 22, rad, 1);
            }
            if (foc) {
                cv_ring(c, x, y, it->w, it->h, acc ? RGB(255, 236, 200) : C_ACCENT, 255, rad, SX(2) < 2 ? 2 : SX(2));
            }
            cv_text(c, g_f[F_SEMI], it->label, x, y, it->w, it->h, acc ? C_ON_ACCENT : C_TEXT,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
    if (d->msg[0]) {
        cv_text(c, g_f[F_BODY], d->msg, ox + SX(LXW_PAD), oy + d->msg_y, d->w - 2 * SX(LXW_PAD), d->msg_h,
                d->msg_kind == 2 ? C_ERR : C_ACCENT, DT_LEFT | DT_WORDBREAK);
    }
}

/* ------------------------------------------------------------------ */
/* Aktionen                                                             */
/* ------------------------------------------------------------------ */
static void lxw_msg(lxw_t *d, const char *m, int kind)
{
    strncpy_s(d->msg, sizeof d->msg, m ? m : "", _TRUNCATE);
    d->msg_kind = kind;
    if (m && m[0]) {
        set_status_k(m, kind);
    }
}

static void lxw_open_url(const char *anchor)
{
    char url[300];
    _snprintf_s(url, sizeof url, _TRUNCATE, "%s%s", LX_README_URL, anchor ? anchor : ""); /* fixed address */
    strncpy_s(g_lxs_last_url, sizeof g_lxs_last_url, url, _TRUNCATE);
    if (lxs_test_mode()) {
        return;
    }
    {
        wchar_t w[300];
        u8_to_w(url, w, 300);
        ShellExecuteW(g_hwnd, L"open", w, NULL, NULL, SW_SHOWNORMAL);
    }
}

static int lxw_ask(HWND owner, const char *title, const char *text)
{
    strncpy_s(g_lxs_dlg_text, sizeof g_lxs_dlg_text, text, _TRUNCATE);
    return ui_msgbox(owner, text, title, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

/* Ein Element ausloesen. 1 = Dialog schliessen */
int lxw_activate(lxw_t *d, HWND owner, int id)
{
    char t[1600], cmd[1400];
    if (id == LXW_CLOSE) {
        return 1;
    }
    if (id >= LXW_HELP0 && id < LXW_HELP0 + LXS_N) {
        lxw_open_url(lxs_help_anchor(id - LXW_HELP0));
        return 0;
    }
    if (id == LXW_GUIDE) {
        linux_setup_open(); /* W748 HTML guide with all commands (+ Steam launch option to the clipboard) */
        lxw_msg(d, "", 0);
        return 0;
    }
    if (id == LXW_RECHECK) {
        lxs_probe(&d->s);
        lxw_msg(d, LT("gui.lxs_s_checked"), 0);
        return 0;
    }
    if (id == LXW_CHECK) {
        if (d->s.proton) {
            return 0;
        }
        if (!g_lx_autostart) {
            lxs_bridge_cmd_text(&d->s, cmd, sizeof cmd);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.lxs_q_auto"), cmd[0] ? cmd : LCTRL_LX_PLACEHOLDER);
            if (!lxw_ask(owner, LT("gui.lxs_q_auto_t"), t)) {
                lxw_msg(d, LT("gui.lxs_s_refused"), 0);
                return 0;
            }
            g_lx_autostart = 1;
            ui_cfg_save_bg(g_client_dir, g_bg_on);
            lxw_msg(d, LT("gui.lxs_s_auto_on"), 0);
            if (d->s.can_start) {
                int rc = lxs_start_bridge();
                lxw_msg(d, LT(rc == 1 ? "gui.lxs_s_started" : "gui.lxs_s_start_fail"), rc == 1 ? 0 : 2);
            }
        } else {
            g_lx_autostart = 0;
            ui_cfg_save_bg(g_client_dir, g_bg_on);
            lxw_msg(d, LT("gui.lxs_s_auto_off"), 0);
        }
        return 0;
    }
    if (id == LXW_ACT0 + LXS_BRIDGE) {
        if (d->s.proton) {
            lctrl_linux_cmd(LCTRL_LX_STEAM, d->s.bridge_unix, cmd, sizeof cmd);
            lxw_msg(d, LT(lx_clip_put(cmd) ? "gui.lxs_s_copied_steam" : "gui.lx_open_noclip"), 0);
            return 0;
        }
        lxs_probe(&d->s); /* state may have changed since the dialog opened */
        if (d->s.running) {
            lxw_msg(d, LT("gui.lxs_s_running"), 0);
            return 0;
        }
        if (!d->s.can_start) {
            lxw_msg(d, LT("gui.lxs_s_cannot"), 2);
            return 0;
        }
        lxs_bridge_cmd_text(&d->s, cmd, sizeof cmd);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.lxs_q_start"), cmd);
        if (!lxw_ask(owner, LT("gui.lxs_q_start_t"), t)) {
            lxw_msg(d, LT("gui.lxs_s_refused"), 0);
            return 0;
        }
        {
            int rc = lxs_start_bridge();
            lxw_msg(d, LT(rc == 1 ? "gui.lxs_s_started" : rc == 0 ? "gui.lxs_s_running" : "gui.lxs_s_start_fail"),
                    rc < 0 ? 2 : 0);
            d->refresh = rc == 1 ? 8 : 0;
        }
        return 0;
    }
    if (id == LXW_ACT0 + LXS_ACCESS) {
        if (!d->s.pkexec) {
            lctrl_linux_cmd(LCTRL_LX_UDEV, d->s.bridge_unix, cmd, sizeof cmd);
            lxw_msg(d, LT(lx_clip_put(cmd) ? "gui.lxs_s_copied_udev" : "gui.lx_open_noclip"), 0);
            return 0;
        }
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.lxs_q_udev"), LX_UDEV_RULE, LXS_RULE_FILE);
        if (!lxw_ask(owner, LT("gui.lxs_q_udev_t"), t)) {
            lxw_msg(d, LT("gui.lxs_s_refused"), 0);
            return 0;
        }
        {
            const char *a[3];
            a[0] = "/bin/sh";
            a[1] = "-c";
            a[2] = LXS_UDEV_SCRIPT;
            if (lxs_exec("/usr/bin/pkexec", a, 3)) {
                lxw_msg(d, LT("gui.lxs_s_pkexec"), 0);
                d->refresh = 15;
            } else {
                lxw_msg(d, LT("gui.lxs_s_start_fail"), 2);
            }
        }
        return 0;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Fenster (nur Normalbetrieb)                                          */
/* ------------------------------------------------------------------ */
typedef struct {
    lxw_t d;
    int done, tracking;
    HWND hd;
} lxrun_t;

#define LXW_TIMER 1

static void lxw_relayout(lxrun_t *r)
{
    RECT wr;
    int oh = r->d.h;
    lxw_layout(&r->d, 0);
    if (r->d.h != oh && GetWindowRect(r->hd, &wr)) {
        SetWindowPos(r->hd, NULL, 0, 0, r->d.w, r->d.h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(r->hd, NULL, FALSE);
}

static void lxw_do(lxrun_t *r, int id)
{
    if (lxw_activate(&r->d, r->hd, id)) {
        r->done = 1;
        return;
    }
    if (r->d.refresh > 0) {
        SetTimer(r->hd, LXW_TIMER, 2000, NULL);
    }
    lxw_relayout(r);
}

static LRESULT CALLBACK lxw_proc(HWND hd, UINT msg, WPARAM wp, LPARAM lp)
{
    lxrun_t *r = (lxrun_t *)GetWindowLongPtrW(hd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE:
        SetWindowLongPtrW(hd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)lp)->lpCreateParams);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hd, &ps);
        canvas_t c;
        memset(&c, 0, sizeof c);
        if (r && cv_make(&c, r->d.w, r->d.h)) {
            cv_fill(&c, 0, 0, r->d.w, r->d.h, C_DIALOG, 255, 0);
            lxw_paint(&c, &r->d, 0, 0);
            GdiFlush();
            BitBlt(dc, 0, 0, r->d.w, r->d.h, c.dc, 0, 0, SRCCOPY);
            cv_free(&c);
        }
        EndPaint(hd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (r && wp == LXW_TIMER) {
            lxs_probe(&r->d.s);
            if (--r->d.refresh <= 0 || (r->d.s.running && r->d.s.st[LXS_ACCESS] == LXS_OK)) {
                r->d.refresh = 0;
                KillTimer(hd, LXW_TIMER);
            }
            lxw_relayout(r);
        }
        return 0;
    case WM_NCHITTEST: {
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(hd, &p);
        if (r && lxw_hit(&r->d, p.x, p.y) < 0) {
            return HTCAPTION;
        }
        return HTCLIENT;
    }
    case WM_MOUSEMOVE:
        if (r) {
            int h = lxw_hit(&r->d, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (!r->tracking) {
                TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, hd, 0 };
                TrackMouseEvent(&t);
                r->tracking = 1;
            }
            if (h != r->d.hot) {
                r->d.hot = h;
                InvalidateRect(hd, NULL, FALSE);
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (r) {
            r->tracking = 0;
            r->d.hot = -1;
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (r) {
            r->d.down = lxw_hit(&r->d, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (r->d.down >= 0) {
                r->d.focus = r->d.down;
                SetCapture(hd);
            }
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (r && r->d.down >= 0) {
            int h = lxw_hit(&r->d, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)), dn = r->d.down;
            ReleaseCapture();
            r->d.down = -1;
            if (h == dn) {
                lxw_do(r, r->d.it[h].id);
            }
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (r) {
            int id;
            if (msg == WM_SYSKEYDOWN) {
                if (wp == VK_F4) {
                    r->done = 1;
                    return 0;
                }
                break;
            }
            id = lxw_key(&r->d, (int)wp, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (id) {
                lxw_do(r, id);
            }
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_CLOSE:
        if (r) {
            r->done = 1;
        }
        return 0;
    }
    return DefWindowProcW(hd, msg, wp, lp);
}

/* Knopf "Linux setup" (unter Wine): Pruefen und Dialog. Test/Shot: nur pruefen + aufbauen, kein Fenster. */
void lxw_open(void)
{
    static int reg;
    static lxrun_t r; /* one dialog at a time */
    RECT orc;
    MONITORINFO mi;
    HWND owner = g_hwnd, prev_focus = GetFocus();
    MSG msg;
    int x, y;
    BOOL owner_on;
    memset(&r, 0, sizeof r);
    r.d.hot = r.d.down = -1;
    r.d.focus = -1;
    lxs_probe(&r.d.s);
    if (lxw_layout(&r.d, 0) != 0) {
        linux_setup_open(); /* no launcher fonts: fall back to the guide */
        return;
    }
    if (lxs_test_mode() || !owner || !IsWindowVisible(owner) || IsIconic(owner)) {
        char s[600];
        lxs_summary(&r.d.s, s, sizeof s);
        printf("[lxsetup] %s\n", s);
        return;
    }
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    GetWindowRect(owner, &orc);
    if (!GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi)) {
        mi.rcWork = orc;
    }
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = lxw_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbLinuxSetup";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        if (!RegisterClassW(&wc)) {
            linux_setup_open();
            return;
        }
        reg = 1;
    }
    x = orc.left + ((orc.right - orc.left) - r.d.w) / 2;
    y = orc.top + ((orc.bottom - orc.top) - r.d.h) / 2;
    if (x + r.d.w > mi.rcWork.right) x = mi.rcWork.right - r.d.w;
    if (y + r.d.h > mi.rcWork.bottom) y = mi.rcWork.bottom - r.d.h;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    {
        wchar_t *wt = u8_wdup(LT("gui.lxs_title"));
        r.hd = CreateWindowExW(0, L"SbLinuxSetup", wt ? wt : L"", WS_POPUP, x, y, r.d.w, r.d.h, owner, NULL,
                               GetModuleHandleW(NULL), &r);
        free(wt);
    }
    if (!r.hd) {
        linux_setup_open();
        return;
    }
    {
        int corner = 2;
        BOOL dark = TRUE;
        DwmSetWindowAttribute(r.hd, 33, &corner, sizeof corner);
        DwmSetWindowAttribute(r.hd, 20, &dark, sizeof dark);
    }
    owner_on = IsWindowEnabled(owner);
    if (owner_on) {
        EnableWindow(owner, FALSE);
    }
    ShowWindow(r.hd, SW_SHOW);
    UpdateWindow(r.hd);
    SetFocus(r.hd);
    while (!r.done) {
        int got = GetMessageW(&msg, NULL, 0, 0);
        if (got <= 0) {
            if (got == 0) {
                PostQuitMessage((int)msg.wParam);
            }
            break;
        }
        if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) && msg.hwnd != r.hd) {
            msg.hwnd = r.hd; /* keys belong to the dialog (nested questions run their own loop) */
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    KillTimer(r.hd, LXW_TIMER);
    if (owner_on) {
        EnableWindow(owner, TRUE);
    }
    DestroyWindow(r.hd);
    r.hd = NULL;
    if (prev_focus && IsWindow(prev_focus)) {
        SetFocus(prev_focus);
    }
    update_sbc_status(); /* status line of the controller card */
}

/* CLI --lx-probe [--lx-start] (ohne Fenster, Linux-Bank): Zustand als eine Zeile ohne Pfade. Der Start folgt
 * denselben Regeln wie im Dialog (reines Wine, Datei geprueft, Python da, keine Bridge); der Aufruf selbst ist die
 * Zustimmung. */
int gui_lx_probe_cli(int start)
{
    lxs_t r;
    char s[700];
    int rc = 0;
    lxs_probe(&r);
    lxs_summary(&r, s, sizeof s);
    printf("%s wine=%d\n", s, lst_under_wine());
    if (start) {
        rc = lst_under_wine() ? lxs_start_bridge() : 0;
        printf("LXS start=%s\n", rc == 1 ? "started" : rc == 0 ? "not-needed-or-not-possible" : "failed");
    }
    return rc < 0 ? 1 : 0;
}
