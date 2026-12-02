/* pso_pathfind.h - readable core: the movement flood.
 *
 * Faithful port of rules.py's pathfind_flood (PSO3_Pathfind_FloodStep 0x80278D10
 * as driven by PSO3_Pathfind_ReachAndCost 0x80273FC0): a depth-limited recursive
 * flood that returns the FREE squares reachable within the movement allowance.
 *
 * A square is free when it is inside the playable area (outer ring impassable),
 * its tile type is 1 and it holds no other live card. A free square is
 * cost-checked against `budget` (the cost is supplied by the caller - e.g.
 * pso_move.h's pso_step_cost - with base = free_steps + occupied_steps + 1 and
 * extra = occupied_steps if pass-through else 0) and marked. A non-free square is
 * TRAVERSED only if `enter_occupied`, counts as an occupied step and is NOT
 * marked. Each expansion uses 3 of the 4 directions (never reversing) and stops
 * after `allow` steps.
 *
 * The direction table is rules.py's PF_DIRS = ((1,0),(0,-1),(-1,0),(0,1)); see
 * the note in pso_ep3_rules_engine.md (the engine's own flood table order is a
 * pre-existing open question - the reached set can depend on it for a
 * depth-limited flood).
 */
#ifndef PSO_PATHFIND_H
#define PSO_PATHFIND_H

#include <string.h>

#define PSO_PF_MAX_W 32
#define PSO_PF_MAX_H 32

typedef struct {
    int width, height;
    const unsigned char* tiles;          /* [y*width + x], tile type (1 = free) */
    const unsigned char* occupied;       /* [y*width + x], 1 = another live card */
    int sx, sy;                          /* the mover's square */
    int allow;                           /* movement allowance (steps) */
    int budget;                          /* cost budget for a free square */
    int enter_occupied;                  /* may traverse a non-free square */
    int pass_through;                    /* add the occupied-step count to the cost */
    /* cost = base + (pass_through ? occupied_steps : 0), clamped; the caller
     * supplies it (e.g. pso_move.h's pso_step_cost over the mover's statuses). */
    int (*step_cost)(void* user, int base, int extra);
    void* cost_user;
    unsigned char reached[PSO_PF_MAX_W * PSO_PF_MAX_H];  /* OUT: free reachable squares */
} PsoPathCtx;

static inline int pso_pf_passable(const PsoPathCtx* c, int x, int y) {
    if (x < 1 || y < 1 || x > c->width - 2 || y > c->height - 2) return 0;
    return c->tiles[y * c->width + x] == 1;
}

static inline int pso_pf_free(const PsoPathCtx* c, int x, int y) {
    if (!pso_pf_passable(c, x, y)) return 0;
    return !c->occupied[y * c->width + x];
}

static inline void pso_pf_step(PsoPathCtx* c, int x, int y, int d, int remaining,
                               int occ, int nfree) {
    static const int dirs[4][2] = { { 1, 0 }, { 0, -1 }, { -1, 0 }, { 0, 1 } };
    int k;
    if (!pso_pf_free(c, x, y)) {
        if (!c->enter_occupied) return;
        occ += 1;
    } else {
        int cost = c->step_cost ? c->step_cost(c->cost_user, nfree + occ + 1,
                                                c->pass_through ? occ : 0)
                                : (nfree + occ + 1);
        if (c->budget < cost) return;
        c->reached[y * c->width + x] = 1;
        nfree += 1;
    }
    remaining -= 1;
    if (remaining <= 0) return;
    for (k = 0; k < 3; k++) {
        int nd = (d + k) & 3;
        pso_pf_step(c, x + dirs[nd][0], y + dirs[nd][1], nd, remaining, occ, nfree);
    }
}

/* Run the flood; fills ctx->reached (1 = a free reachable destination). The start
 * square is never marked. Returns the number of marked squares. */
static inline int pso_pathfind_flood(PsoPathCtx* c) {
    static const int dirs[4][2] = { { 1, 0 }, { 0, -1 }, { -1, 0 }, { 0, 1 } };
    int d, i, n = 0;
    memset(c->reached, 0, (size_t)c->width * (size_t)c->height);
    for (d = 0; d < 4; d++)
        pso_pf_step(c, c->sx + dirs[d][0], c->sy + dirs[d][1], d, c->allow, 0, 0);
    if (c->sx >= 0 && c->sx < c->width && c->sy >= 0 && c->sy < c->height)
        c->reached[c->sy * c->width + c->sx] = 0;   /* the start is not a destination */
    for (i = 0; i < c->width * c->height; i++) if (c->reached[i]) n++;
    return n;
}

/* rules.py movement_range: the simpler 4-connected BFS within `allow` steps. A
 * square is reached when it is PASSABLE (valid + type 1) and either unoccupied or
 * `pass_through` is set; unlike the flood it does not distinguish free from
 * occupied destinations. Fills ctx->reached (start excluded) and returns the
 * count. This is the reference model `battledrv` uses; the flood above is the
 * engine-faithful one. */
static inline int pso_movement_range(PsoPathCtx* c) {
    static const int dirs[4][2] = { { 1, 0 }, { 0, -1 }, { -1, 0 }, { 0, 1 } };
    static int fx[PSO_PF_MAX_W * PSO_PF_MAX_H], fy[PSO_PF_MAX_W * PSO_PF_MAX_H];
    static unsigned char seen[PSO_PF_MAX_W * PSO_PF_MAX_H];
    int head = 0, tail = 0, step, i, n = 0;
    memset(seen, 0, (size_t)c->width * (size_t)c->height);
    memset(c->reached, 0, (size_t)c->width * (size_t)c->height);
    seen[c->sy * c->width + c->sx] = 1;
    fx[tail] = c->sx; fy[tail] = c->sy; tail++;
    for (step = 0; step < c->allow; step++) {
        int end = tail;
        while (head < end) {
            int x = fx[head], y = fy[head];
            head++;
            for (i = 0; i < 4; i++) {
                int nx = x + dirs[i][0], ny = y + dirs[i][1];
                if (!pso_pf_passable(c, nx, ny)) continue;
                if (c->occupied[ny * c->width + nx] && !c->pass_through) continue;
                if (seen[ny * c->width + nx]) continue;
                seen[ny * c->width + nx] = 1;
                c->reached[ny * c->width + nx] = 1;
                fx[tail] = nx; fy[tail] = ny; tail++;
                n++;
            }
        }
    }
    return n;
}

#endif /* PSO_PATHFIND_H */
