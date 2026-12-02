/* fntest (rendering bring-up): call single recompiled game functions with chosen
 * arguments and compare the results with the exact math - a unit test of the recompiled code.
 *
 *   pso_fntest <save state>
 *
 * The save state supplies RAM and the CPU state the game had (r2/r13 small-data bases, HID2 for
 * paired singles, GQRs, FPSCR); each call sets pc = the function, lr = a sentinel, and runs the
 * dispatcher until the function returns to the sentinel. Started for the animation glitches in
 * the live renderer (limbs rotated wrong, a prop spinning about the wrong axis): it checks the
 * chain PSO3_Nj_RotateX/Y/Z -> int->double angle -> MTXRotRad -> sinf/cosf -> MTXRotTrig ->
 * MTXConcat, and the PSO3_Nj_Sin table.
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/cpu.h"
#include "dol_image.h"
#include "host.h"
#include "generated.h"
#include "game_symbols.h"

#define SNAP_CPU_BYTES offsetof(CPUState, external_read)
#define SENTINEL 0x80000004u
#define PI2 6.283185307179586

static CPUState cpu;
static int fails, checks;

static u32 rd32(u32 a) { const u8* p = cpu.ram + (a & 0x01FFFFFFu); return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void wr32(u32 a, u32 v) { u8* p = cpu.ram + (a & 0x01FFFFFFu); p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static float rdf(u32 a) { u32 v = rd32(a); float f; memcpy(&f, &v, 4); return f; }
static void wrf(u32 a, float f) { u32 v; memcpy(&v, &f, 4); wr32(a, v); }

static int load_state(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    char magic[8]; u32 cb = 0, rs = 0; u64 blocks, batches;
    CPUState saved = cpu;
    int ok = fread(magic, 1, 8, f) == 8 &&
             (!memcmp(magic, "PSOSNAP1", 8) || !memcmp(magic, "PSOSNAP2", 8)) &&
             fread(&cb, 4, 1, f) == 1 && cb == (u32)SNAP_CPU_BYTES && fread(&cpu, SNAP_CPU_BYTES, 1, f) == 1 &&
             fread(&blocks, 8, 1, f) == 1 && fread(&batches, 8, 1, f) == 1 &&
             fread(&rs, 4, 1, f) == 1 && rs == saved.ram_size && fread(saved.ram, rs, 1, f) == 1;
    fclose(f);
    memcpy((u8*)&cpu + SNAP_CPU_BYTES, (u8*)&saved + SNAP_CPU_BYTES, sizeof(CPUState) - SNAP_CPU_BYTES);
    return ok;
}

/* run the function at fn until it returns (lr = SENTINEL); r1 gets its own frame area */
static CPUState base;
static int call(u32 fn) {
    cpu.pc = fn;
    cpu.lr = SENTINEL;
    for (long n = 0; n < 5000000; n++) {
        if (cpu.pc == SENTINEL) return 1;
        if (!dolrecomp_call(&cpu, cpu.pc)) break;
    }
    printf("   call %08X (%s) did not return (pc %08X)\n", fn, pso_sym_describe(fn), cpu.pc);
    return 0;
}
static void reset_regs(void) {
    u8* ram = cpu.ram;
    cpu = base;
    cpu.ram = ram;
}

static void check(const char* what, double got, double want, double tol) {
    checks++;
    if (!(fabs(got - want) <= tol)) {
        fails++;
        if (fails <= 40) printf("   FAIL %s: got %.7f want %.7f\n", what, got, want);
    }
}

#define SCRATCH_A (base.gpr[1] - 0x800)            /* above the callee frames (r1 moved down 0x1000) */
#define SCRATCH_B (base.gpr[1] - 0x700)
#define SCRATCH_C (base.gpr[1] - 0x600)

static void set_mtx(u32 a, const double m[12]) { for (int i = 0; i < 12; i++) wrf(a + 4 * i, (float)m[i]); }
static void rot_expected(char axis, double rad, double m[12]) {
    /* the SDK's MTXRotTrig: a column-vector rotation matrix, rows of a 3x4 */
    double s = sin(rad), c = cos(rad);
    memset(m, 0, 12 * sizeof(double));
    if (axis == 'x') { m[0] = 1; m[5] = c; m[6] = -s; m[9] = s; m[10] = c; }
    if (axis == 'y') { m[0] = c; m[2] = s; m[5] = 1; m[8] = -s; m[10] = c; }
    if (axis == 'z') { m[0] = c; m[1] = -s; m[4] = s; m[5] = c; m[10] = 1; }
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: pso_fntest <save state>\n"); return 1; }
    if (!cpu_init(&cpu)) return 1;
    cpu.external_read = recomp_external_read;
    cpu.external_write = recomp_external_write;
    cpu.host_call = recomp_host_call;
    if (!dol_load(&cpu, "../pso_ep3_extracted/PsoV3.dol") && !dol_load(&cpu, "pso_ep3_extracted/PsoV3.dol")) return 1;
    if (!load_state(argv[1])) { printf("cannot load %s\n", argv[1]); return 1; }
    cpu.gpr[1] -= 0x1000;
    base = cpu;
    printf("state %s: r1 %08X r2 %08X r13 %08X hid2 %08X\n", argv[1], cpu.gpr[1], cpu.gpr[2], cpu.gpr[13], cpu.hid2);

    /* 1. sinf / cosf (0x8034CAFC / 0x8034CB20): f1 = x -> f1 */
    int f0 = fails;
    for (int i = -16; i <= 64; i++) {
        double x = i * 0.1963495408;              /* pi/16 steps, -pi .. 4 pi */
        reset_regs(); cpu.fpr[1] = x; call(0x8034CAFCu);
        char w[64]; snprintf(w, sizeof w, "sinf(%.4f)", x); check(w, cpu.fpr[1], sin(x), 2e-6);
        reset_regs(); cpu.fpr[1] = x; call(0x8034CB20u);
        snprintf(w, sizeof w, "cosf(%.4f)", x); check(w, cpu.fpr[1], cos(x), 2e-6);
    }
    printf("1. sinf/cosf: %d failures\n", fails - f0);

    /* 2. MTXRotTrig (0x8031EF5C): r3 = m, r4 = axis char, f1 = sin, f2 = cos */
    f0 = fails;
    for (int ax = 0; ax < 3; ax++) {
        char axis = "xyz"[ax];
        for (int k = 0; k < 8; k++) {
            double rad = k * 0.785398163 + 0.1, want[12];
            reset_regs(); cpu.gpr[3] = SCRATCH_A; cpu.gpr[4] = (u32)axis; cpu.fpr[1] = sin(rad); cpu.fpr[2] = cos(rad);
            call(0x8031EF5Cu);
            rot_expected(axis, rad, want);
            for (int i = 0; i < 12; i++) {
                char w[64]; snprintf(w, sizeof w, "MTXRotTrig %c %.3f [%d]", axis, rad, i);
                check(w, rdf(SCRATCH_A + 4 * i), want[i], 1e-5);
            }
        }
    }
    printf("2. MTXRotTrig: %d failures\n", fails - f0);

    /* 3. MTXConcat (0x8031ECD8): r3 = a, r4 = b, r5 = ab */
    f0 = fails;
    {
        double a[12], b[12];
        for (int i = 0; i < 12; i++) { a[i] = sin(i * 1.3 + 0.2) * 2; b[i] = cos(i * 0.7 + 0.5) * 3; }
        set_mtx(SCRATCH_A, a); set_mtx(SCRATCH_B, b);
        reset_regs(); cpu.gpr[3] = SCRATCH_A; cpu.gpr[4] = SCRATCH_B; cpu.gpr[5] = SCRATCH_C;
        call(0x8031ECD8u);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++) {
                double v = 0;
                for (int k = 0; k < 3; k++) v += (double)(float)a[r * 4 + k] * (double)(float)b[k * 4 + c];
                if (c == 3) v += (float)a[r * 4 + 3];
                char w[64]; snprintf(w, sizeof w, "MTXConcat [%d][%d]", r, c);
                check(w, rdf(SCRATCH_C + 4 * (r * 4 + c)), v, 1e-4);
            }
    }
    printf("3. MTXConcat: %d failures\n", fails - f0);

    /* 4. PSO3_Nj_RotateX/Y/Z (r3 = m, r4 = BAMS angle): m = m * R(angle * 2pi / 65536) */
    f0 = fails;
    const u32 rot_fn[3] = {0x80387D2Cu, 0x80387898u, 0x80387920u};
    for (int ax = 0; ax < 3; ax++)
        for (int k = 0; k < 16; k++) {
            int ang = k * 4096 + 300 - 32768;   /* negative and positive */
            double ident[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, want[12];
            set_mtx(SCRATCH_A, ident);
            reset_regs(); cpu.gpr[3] = SCRATCH_A; cpu.gpr[4] = (u32)ang;
            call(rot_fn[ax]);
            rot_expected("xyz"[ax], ang * PI2 / 65536.0, want);
            for (int i = 0; i < 12; i++) {
                char w[80]; snprintf(w, sizeof w, "Nj_Rotate%c(%d) [%d]", "XYZ"[ax], ang, i);
                check(w, rdf(SCRATCH_A + 4 * i), want[i], 2e-5);
            }
        }
    printf("4. Nj_RotateX/Y/Z: %d failures\n", fails - f0);

    /* 5. PSO3_Nj_Sin table (0x80384780): r3 = angle -> f1 */
    f0 = fails;
    for (int ang = 0; ang < 65536; ang += 1021) {
        reset_regs(); cpu.gpr[3] = (u32)ang; call(0x80384780u);
        char w[64]; snprintf(w, sizeof w, "Nj_Sin(%d)", ang);
        check(w, cpu.fpr[1], sin(ang * PI2 / 65536.0), 2e-3);
    }
    printf("5. Nj_Sin table: %d failures\n", fails - f0);

    printf("== %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
