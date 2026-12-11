/* sb_gpumem.c - W780 GPU-VRAM-32BIT: eigener Grafikspeicher als 64-Bit-Wert (Beschreibung s. sb_gpumem.h). */
#include "sb_gpumem.h"

/* Abbild der benoetigten Teile aus d3dkmthk.h (Windows SDK, shared/), Felder und Reihenfolge unveraendert. */
typedef UINT sbgm_handle_t; /* D3DKMT_HANDLE */
typedef struct {
    LUID AdapterLuid;
    sbgm_handle_t hAdapter;
} sbgm_open_luid_t; /* D3DKMT_OPENADAPTERFROMLUID */
typedef struct {
    sbgm_handle_t hAdapter;
    int Type; /* KMTQUERYADAPTERINFOTYPE */
    void *pPrivateDriverData;
    UINT PrivateDriverDataSize;
} sbgm_query_t; /* D3DKMT_QUERYADAPTERINFO */
typedef struct {
    sbgm_handle_t hAdapter;
} sbgm_close_t; /* D3DKMT_CLOSEADAPTER */
typedef struct {
    unsigned long long DedicatedVideoMemorySize;
    unsigned long long DedicatedSystemMemorySize;
    unsigned long long SharedSystemMemorySize;
} sbgm_segsize_t; /* D3DKMT_SEGMENTSIZEINFO */
#define SBGM_KMTQAITYPE_GETSEGMENTSIZE 3

typedef char sbgm_chk_open[sizeof(sbgm_open_luid_t) == 12 ? 1 : -1];
typedef char sbgm_chk_seg[sizeof(sbgm_segsize_t) == 24 ? 1 : -1];
typedef char sbgm_chk_query[sizeof(sbgm_query_t) == 3 * sizeof(UINT) + sizeof(void *) ? 1 : -1];

typedef LONG(WINAPI *sbgm_open_fn)(sbgm_open_luid_t *);
typedef LONG(WINAPI *sbgm_query_fn)(const sbgm_query_t *);
typedef LONG(WINAPI *sbgm_close_fn)(const sbgm_close_t *);

static sbgm_open_fn s_open;
static sbgm_query_fn s_query;
static sbgm_close_fn s_close;
static volatile LONG s_init; /* 0 = noch nicht, 1 = geladen (Zeiger ggf. NULL) */

static void sbgm_load(void)
{
    HMODULE g;
    if (s_init) { return; }
    g = LoadLibraryW(L"gdi32.dll"); /* bleibt geladen (Systembibliothek, in GUI-Prozessen ohnehin da) */
    if (g) {
        sbgm_open_fn o = (sbgm_open_fn)(void *)GetProcAddress(g, "D3DKMTOpenAdapterFromLuid");
        sbgm_query_fn q = (sbgm_query_fn)(void *)GetProcAddress(g, "D3DKMTQueryAdapterInfo");
        sbgm_close_fn c = (sbgm_close_fn)(void *)GetProcAddress(g, "D3DKMTCloseAdapter");
        if (o && q && c) {
            s_open = o;
            s_query = q;
            s_close = c;
        }
    }
    InterlockedExchange(&s_init, 1);
}

/* D3DKMT: Segmentgroessen des Adapters. 1 = ok. */
static int sbgm_kmt(const LUID *luid, unsigned long long *ded)
{
    sbgm_open_luid_t op;
    sbgm_query_t q;
    sbgm_close_t cl;
    sbgm_segsize_t ss;
    LONG st;
    *ded = 0;
    if (!luid) { return 0; }
    sbgm_load();
    if (!s_open || !s_query || !s_close) { return 0; }
    ZeroMemory(&op, sizeof op);
    op.AdapterLuid = *luid;
    if (s_open(&op) < 0 || !op.hAdapter) { return 0; }
    ZeroMemory(&ss, sizeof ss);
    q.hAdapter = op.hAdapter;
    q.Type = SBGM_KMTQAITYPE_GETSEGMENTSIZE;
    q.pPrivateDriverData = &ss;
    q.PrivateDriverDataSize = (UINT)sizeof ss;
    st = s_query(&q);
    cl.hAdapter = op.hAdapter;
    s_close(&cl);
    if (st < 0) { return 0; }
    *ded = ss.DedicatedVideoMemorySize;
    return 1;
}

unsigned long long sb_gpumem_pick(int kmt_ok, unsigned long long kmt_ded, unsigned long long desc_ded, unsigned desc_bits,
                                  int *src)
{
    if (src) { *src = SB_GM_SRC_NONE; }
    if (kmt_ok && kmt_ded) {
        if (src) { *src = SB_GM_SRC_KMT; }
        return kmt_ded;
    }
    /* DXGI nur mit 64-Bit-SIZE_T: mit 32 Bit kann jeder Wert unter 4 GB ein abgeschnittener groesserer sein */
    if (desc_bits >= 64u && desc_ded) {
        if (src) { *src = SB_GM_SRC_DESC64; }
        return desc_ded;
    }
    return 0;
}

int sb_gpumem_query(const LUID *luid, SIZE_T desc_ded, sb_gpumem_t *o)
{
    unsigned long long k = 0;
    int ok = sbgm_kmt(luid, &k);
    o->ded = sb_gpumem_pick(ok, k, (unsigned long long)desc_ded, (unsigned)(sizeof(SIZE_T) * 8u), &o->src);
    return o->ded != 0;
}

unsigned sb_gpumem_mb(unsigned long long bytes)
{
    unsigned long long mb = bytes >> 20;
    return mb > 0xFFFFFFFFull ? 0xFFFFFFFFu : (unsigned)mb;
}

const char *sb_gpumem_src_name(int src)
{
    return src == SB_GM_SRC_KMT ? "kmt" : src == SB_GM_SRC_DESC64 ? "dxgi64" : "unbekannt";
}

void sb_gpumem_photo_limits(unsigned long long ded, double *res_max, double *total_max)
{
    *res_max = 2048.0 * 1048576.0;
    *total_max = 3.0e9;
    if (ded) {
        double vram = (double)ded, r = vram * 0.25, t = vram * 0.6;
        if (r < 128.0 * 1048576.0) { r = 128.0 * 1048576.0; }
        if (r < *res_max) { *res_max = r; }
        if (t < 256.0 * 1048576.0) { t = 256.0 * 1048576.0; }
        if (t < *total_max) { *total_max = t; }
    }
}
