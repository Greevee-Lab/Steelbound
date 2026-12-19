#pragma once
/* launcher_hwid.h - W826 HW-BIND (K41): PC-Hash fuer "ein PC - ein steelnet-Konto". Ehrlich benannt: feste,
 * oeffentliche Domaenentrennung (kein geheimes Salz) - H_c ist eine dauerhafte pseudonyme PC-Kennung; wer MachineGuid
 * und UUID kennt, kann ihn berechnen. Die SMBIOS-Tabelle wird gelesen, verwendet wird nur die System-UUID.
 *
 * Nur der Hash verlaesst den PC (Feld "hw" der Konto-API und des Spiel-Hello, PROTOKOLL.md W826). Merkmale:
 *   - MachineGuid (HKLM\SOFTWARE\Microsoft\Cryptography, 64-Bit-Sicht): Zufalls-GUID der Windows-Installation,
 *     keine Hardware-Seriennummer; bleibt bei Treiber-/Hardwaretausch und Funktionsupdates, neu nach Neuinstallation;
 *     unter Wine/Proton die GUID des Prefix (wineboot legt sie an, stabil solange das Prefix bleibt);
 *   - SMBIOS-System-UUID (Typ 1), nur wenn plausibel (nicht 00/FF, kein bekannter Platzhalter): trennt geklonte
 *     Windows-Abbilder auf verschiedenen Rechnern. Wine liefert eine feste UUID auch ohne lesbares DMI (gemessen
 *     Wine 9.0 unter WSL: Hash ueber Laeufe gleich, je Prefix verschieden).
 * Keine MAC-Adressen, Seriennummern von Platten/Board/CPU, Volumes oder Benutzernamen.
 * Ableitung: H_c = HMAC-SHA256(SHA256("steelnet-pc-bind-v1|Steelbound"), "v1|mg=<guid>|su=<uuid-hex|->")
 * - die steelnet-eigene Konstante sorgt nur dafuer, dass derselbe Wert nicht unveraendert bei anderen Diensten
 * auftaucht; der Dienst speichert ihn nur nochmals mit eigenem Pepper gehasht. Rohwerte werden nie geloggt,
 * nie gespeichert und nach der Ableitung geloescht. Quelltext ASCII. */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LHW_SRC_GUID 1   /* MachineGuid verwendet */
#define LHW_SRC_SMBIOS 2 /* SMBIOS-System-UUID verwendet */
#define LHW_SRC_TEST 4   /* Test-Haken SB_TEST_PC_SEED (nur Entwickler-Builds) */

/* Rein: MachineGuid-Text -> 36 Zeichen klein ("xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"), Klammern/Leerraum am Rand
 * erlaubt. 1 = gueltig. */
int lhw_norm_guid(const char *in, char out[37]);
/* Rein: SMBIOS-Rohdaten (RawSMBIOSData von GetSystemFirmwareTable 'RSMB') -> System-UUID (Typ 1, 16 Bytes wie
 * gespeichert). 1 = gefunden und plausibel; 0 = fehlt, abgeschnitten oder Platzhalter. Liest nie ausserhalb n. */
int lhw_smbios_uuid(const uint8_t *raw, size_t n, uint8_t uuid[16]);
/* Rein: 1 = UUID taugt als Merkmal (nicht alle Bytes gleich, kein bekannter Board-Platzhalter). */
int lhw_uuid_plausible(const uint8_t uuid[16]);
/* Rein: H_c aus den Merkmalen (guid normalisiert oder "" , uuid oder NULL). 1 = ok (mind. ein Merkmal). */
int lhw_derive(const char *guid, const uint8_t *uuid, char out[65]);
/* PC-Hash dieses Rechners (je Prozess einmal ermittelt). 1 = ok, out = 64 Hex klein; 0 = kein stabiles Merkmal
 * (dann sendet der Launcher kein "hw"; ein Dienst mit Pflicht antwortet hw_required). src (darf NULL sein):
 * LHW_SRC_*-Maske. */
int lhw_pc_hash(char out[65], int *src);
/* W826 (M1): kurze PC-Referenz fuer den Hilfeweg bei pc_bound: erste 16 Hex von
 * HMAC-SHA256(SHA256("steelnet-pc-ref-v1|Steelbound"), hw) als "ABCD-EF01-2345-6789". Die Verwaltung findet den PC
 * damit nur mit ihrem Pepper; ohne ihn ist die Referenz wertlos und verraet nichts ueber hw. Rein: aus hw (64 Hex).
 * 1 = ok. */
int lhw_ref_from_hash(const char *hw, char out[20]);
/* Referenz dieses PCs (aus lhw_pc_hash). 1 = ok, 0 = kein PC-Hash (out = "-"). */
int lhw_pc_ref(char out[20]);
/* R4: Platzhalter {ref} in einem (uebersetzten) Text als Text ersetzen - der Text ist nie Formatstring. Ohne
 * Platzhalter: "<Text> (<ref>)". */
void lhw_fill_ref(const char *tmpl, const char *ref, char *out, size_t cap);
/* Selbsttest: lacc_selftest (launcher_account_net.c, Fall "W826"). */

#ifdef __cplusplus
}
#endif
