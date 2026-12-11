/* W751 PUNCH-DIAG: NAT-Zuordnungsklasse aus den Beobachtungen der Relays (PING2/PONG2, PROTOKOLL.md "W751").
 *
 * Jedes Relay nennt die Absenderadresse, unter der es unseren UDP-Socket sieht.
 * - "sym": zwei Relays sehen verschiedene Zuordnungen (Port bzw. Adresse je Ziel = endpunkt-abhaengig, auch die meisten
 *   CGNAT). Reicht schon bei zwei Relays auf derselben IP (anderer Port). Die vom Treffpunkt gesehene Zuordnung gilt
 *   dann nicht fuer den Partner; Durchstich nur mit offenen/cone-Partnern ohne Portfilter oder ueber IPv6.
 * - "open": Zuordnung = eigene Adresse und eigener Port (keine Uebersetzung).
 * - "cone": dieselbe Zuordnung bei mindestens zwei Relays mit verschiedener IP (endpunkt-unabhaengig: der Partner
 *   erreicht uns ueber die vom Treffpunkt gemeldete Adresse).
 * - "unk": sonst (eine Beobachtung hinter NAT, nur Relays auf einer IP, keine Antwort von aelteren Diensten).
 * Rein (kein Zustand, keine Adressen im Ergebnis), damit Selbsttest, Client und spaeter die Anzeige (W753) dieselbe
 * Regel benutzen. Adressen in Netzbyte-Reihenfolge, Ports in Host-Reihenfolge; relay[i] = IP des i-ten Relays. */
#include "loc_tun.h"

int loctun_nat_classify(const uint32_t *ip, const uint16_t *port, const uint32_t *relay, int n, uint32_t own_ip,
                        uint16_t own_port)
{
    int i, k, ips = 0;
    if (!ip || !port || !relay || n <= 0) return LOCNAT_UNK;
    for (i = 1; i < n; i++) {
        if (ip[i] != ip[0] || port[i] != port[0]) return LOCNAT_SYM; /* verschiedene Zuordnung je Ziel */
    }
    if (own_ip && ip[0] == own_ip && port[0] == own_port) return LOCNAT_OPEN;
    for (i = 0; i < n && ips < 2; i++) { /* verschiedene Relay-IPs zaehlen (2 reichen) */
        int dup = 0;
        for (k = 0; k < i; k++) dup |= relay[k] == relay[i];
        if (!dup) ips++;
    }
    return ips >= 2 ? LOCNAT_CONE : LOCNAT_UNK;
}

const char *loctun_nat_name(int cls)
{
    switch (cls) {
    case LOCNAT_OPEN: return "open";
    case LOCNAT_CONE: return "cone";
    case LOCNAT_SYM: return "sym";
    default: return "unk";
    }
}
