/* veh_oob_selftest.c - W763 OOB-READ: Dekoder veh_oob_read (Lesebefehl mit Speicherwert 0) und der echte Fall
 * "Lesen im unbelegbaren Rest einer 64-KB-Granule" (GitHub #186: 0x22064 mov bl,[edx+eax*4+0x8100]).
 * Kein Spiel, kein Fenster, kein Netz. Exit 0 = alles PASS. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "veh_oob.h"

static int g_pass, g_fail;

static void check(int ok, const char *what)
{
    if (ok) { g_pass++; } else { g_fail++; printf("FAIL %s\n", what); }
}

static CONTEXT ctx_init(void)
{
    CONTEXT c;
    memset(&c, 0, sizeof c);
    c.Eax = 0x11111111u; c.Ecx = 0x22222222u; c.Edx = 0x33333333u; c.Ebx = 0x44444444u;
    c.Esp = 0x55555555u; c.Ebp = 0x66666666u; c.Esi = 0x77777777u; c.Edi = 0x88888888u;
    c.EFlags = 0x00000202u;
    return c;
}

/* nur die erwarteten Register geaendert? */
static int regs_same_except(const CONTEXT *a, const CONTEXT *b, int skip_reg, int skip_flags)
{
    const DWORD va[8] = { a->Eax, a->Ecx, a->Edx, a->Ebx, a->Esp, a->Ebp, a->Esi, a->Edi };
    const DWORD vb[8] = { b->Eax, b->Ecx, b->Edx, b->Ebx, b->Esp, b->Ebp, b->Esi, b->Edi };
    int i;
    for (i = 0; i < 8; i++) {
        if (i != skip_reg && va[i] != vb[i]) { return 0; }
    }
    if (!skip_flags && a->EFlags != b->EFlags) { return 0; }
    return a->Eip == b->Eip;
}

#define CF 0x001u
#define PF 0x004u
#define ZF 0x040u
#define SF 0x080u
#define OF 0x800u

static void test_decoder(void)
{
    unsigned char b[16];
    CONTEXT c, c0;
    unsigned l;

    /* GitHub #186: 0x22064 mov bl,[edx+eax*4+0x8100] (Register wie im Absturzbericht) */
    memset(b, 0x90, sizeof b); memcpy(b, "\x8A\x9C\x82\x00\x81\x00\x00", 7);
    c = ctx_init(); c.Eax = 0xFFFFD7FBu; c.Edx = 0x034B0000u; c.Ebx = 0x12345678u; c0 = c;
    l = veh_oob_read(&c, b, sizeof b);
    check(l == 7, "W763 0x22064: Laenge 7");
    check(c.Ebx == 0x12345600u, "W763 0x22064: BL = 0, Rest von EBX bleibt");
    check(regs_same_except(&c, &c0, 3, 0), "W763 0x22064: sonst nichts geaendert");
    check(strcmp(veh_oob_read_kind(b, sizeof b), "mov") == 0, "W763 0x22064: Art mov");

    /* W321 (#35): 0x4AD6E cmp word ptr [esi+2],0x27d -> wie cmp 0,0x27d */
    memset(b, 0x90, sizeof b); memcpy(b, "\x66\x81\x7E\x02\x7D\x02", 6);
    c = ctx_init(); c0 = c;
    l = veh_oob_read(&c, b, sizeof b);
    check(l == 6, "W321 cmp m16,imm16: Laenge 6");
    check((c.EFlags & (CF | ZF)) == CF, "W321 cmp m16,imm16: CF=1 ZF=0 (0 < 0x27d)");
    check(regs_same_except(&c, &c0, -1, 1), "W321 cmp: keine Register");
    /* cmp byte [eax],0 -> ZF */
    memset(b, 0x90, sizeof b); memcpy(b, "\x80\x38\x00", 3);
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 3 && (c.EFlags & (CF | ZF | SF | OF | PF)) == (ZF | PF), "cmp m8,0: ZF PF");
    /* cmp dword [ebp-8],-1 (83 /7 ib) */
    memset(b, 0x90, sizeof b); memcpy(b, "\x83\x7D\xF8\xFF", 4);
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 4 && (c.EFlags & (CF | ZF | SF | OF)) == CF, "cmp m32,-1: CF=1 SF=0 OF=0");

    /* mov eax,[ebx+esi*4] / mov eax,[ecx*4+0x1000] / mov bl,[abs] */
    memset(b, 0x90, sizeof b); memcpy(b, "\x8B\x04\xB3", 3);
    c = ctx_init(); c0 = c; l = veh_oob_read(&c, b, sizeof b);
    check(l == 3 && c.Eax == 0 && regs_same_except(&c, &c0, 0, 0), "mov r32,[SIB]: EAX=0");
    memset(b, 0x90, sizeof b); memcpy(b, "\x8B\x04\x8D\x00\x10\x00\x00", 7);
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 7 && c.Eax == 0, "mov r32,[idx*4+disp32]: Laenge 7");
    memset(b, 0x90, sizeof b); memcpy(b, "\x8A\x1D\x44\x33\x22\x11", 6);
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 6 && c.Ebx == 0x44444400u, "mov r8,[disp32]: Laenge 6, BL=0");
    memset(b, 0x90, sizeof b); memcpy(b, "\x8A\x60\x10", 3); /* mov ah,[eax+0x10] */
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 3 && c.Eax == 0x11110011u, "mov ah,[m]: nur AH = 0");
    memset(b, 0x90, sizeof b); memcpy(b, "\x66\x8B\x4E\x04", 4); /* mov cx,[esi+4] */
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 4 && c.Ecx == 0x22220000u, "mov r16,[m]: nur CX = 0");
    memset(b, 0x90, sizeof b); memcpy(b, "\x0F\xB6\x48\x08", 4); /* movzx ecx,byte [eax+8] */
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 4 && c.Ecx == 0, "movzx r32,m8: ECX=0");
    memset(b, 0x90, sizeof b); memcpy(b, "\x0F\xBF\x96\x00\x01\x00\x00", 7); /* movsx edx,word [esi+0x100] */
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 7 && c.Edx == 0, "movsx r32,m16: EDX=0");

    /* cmp m,r / cmp r,m / test */
    memset(b, 0x90, sizeof b); memcpy(b, "\x39\x08", 2); /* cmp [eax],ecx */
    c = ctx_init(); c.Ecx = 5; l = veh_oob_read(&c, b, sizeof b);
    check(l == 2 && (c.EFlags & (CF | ZF | SF)) == (CF | SF), "cmp m32,r32: 0-5 -> CF SF");
    memset(b, 0x90, sizeof b); memcpy(b, "\x3B\x08", 2); /* cmp ecx,[eax] */
    c = ctx_init(); c.Ecx = 5; l = veh_oob_read(&c, b, sizeof b);
    check(l == 2 && (c.EFlags & (CF | ZF | SF)) == 0, "cmp r32,m32: 5-0 -> keine");
    memset(b, 0x90, sizeof b); memcpy(b, "\x38\x20", 2); /* cmp [eax],ah */
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 2 && (c.EFlags & CF) == CF, "cmp m8,ah: 0-0x11 -> CF");
    memset(b, 0x90, sizeof b); memcpy(b, "\xF7\x40\x04\x00\x00\x00\x80", 7); /* test dword [eax+4],0x80000000 */
    c = ctx_init(); c.EFlags |= CF | SF | OF; l = veh_oob_read(&c, b, sizeof b);
    check(l == 7 && (c.EFlags & (CF | ZF | SF | OF | PF)) == (ZF | PF), "test m32,imm32: ZF PF, CF/SF/OF aus");
    memset(b, 0x90, sizeof b); memcpy(b, "\xF6\x05\x00\x20\x00\x00\x01", 7); /* test byte [0x2000],1 */
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 7 && (c.EFlags & ZF), "test m8,imm8: Laenge 7");
    memset(b, 0x90, sizeof b); memcpy(b, "\x85\x0E", 2); /* test [esi],ecx */
    c = ctx_init(); l = veh_oob_read(&c, b, sizeof b);
    check(l == 2 && (c.EFlags & ZF), "test m32,r32: ZF");

    /* nicht behandelt: Schreiben, Registeroperand, ESP als Ziel, Segment-/lock-Praefix, rmw, zu kurz */
    {
        static const struct { const char *code; unsigned n; const char *what; } neg[] = {
            { "\x89\x08", 2, "mov [eax],ecx (Schreiben)" },
            { "\x88\x18", 2, "mov [eax],bl (Schreiben)" },
            { "\x8B\xC1", 2, "mov eax,ecx (Register)" },
            { "\x8B\x20", 2, "mov esp,[eax]" },
            { "\x64\x8B\x00", 3, "mov eax,fs:[eax]" },
            { "\xF0\x83\x38\x00", 4, "lock-Praefix" },
            { "\xFF\x00", 2, "inc [eax] (rmw)" },
            { "\x83\x00\x01", 3, "add [eax],1 (rmw)" },
            { "\xF6\x10", 2, "not [eax] (F6 /2)" },
            { "\x67\x8B\x00", 3, "Adressgroesse 67" },
            { "\x0F\xB6\x20", 3, "movzx esp,[eax]" },
        };
        unsigned k;
        for (k = 0; k < sizeof neg / sizeof neg[0]; k++) {
            memset(b, 0x90, sizeof b); memcpy(b, neg[k].code, neg[k].n);
            c = ctx_init(); c0 = c;
            l = veh_oob_read(&c, b, sizeof b);
            check(l == 0 && regs_same_except(&c, &c0, -1, 0), neg[k].what);
        }
        memcpy(b, "\x8A\x9C\x82\x00\x81\x00\x00", 7);
        c = ctx_init();
        check(veh_oob_read(&c, b, 6) == 0, "abgeschnittener Befehl (6 von 7 Bytes)");
        check(veh_oob_read(NULL, b, sizeof b) == 0, "ohne Kontext");
    }
}

/* ---- echter Fall: AV im unbelegbaren Rest einer Granule, VEH wie emu_main (BULKFIX scheitert -> veh_oob_read) ---- */
static unsigned char *g_lo, *g_hi;
static volatile LONG g_veh_hits, g_bulk_gle;

static LONG CALLBACK test_veh(PEXCEPTION_POINTERS ep)
{
    unsigned char *flt;
    unsigned l;
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || ep->ExceptionRecord->NumberParameters < 2 ||
        ep->ExceptionRecord->ExceptionInformation[0] != 0) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    flt = (unsigned char *)ep->ExceptionRecord->ExceptionInformation[1];
    if (flt < g_lo || flt >= g_hi) { return EXCEPTION_CONTINUE_SEARCH; }
    /* BULKFIX-Versuch wie emu_main: Seite reservieren + anlegen */
    if (VirtualAlloc((void *)((uintptr_t)flt & ~(uintptr_t)0xFFFu), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) {
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    g_bulk_gle = (LONG)GetLastError();
    l = veh_oob_read(ep->ContextRecord, (const unsigned char *)(uintptr_t)ep->ContextRecord->Eip, 16);
    if (!l) { return EXCEPTION_CONTINUE_SEARCH; }
    ep->ContextRecord->Eip += l;
    InterlockedIncrement(&g_veh_hits);
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void test_granule_rest(void)
{
    unsigned char *base = NULL, *res, *code;
    void *veh;
    unsigned grid, ret = 0;
    int tries;
    /* freie 3 Granulen suchen, davon die erste mit 0xE000 Byte belegen: 0xE000..0x10000 ist dann frei, aber
     * nicht reservierbar (Lage wie im Bericht #186: Karte 0x034B0000, Fault 0x034AE0EC, Region +0x2000 FREE) */
    for (tries = 0; tries < 16 && !base; tries++) {
        unsigned char *p = (unsigned char *)VirtualAlloc(NULL, 0x30000, MEM_RESERVE, PAGE_NOACCESS);
        if (!p) { break; }
        VirtualFree(p, 0, MEM_RELEASE);
        res = (unsigned char *)VirtualAlloc(p, 0xE000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (res == p) { base = p; }
    }
    check(base != NULL, "Granule-Rest: Testlage aufgebaut");
    if (!base) { return; }
    {
        MEMORY_BASIC_INFORMATION mi;
        void *t;
        SIZE_T qr = VirtualQuery(base + 0xE0ECu, &mi, sizeof mi);
        check(qr && mi.State == MEM_FREE, "Granule-Rest: Zielseite frei");
        t = VirtualAlloc(base + 0xE000u, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        check(t == NULL && GetLastError() == ERROR_INVALID_ADDRESS, "Granule-Rest: Anlegen scheitert mit GLE 487 (wie BULKFIX)");
        if (t) { VirtualFree(t, 0, MEM_RELEASE); }
    }
    g_lo = base + 0xE000u; g_hi = base + 0x10000u;
    grid = (unsigned)(uintptr_t)(base + 0x10000u); /* Zellenkarte direkt hinter dem Granule-Rest */
    code = (unsigned char *)VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    check(code != NULL, "Granule-Rest: Codepuffer");
    if (!code) { return; }
    {
        unsigned char s[64];
        unsigned n = 0;
        s[n++] = 0x53;                                                  /* push ebx */
        s[n++] = 0xBB; memcpy(s + n, "\x78\x56\x34\x12", 4); n += 4;   /* mov ebx,0x12345678 */
        s[n++] = 0xBA; memcpy(s + n, &grid, 4); n += 4;                 /* mov edx,grid */
        s[n++] = 0xB8; memcpy(s + n, "\xFB\xD7\xFF\xFF", 4); n += 4;   /* mov eax,0xFFFFD7FB (NaN-Position, cx=133 cy=79) */
        memcpy(s + n, "\x8A\x9C\x82\x00\x81\x00\x00", 7); n += 7;       /* 0x22064: mov bl,[edx+eax*4+0x8100] */
        s[n++] = 0x89; s[n++] = 0xD8;                                   /* mov eax,ebx */
        s[n++] = 0x5B;                                                  /* pop ebx */
        s[n++] = 0xC3;                                                  /* ret */
        memcpy(code, s, n);
        FlushInstructionCache(GetCurrentProcess(), code, n);
    }
    veh = AddVectoredExceptionHandler(1, test_veh);
    check(veh != NULL, "Granule-Rest: VEH");
    if (veh) {
        ret = ((unsigned(__cdecl *)(void))(uintptr_t)code)();
        RemoveVectoredExceptionHandler(veh);
    }
    check(g_veh_hits == 1, "Granule-Rest: genau ein Zugriff abgefangen (Fault grid-0x1F14)");
    check(g_bulk_gle == ERROR_INVALID_ADDRESS, "Granule-Rest: BULKFIX-Versuch GLE 487");
    check(ret == 0x12345600u, "Granule-Rest: BL = 0 wie aus genullter Seite, Spielcode laeuft weiter");
    printf("Granule-Rest: base=%p Fault=%p ret=0x%08X hits=%ld gle=%ld\n", (void *)base,
           (void *)(uintptr_t)(grid - 0x1F14u), ret, g_veh_hits, g_bulk_gle);
    VirtualFree(code, 0, MEM_RELEASE);
    VirtualFree(base, 0, MEM_RELEASE);
}

int main(void)
{
    test_decoder();
    test_granule_rest();
    printf("veh_oob_selftest: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
