/* loc_lsarb_selftest.c - LOC-LOCKSTEP-ARBITER: Selbsttest des Pufferreglers (src/loc_lsarb.c, Faelle tests/loc_lsarb_cases.c).
 * W887: bis dahin Teil von loc_rbi_selftest (Rollback, ausgebaut - docs/ROLLBACK_ARCHIV.md). Nur Zahlen, kein Netz. */
#include <stdio.h>

int lsarb_selftest(int *ok); /* tests/loc_lsarb_cases.c */

int main(void)
{
    int ok = 0, fail;
    printf("loc_lsarb_selftest (LOC-LOCKSTEP-ARBITER)\n");
    fail = lsarb_selftest(&ok);
    printf("loc_lsarb_selftest: %d OK, %d Fehler -> %s\n", ok, fail, fail ? "FEHLER" : "OK");
    return fail ? 1 : 0;
}
