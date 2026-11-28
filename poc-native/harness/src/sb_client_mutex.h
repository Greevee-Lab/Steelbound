/* sb_client_mutex.h - W575 AV-070: "Spiel laeuft" ohne Prozessliste.
 *
 * Der Client (sb_emu.dll im Prozess sb_ldr.exe) legt beim Start zwei benannte Mutexe an und haelt sie bis zum
 * Prozessende (Windows gibt sie dann frei):
 *   Local\Steelbound-Client-<16 hex>  FNV-1a-64 des Installationsordners (Ordner der sb_ldr.exe, voll, lang,
 *                                     '\', ohne Schluss-'\', klein geschrieben, UTF-16)
 *   Local\Steelbound-Client           irgendein Client in dieser Sitzung (Rueckfall, wenn der Launcher den
 *                                     Client-Ordner nicht kennt; entspricht dem alten "jedes sb_ldr.exe")
 * Der Launcher prueft nur OpenMutexW(SYNCHRONIZE) - keine Prozessliste, kein Oeffnen fremder Prozesse
 * (bis 0.7.0: CreateToolhelp32Snapshot + OpenProcess + QueryFullProcessImageNameW, W573).
 * Nur Win32-Header, alles static: wird von Client und Launcher eingebunden (gleicher Name auf beiden Seiten). */
#ifndef SB_CLIENT_MUTEX_H
#define SB_CLIENT_MUTEX_H

#include <windows.h>
#include <wchar.h>

#define SBCM_ANY L"Local\\Steelbound-Client"
#define SBCM_NAME_CAP 64

/* Ordner normalisieren: voll, lang, '/' -> '\', ohne Schluss-'\' (ausser "C:\"), klein. 1 = ok. */
static __inline int sbcm_norm_dir(const wchar_t *dir, wchar_t *out, DWORD cap)
{
    wchar_t full[2048];
    wchar_t *p;
    DWORD n;
    size_t len;
    if (!dir || !dir[0] || cap < 4) {
        return 0;
    }
    n = GetFullPathNameW(dir, (DWORD)(sizeof full / sizeof full[0]), full, NULL);
    if (n == 0 || n >= sizeof full / sizeof full[0]) {
        return 0;
    }
    for (p = full; *p; p++) {
        if (*p == L'/') {
            *p = L'\\';
        }
    }
    n = GetLongPathNameW(full, out, cap);
    if (n == 0 || n >= cap) { /* Ordner fehlt o. ae.: voller Pfad wie er ist */
        if (wcslen(full) >= cap) {
            return 0;
        }
        wcscpy_s(out, cap, full);
    }
    len = wcslen(out);
    while (len > 3 && out[len - 1] == L'\\') {
        out[--len] = 0;
    }
    CharLowerBuffW(out, (DWORD)len);
    return 1;
}

/* Name des Mutex fuer einen Installationsordner (dir = Ordner der sb_ldr.exe). 1 = ok. */
static __inline int sbcm_name_dir(const wchar_t *dir, wchar_t *out, size_t cap)
{
    wchar_t nd[2048];
    unsigned long long h = 0xcbf29ce484222325ULL; /* FNV-1a 64 ueber die UTF-16-Einheiten (low, high) */
    const wchar_t *p;
    if (cap < SBCM_NAME_CAP || !sbcm_norm_dir(dir, nd, (DWORD)(sizeof nd / sizeof nd[0]))) {
        return 0;
    }
    for (p = nd; *p; p++) {
        h ^= (unsigned)(*p & 0xFF);
        h *= 0x100000001b3ULL;
        h ^= (unsigned)((*p >> 8) & 0xFF);
        h *= 0x100000001b3ULL;
    }
    return _snwprintf_s(out, cap, _TRUNCATE, SBCM_ANY L"-%016llx", h) > 0;
}

/* Wie sbcm_name_dir, aber mit dem Pfad der Programmdatei (Dateiname wird abgeschnitten). */
static __inline int sbcm_name_exe(const wchar_t *exe, wchar_t *out, size_t cap)
{
    wchar_t d[2048];
    wchar_t *s;
    if (!exe || !exe[0] || wcslen(exe) >= sizeof d / sizeof d[0]) {
        return 0;
    }
    wcscpy_s(d, sizeof d / sizeof d[0], exe);
    s = wcsrchr(d, L'\\');
    if (!s || (wcsrchr(d, L'/') && wcsrchr(d, L'/') > s)) {
        s = wcsrchr(d, L'/');
    }
    if (!s) {
        return 0;
    }
    *s = 0;
    return sbcm_name_dir(d, out, cap);
}

/* Gibt es einen Client mit diesem Mutex-Namen? (nur Existenz; SYNCHRONIZE, Handle sofort zu) */
static __inline int sbcm_exists(const wchar_t *name)
{
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (!h) {
        return 0; /* ERROR_FILE_NOT_FOUND = kein Client; andere Fehler (z. B. Zugriff) s. sbcm_exists_or_denied */
    }
    CloseHandle(h);
    return 1;
}

/* Wie sbcm_exists, zaehlt aber "Zugriff verweigert" (Objekt existiert, z. B. Client als Administrator) als laeuft. */
static __inline int sbcm_exists_or_denied(const wchar_t *name)
{
    if (sbcm_exists(name)) {
        return 1;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;
}

#endif /* SB_CLIENT_MUTEX_H */
