/* sb_rpf_atlas.h - W833 ISSUE-250: Erkennung des Schrift-/UI-Atlas mit REPLAY-Schriftzug und Spiel-Logo.
 *
 * W290 erkannte den Atlas am Inhalts-Hash der ganzen Textur (32f1c04c11f5ef59). Das Spiel hat aber drei
 * solche Atlanten (TEXOBJ-Eintraege 218/219/220, DXT3 256x256), einen je VT-Generation: Die HUD-Schrift
 * (linke Haelfte, Texel x < 112) ist je Generation anders gezeichnet, der Bereich mit REPLAY-Schriftzug und
 * Logo (Texel 176..256 x 160..256) ist in allen dreien Byte fuer Byte gleich. Mit dem Hash der ganzen Textur
 * galt nur die 1. Generation; VTs der 2./3. Generation zeigten Schriftzug und Logo trotz Schalter aus.
 *
 * Jetzt: Inhalts-Hash "sbt1" (wie tex_content_hash) nur ueber die DXT3-Bloecke dieses Bereichs. Offline
 * geprueft (EU-Disc, alle 64 DXT3-256x256-Texturen): genau die drei Atlanten haben diesen Bereichs-Hash.
 * Nur Hash-Zahl und Bereich stehen im Code, keine Textur.
 *
 * Nur statische Funktionen: von sb_remaster.c und render_selftest.c benutzt (der Selbsttest prueft damit
 * genau den Client-Code). Braucht sb_texhash.h davor. */
#ifndef SB_RPF_ATLAS_H
#define SB_RPF_ATLAS_H

#define RPF_ATLAS_CODE 14u /* DXT3 */
#define RPF_ATLAS_W 256u
#define RPF_ATLAS_H 256u
#define RPF_REG_X0 176u /* Bereich REPLAY-Schriftzug + Logo (Texel, Vielfache von 4) */
#define RPF_REG_Y0 160u
#define RPF_REG_W 80u
#define RPF_REG_H 96u
#define RPF_REGION_HASH 0x6e3f134cb871f869ull /* sbt1 des Bereichs, gleich in allen drei Atlanten (EU) */

/* Beginn des Bereichs in den DXT3-Daten (pitch = Bytes je Blockzeile, 16 Byte je Block). */
static const unsigned char *rpf_region_ptr(const void *pix, unsigned pitch)
{
    return (const unsigned char *)pix + (size_t)(RPF_REG_Y0 / 4u) * pitch + (size_t)(RPF_REG_X0 / 4u) * 16u;
}

/* sbt1-Hash des REPLAY-/Logo-Bereichs einer DXT3-256x256-Textur (Kopf mit Bereichsgroesse 80x96, Zeilen
 * ab rpf_region_ptr). 0 = Form passt nicht oder nicht lesbar. Python-Referenz: tools/pack/tests/test_rpf_atlas.py */
static unsigned long long rpf_region_hash(int kind, unsigned code, unsigned w, unsigned h, const void *pix,
                                          unsigned pitch)
{
    int ok = 0;
    unsigned long long hv;
    if (kind != 1 || code != RPF_ATLAS_CODE || w != RPF_ATLAS_W || h != RPF_ATLAS_H || !pix ||
        pitch < (RPF_ATLAS_W / 4u) * 16u) {
        return 0;
    }
    hv = tex_content_hash(1, RPF_ATLAS_CODE, RPF_REG_W, RPF_REG_H, rpf_region_ptr(pix, pitch), pitch, &ok);
    return ok ? hv : 0;
}

/* 1 = Textur ist ein Schrift-/UI-Atlas mit REPLAY-Schriftzug und Logo (jede VT-Generation).
 * rh (optional) = Bereichs-Hash, 0 wenn Form nicht passt oder nicht lesbar. */
static int rpf_atlas_match(int kind, unsigned code, unsigned w, unsigned h, const void *pix, unsigned pitch,
                           unsigned long long *rh)
{
    unsigned long long hv = rpf_region_hash(kind, code, w, h, pix, pitch);
    if (rh) { *rh = hv; }
    return hv != 0 && hv == RPF_REGION_HASH;
}

#endif
