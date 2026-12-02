#pragma once
/* sb_packtag.h - W593 PACK-HUD-CRISP: Ersatz-Texturen aus Texturpaketen am SRV markieren.
 *
 * sb_remaster.c markiert jede HD-Ersatz-SRV (hd_lookup, hd_atlas) per SetPrivateData; der Shading-Pfad
 * fragt beim Sampler-Bau (render_shade.c, nur mit aktivem Ersatz) per GetPrivateData ab. Die Marke lebt
 * am D3D-Objekt selbst: kein Zeiger-Register, keine veralteten Eintraege nach Cache-Verdraengung oder
 * Wiederverwendung der Adresse. Ohne Texturpaket wird nie markiert -> Original bitgleich.
 * Header-only, damit render_selftest (ohne sb_remaster.c) dieselben Funktionen prueft. */
#ifndef COBJMACROS
#define COBJMACROS /* vor dem ersten d3d11.h-Include noetig (C-Makros ID3D11..._SetPrivateData) */
#endif
#include <d3d11.h>

/* {5B0F3A93-7C21-4E6B-9D4A-57E3B9C1A593} */
static const GUID SB_PACKTAG_GUID = { 0x5b0f3a93, 0x7c21, 0x4e6b, { 0x9d, 0x4a, 0x57, 0xe3, 0xb9, 0xc1, 0xa5, 0x93 } };

/* Marke setzen (1 Byte "P"). Rueckgabe 1 = gesetzt. */
static __inline int sb_packtag_set(ID3D11ShaderResourceView *s)
{
    unsigned char v = 'P';
    if (!s) { return 0; }
    return SUCCEEDED(ID3D11ShaderResourceView_SetPrivateData(s, &SB_PACKTAG_GUID, 1u, &v)) ? 1 : 0;
}

/* 1 = SRV traegt die Pack-Marke. */
static __inline int sb_packtag_get(ID3D11ShaderResourceView *s)
{
    unsigned char v = 0;
    UINT n = 1u;
    if (!s) { return 0; }
    if (FAILED(ID3D11ShaderResourceView_GetPrivateData(s, &SB_PACKTAG_GUID, &n, &v))) { return 0; }
    return n == 1u && v == 'P';
}
