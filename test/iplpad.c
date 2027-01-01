// Host-side tool: derives the controller rule's table row (padrule_rev_table in
// patches/source/padrule.c) from a descrambled IPL image by locating the SDK pad driver's
// state through its code shapes. Not part of the IPL build; padrule_test.c includes it to
// check the table against the images, and `make iplpad` builds it as a command:
//   ./iplpad bs2_<revision>.bin
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include "gctypes.h"

// Does instruction w write general register r? Covers the forms the SDK compiler emits here.
static bool padrule_writes_gpr(u32 w, u32 r) {
    if (w == 0x60000000u) return false;                                          // nop
    u32 op = w >> 26, rt = (w >> 21) & 31, ra = (w >> 16) & 31;
    switch (op) {
    case 7: case 8: case 12: case 13: case 14: case 15:                         // mulli subfic addic addic. addi addis
    case 32: case 33: case 34: case 35: case 40: case 41: case 42: case 43:     // lwz lwzu lbz lbzu lhz lhzu lha lhau
        return rt == r;
    case 46: return r >= rt;                                                     // lmw
    case 20: case 21: case 23: case 24: case 25: case 26: case 27: case 28: case 29: // rlwimi rlwinm rlwnm ori oris xori xoris andi. andis.
        return ra == r;
    case 31: {
        u32 xo = (w >> 1) & 0x3FF;
        switch (xo) {                                                            // logical / shift group: rA
        case 28: case 60: case 124: case 284: case 316: case 412: case 444: case 476:
        case 24: case 536: case 792: case 824: case 26: case 922: case 954:
            return ra == r;
        }
        switch (xo & 0x1FF) {                                                    // arithmetic (OE ignored), indexed loads, mf*: rT
        case 266: case 40: case 104: case 235: case 75: case 11: case 491: case 459: case 10: case 138:
        case 8: case 136: case 202: case 234: case 200: case 232: case 23: case 55: case 87: case 119:
        case 279: case 311: case 343: case 375: case 339: case 19: case 83: case 371:
            return rt == r;
        }
        return false;
    }
    }
    return false;
}

// Resolves the address held in `reg` at code[at] by walking back over lwzu, add, addi and lis.
// Any other write to the register ends the walk. Some revisions form the base 140 words earlier.
#define PADRULE_TRACE_WORDS 160
static bool padrule_trace_base(const u32 *code, u32 at, u32 reg, u32 *out, int depth) {
    s32 disp = 0;
    for (u32 k = 1; k <= PADRULE_TRACE_WORDS && k <= at; k++) {
        u32 w = code[at - k], op = w >> 26, rt = (w >> 21) & 31, ra = (w >> 16) & 31;
        if (op == 33 && ra == reg) { disp += (s16)(w & 0xFFFF); continue; }                  // lwzu rX,d(reg)
        if (op == 31 && ((w >> 1) & 0x1FF) == 266 && rt == reg) {                           // add reg,rA,rB
            u32 rb = (w >> 11) & 31, a;
            if (depth > 0 && padrule_trace_base(code, at - k, ra, &a, depth - 1)) { *out = a + disp; return true; }
            if (depth > 0 && padrule_trace_base(code, at - k, rb, &a, depth - 1)) { *out = a + disp; return true; }
            return false;
        }
        if (op == 14 && rt == reg) {                                                         // addi reg,rA,lo (li when rA = 0)
            disp += (s16)(w & 0xFFFF);
            if (ra == 0) { *out = (u32)disp; return true; }
            reg = ra;
            continue;
        }
        if (op == 15 && rt == reg && ra == 0) { *out = (u32)((s32)(w << 16) + disp); return true; } // lis reg,hi
        if (padrule_writes_gpr(w, reg)) return false;
    }
    return false;
}

// Finds the SI driver's Type[4]. Every SI.c that has it stores SI_ERROR_NO_RESPONSE into
// Type[chan] unless the entry is busy:
//   lwz r0,0(rA) ; rlwinm. r0,r0,0,24,24 ; bne ; stw rZ,0(rA)      rZ = 8, set within 12 words
// Registers are wild-carded; rA is resolved with padrule_trace_base. Returns 0 when not found.
static u32 padrule_find_si_type(const u32 *code, u32 nwords) {
    for (u32 st = 2; st < nwords; st++) {
        if ((code[st] & 0xFC00FFFFu) != 0x90000000u) continue;                              // stw rZ,0(rA)
        u32 rz = (code[st] >> 21) & 31, ra = (code[st] >> 16) & 31;
        bool have_li = false;                                                                 // li rZ,8 before it, rZ untouched since
        for (u32 k = 1; k <= 12 && k <= st; k++) {
            u32 w = code[st - k];
            if (w == (0x38000008u | (rz << 21))) { have_li = true; break; }
            if (padrule_writes_gpr(w, rz)) break;
        }
        if (!have_li) continue;
        bool have_test = false;
        for (u32 k = 1; k <= 6 && k <= st; k++) if ((code[st - k] & 0xFC00FFFFu) == 0x54000631u) have_test = true;
        if (!have_test) continue;
        u32 addr;
        if (!padrule_trace_base(code, st, ra, &addr, 1)) continue;
        if (addr >= 0x81400000u && addr < 0x81700000u && (addr & 3) == 0) return addr;
    }
    return 0;
}

// Finds PAD.c's EnabledBits / ResettingBits / ResettingChan through PADRead's "no controller"
// branch:
//     lwz r0,E(r13) ; and. r0,r0,rBit ; bne ; li r0,-1 ; stb r0,10(rStatus)        E = EnabledBits
// preceded within 44 words by the "not ready" test
//     lwz r0,R(r13) ; .. and. r0,r0,rBit ; .. bne ; lwz r0,C(r13) ; cmpw r0,rChan ; bne ; li r0,-2
// Offsets are SDA-relative; the caller adds the IPL's r13.
static bool padrule_find_pad_bits(const u32 *code, u32 nwords, s16 off[3]) {
    for (u32 i = 4; i + 1 < nwords; i++) {
        if (code[i] != 0x3800FFFFu || (code[i + 1] & 0xFFE0FFFFu) != 0x9800000Au) continue;   // li r0,-1 ; stb r0,10(rS)
        s16 e = 0; bool have_e = false, have_and = false, have_bne = false;
        for (u32 k = 1; k <= 3; k++) {
            u32 w = code[i - k];
            if ((w & 0xFFFF0003u) == 0x40820000u) have_bne = true;
            else if ((w & 0xFFE007FFu) == 0x7C000039u) have_and = true;
            else if ((w & 0xFFFF0000u) == 0x800D0000u) { e = (s16)(w & 0xFFFF); have_e = true; }
        }
        if (!(have_e && have_and && have_bne)) continue;
        s16 c = 0, r = 0; bool have_c = false, have_r = false, have_m2 = false;
        for (u32 k = 4; k <= 44 && k <= i; k++) {
            u32 w = code[i - k];
            if (w == 0x3800FFFEu) have_m2 = true;                                                 // li r0,-2 (PAD_ERR_NOT_READY)
            if (!have_c) {
                if ((w & 0xFFFF0000u) == 0x800D0000u && (code[i - k + 1] & 0xFFE007FFu) == 0x7C000000u) { c = (s16)(w & 0xFFFF); have_c = true; }
                continue;
            }
            if ((w & 0xFFFF0000u) == 0x800D0000u) {
                for (u32 j = 1; j <= 6; j++) if ((code[i - k + j] & 0xFFE007FFu) == 0x7C000039u) { r = (s16)(w & 0xFFFF); have_r = true; break; }
                if (have_r) break;
            }
        }
        if (have_c && have_r && have_m2 && e != r && e != c && r != c) { off[0] = e; off[1] = r; off[2] = c; return true; }
    }
    return false;
}

#ifdef IPLPAD_MAIN
// The IPL's own register setup, lis rN,hi ; ori rN,rN,lo near the start of the image.
static u32 iplpad_find_reg(const u32 *code, u32 n, u32 reg) {
    for (u32 i = 0; i + 1 < n && i < 0x400; i++)
        if ((code[i] & 0xFFFF0000u) == (0x3C000000u | (reg << 21)) &&
            (code[i + 1] & 0xFFFF0000u) == (0x60000000u | (reg << 21) | (reg << 16)))
            return (code[i] << 16) | (code[i + 1] & 0xFFFF);
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: %s <descrambled IPL image>\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    static u32 img[0x100000 / 4];
    size_t n = fread(img, 4, sizeof img / 4, f); fclose(f);
    for (size_t k = 0; k < n; k++) img[k] = __builtin_bswap32(img[k]);   // big-endian file
    u32 r2 = iplpad_find_reg(img, (u32)n, 2), r13 = iplpad_find_reg(img, (u32)n, 13);
    u32 type = padrule_find_si_type(img, (u32)n);
    s16 off[3]; bool bits = padrule_find_pad_bits(img, (u32)n, off);
    printf("r2 (sdata2) = %08x   r13 (sdata) = %08x   (get_ipl_revision in patches/source/ipl.c)\n", r2, r13);
    printf("SI Type[]     = %08x%s\n", type, type ? "" : "   (none: SDK without Type[], as NTSC 1.0)");
    if (!bits) { printf("PAD bits not found\n"); return 1; }
    printf("EnabledBits   = %08x   ResettingBits = %08x   ResettingChan = %08x\n",
           r13 + (s32)off[0], r13 + (s32)off[1], r13 + (s32)off[2]);
    printf("table row:      { IPL_xxx, 0x%08Xu, 0x%08Xu, 0x%08Xu, 0x%08Xu },\n",
           type, r13 + (s32)off[0], r13 + (s32)off[1], r13 + (s32)off[2]);
    return 0;
}
#endif
