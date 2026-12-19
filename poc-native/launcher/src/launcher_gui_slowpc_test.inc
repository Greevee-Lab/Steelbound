/* launcher_gui_slowpc_test.inc - Testzugriff Langsamer-PC-Plan (spq_test_plan).
 * W939 V9: mechanisch aus launcher_gui_slowpc.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gui_slowpc.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* Selbsttest: Plan des Knopfs fuer den eben gezeigten Datensatz */
void spq_test_plan(int *orig, int *ipf)
{
    *orig = s_plan_orig;
    *ipf = s_plan_ipf;
}
