/* loc_hostmig_rules.h - W540 HOSTMIG-MEM: Pruefung der Regeln des Hosts (rein; Transport, Spiel-Treiber, Selbsttest). */
#pragma once

/* Regeln aus dem Lobby-Zustand von steelnet (rules des Hosts): S[0..7] = Lager A/B, Sitze A/B, Modus, Mission,
 * Bestaetigung, Option; Wertebereiche wie die Host-Info des Originals (LOC_BOOT §49.2, loc_guard hostinfo_ok). */
static __inline int hmm_rules_ok(const unsigned char s[8])
{
    int a = (signed char)s[2], b = (signed char)s[3];
    return s[0] <= 3 && s[1] <= 3 && a >= 1 && b >= 0 && a + b <= 10 && s[4] <= 2 && s[5] < 0x1B && s[5] != 0x18 &&
           s[5] != 0x1A && s[6] <= 2 && s[7] <= 1;
}
/* Spielzeit des Regel-Menues in Spieltakten (20/s, 72000 = 60 min; 0x6CC3C0 = Obergrenze des Originals). */
static __inline int hmm_pt_ok(long pt) { return pt >= 1200 && pt <= 0x6CC3C0; }
/* Weitere Werte des Regel-Menues (FUN_000F3C80 / FUN_00104760 setzen sie zusammen mit der Spielzeit; der Host uebertraegt
 * sie beim Start an alle): hx[0] Spielzeit 0x307280, hx[1] 0x3067D4, hx[2] 0x3071C8, hx[3] 0x73AD00 (Strategiepunkte),
 * hx[4] 0x73ACDC. Ohne sie startet ein neuer Host mit 0 Strategiepunkten - niemand kann einsetzen (Labor W540 M2b). */
#define HMM_HX_N 5
static __inline int hmm_hx_ok(const long hx[HMM_HX_N])
{
    int i;
    if (!hmm_pt_ok(hx[0])) return 0;
    for (i = 1; i < HMM_HX_N; i++)
        if (hx[i] < 0 || hx[i] > 0x6CC3C0) return 0;
    return 1;
}
