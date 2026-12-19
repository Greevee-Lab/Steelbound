/* launcher_xmas_test.inc - Testzugriffe Weihnachts-Skin (xmas_test_*).
 * W939 V9: mechanisch aus launcher_xmas.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_xmas.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* Selbsttest: n Bilder wie der Takt (ohne Sichtbarkeitsbedingung, Fenster liegt ausserhalb des Bildschirms);
 * Rueckgabe = mittlere Zeit je Bild in Mikrosekunden (-1 = Skin nicht aktiv). */
double xmas_test_ticks(int n)
{
    LARGE_INTEGER f, a, b;
    int i;
    if (!g_hwnd || !prepare()) {
        return -1.0;
    }
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    for (i = 0; i < n; i++) {
        prepare();
        tick_frame((double)XMAS_TICK_MS / 1000.0);
    }
    QueryPerformanceCounter(&b);
    return n > 0 ? (double)(b.QuadPart - a.QuadPart) * 1e6 / (double)f.QuadPart / n : 0.0;
}
/* Selbsttest: Anzahl Flocken, Flocke i (Mitte, Pixel), Schneeflaeche. */
int xmas_test_flakes(void)
{
    return s_nfl;
}

void xmas_test_flake(int i, float *x, float *y)
{
    *x = flake_x(&s_fl[i]);
    *y = s_fl[i].y;
}

void xmas_test_area(RECT *r)
{
    snow_area(r);
}
