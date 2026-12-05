/* loc_bot_arm.h - W717 BOT-NOFIRE: Waffenarm-Nick zwischen LoC und Bot-KI (rein, ohne Spielspeicher; auch im bot_selftest S52).
 *
 * Spiel (B): Zielhebel y ist Lage, nicht Rate - Soll VT+0x278 = Hebel * 0,0061359 rad (W376, LOC_BOT.md §7), Hebel y > 0 -> VT+0x278 > 0.
 * FUN_000B8B00 baut daraus den Fadenkreuz-Strahl VT+0x348 = VT+0x39C + Rot(VT+0x278, Gier) * (0, 0, 2500 m) mit y = -sin(VT+0x278):
 * VT+0x278 positiv = Arm nach UNTEN (Lauf W717_h4, Zeilen "Lockroh"). Die KI rechnet den Nick als Hoehenwinkel (oben positiv). */
#pragma once
#include <math.h>

#define LOC_ARM_PITCH_PER_LEVER 0.0061359      /* rad VT+0x278 je Hebeleinheit y (Betrag) */
#define LOC_BOT_AIM_Y_PER_UNIT (-LOC_ARM_PITCH_PER_LEVER) /* KI: Hoehenwinkel je Hebeleinheit (Hebel y > 0 senkt den Arm) */

static __inline double loc_arm_elev(double vt278) { return -vt278; }   /* VT+0x278 -> Hoehenwinkel (oben positiv) */
static __inline double loc_arm_ray_y(double vt278) { return -sin(vt278); } /* y-Anteil des Spiel-Strahls (FUN_000B8B00) */
