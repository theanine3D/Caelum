/* pf_cli.c - cross-check CLI for the movement flood (pso_pathfind.h). Reads one
 * scenario from stdin (dimensions, start, allowance, budget, flags, the tile
 * grid, the occupied squares) and prints the reached grid. tools/pfcross.py
 * drives it against tools/rules.py. Not part of the game runtime.
 */
#include <stdio.h>
#include <string.h>
#include "pso_pathfind.h"

/* rules.py pathfind_step_cost with no statuses: base + extra, clamped [0,99] */
static int cost(void* u, int base, int extra) {
    int v = base + extra;
    (void)u;
    if (v < 0) v = 0;
    if (v > 99) v = 99;
    return v;
}

int main(void) {
    static unsigned char tiles[PSO_PF_MAX_W * PSO_PF_MAX_H];
    static unsigned char occ[PSO_PF_MAX_W * PSO_PF_MAX_H];
    char row[64];
    PsoPathCtx c;
    int W, H, sx, sy, allow, budget, enter, pass, n, i, j;
    if (scanf("%d %d %d %d %d %d %d %d", &W, &H, &sx, &sy, &allow, &budget,
              &enter, &pass) != 8)
        return 1;
    memset(tiles, 0, sizeof(tiles));
    for (i = 0; i < H; i++) {
        if (scanf("%63s", row) != 1) return 1;
        for (j = 0; j < W; j++) tiles[i * W + j] = (unsigned char)(row[j] - '0');
    }
    memset(occ, 0, sizeof(occ));
    if (scanf("%d", &n) != 1) return 1;
    for (i = 0; i < n; i++) {
        int x, y;
        if (scanf("%d %d", &x, &y) != 2) return 1;
        occ[y * W + x] = 1;
    }
    memset(&c, 0, sizeof(c));
    c.width = W; c.height = H; c.tiles = tiles; c.occupied = occ;
    c.sx = sx; c.sy = sy; c.allow = allow; c.budget = budget;
    c.enter_occupied = enter; c.pass_through = pass;
    c.step_cost = cost; c.cost_user = 0;
    i = pso_pathfind_flood(&c);
    printf("count %d\n", i);
    for (i = 0; i < H; i++) {
        for (j = 0; j < W; j++) printf("%d", c.reached[i * W + j]);
        printf("\n");
    }
    i = pso_movement_range(&c);
    printf("range %d\n", i);
    for (i = 0; i < H; i++) {
        for (j = 0; j < W; j++) printf("%d", c.reached[i * W + j]);
        printf("\n");
    }
    return 0;
}
