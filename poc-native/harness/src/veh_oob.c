/* veh_oob.c - FIX(OOB-READ,W763): Lesebefehl aus Spielcode mit Speicherwert 0 ausfuehren, wenn
 * BULKFIX die Seite nicht anlegen kann. Regel und Befehlsliste siehe veh_oob.h. Reiner Dekoder
 * ohne Speicherzugriff auf den Operanden (Selbsttest tests/veh_oob_selftest.c). */
#include "veh_oob.h"

enum { K_NONE, K_CMP_MI, K_CMP_MR, K_CMP_RM, K_TEST, K_MOV };

typedef struct {
    unsigned len;  /* Befehlslaenge */
    int kind;
    unsigned osz;  /* Operandenbreite 8/16/32 */
    unsigned dsz;  /* Breite des Zielregisters (mov/movzx/movsx) */
    unsigned reg;  /* ModRM.reg (Register-Operand bzw. Ziel) */
    unsigned imm;
} oob_ins;

/* Laenge des Speicheroperanden ab ModRM-Byte b[p] (32-Bit-Adressierung). 0 = Registeroperand/zu kurz. */
static unsigned modrm_end(const unsigned char *b, unsigned n, unsigned p)
{
    unsigned mod, rm, l;
    if (p >= n) { return 0; }
    mod = b[p] >> 6;
    rm = b[p] & 7u;
    if (mod == 3u) { return 0; }
    l = p + 1;
    if (rm == 4u) {
        if (l >= n) { return 0; }
        if (mod == 0u && (b[l] & 7u) == 5u) { l += 4; }
        l++;
    } else if (mod == 0u && rm == 5u) {
        l += 4;
    }
    if (mod == 1u) { l += 1; } else if (mod == 2u) { l += 4; }
    return l <= n ? l : 0;
}

static unsigned rd_imm(const unsigned char *b, unsigned p, unsigned sz)
{
    if (sz == 8) { return b[p]; }
    if (sz == 16) { return (unsigned)b[p] | ((unsigned)b[p + 1] << 8); }
    return (unsigned)b[p] | ((unsigned)b[p + 1] << 8) | ((unsigned)b[p + 2] << 16) | ((unsigned)b[p + 3] << 24);
}

static int decode(const unsigned char *b, unsigned n, oob_ins *d)
{
    unsigned i = 0, op, e, wide;
    d->kind = K_NONE;
    d->osz = 32;
    d->imm = 0;
    if (!b || n < 2) { return 0; }
    if (b[0] == 0x66u) { d->osz = 16; i = 1; }
    op = b[i];
    wide = d->osz;
    if (op == 0x0Fu) { /* movzx/movsx r, m8/m16 */
        unsigned op2 = (i + 1 < n) ? b[i + 1] : 0u;
        if (op2 != 0xB6u && op2 != 0xB7u && op2 != 0xBEu && op2 != 0xBFu) { return 0; }
        e = modrm_end(b, n, i + 2);
        if (!e) { return 0; }
        d->reg = (b[i + 2] >> 3) & 7u;
        d->dsz = wide;
        d->osz = (op2 & 1u) ? 16u : 8u;
        d->kind = K_MOV;
        d->len = e;
        return d->reg != 4u; /* nie ESP */
    }
    e = modrm_end(b, n, i + 1);
    if (!e) { return 0; }
    d->reg = (b[i + 1] >> 3) & 7u;
    switch (op) {
    case 0x80u: case 0x81u: case 0x83u: /* cmp m, imm */
        if (d->reg != 7u || (op == 0x80u && i)) { return 0; }
        if (op == 0x80u) { d->osz = 8; }
        if (op == 0x83u) {
            if (e + 1 > n) { return 0; }
            d->imm = (unsigned)(int)(signed char)b[e]; e += 1;
        } else {
            unsigned isz = (d->osz == 8u) ? 1u : (d->osz == 16u ? 2u : 4u);
            if (e + isz > n) { return 0; }
            d->imm = rd_imm(b, e, d->osz); e += isz;
        }
        d->kind = K_CMP_MI;
        break;
    case 0xF6u: case 0xF7u: /* test m, imm */
        if (d->reg != 0u || (op == 0xF6u && i)) { return 0; }
        if (op == 0xF6u) { d->osz = 8; }
        {
            unsigned isz = (d->osz == 8u) ? 1u : (d->osz == 16u ? 2u : 4u);
            if (e + isz > n) { return 0; }
            e += isz;
        }
        d->kind = K_TEST;
        break;
    case 0x38u: case 0x39u: d->kind = K_CMP_MR; break; /* cmp m, r */
    case 0x3Au: case 0x3Bu: d->kind = K_CMP_RM; break; /* cmp r, m */
    case 0x84u: case 0x85u: d->kind = K_TEST; break;   /* test m, r */
    case 0x8Au: case 0x8Bu: d->kind = K_MOV; break;    /* mov r, m */
    default: return 0;
    }
    if (op == 0x38u || op == 0x3Au || op == 0x84u || op == 0x8Au) {
        if (i) { return 0; } /* 66 vor 8-Bit-Befehl: nicht ueblich, nicht raten */
        d->osz = 8;
    }
    d->dsz = d->osz;
    if (d->kind == K_MOV && d->osz != 8u && d->reg == 4u) { return 0; } /* nie ESP */
    d->len = e;
    return 1;
}

static DWORD *reg32(CONTEXT *cx, unsigned r)
{
    switch (r & 7u) {
    case 0: return &cx->Eax;
    case 1: return &cx->Ecx;
    case 2: return &cx->Edx;
    case 3: return &cx->Ebx;
    case 4: return &cx->Esp;
    case 5: return &cx->Ebp;
    case 6: return &cx->Esi;
    default: return &cx->Edi;
    }
}

static unsigned reg_get(CONTEXT *cx, unsigned r, unsigned sz)
{
    if (sz == 8u) {
        DWORD v = *reg32(cx, r & 3u);
        return (r & 4u) ? ((v >> 8) & 0xFFu) : (v & 0xFFu);
    }
    return (unsigned)(*reg32(cx, r) & (sz == 16u ? 0xFFFFu : 0xFFFFFFFFu));
}

static void reg_zero(CONTEXT *cx, unsigned r, unsigned sz)
{
    if (sz == 8u) {
        *reg32(cx, r & 3u) &= (r & 4u) ? ~(DWORD)0xFF00u : ~(DWORD)0xFFu;
    } else if (sz == 16u) {
        *reg32(cx, r) &= ~(DWORD)0xFFFFu;
    } else {
        *reg32(cx, r) = 0;
    }
}

static DWORD parity_flag(unsigned r)
{
    unsigned p = r & 0xFFu;
    p ^= p >> 4; p ^= p >> 2; p ^= p >> 1;
    return (p & 1u) ? 0u : 0x004u;
}

/* Flags von a - b (cmp) in Breite sz */
static DWORD sub_flags(DWORD ef, unsigned a, unsigned b, unsigned sz)
{
    unsigned mask = (sz == 32u) ? 0xFFFFFFFFu : ((1u << sz) - 1u);
    unsigned sign = 1u << (sz - 1u);
    unsigned r;
    a &= mask; b &= mask;
    r = (a - b) & mask;
    ef &= ~(DWORD)0x8D5u; /* CF PF AF ZF SF OF */
    if (a < b) { ef |= 0x001u; }
    ef |= parity_flag(r);
    if ((a ^ b ^ r) & 0x10u) { ef |= 0x010u; }
    if (!r) { ef |= 0x040u; }
    if (r & sign) { ef |= 0x080u; }
    if ((a ^ b) & (a ^ r) & sign) { ef |= 0x800u; }
    return ef;
}

unsigned veh_oob_read(CONTEXT *cx, const unsigned char *b, unsigned n)
{
    oob_ins d;
    if (!cx || !decode(b, n, &d)) { return 0; }
    switch (d.kind) {
    case K_CMP_MI: cx->EFlags = sub_flags(cx->EFlags, 0u, d.imm, d.osz); break;
    case K_CMP_MR: cx->EFlags = sub_flags(cx->EFlags, 0u, reg_get(cx, d.reg, d.osz), d.osz); break;
    case K_CMP_RM: cx->EFlags = sub_flags(cx->EFlags, reg_get(cx, d.reg, d.osz), 0u, d.osz); break;
    case K_TEST:   cx->EFlags = (cx->EFlags & ~(DWORD)0x8D5u) | 0x044u; break; /* 0 AND x = 0: ZF PF, CF=OF=0 */
    case K_MOV:    reg_zero(cx, d.reg, d.dsz); break;
    default: return 0;
    }
    return d.len;
}

const char *veh_oob_read_kind(const unsigned char *b, unsigned n)
{
    oob_ins d;
    if (!decode(b, n, &d)) { return ""; }
    switch (d.kind) {
    case K_CMP_MI: case K_CMP_MR: case K_CMP_RM: return "cmp";
    case K_TEST: return "test";
    case K_MOV: return "mov";
    default: return "";
    }
}
