/* prs_cli.c - decompress a PRS file: `prs_cli <in.prs> <out.bin>`.
 * Used by tools/prscross.py to compare the readable-core PRS decoder against
 * tools/prs.py on a real shipped file.
 */
#include <stdio.h>
#include <stdlib.h>

#include "pso_prs.h"

int main(int argc, char** argv) {
    FILE* f;
    long n;
    uint8_t* src;
    uint8_t* dst;
    int out;
    if (argc < 3) {
        fprintf(stderr, "usage: prs_cli <in.prs> <out.bin>\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "prs_cli: cannot open %s\n", argv[1]); return 1; }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    src = (uint8_t*)malloc((size_t)(n > 0 ? n : 1));
    dst = (uint8_t*)malloc(1u << 26);            /* 64 MB is plenty */
    if (!src || !dst || fread(src, 1, (size_t)n, f) != (size_t)n) {
        fprintf(stderr, "prs_cli: read failed\n"); fclose(f); return 1;
    }
    fclose(f);
    out = pso_prs_decompress(src, (uint32_t)n, dst, 1u << 26, NULL);
    if (out < 0) { fprintf(stderr, "prs_cli: decompress failed\n"); return 1; }
    f = fopen(argv[2], "wb");
    if (!f) { fprintf(stderr, "prs_cli: cannot write %s\n", argv[2]); return 1; }
    fwrite(dst, 1, (size_t)out, f);
    fclose(f);
    printf("prs_cli: %ld -> %d bytes\n", n, out);
    free(src); free(dst);
    return 0;
}
