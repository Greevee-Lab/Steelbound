/* loc_ray.c - W724 LOC-GUARDPAGE: Kollisionsstrahl FUN_00094B90 von Line of Contact.
 *
 * Ursache (Nutzerabsturz 4.12., Bot-Match, 0x80000001 bei RIP 0x94CA5): Der Strahl blendet das "ignorierte Objekt"
 * aus, indem er dessen Modell-Id (Objekttabelle + Index * 0x60 + 8) merkt, 0xFFFF eintraegt und am Ende zurueck-
 * schreibt - ohne Bereichspruefung (Regeln und Belege: loc_ray_rule.h, docs/loc/LOC_BOT.md §9). Ein Index ausserhalb
 * der Tabelle liest/schreibt auf der Xbox ein beliebiges Wort im flachen RAM (und stellt es wieder her), im Client
 * hinter der Host-Anforderung der Tabelle -> Schutzseite eines fremden Thread-Stapels (0x80000001) oder Zugriffs-
 * verletzung. Wie W277 (Bodenmaterial-Index 0x7FFF, gleiche Tabelle).
 *
 * Behebung (Xbox-Verhalten nachgebildet): Liegt der Index nicht in der Tabelle, laufen Merken/Eintragen/
 * Zurueckschreiben auf ein eigenes Ersatzwort statt hinter die Tabelle. Der Strahl rechnet damit genau wie auf der
 * Xbox (dort traf das Ausblenden ebenfalls kein Objekt der Tabelle). Der Rueckschreibpfad (0x950D1: Tabelle +
 * gemerkter Versatz + 8) bleibt unveraendert und trifft so dasselbe Ersatzwort. Indizes in der Tabelle: bitgleich.
 * Eigene Strahlen (Bots, loc_ray_cast) nur mit endlichen Koordinaten im Bereich (Rasterzelle ohne Ueberlauf). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_ray.h"
#include "loc_ray_rule.h"
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;
typedef int(__cdecl *loc_ray_fn)(const float *from, const float *to, int a3, u32 mask, int ignore, int flags);

static volatile uint16_t s_ray_sink[2]; /* Ersatzwort fuer Indizes ausserhalb der Tabelle (Inhalt ohne Bedeutung) */
static volatile LONG s_ign_out, s_rejected;

#define LOC_RAY_NOTE_MAX 16
static struct { u32 caller, ign; } s_note[LOC_RAY_NOTE_MAX];
static volatile LONG s_note_n;
static CRITICAL_SECTION s_note_cs;
static volatile LONG s_note_cs_init;

/* Aus dem Stub (Spiel-Thread): je (Aufrufer, Index) eine Logzeile, hoechstens LOC_RAY_NOTE_MAX. */
static void __cdecl loc_ray_ign_note(u32 ign, u32 caller)
{
    LONG i, n;
    InterlockedIncrement(&s_ign_out);
    if (InterlockedCompareExchange(&s_note_cs_init, 1, 0) == 0) {
        InitializeCriticalSection(&s_note_cs);
        InterlockedExchange(&s_note_cs_init, 2);
    }
    while (s_note_cs_init != 2) Sleep(0);
    EnterCriticalSection(&s_note_cs);
    n = s_note_n;
    for (i = 0; i < n; i++)
        if (s_note[i].caller == caller && s_note[i].ign == ign) break;
    if (i == n && n < LOC_RAY_NOTE_MAX) {
        s_note[n].caller = caller;
        s_note[n].ign = ign;
        s_note_n = n + 1;
        HLOG_I("LOCRAY: Strahl 0x94B90 von 0x%X mit ignoriertem Objekt %u ausserhalb der Objekttabelle (%u Eintraege) "
               "- ohne Ausblenden wie auf der Xbox (W724)", caller - 5u, ign, *(volatile u32 *)(uintptr_t)LOC_RAY_OBJN);
    }
    LeaveCriticalSection(&s_note_cs);
}

/* Ersetzt 0x94C9F..0x94CB6 (24 Byte):
 *   mov ecx,[0x2F70AC]; mov bp,[eax+ecx+8]; sub esi,ebx; mov [esp+0x48],eax; mov word [eax+ecx+8],0xFFFF
 * EAX = Index * 0x60 (Versatz), Index = Argument 5 bei [esp+0x1A8C], Ruecksprung bei [esp+0x1A78] (Rahmen 0x1A68 +
 * 4 gesicherte Register). Danach (0x94CB7) setzt das Spiel EAX und die Flags neu. */
__declspec(naked) void loc_ray_ign_guard(void)
{
    __asm {
        mov ecx, dword ptr ds:[0x2F70AC]
        sub esi, ebx
        push edx
        mov edx, dword ptr [esp + 0x1A90]
        cmp edx, dword ptr ds:[0x30675C]
        pop edx
        jae outside
        mov bp, word ptr [eax + ecx + 8]
        mov dword ptr [esp + 0x48], eax
        mov word ptr [eax + ecx + 8], 0xFFFF
        push 0x94CB7
        ret
    outside:
        pushad
        push dword ptr [esp + 0x20 + 0x1A78]
        push dword ptr [esp + 0x24 + 0x1A8C]
        call loc_ray_ign_note
        add esp, 8
        popad
        lea eax, s_ray_sink
        sub eax, ecx
        sub eax, 8
        mov dword ptr [esp + 0x48], eax
        mov bp, word ptr [eax + ecx + 8]
        mov word ptr [eax + ecx + 8], 0xFFFF
        push 0x94CB7
        ret
    }
}

uint32_t loc_ray_ign_outside_count(void) { return (uint32_t)s_ign_out; }
uint32_t loc_ray_rejected_count(void) { return (uint32_t)s_rejected; }

int loc_ray_cast(const float *from, const float *to, int a3, uint32_t mask, int ignore, int flags)
{
    if (!loc_ray_point_ok(from) || !loc_ray_point_ok(to)) {
        if (InterlockedIncrement(&s_rejected) <= 4)
            HLOG_W("LOCRAY: eigener Strahl mit ungueltiger Koordinate abgewiesen (kein Aufruf, W724)");
        return 0;
    }
    return ((loc_ray_fn)(uintptr_t)LOC_RAY_FN)(from, to, a3, mask, ignore, flags);
}

/* ================= DIAG: Selbsttest im laufenden Spiel ================= */
#define LR_REC 0x57BAF8u   /* Ergebnissatz Klasse 0x80000000: +0 Trefferpunkt f32 x3, +0x60 Objekt */
#define LR_ROWS 0x306C6Cu  /* Rasterzellen (100 m) */
#define LR_COLS 0x3069DCu

static u32 lr_rd32(u32 va) { return *(volatile u32 *)(uintptr_t)va; }
static uint16_t lr_rd16(u32 va) { return *(volatile uint16_t *)(uintptr_t)va; }

typedef struct {
    int r;
    float hit[3];
    u32 obj;
} lr_res_t;

static lr_res_t lr_ray(const float *a, const float *b, u32 mask, u32 ign, int flags)
{
    lr_res_t o;
    memset(&o, 0, sizeof o);
    o.r = ((loc_ray_fn)(uintptr_t)LOC_RAY_FN)(a, b, 0, mask, (int)ign, flags);
    if (o.r && mask == 0x80000000u) {
        memcpy(o.hit, (const void *)(uintptr_t)LR_REC, sizeof o.hit);
        o.obj = lr_rd32(LR_REC + 0x60u) & 0xFFFFu;
    }
    return o;
}

static int lr_same(const lr_res_t *x, const lr_res_t *y)
{
    return x->r == y->r && (!x->r || (x->obj == y->obj && memcmp(x->hit, y->hit, sizeof x->hit) == 0));
}

void loc_ray_selftest_run(void)
{
    static int done;
    u32 t = lr_rd32(LOC_RAY_OBJT), n = lr_rd32(LOC_RAY_OBJN), rows = lr_rd32(LR_ROWS), cols = lr_rd32(LR_COLS);
    u32 free_ix = 0xFFFFFFFFu, used_ix = 0xFFFFFFFFu, i, out0, rej0;
    int pass = 0, total = 0, k, f;
    float mx, mz, y = 500000.0f;
    char fails[160] = "";
#define LR_CHECK(c, name)                                                                                      \
    do {                                                                                                       \
        total++;                                                                                               \
        if (c) pass++;                                                                                         \
        else if (strlen(fails) + strlen(name) + 2 < sizeof fails) { strcat_s(fails, sizeof fails, " ");       \
            strcat_s(fails, sizeof fails, name); }                                                              \
    } while (0)
    if (done || !g_cfg.loc_ray_selftest) return;
    done = 1;
    if (!t || !n || n > 0xFFFFu || !rows || !cols || rows > 4096u || cols > 4096u) {
        HLOG_W("LOCRAY-SELFTEST: Spielstand unvollstaendig (Tabelle 0x%X, %u Eintraege, Raster %ux%u) - entfaellt", t, n,
               cols, rows);
        return;
    }
    for (i = n; i-- > 0;) { /* unbenutzter Eintrag (+0 == 0): Ausblenden wirkungslos -> Vergleichsbasis */
        if (lr_rd16(t + i * 0x60u) == 0) { free_ix = i; break; }
    }
    for (i = 0; i < n; i++) {
        if (lr_rd16(t + i * 0x60u) != 0) { used_ix = i; break; }
    }
    { /* Was liegt im Client hinter der Tabelle (Zieladresse des Ausblendens bei Index n, 0x1000, 0x7FFF, 0xFFFF)? */
        static const u32 k_ix[4] = { 0, 0x1000u, 0x7FFFu, 0xFFFFu };
        char ln[400] = "";
        int o = 0;
        for (k = 0; k < 4; k++) {
            u32 ix = k ? k_ix[k] : n, va = t + ix * 0x60u + 8u;
            MEMORY_BASIC_INFORMATION mi;
            memset(&mi, 0, sizeof mi);
            VirtualQuery((LPCVOID)(uintptr_t)va, &mi, sizeof mi);
            int r = _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " [%u]=0x%08X %s/%s%s/%s", ix, va,
                                mi.State == MEM_COMMIT ? "belegt" : mi.State == MEM_RESERVE ? "reserviert" : "frei",
                                (mi.Protect & 0xFFu) == PAGE_NOACCESS ? "keinzugriff" : mi.Protect ? "lesbar" : "-",
                                (mi.Protect & PAGE_GUARD) ? "+SCHUTZSEITE" : "",
                                mi.Type == MEM_PRIVATE ? "privat" : mi.Type == MEM_IMAGE ? "abbild" : mi.Type == MEM_MAPPED ? "abgebildet" : "-");
            if (r < 0) break;
            o += r;
        }
        HLOG_I("LOCRAY-SELFTEST: Objekttabelle 0x%08X..0x%08X (%u x 0x60), Ziel des Ausblendens:%s", t, t + n * 0x60u, n, ln);
    }
    { /* Waffen, deren Einschlag FUN_000D0F40 (Typ 13, Tabelle 0x277F10, Ignorier-Festwert 0x1000) nutzt */
        char ln[700] = "";
        int o = 0, blk;
        for (blk = 0; blk < 2; blk++) {
            u32 tab = lr_rd32(0x6D8170u + 4u * (u32)blk), cnt = lr_rd32(0x6D8180u + 4u * (u32)blk);
            for (i = 0; tab && i < cnt && i < 512u; i++) {
                if (*(volatile uint8_t *)(uintptr_t)(tab + i * 0x54u + 0x31u) == 13u) {
                    int r = _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %s%u", blk ? "N" : "H", i);
                    if (r < 0) break;
                    o += r;
                }
            }
        }
        HLOG_I("LOCRAY-SELFTEST: Waffen mit Einschlag Typ 13 (Ignorier 0x1000):%s", o ? ln : " keine");
        o = 0;
        ln[0] = 0;
        for (blk = 0; blk < 2; blk++) { /* Einschlag-Typ je Waffe (+0x31) */
            u32 tab = lr_rd32(0x6D8170u + 4u * (u32)blk), cnt = lr_rd32(0x6D8180u + 4u * (u32)blk);
            for (i = 0; tab && i < cnt && i < 64u; i++) {
                int r = _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %s%u:%u", blk ? "N" : "H", i,
                                    *(volatile uint8_t *)(uintptr_t)(tab + i * 0x54u + 0x31u));
                if (r < 0) break;
                o += r;
            }
        }
        HLOG_I("LOCRAY-SELFTEST: Einschlag-Typen:%s", ln);
    }
    mx = (float)cols * 10000.0f;
    mz = (float)rows * 10000.0f;
    out0 = loc_ray_ign_outside_count();
    rej0 = loc_ray_rejected_count();
    __try {
        /* 1. Diagonale ueber die Karte in 5 m (Objekte) und senkrecht (Gelaende + Objekte): Indizes ausserhalb wie
         *    ein wirkungsloser Index in der Tabelle, Ersatzwort statt Speicher hinter der Tabelle. */
        static const u32 k_out_fix[] = { 0x7FFFu, 0xFFFFu, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
        float a[3], b[3], v0[3], v1[3];
        u32 outs[8];
        int nout = 0;
        lr_res_t base, base_v, r;
        a[0] = mx * 0.1f; a[1] = 500.0f; a[2] = mz * 0.1f;
        b[0] = mx * 0.9f; b[1] = 500.0f; b[2] = mz * 0.9f;
        v0[0] = v1[0] = mx * 0.5f; v0[2] = v1[2] = mz * 0.5f; v0[1] = y; v1[1] = -y;
        outs[nout++] = n;
        outs[nout++] = n + 1u;
        if (n <= 0x1000u) outs[nout++] = 0x1000u;
        for (k = 0; k < (int)(sizeof k_out_fix / sizeof k_out_fix[0]); k++)
            if (k_out_fix[k] >= n) outs[nout++] = k_out_fix[k];
        if (free_ix != 0xFFFFFFFFu) {
            uint16_t w0 = lr_rd16(t + free_ix * 0x60u + 8u);
            base = lr_ray(a, b, 0x80000000u, free_ix, 0);
            base_v = lr_ray(v0, v1, 0x40000000u, free_ix, 0x1200);
            LR_CHECK(lr_rd16(t + free_ix * 0x60u + 8u) == w0, "frei-zurueck");
            for (k = 0; k < nout; k++) {
                r = lr_ray(a, b, 0x80000000u, outs[k], 0);
                LR_CHECK(lr_same(&r, &base), "aussen-waagrecht");
                r = lr_ray(v0, v1, 0x40000000u, outs[k], 0x1200);
                LR_CHECK(r.r == base_v.r, "aussen-senkrecht");
            }
        } else {
            for (k = 0; k < nout; k++) {
                (void)lr_ray(a, b, 0x80000000u, outs[k], 0);
                (void)lr_ray(v0, v1, 0x40000000u, outs[k], 0x1200);
                LR_CHECK(1, "aussen");
            }
        }
        LR_CHECK(loc_ray_ign_outside_count() - out0 == (u32)(2 * nout), "zaehler-aussen");
        /* 2. benutzter Eintrag: Modell-Id nach dem Strahl wiederhergestellt */
        if (used_ix != 0xFFFFFFFFu) {
            uint16_t w0 = lr_rd16(t + used_ix * 0x60u + 8u);
            (void)lr_ray(a, b, 0x80000000u, used_ix, 0);
            (void)lr_ray(v0, v1, 0x40000000u, used_ix, 0x1200);
            LR_CHECK(lr_rd16(t + used_ix * 0x60u + 8u) == w0, "belegt-zurueck");
        }
        /* 3. Raster-Rand: Ecken, ausserhalb, ganz ausserhalb, sehr weit (endlich) - das Spiel klemmt die Zellen */
        {
            static const float k_ex[][6] = {
                { 0, 500, 0, 1, 500, 1 }, { -1, 500, -1, 2, 500, 2 }, { 1, 500, 1, -1, 500, -1 },
                { 2, 500, 2, 3, 500, 3 }, { -3, 500, -3, -2, 500, -2 }, { 0, 500, 1, 1, 500, 0 },
                { 0.5f, 500, -50, 0.5f, 500, 50 }, { -50, 500, 0.5f, 50, 500, 0.5f } };
            for (k = 0; k < (int)(sizeof k_ex / sizeof k_ex[0]); k++) {
                a[0] = k_ex[k][0] * mx; a[1] = k_ex[k][1]; a[2] = k_ex[k][2] * mz;
                b[0] = k_ex[k][3] * mx; b[1] = k_ex[k][4]; b[2] = k_ex[k][5] * mz;
                for (f = 0; f < 2; f++) {
                    (void)lr_ray(a, b, f ? 0x40000000u : 0x80000000u, used_ix != 0xFFFFFFFFu ? used_ix : 0u, f ? 0x1200 : 0);
                    total++;
                    pass++; /* zurueckgekehrt */
                }
            }
            a[0] = a[2] = -LOC_RAY_COORD_MAX; a[1] = 500.0f;
            b[0] = b[2] = LOC_RAY_COORD_MAX; b[1] = 500.0f;
            (void)lr_ray(a, b, 0x80000000u, n, 0); /* Grenzwert selbst ist erlaubt */
            LR_CHECK(1, "grenze");
        }
        /* 4. eigener Aufruf: ungueltige Koordinaten nie an das Spiel, gueltige unveraendert */
        {
            float bad[5];
            float nanv;
            u32 z = 0x7FC00000u;
            memcpy(&nanv, &z, sizeof nanv);
            bad[0] = nanv;
            z = 0x7F800000u; memcpy(&bad[1], &z, sizeof bad[1]); /* +Inf */
            z = 0xFF800000u; memcpy(&bad[2], &z, sizeof bad[2]); /* -Inf */
            bad[3] = 1.0e9f;
            bad[4] = -2.0e13f; /* waere im Spiel ftol-Ueberlauf (Zelle 0x80000000) */
            a[0] = mx * 0.5f; a[1] = 500.0f; a[2] = mz * 0.5f;
            for (k = 0; k < 5; k++) {
                for (f = 0; f < 3; f++) {
                    b[0] = mx * 0.6f; b[1] = 500.0f; b[2] = mz * 0.6f;
                    b[f] = bad[k];
                    LR_CHECK(loc_ray_cast(a, b, 0, 0x80000000u, 0, 0) == 0, "abgewiesen");
                    LR_CHECK(loc_ray_cast(b, a, 0, 0x40000000u, 0, 0x1200) == 0, "abgewiesen2");
                }
            }
            LR_CHECK(loc_ray_rejected_count() - rej0 == 30u, "zaehler-abgewiesen");
            b[0] = mx * 0.9f; b[1] = 500.0f; b[2] = mz * 0.9f;
            {
                int d = ((loc_ray_fn)(uintptr_t)LOC_RAY_FN)(a, b, 0, 0x80000000u, 0, 0);
                LR_CHECK(loc_ray_cast(a, b, 0, 0x80000000u, 0, 0) == d, "gueltig-gleich");
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        HLOG_E("LOCRAY-SELFTEST: FEHLER - Ausnahme 0x%lX im Strahl (%d/%d bis dahin)", GetExceptionCode(), pass, total);
        return;
    }
    if (pass == total)
        HLOG_I("LOCRAY-SELFTEST: ok (%d/%d) Tabelle %u Eintraege (frei %d, belegt %d), Raster %ux%u, aussen %u, abgewiesen %u",
               pass, total, n, (int)free_ix, (int)used_ix, cols, rows, loc_ray_ign_outside_count() - out0,
               loc_ray_rejected_count() - rej0);
    else
        HLOG_E("LOCRAY-SELFTEST: FEHLER (%d/%d):%s", pass, total, fails);
#undef LR_CHECK
}
