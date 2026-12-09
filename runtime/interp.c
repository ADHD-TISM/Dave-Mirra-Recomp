/* Fallback interpreter for PS1 code the recompiler missed. Off in normal play.
 *
 * With RECOMP_DISCOVER=1, a call to a missing function is logged to
 * missing_entries.txt and run here, so one run finds every missing function
 * instead of stopping at the first. It follows tools/recomp.py instruction by
 * instruction: the same helpers, the same order around delay slots, the same
 * cycle counts. Change both together; tools/interptest.py compares them. */
#include "hw.h"
#include <stdlib.h>

psx_fn psx_lookup(u32 a);

#define OP (w >> 26)
#define RS ((w >> 21) & 31)
#define RT ((w >> 16) & 31)
#define RD ((w >> 11) & 31)
#define SA ((w >> 6) & 31)
#define FN (w & 63)
#define IMM (w & 0xffffu)
#define SIMM ((u32)(s32)(s16)w)

int interp_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("RECOMP_DISCOVER"); on = e && *e && *e != '0'; }
    return on;
}

static int valid(u32 w) {
    static const u8 special[64] = { [0] = 1, [2] = 1, 1, 1, [6] = 1, 1, 1, 1, [12] = 1, 1, [16] = 1, 1, 1, 1,
                                    [24] = 1, 1, 1, 1, [32] = 1, 1, 1, 1, 1, 1, 1, 1, [42] = 1, 1 };
    u32 op = OP;
    if (op == 0) return special[FN];
    return op <= 16 || op == 18 || (op >= 32 && op <= 38) || (op >= 40 && op <= 43) || op == 46 || op == 50 || op == 58;
}
static int is_jump(u32 w) { return OP == 0 ? (FN == 8 || FN == 9) : OP >= 1 && OP <= 7; }

/* A bad pointer is not a missing function: ask for valid instructions up to a jump that ends the run. */
int interp_plausible(u32 a) {
    if (a & 3 || mr32(a) == 0) return 0;
    for (int n = 0; n < 4096; n++, a += 4) {
        u32 w = mr32(a);
        if (!valid(w)) return 0;
        if ((OP == 0 && FN == 8) || OP == 2 || (w >> 16) == 0x1000) return valid(mr32(a + 4));
    }
    return 0;
}

static void exec(u32 pc, u32 w) {
    u32 s = R[RS], t = R[RT], ea = s + SIMM, *d = &R[RD], *T = &R[RT];
    switch (OP) {
    case 0:
        switch (FN) {
        case 0:  *d = t << SA; break;
        case 2:  *d = t >> SA; break;
        case 3:  *d = (u32)((s32)t >> SA); break;
        case 4:  *d = t << (s & 31); break;
        case 6:  *d = t >> (s & 31); break;
        case 7:  *d = (u32)((s32)t >> (s & 31)); break;
        case 12: psx_syscall(pc); break;
        case 13: psx_break(pc, (w >> 6) & 0xfffff); break;
        case 16: *d = cpu.hi; break;
        case 17: cpu.hi = s; break;
        case 18: *d = cpu.lo; break;
        case 19: cpu.lo = s; break;
        case 24: { s64 m = (s64)(s32)s * (s32)t; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; }
        case 25: { u64 m = (u64)s * t; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; }
        case 26: psx_div(s, t); break;
        case 27: psx_divu(s, t); break;
        case 32: case 33: *d = s + t; break;
        case 34: case 35: *d = s - t; break;
        case 36: *d = s & t; break;
        case 37: *d = s | t; break;
        case 38: *d = s ^ t; break;
        case 39: *d = ~(s | t); break;
        case 42: *d = (s32)s < (s32)t; break;
        case 43: *d = s < t; break;
        }
        break;
    case 8: case 9: *T = ea; break;
    case 10: *T = (s32)s < (s32)SIMM; break;
    case 11: *T = s < SIMM; break;
    case 12: *T = s & IMM; break;
    case 13: *T = s | IMM; break;
    case 14: *T = s ^ IMM; break;
    case 15: *T = IMM << 16; break;
    case 16:
        if (RS == 0) { if (RT) *T = cop0_read(RD); }
        else if (RS == 4) cop0_write(RD, t);
        else if (RS == 16 && FN == 16) cop0_rfe();
        break;
    case 18:
        if (RS == 0) { if (RT) *T = gte_read(RD); }
        else if (RS == 2) { if (RT) *T = gte_readc(RD); }
        else if (RS == 4) gte_write(RD, t);
        else if (RS == 6) gte_writec(RD, t);
        else if (RS >= 16) gte_cmd(w & 0x1ffffff);
        break;
    case 32: *T = (u32)(s32)(s8)mr8(ea); break;
    case 33: *T = (u32)(s32)(s16)mr16(ea); break;
    case 34: if (RT) *T = mlwl(ea, t); break;
    case 35: *T = mr32(ea); break;
    case 36: *T = mr8(ea); break;
    case 37: *T = mr16(ea); break;
    case 38: if (RT) *T = mlwr(ea, t); break;
    case 40: mw8(ea, (u8)t); break;
    case 41: mw16(ea, (u16)t); break;
    case 42: mswl(ea, t); break;
    case 43: mw32(ea, t); break;
    case 46: mswr(ea, t); break;
    case 50: gte_write(RT, mr32(ea)); break;
    case 58: mw32(ea, gte_read(RT)); break;
    }
    R[0] = 0;
}

static int cond(u32 w) {
    u32 s = R[RS], t = R[RT];
    switch (OP) {
    case 4: return s == t;
    case 5: return s != t;
    case 6: return (s32)s <= 0;
    case 7: return (s32)s > 0;
    default: return RT & 1 ? (s32)s >= 0 : (s32)s < 0;
    }
}

/* Runs from pc until the function returns. Calls go through psx_call, so known functions run as native code. */
void psx_interp(u32 pc) {
    unsigned n = 0;
    for (;;) {
        u32 w = mr32(pc);
        if (!valid(w)) { psx_bad(pc, w); return; }
        n++;
        if (!is_jump(w)) {
            exec(pc, w); pc += 4;
            if (n >= 64) { CYC(n); n = 0; }
            continue;
        }
        u32 dw = mr32(pc + 4), op = OP, target = pc + 4 + (SIMM << 2);
#define DELAY() do { if (!is_jump(dw)) { if (!valid(dw)) { psx_bad(pc + 4, dw); return; } exec(pc + 4, dw); } } while (0)
        n++; CYC(n); n = 0;
        if (op == 0) {
            u32 t = R[RS];
            DELAY();
            if (FN == 9) {
                if (RD) R[RD] = pc + 8;
                psx_call(t); pc += 8; continue;
            }
            if (RS == 31) return;
            /* a switch jump stays in this function; a known function or the BIOS is a tail call */
            u32 p = t & 0x1fffffffu;
            if (p == 0xa0 || p == 0xb0 || p == 0xc0 || (t >> 16) == 0xbfc1 || psx_lookup(0x80000000u | (p & 0x1fffffu))) { psx_call(t); return; }
            if (!interp_plausible(t)) { psx_bad(t, mr32(t)); return; }
            pc = t; continue;
        }
        if (op == 2 || op == 3) {
            u32 t = ((pc + 4) & 0xf0000000u) | ((w & 0x3ffffffu) << 2);
            DELAY();
            if (op == 3) { R[31] = pc + 8; psx_call(t); pc += 8; continue; }
            if (psx_lookup(0x80000000u | (t & 0x1fffffu))) { psx_call(t); return; }
            pc = t; continue;
        }
        int c = cond(w);
        if (op == 1 && (RT & 0x1e) == 0x10) {   /* bltzal, bgezal */
            if (RS == 0 && (RT & 1)) { DELAY(); R[31] = pc + 8; }
            else { R[31] = pc + 8; DELAY(); }
            if (c) psx_call(target);
            pc += 8; continue;
        }
        DELAY();
        pc = c ? target : pc + 8;
#undef DELAY
    }
}
