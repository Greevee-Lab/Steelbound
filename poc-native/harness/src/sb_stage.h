/* sb_stage.h - W579 SB-ATMOS: Stage-Licht-Daten (Nebel, Licht, Schatten, Himmel) aus einem Override-Ordner
 * und Test-Haken fuer Vorher/Nachher-Bilder. Standard aus (Original). Quelltext ASCII. */
#ifndef SB_STAGE_H
#define SB_STAGE_H
#include <stddef.h>

/* [stage] stage_dir=<ordner>: liegt dort eine Datei gleichen Namens (STGDATnn.STG bzw. std*.stg), liefert NtCreateFile
 * sie statt der Spieldatei aus (nur lesend). drel = D:-Pfad relativ zur Wurzel. 1 = umgeleitet (host = Datei im
 * Ordner), 0 = Original. Merkt sich in jedem Fall die zuletzt geoeffnete Stage-Datei (fuer stage_ab). */
int sb_stage_redirect(const char *drel, char *host, size_t cap);

/* TEST(W579) [stage] stage_ab=<ordner1>|<ordner2>|...: im Present nach dem Screenshot-Block. Zu jedem Screenshot-
 * Zeitpunkt (screenshot_frame/_every) gilt Bild +0 = Original; Variante k (Werte aus <ordner k>\<Stage-Datei>,
 * nur Licht-/Nebel-/Schatten-/Himmelsfelder) wird fuer die Bilder +2k-1/+2k in die Spiel-Globals geschrieben,
 * Bild +2k als shot_<f>_s<k> gespeichert, danach Original zurueck. Nur SB1, nur Mission.
 * <ordner k>iew.txt: "far=.. far_sub=.. cell=.." (Rohwerte) bzw. W595 "pct=.. fog=.. azim=.. elev=.." (Regler-Werte
 * ueber sb_view). Der fruehere Dauer-Schalter stage_view ist in den Regler view_dist uebergegangen (W595). */
void sb_stage_ab_present(unsigned n);

#endif
