/* loc_wpreset_file.h - W873 LOADOUT-DEFAULTS (#263): Waffensaetze TYPE A/B/C in eine vorhandene LoC-Pilotdatei
 * (CAMPUSER/LIVEUSER/LINKUSER) schreiben - rein, ohne Spielspeicher (Launcher "Jetzt uebernehmen", Selbsttests).
 *
 * Datei (B, Dekompilat FUN_000A4B80 = Laden): 0x18 B Kopf + Pilotblock 0x131F0 B. Kopf = u32 Dateigroesse + 20 B
 * Signatur (XCalculateSignature ueber den Block). Das Spiel laedt nur, wenn Groesse und Signatur stimmen. Im Client
 * liefert XcHMAC/XcSHA den Null-Digest (krnl_loc.c, kernel_hle.c), jede Datei des Clients traegt also 20 Nullbytes und
 * bleibt nach einer Aenderung des Blocks gueltig. Eine Datei mit anderer Signatur (z. B. von einer echten Xbox) laedt
 * der Client ohnehin nicht; sie wird nicht angefasst (LWPF_E_SIG).
 *
 * Geschrieben werden nur TYPE A/B/C (Felder 0..5 und 10, lwp_store); CUSTOM, Optionen, Farben und alles andere
 * bleiben. Ungueltige Eintraege (lwp_build) bleiben wie in der Datei. VT-Tabellen: lwp_vt_from_rom (loc_wpreset_vt.h). */
#ifndef LOC_WPRESET_FILE_H
#define LOC_WPRESET_FILE_H

#include "loc_wpreset_rule.h"
#include "loc_wpreset_vt.h"

#define LWPF_HDR 0x18u
#define LWPF_BLOCK 0x131F0u
#define LWPF_SIZE (LWPF_HDR + LWPF_BLOCK)

enum { LWPF_OK = 0, LWPF_E_SIZE = -1, LWPF_E_HDR = -2, LWPF_E_SIG = -3 };

/* Spieltabelle eines VT aus der eingebauten Tabelle. 0 = VT ohne Listen. */
static int lwp_vt_from_rom(int vt, lwp_vt *v)
{
    const lwp_vt_rom *r;
    int b, i;
    memset(v, 0, sizeof *v);
    if (vt < 0 || vt >= LWP_NVT) return 0;
    r = &k_lwp_vt_rom[vt];
    if (!r->n[0] || !r->n[1] || !r->n[2]) return 0;
    for (b = 0; b < 3; b++) {
        v->n[b] = r->n[b];
        memcpy(v->list[b], r->list[b], r->n[b]);
    }
    for (i = 0; i < 6; i++) {
        v->fixed[i] = r->fixed[i];
        v->factory[i] = r->factory[i];
    }
    for (b = 0; b < 2; b++)
        for (i = 0; i < LWP_LIST_MAX; i++) v->filt[b][i] = (uint8_t)((r->filt[b] >> i) & 1u);
    return 1;
}

/* Gleichheit zweier VT-Tabellen in allem, was lwp_build liest (Filter nur fuer Waffen der Listen). 1 = gleich. */
static int lwp_vt_same(const lwp_vt *a, const lwp_vt *b)
{
    int k, i;
    for (k = 0; k < 3; k++)
        if (a->n[k] != b->n[k] || memcmp(a->list[k], b->list[k], (size_t)a->n[k]) != 0) return 0;
    if (memcmp(a->fixed, b->fixed, 6) != 0 || memcmp(a->factory, b->factory, 6) != 0) return 0;
    for (k = 0; k < 2; k++)
        for (i = 0; i < a->n[k]; i++) {
            const uint8_t w = a->list[k][i];
            if (w < LWP_LIST_MAX && a->filt[k][w] != b->filt[k][w]) return 0;
        }
    return 1;
}

/* Kopf pruefen: Groesse, Groessenfeld, Null-Signatur (Client). */
static int lwpf_check(const uint8_t *d, size_t n)
{
    uint32_t sz;
    size_t i;
    if (n != LWPF_SIZE) return LWPF_E_SIZE;
    memcpy(&sz, d, 4);
    if (sz != LWPF_SIZE) return LWPF_E_HDR;
    for (i = 4; i < LWPF_HDR; i++)
        if (d[i] != 0) return LWPF_E_SIG;
    return LWPF_OK;
}

/* Tabelle in den Puffer einer Pilotdatei schreiben (Kopf vorher pruefen). *set = gesetzte Saetze, *bad = ungueltige
 * Eintraege (bleiben), *chg = Saetze, deren Bytes sich geaendert haben. getvt: VT-Tabelle (NULL = eingebaut). */
static void lwpf_apply(uint8_t *d, const lwp_entry *e, int ne, int (*getvt)(int vt, lwp_vt *v), int *set, int *bad,
                       int *chg)
{
    uint8_t *blk = d + LWPF_HDR + LWP_OFF;
    int i;
    *set = *bad = *chg = 0;
    for (i = 0; i < ne; i++) {
        lwp_vt v;
        uint16_t idx[6], t;
        uint8_t before[LWP_SET_U16 * 2];
        uint8_t *p = blk + e[i].vt * LWP_VT_BYTES + e[i].type * LWP_SET_U16 * 2;
        if (!(getvt ? getvt(e[i].vt, &v) : lwp_vt_from_rom(e[i].vt, &v)) || !lwp_build(&e[i], &v, idx, &t, NULL, 0)) {
            (*bad)++;
            continue;
        }
        memcpy(before, p, sizeof before);
        lwp_store(blk + e[i].vt * LWP_VT_BYTES, e[i].type, idx, t);
        (*set)++;
        if (memcmp(before, p, sizeof before) != 0) (*chg)++;
    }
}

/* W892 SHARE: TYPE A/B/C aller VTs mit Listen aus dem Puffer einer Pilotdatei lesen (Kopf vorher pruefen) - fuer
 * "Export..." (nur lesen). Indizes -> Waffen-IDs ueber die Listen des VT; ein Satz wird nur geliefert, wenn er die
 * Regel erfuellt (lwp_build) und dieselben Indizes ergibt (sonst *bad++, z. B. unbekannte Bytes). Rueckgabe Anzahl. */
static int lwpf_read(const uint8_t *d, lwp_entry *out, int cap, int *bad)
{
    const uint8_t *blk = d + LWPF_HDR + LWP_OFF;
    int vt, t, s, n = 0;
    *bad = 0;
    for (vt = 0; vt < 32; vt++) {
        lwp_vt v;
        if (!lwp_vt_from_rom(vt, &v)) continue;
        for (t = 0; t < 3; t++) {
            const uint8_t *p = blk + vt * LWP_VT_BYTES + t * LWP_SET_U16 * 2;
            uint16_t idx[6], ti, chk[6], tc;
            lwp_entry e;
            int ok = 1;
            memset(&e, 0, sizeof e);
            for (s = 0; s < 6; s++) {
                const int b = s < 3 ? 0 : 1;
                memcpy(&idx[s], p + s * 2, 2);
                if (idx[s] >= v.n[b] || v.list[b][idx[s]] == 0xFE) ok = 0;
                else e.w[s] = v.list[b][idx[s]];
            }
            memcpy(&ti, p + LWP_TANK_FIELD * 2, 2);
            if (ti >= v.n[2] || v.list[2][ti] == 0xFE) ok = 0;
            else e.tank = v.list[2][ti];
            e.vt = (uint8_t)vt;
            e.type = (uint8_t)t;
            if (!ok || !lwp_build(&e, &v, chk, &tc, NULL, 0) || memcmp(chk, idx, sizeof idx) != 0 || tc != ti) {
                (*bad)++;
                continue;
            }
            if (n < cap) out[n++] = e;
        }
    }
    return n;
}

/* FNV-1a 64 (Aenderungserkennung fuer "Rueckgaengig", keine Sicherheitsfunktion). */
static uint64_t lwpf_fnv(const uint8_t *d, size_t n)
{
    uint64_t h = 14695981039346656037ULL; /* 0xCBF29CE484222325 */
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= d[i];
        h *= 1099511628211ULL;
    }
    return h;
}

#endif
