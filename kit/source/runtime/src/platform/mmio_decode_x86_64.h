/*
 * mmio_decode_x86_64.h -- the x86-64 Linux twin of mmio_decode_a64.h, for
 * trapped MMIO on a POSIX host.
 *
 * The device page is PROT_NONE (or PROT_READ for the AC'97 write trap); the
 * access arrives as SIGSEGV with the faulting data address in si_addr and the
 * thread state in the ucontext. The decoder reads the faulting instruction at
 * RIP, works out direction, width and destination/source register, performs
 * the access through the callbacks, and advances RIP past the instruction.
 * This is the POSIX/Linux x86-64 counterpart of mmio_decode_a64.h.
 *
 * The address itself comes from si_addr, so the ModRM/SIB decode here exists
 * to get the *length* right (a wrong RIP advance is an immediate crash loop),
 * not to reconstruct the effective address. RIP-relative mod=00 rm=101 is
 * decoded with its disp32, so its length is right too.
 *
 * Covered forms: MOV 88/89 8A/8B, MOV moffs A0-A3, MOVZX 0F B6/B7, MOVSX
 * 0F BE/BF, MOV r/m,imm C6/C7, MOVD/MOVQ 0F 6E/7E between XMM and r/m, and
 * MOVUPS/MOVAPS 0F 10/11 (four dword accesses). Anything else returns 0 and
 * logs the faulting RIP plus the first eight opcode bytes once per unique
 * opcode -- stepping an instruction that was not understood corrupts the
 * guest silently, which is far worse than a fault naming the opcode.
 */
#ifndef MMIO_DECODE_X86_64_H
#define MMIO_DECODE_X86_64_H

#include <stdint.h>
#include <string.h>
#include <stdio.h>

#if defined(__x86_64__) && defined(__linux__)

/* REG_* in <sys/ucontext.h> is glibc's __USE_GNU set. Define it here as well
 * so this header works whether or not the including TU asked for it first;
 * the fallback numbers are the x86-64 Linux gregset ABI and are used when a
 * system header was pulled in under -std=c11 before this point. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#include <sys/ucontext.h>

#ifndef REG_RIP
#define REG_R8   0
#define REG_R9   1
#define REG_R10  2
#define REG_R11  3
#define REG_R12  4
#define REG_R13  5
#define REG_R14  6
#define REG_R15  7
#define REG_RDI  8
#define REG_RSI  9
#define REG_RBP  10
#define REG_RBX  11
#define REG_RDX  12
#define REG_RAX  13
#define REG_RCX  14
#define REG_RSP  15
#define REG_RIP  16
#define REG_EFL  17
#endif

typedef ucontext_t mmio_ctx_t;

#define MMIO_CTX_PC(uc)        ((uintptr_t)((uc)->uc_mcontext.gregs[REG_RIP]))
#define MMIO_CTX_SET_PC(uc, v) ((uc)->uc_mcontext.gregs[REG_RIP] = (greg_t)(v))

typedef uint64_t (*mmio_x86_read_fn)(void *dev, uint32_t off, int size);
typedef void     (*mmio_x86_write_fn)(void *dev, uint32_t off, uint64_t val, int size);

/* x86 encoding order, not gregset order. */
static inline int mmio_x86_greg_index(int r)
{
    static const int map[16] = {
        REG_RAX, REG_RCX, REG_RDX, REG_RBX,
        REG_RSP, REG_RBP, REG_RSI, REG_RDI,
        REG_R8,  REG_R9,  REG_R10, REG_R11,
        REG_R12, REG_R13, REG_R14, REG_R15
    };
    return map[r & 15];
}

static inline uint64_t mmio_x86_get_reg(mmio_ctx_t *uc, int reg)
{
    uint64_t v;

    memcpy(&v, &uc->uc_mcontext.gregs[mmio_x86_greg_index(reg)], sizeof v);
    return v;
}

static inline void mmio_x86_put_reg(mmio_ctx_t *uc, int reg, uint64_t v)
{
    memcpy(&uc->uc_mcontext.gregs[mmio_x86_greg_index(reg)], &v, sizeof v);
}

static inline uint64_t mmio_x86_size_mask(int size)
{
    return size >= 8 ? ~0ULL : (1ULL << (size * 8)) - 1;
}

/* Read a general register at an operand width. Without a REX prefix, byte
 * registers 4-7 are AH, CH, DH and BH -- bits 15:8 of registers 0-3. */
static inline uint64_t mmio_x86_read_operand_reg(mmio_ctx_t *uc, int reg,
                                                 int size, int has_rex)
{
    if (size == 1 && !has_rex && reg >= 4 && reg < 8)
        return (mmio_x86_get_reg(uc, reg - 4) >> 8) & 0xFF;
    return mmio_x86_get_reg(uc, reg) & mmio_x86_size_mask(size);
}

/* Write with x86-64 width rules: a 32-bit write zeroes bits 63:32, an 8- or
 * 16-bit write merges into what was there. */
static inline void mmio_x86_write_operand_reg(mmio_ctx_t *uc, int reg,
                                              uint64_t v, int size,
                                              int has_rex)
{
    uint64_t cur;

    if (size == 1 && !has_rex && reg >= 4 && reg < 8) {
        cur = mmio_x86_get_reg(uc, reg - 4);
        cur = (cur & ~0xFF00ULL) | ((v & 0xFF) << 8);
        mmio_x86_put_reg(uc, reg - 4, cur);
        return;
    }
    if (size == 8) {
        mmio_x86_put_reg(uc, reg, v);
        return;
    }
    if (size == 4) {
        /* A 32-bit write zeroes bits 63:32; a merge would keep stale bits. */
        mmio_x86_put_reg(uc, reg, v & 0xFFFFFFFFu);
        return;
    }
    cur = mmio_x86_get_reg(uc, reg);
    cur = (cur & ~mmio_x86_size_mask(size)) | (v & mmio_x86_size_mask(size));
    mmio_x86_put_reg(uc, reg, cur);
}

/* The XMM file lives in the FXSAVE area. The kernel points fpregs at it on
 * signal delivery; __fpregs_mem is the in-ucontext copy for the case where it
 * does not. */
static inline uint8_t *mmio_x86_xmm(mmio_ctx_t *uc, int reg)
{
    struct _libc_fpstate *fp = uc->uc_mcontext.fpregs;

    if (!fp)
        fp = &uc->__fpregs_mem;
    return (uint8_t *)&fp->_xmm[reg & 15];
}

/* Decode one ModRM byte plus any SIB/displacement that follows it. Returns
 * the operand length in bytes and, for a memory operand, mod/reg/rm and
 * whether mod=00 rm=101 (RIP-relative). For mod=3, *reg and *rm may be
 * register numbers; callers that only service memory reject that. */
static inline int mmio_x86_modrm(const uint8_t *p, int rex_r, int rex_b,
                                 int *mod, int *reg, int *rm, int *rip_rel)
{
    uint8_t b = p[0];
    int m = (b >> 6) & 3;
    int r = (b >> 3) & 7;
    int rmv = b & 7;
    int len = 1;

    *mod = m;
    *reg = r | (rex_r ? 8 : 0);
    *rm  = rmv | (rex_b ? 8 : 0);
    *rip_rel = 0;

    if (m == 3)
        return len;

    if (rmv == 4) {                         /* SIB */
        uint8_t sib = p[1];
        len++;
        if (m == 0 && (sib & 7) == 5)
            len += 4;                       /* no base: disp32 */
    } else if (m == 0 && rmv == 5) {
        *rip_rel = 1;                       /* RIP + disp32 */
        len += 4;
    }
    if (m == 1)
        len += 1;
    else if (m == 2)
        len += 4;
    return len;
}

/* imm8 / imm16 / imm32 (sign-extended for a 64-bit operand). */
static inline uint64_t mmio_x86_imm(const uint8_t *p, int size, int *len)
{
    if (size == 1) {
        *len = 1;
        return p[0];
    }
    if (size == 2) {
        *len = 2;
        return (uint64_t)p[0] | ((uint64_t)p[1] << 8);
    }
    *len = 4;
    return (uint64_t)(int64_t)(int32_t)((uint32_t)p[0]
                                      | ((uint32_t)p[1] << 8)
                                      | ((uint32_t)p[2] << 16)
                                      | ((uint32_t)p[3] << 24));
}

/* One-shot diagnostic: one line per unique opcode prefix, not per fault. A
 * title can take thousands of faults on a form that is not decoded, and a
 * line per fault both floods the log and hides the other forms. */
static inline void mmio_x86_report_undecoded(mmio_ctx_t *uc)
{
    static uint32_t seen[64];
    static int nseen;
    const uint8_t *ip = (const uint8_t *)(uintptr_t)MMIO_CTX_PC(uc);
    uint32_t key = 0;
    uintptr_t page_end = (MMIO_CTX_PC(uc) | 0xFFFu) + 1;
    int n = (int)(page_end - MMIO_CTX_PC(uc));
    int i;

    if (n > 8)
        n = 8;
    if (n <= 0)
        n = 1;
    for (i = 0; i < n && i < 4; i++)
        key |= (uint32_t)ip[i] << (i * 8);
    for (i = 0; i < nseen; i++)
        if (seen[i] == key)
            return;
    if (nseen < (int)(sizeof seen / sizeof seen[0]))
        seen[nseen++] = key;

    fprintf(stderr, "[MMIO] x86-64 undecodable opcode at RIP=%p:",
            (void *)MMIO_CTX_PC(uc));
    for (i = 0; i < n; i++)
        fprintf(stderr, " %02X", ip[i]);
    fprintf(stderr, "\n");
    fflush(stderr);
}


/* ---- arithmetic on a register --------------------------------------------
 *
 * Clang (and GCC from 16) folds a volatile access into the instruction that
 * uses it, so `reg |= 2` arrives as `or byte [mem], 2` and `if (reg & 1)` as
 * `test byte [mem], 1`. MSVC never does, which is why only moves used to be
 * needed. Results and flags as the processor leaves them, except that flags
 * the manual calls undefined keep whatever falls out. */
#define MMIO_X86_CF 0x001u
#define MMIO_X86_PF 0x004u
#define MMIO_X86_AF 0x010u
#define MMIO_X86_ZF 0x040u
#define MMIO_X86_SF 0x080u
#define MMIO_X86_OF 0x800u
#define MMIO_X86_FLAGS (MMIO_X86_CF | MMIO_X86_PF | MMIO_X86_AF | MMIO_X86_ZF | MMIO_X86_SF | MMIO_X86_OF)

static inline uint32_t mmio_x86_flags(mmio_ctx_t *uc)
{
    return (uint32_t)uc->uc_mcontext.gregs[REG_EFL];
}

static inline void mmio_x86_set_flags(mmio_ctx_t *uc, uint32_t f, uint32_t which)
{
    uint64_t e = (uint64_t)uc->uc_mcontext.gregs[REG_EFL];
    uc->uc_mcontext.gregs[REG_EFL] = (greg_t)((e & ~(uint64_t)which) | (f & which));
}

/* ZF, SF and PF of a result. */
static inline uint32_t mmio_x86_szp(uint64_t r, int size)
{
    uint32_t f = 0;
    r &= mmio_x86_size_mask(size);
    if (!r) f |= MMIO_X86_ZF;
    if ((r >> (size * 8 - 1)) & 1) f |= MMIO_X86_SF;
    if (!(__builtin_popcount((unsigned)(r & 0xFF)) & 1)) f |= MMIO_X86_PF;
    return f;
}

/* Group 1, by the number its opcodes carry: add or adc sbb and sub xor cmp. */
static inline uint64_t mmio_x86_alu(mmio_ctx_t *uc, int op, uint64_t a, uint64_t b, int size)
{
    uint64_t m = mmio_x86_size_mask(size), r;
    uint32_t c = (mmio_x86_flags(uc) & MMIO_X86_CF) ? 1u : 0u, f = 0;
    int top = size * 8 - 1;

    a &= m;
    b &= m;
    switch (op & 7) {
    case 1: r = a | b; break;
    case 4: r = a & b; break;
    case 6: r = a ^ b; break;
    case 0: c = 0;                                      /* fall through */
    case 2: {
        unsigned __int128 w = (unsigned __int128)a + b + c;
        r = (uint64_t)w & m;
        if (w >> (size * 8)) f |= MMIO_X86_CF;
        if (((~(a ^ b) & (a ^ r)) >> top) & 1) f |= MMIO_X86_OF;
        if ((a ^ b ^ r) & 0x10) f |= MMIO_X86_AF;
        break;
    }
    default: {                                          /* sbb, sub, cmp */
        unsigned __int128 need = (unsigned __int128)b;
        if ((op & 7) != 3) c = 0;
        need += c;
        r = (a - b - c) & m;
        if ((unsigned __int128)a < need) f |= MMIO_X86_CF;
        if ((((a ^ b) & (a ^ r)) >> top) & 1) f |= MMIO_X86_OF;
        if ((a ^ b ^ r) & 0x10) f |= MMIO_X86_AF;
        break;
    }
    }
    mmio_x86_set_flags(uc, f | mmio_x86_szp(r, size), MMIO_X86_FLAGS);
    return r;
}

static inline int mmio_x86_cond(mmio_ctx_t *uc, int cc)
{
    uint32_t f = mmio_x86_flags(uc);
    int cf = !!(f & MMIO_X86_CF), zf = !!(f & MMIO_X86_ZF), sf = !!(f & MMIO_X86_SF),
        of = !!(f & MMIO_X86_OF), pf = !!(f & MMIO_X86_PF), v = 0;
    switch ((cc >> 1) & 7) {
    case 0: v = of; break;
    case 1: v = cf; break;
    case 2: v = zf; break;
    case 3: v = cf | zf; break;
    case 4: v = sf; break;
    case 5: v = pf; break;
    case 6: v = sf != of; break;
    case 7: v = zf | (sf != of); break;
    }
    return (cc & 1) ? !v : v;
}

/* The general-register instructions with a memory operand, other than the
 * moves. Returns 1 when serviced, RIP advanced. */
static inline int mmio_x86_emulate_alu(mmio_ctx_t *uc, uint32_t off, void *dev,
                                       mmio_x86_read_fn rd, mmio_x86_write_fn wr,
                                       const uint8_t *op, int prefix, int has_rex,
                                       int rex_w, int rex_r, int rex_b, int has66)
{
    int size = rex_w ? 8 : (has66 ? 2 : 4), mod, reg, rm, rip_rel, mlen, ilen = 0, oplen = 1;
    uint64_t a, b, r, m;
    uint8_t o = op[0];

#define MMIO_MODRM(at)                                                          \
    do {                                                                        \
        mlen = mmio_x86_modrm(op + (at), rex_r, rex_b, &mod, &reg, &rm, &rip_rel); \
        if (mod == 3) return 0;                                                 \
    } while (0)
#define MMIO_RD()  (rd(dev, off, size) & mmio_x86_size_mask(size))
#define MMIO_WR(v) wr(dev, off, (v) & mmio_x86_size_mask(size), size)

    if (o < 0x40 && (o & 7) <= 3) {                     /* op r/m,r  op r,r/m */
        if (!(o & 1)) size = 1;
        MMIO_MODRM(1);
        a = MMIO_RD();
        b = mmio_x86_read_operand_reg(uc, reg, size, has_rex);
        if (o & 2) {
            r = mmio_x86_alu(uc, o >> 3, b, a, size);
            if ((o >> 3) != 7)
                mmio_x86_write_operand_reg(uc, reg, r, size, has_rex);
        } else {
            r = mmio_x86_alu(uc, o >> 3, a, b, size);
            if ((o >> 3) != 7)
                MMIO_WR(r);
        }
        goto done;
    }
    switch (o) {
    case 0x80: case 0x81: case 0x83:                    /* op r/m,imm */
        if (o == 0x80) size = 1;
        MMIO_MODRM(1);
        if (o == 0x81) {
            b = mmio_x86_imm(op + 1 + mlen, size, &ilen);
        } else {
            b = (uint64_t)(int64_t)(int8_t)op[1 + mlen];
            ilen = 1;
        }
        a = MMIO_RD();
        r = mmio_x86_alu(uc, reg & 7, a, b, size);
        if ((reg & 7) != 7)
            MMIO_WR(r);
        goto done;
    case 0x84: case 0x85:                               /* test r/m,r */
        if (o == 0x84) size = 1;
        MMIO_MODRM(1);
        a = MMIO_RD();
        mmio_x86_alu(uc, 4, a, mmio_x86_read_operand_reg(uc, reg, size, has_rex), size);
        goto done;
    case 0x86: case 0x87:                               /* xchg */
        if (o == 0x86) size = 1;
        MMIO_MODRM(1);
        a = MMIO_RD();
        MMIO_WR(mmio_x86_read_operand_reg(uc, reg, size, has_rex));
        mmio_x86_write_operand_reg(uc, reg, a, size, has_rex);
        goto done;
    case 0x63:                                          /* movsxd */
        MMIO_MODRM(1);
        a = (uint64_t)(int64_t)(int32_t)rd(dev, off, 4);
        mmio_x86_write_operand_reg(uc, reg, a, rex_w ? 8 : 4, has_rex);
        goto done;
    case 0xF6: case 0xF7:                               /* test imm, not, neg */
        if (o == 0xF6) size = 1;
        MMIO_MODRM(1);
        if ((reg & 7) > 3)
            return 0;
        a = MMIO_RD();
        if ((reg & 7) < 2) {
            b = mmio_x86_imm(op + 1 + mlen, size, &ilen);
            mmio_x86_alu(uc, 4, a, b, size);
        } else if ((reg & 7) == 2) {
            MMIO_WR(~a);
        } else {
            MMIO_WR(mmio_x86_alu(uc, 5, 0, a, size));
        }
        goto done;
    case 0xFE: case 0xFF: {                             /* inc, dec (CF kept), push */
        uint32_t cf = mmio_x86_flags(uc);
        if (o == 0xFE) size = 1;
        MMIO_MODRM(1);
        if ((reg & 7) == 6 && o == 0xFF) {
            uint64_t sp = mmio_x86_get_reg(uc, 4) - 8;
            size = 8;
            a = MMIO_RD();
            *(uint64_t *)(uintptr_t)sp = a;
            mmio_x86_put_reg(uc, 4, sp);
            goto done;
        }
        if ((reg & 7) > 1)
            return 0;
        a = MMIO_RD();
        r = mmio_x86_alu(uc, (reg & 7) ? 5 : 0, a, 1, size);
        mmio_x86_set_flags(uc, cf, MMIO_X86_CF);
        MMIO_WR(r);
        goto done;
    }
    case 0x69: case 0x6B:                               /* imul r,r/m,imm */
        MMIO_MODRM(1);
        if (o == 0x69) {
            b = mmio_x86_imm(op + 1 + mlen, size, &ilen);
        } else {
            b = (uint64_t)(int64_t)(int8_t)op[1 + mlen];
            ilen = 1;
        }
        a = MMIO_RD();
    imul:
        {
            int sh = 64 - size * 8;
            int64_t x = (int64_t)(a << sh) >> sh, y = (int64_t)(b << sh) >> sh, z;
            __int128 w = (__int128)x * y;
            r = (uint64_t)w & mmio_x86_size_mask(size);
            z = (int64_t)(r << sh) >> sh;
            mmio_x86_set_flags(uc, (__int128)z != w ? MMIO_X86_CF | MMIO_X86_OF : 0,
                               MMIO_X86_CF | MMIO_X86_OF);
            mmio_x86_write_operand_reg(uc, reg, r, size, has_rex);
        }
        goto done;
    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {     /* shl shr sar */
        int n, k;
        uint32_t f = 0;
        if (!(o & 1)) size = 1;
        MMIO_MODRM(1);
        k = reg & 7;
        if (k < 4)
            return 0;                                   /* rotates */
        if (o < 0xD0) { n = op[1 + mlen]; ilen = 1; }
        else n = o < 0xD2 ? 1 : (int)(mmio_x86_get_reg(uc, 1) & 0xFF);
        n &= size == 8 ? 63 : 31;
        a = MMIO_RD();
        if (n) {
            int bits = size * 8, sh = 64 - bits;
            int64_t sa = (int64_t)(a << sh) >> sh;
            if (k == 5) {
                r = n < bits ? a >> n : 0;
                if (n <= bits && ((a >> (n - 1)) & 1)) f |= MMIO_X86_CF;
                if ((a >> (bits - 1)) & 1) f |= MMIO_X86_OF;
            } else if (k == 7) {
                r = (uint64_t)(sa >> (n < 63 ? n : 63));
                if ((sa >> (n - 1 < 63 ? n - 1 : 63)) & 1) f |= MMIO_X86_CF;
            } else {
                r = n < bits ? a << n : 0;
                if (n <= bits && ((a >> (bits - n)) & 1)) f |= MMIO_X86_CF;
                if (((r >> (bits - 1)) & 1) != !!(f & MMIO_X86_CF)) f |= MMIO_X86_OF;
            }
            mmio_x86_set_flags(uc, f | mmio_x86_szp(r, size),
                               MMIO_X86_FLAGS & ~MMIO_X86_AF & ~(n == 1 ? 0 : MMIO_X86_OF));
        } else {
            r = a;
        }
        MMIO_WR(r);
        goto done;
    }
    case 0x0F:
        oplen = 2;
        if ((op[1] & 0xF0) == 0x40) {                   /* cmovcc */
            MMIO_MODRM(2);
            a = MMIO_RD();
            if (mmio_x86_cond(uc, op[1] & 15))
                mmio_x86_write_operand_reg(uc, reg, a, size, has_rex);
            else if (size == 4)                         /* zero-extends either way */
                mmio_x86_write_operand_reg(uc, reg, mmio_x86_get_reg(uc, reg), 4, has_rex);
            goto done;
        }
        if ((op[1] & 0xF0) == 0x90) {                   /* setcc */
            size = 1;
            MMIO_MODRM(2);
            MMIO_WR((uint64_t)mmio_x86_cond(uc, op[1] & 15));
            goto done;
        }
        if (op[1] == 0xAF) {                            /* imul r,r/m */
            MMIO_MODRM(2);
            a = MMIO_RD();
            b = mmio_x86_read_operand_reg(uc, reg, size, has_rex);
            goto imul;
        }
        if (op[1] == 0xBA) {                            /* bt bts btr btc r/m,imm8 */
            MMIO_MODRM(2);
            if ((reg & 7) < 4)
                return 0;
            ilen = 1;
            m = 1ull << (op[2 + mlen] & (size * 8 - 1));
            a = MMIO_RD();
            mmio_x86_set_flags(uc, (a & m) ? MMIO_X86_CF : 0, MMIO_X86_CF);
            switch (reg & 7) {
            case 5: MMIO_WR(a | m); break;
            case 6: MMIO_WR(a & ~m); break;
            case 7: MMIO_WR(a ^ m); break;
            }
            goto done;
        }
        if (op[1] == 0xB0 || op[1] == 0xB1) {           /* cmpxchg */
            if (op[1] == 0xB0) size = 1;
            MMIO_MODRM(2);
            a = MMIO_RD();
            b = mmio_x86_read_operand_reg(uc, 0, size, 1);
            mmio_x86_alu(uc, 7, b, a, size);
            if (a == b)
                MMIO_WR(mmio_x86_read_operand_reg(uc, reg, size, has_rex));
            else
                mmio_x86_write_operand_reg(uc, 0, a, size, 1);
            goto done;
        }
        if (op[1] == 0xC0 || op[1] == 0xC1) {           /* xadd */
            if (op[1] == 0xC0) size = 1;
            MMIO_MODRM(2);
            a = MMIO_RD();
            b = mmio_x86_read_operand_reg(uc, reg, size, has_rex);
            r = mmio_x86_alu(uc, 0, a, b, size);
            mmio_x86_write_operand_reg(uc, reg, a, size, has_rex);
            MMIO_WR(r);
            goto done;
        }
        return 0;
    }
    return 0;
done:
    MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + oplen + mlen + ilen);
    return 1;
#undef MMIO_MODRM
#undef MMIO_RD
#undef MMIO_WR
}

/* 1 if the instruction at RIP was serviced against (rd, wr) and RIP advanced.
 * off is the device offset of the faulting data address (from si_addr). */
static inline int mmio_emulate_x86_64(mmio_ctx_t *uc, uint32_t off, void *dev,
                                      mmio_x86_read_fn rd,
                                      mmio_x86_write_fn wr)
{
    const uint8_t *ip = (const uint8_t *)(uintptr_t)MMIO_CTX_PC(uc);
    const uint8_t *op;
    int prefix = 0, has66 = 0, has67 = 0, has_rex = 0, rex = 0;
    int rex_w, rex_r, rex_b, rep = 0;
    int size, mlen, mod, reg, rm, rip_rel, ilen;
    uint64_t v = 0, imm;

    if (!rd || !wr)
        return 0;

    for (;;) {
        uint8_t b = ip[prefix];

        if (b == 0x66) {
            has66 = 1;
            has_rex = 0;
            prefix++;
        } else if (b == 0x67) {
            has67 = 1;
            has_rex = 0;
            prefix++;
        } else if (b == 0x2E || b == 0x36 || b == 0x3E || b == 0x26
                || b == 0x64 || b == 0x65 || b == 0xF0
                || b == 0xF2 || b == 0xF3) {
            if (b == 0xF2 || b == 0xF3)
                rep = b;
            /* A legacy prefix after REX makes it not a REX prefix. */
            has_rex = 0;
            prefix++;
        } else if (b >= 0x40 && b <= 0x4F) {
            rex = b;
            has_rex = 1;
            prefix++;
        } else {
            break;
        }
    }

    rex_w = has_rex && (rex & 0x08) ? 1 : 0;
    rex_r = has_rex && (rex & 0x04) ? 1 : 0;
    rex_b = has_rex && (rex & 0x01) ? 1 : 0;
    op = ip + prefix;
    size = rex_w ? 8 : (has66 ? 2 : 4);

    if (mmio_x86_emulate_alu(uc, off, dev, rd, wr, op, prefix, has_rex,
                             rex_w, rex_r, rex_b, has66))
        return 1;

    switch (op[0]) {
    case 0x88:                                  /* MOV r/m8, r8   (store) */
    case 0x89: {                                /* MOV r/m, r     (store) */
        if (op[0] == 0x88)
            size = 1;
        mlen = mmio_x86_modrm(op + 1, rex_r, rex_b,
                              &mod, &reg, &rm, &rip_rel);
        if (mod == 3)
            goto undecoded;
        v = mmio_x86_read_operand_reg(uc, reg, size, has_rex);
        wr(dev, off, v, size);
        MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 1 + mlen);
        return 1;
    }

    case 0x8A:                                  /* MOV r8, r/m8   (load) */
    case 0x8B: {                                /* MOV r, r/m     (load) */
        if (op[0] == 0x8A)
            size = 1;
        mlen = mmio_x86_modrm(op + 1, rex_r, rex_b,
                              &mod, &reg, &rm, &rip_rel);
        if (mod == 3)
            goto undecoded;
        v = rd(dev, off, size);
        mmio_x86_write_operand_reg(uc, reg, v, size, has_rex);
        MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 1 + mlen);
        return 1;
    }

    case 0xA0:                                  /* MOV AL, moffs8  (load) */
    case 0xA1:                                  /* MOV eAX, moffs  (load) */
    case 0xA2:                                  /* MOV moffs8, AL  (store) */
    case 0xA3: {                                /* MOV moffs, eAX  (store) */
        int asize = has67 ? 4 : 8;              /* 67: 32-bit moffs */

        if (op[0] == 0xA0 || op[0] == 0xA2)
            size = 1;
        if (op[0] == 0xA0 || op[0] == 0xA1) {
            v = rd(dev, off, size);
            mmio_x86_write_operand_reg(uc, 0, v, size, has_rex);
        } else {
            v = mmio_x86_read_operand_reg(uc, 0, size, has_rex);
            wr(dev, off, v, size);
        }
        MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 1 + asize);
        return 1;
    }

    case 0xC6:                                  /* MOV r/m8, imm8  (store) */
    case 0xC7: {                                /* MOV r/m, imm    (store) */
        if (op[0] == 0xC6)
            size = 1;
        mlen = mmio_x86_modrm(op + 1, rex_r, rex_b,
                              &mod, &reg, &rm, &rip_rel);
        if (mod == 3)
            goto undecoded;
        imm = mmio_x86_imm(op + 1 + mlen, size, &ilen);
        wr(dev, off, imm & mmio_x86_size_mask(size), size);
        MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 1 + mlen + ilen);
        return 1;
    }

    case 0x0F:
        if (op[1] == 0xB6 || op[1] == 0xB7    /* MOVZX r, r/m8|16 */
                || op[1] == 0xBE || op[1] == 0xBF) {  /* MOVSX r, r/m8|16 */
            int src_size = (op[1] == 0xB6 || op[1] == 0xBE) ? 1 : 2;
            int dst_size = rex_w ? 8 : (has66 ? 2 : 4);
            int is_signed = (op[1] == 0xBE || op[1] == 0xBF);

            mlen = mmio_x86_modrm(op + 2, rex_r, rex_b,
                                  &mod, &reg, &rm, &rip_rel);
            if (mod == 3)
                goto undecoded;
            v = rd(dev, off, src_size) & mmio_x86_size_mask(src_size);
            if (is_signed) {
                if (src_size == 1)
                    v = (uint64_t)(int64_t)(int8_t)v;
                else
                    v = (uint64_t)(int64_t)(int16_t)v;
            }
            mmio_x86_write_operand_reg(uc, reg, v, dst_size, 1);
            MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 2 + mlen);
            return 1;
        }

        /* MOVD/MOVQ between XMM and r/m. The 66 prefix selects the XMM
         * form; without it the same opcodes address the MMX file, which is
         * not tracked here. F3 0F 7E is the load form MOVQ xmm, r/m64. */
        if (op[1] == 0x6E || op[1] == 0x7E) {
            int load;

            if (op[1] == 0x6E) {
                if (!has66)
                    goto undecoded;
                load = 1;
                size = rex_w ? 8 : 4;
            } else if (rep == 0xF3) {
                load = 1;
                size = 8;
            } else {
                /* F2 0F 7E is another (non-66) form; do not guess its width. */
                if (!has66 || rep == 0xF2)
                    goto undecoded;
                load = 0;
                size = rex_w ? 8 : 4;
            }
            mlen = mmio_x86_modrm(op + 2, rex_r, rex_b,
                                  &mod, &reg, &rm, &rip_rel);
            if (mod == 3)
                goto undecoded;
            if (load) {
                uint8_t *x = mmio_x86_xmm(uc, reg);
                v = rd(dev, off, size);
                memset(x, 0, 16);
                memcpy(x, &v, (size_t)size);
            } else {
                const uint8_t *x = mmio_x86_xmm(uc, reg);
                memcpy(&v, x, (size_t)size);
                wr(dev, off, v, size);
            }
            MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 2 + mlen);
            return 1;
        }

        /* MOVUPS/MOVAPS: 16 bytes, issued as four dword accesses because
         * the device callbacks are dword-granular. F2/F3 are MOVSD/MOVSS
         * (8/4 bytes) and are not these forms. */
        if ((op[1] == 0x10 || op[1] == 0x11) && rep) {  /* MOVSS / MOVSD */
            uint8_t *x;
            size = rep == 0xF3 ? 4 : 8;
            mlen = mmio_x86_modrm(op + 2, rex_r, rex_b,
                                  &mod, &reg, &rm, &rip_rel);
            if (mod == 3)
                goto undecoded;
            x = mmio_x86_xmm(uc, reg);
            if (op[1] == 0x10) {
                v = rd(dev, off, size);
                memset(x, 0, 16);
                memcpy(x, &v, (size_t)size);
            } else {
                memcpy(&v, x, (size_t)size);
                wr(dev, off, v, size);
            }
            MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 2 + mlen);
            return 1;
        }
        if (op[1] == 0xD6 && has66) {                   /* MOVQ r/m64, xmm */
            mlen = mmio_x86_modrm(op + 2, rex_r, rex_b,
                                  &mod, &reg, &rm, &rip_rel);
            if (mod == 3)
                goto undecoded;
            memcpy(&v, mmio_x86_xmm(uc, reg), 8);
            wr(dev, off, v, 8);
            MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 2 + mlen);
            return 1;
        }
        /* And MOVAPS (28/29), MOVDQA/MOVDQU (6F/7F). */
        if (op[1] == 0x10 || op[1] == 0x11 || op[1] == 0x28 || op[1] == 0x29
                || ((op[1] == 0x6F || op[1] == 0x7F) && (has66 || rep == 0xF3))) {
            int is_load = op[1] == 0x10 || op[1] == 0x28 || op[1] == 0x6F;
            int i;

            mlen = mmio_x86_modrm(op + 2, rex_r, rex_b,
                                  &mod, &reg, &rm, &rip_rel);
            if (mod == 3)
                goto undecoded;
            if (is_load) {
                uint8_t *x = mmio_x86_xmm(uc, reg);
                for (i = 0; i < 4; i++) {
                    uint32_t d = (uint32_t)rd(dev, off + (uint32_t)i * 4, 4);
                    memcpy(x + i * 4, &d, 4);
                }
            } else {
                const uint8_t *x = mmio_x86_xmm(uc, reg);
                for (i = 0; i < 4; i++) {
                    uint32_t d;
                    memcpy(&d, x + i * 4, 4);
                    wr(dev, off + (uint32_t)i * 4, d, 4);
                }
            }
            MMIO_CTX_SET_PC(uc, MMIO_CTX_PC(uc) + prefix + 2 + mlen);
            return 1;
        }
        goto undecoded;

    default:
        goto undecoded;
    }

undecoded:
    mmio_x86_report_undecoded(uc);
    return 0;
}

#endif /* __x86_64__ && __linux__ */
#endif /* MMIO_DECODE_X86_64_H */
