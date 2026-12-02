/* host_shadow.c - shadow mode: the readable core checked against the running game.
 *
 * The step from "the readable core matches logs" to "the readable core runs the game": while the
 * recompiled code still decides everything, the core (caelum/core) computes the same result
 * from the same inputs inside the running game, and every difference is reported. A rule that
 * shows no difference over many battles is ready to replace its recompiled original.
 *
 * PSO_SHADOW=1 switches it on (any run: headless or the play window). Checked so far:
 *
 *   hit   PSO3_Card_ApplyOneHit (0x8023792C): at its cross-chunk call of
 *         PSO3_Combat_ApplyDamageModifiers(ctx, card r4, &damage r5, attacker instance r6) the
 *         target card and the raw damage are captured; the core's pso_apply_damage_modifiers +
 *         pso_apply_one_hit (pso_attack_resolve.h) then predict the card's HP, which is compared
 *         with what the game left in card+0x20 (at the card's next hit, or at the end of the pad
 *         frame). The team pool (server +0x1B68/+0x1B6C) absorbs only when the game runs the
 *         effect-0x2D path, seen as a call of PSO3_Battle_ComputeTeamCounter (0x8023E3C0) between
 *         two hits. This is the in-process form of tools/cardlog.py's hit check (core/hit_cli.c).
 *
 * Card fields: +0x1C max HP, +0x20 HP, +0x44 team, +0x50 flags, +0xCC 9 status slots of 0x10
 * (opcode u8 +0, magnitude s16 +8), +0x164 the guard word, +0x1D0 the battle server.
 */
#include "host_shadow.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/pso_attack_resolve.h"

typedef struct {
    int live;
    u32 card;
    int hp, max_hp, raw, team, pool[2], pool_used;
    u32 flags, guard, inst;
    int nstat, op[9], mag[9];
    unsigned long long frame;
} PendingHit;

#define MAX_PENDING 32
static PendingHit pend[MAX_PENDING];
static PendingHit* last_hit;
static unsigned long long n_ok, n_bad;

static u32 rd32(CPUState* ctx, u32 a) {
    if (a < GC_RAM_BASE || (u64)(a - GC_RAM_BASE) + 4 > ctx->ram_size) return 0;
    const u8* p = ctx->ram + (a - GC_RAM_BASE);
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

int host_shadow_on(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("PSO_SHADOW"); v = e && atoi(e) != 0; }
    return v;
}

/* the core's verdict for one captured hit: the HP the card should have afterwards */
static int core_hit(const PendingHit* h, int* dealt) {
    PsoFxBattle b;
    PsoFxCard* t;
    int shields[2], raw, i;
    memset(&b, 0, sizeof b);
    b.card_count = 1;
    b.player_valid[0] = 1; b.team[0] = 0; b.sc[0] = 0;
    for (i = 0; i < 8; i++) b.board[0][i] = PSO_FX_NONE;
    for (i = 1; i < 4; i++) b.sc[i] = PSO_FX_NONE;
    t = &b.cards[0];
    t->owner = 0; t->cur_hp = h->hp; t->max_hp = h->max_hp; t->flags = (int)h->flags; t->guard_flags = (int)h->guard;
    for (i = 0; i < h->nstat && i < PSO_FX_MAX_STATUS; i++) {
        t->status[i].opcode = h->op[i]; t->status[i].mag = h->mag[i]; t->status_count++;
    }
    shields[0] = h->pool_used ? h->pool[h->team & 1] : 0;
    shields[1] = 0;
    *dealt = 0;
    raw = pso_apply_damage_modifiers(&b, 0, h->raw);
    pso_apply_one_hit(&b, PSO_FX_NONE, 0, raw, shields, dealt);
    return t->cur_hp;
}

static void resolve(CPUState* ctx, PendingHit* h) {
    int dealt, want = (int)rd32(ctx, h->card + 0x20), got = core_hit(h, &dealt);
    h->live = 0;
    if (last_hit == h) last_hit = NULL;
    if (got == want) { n_ok++; return; }
    if (++n_bad <= 40) {
        printf("  [shadow] HIT MISMATCH pad frame %llu: card 0x%08X hp %d/%d raw %d from %04X flags %X guard %X pool %d%s ->"
               " game hp %d, core hp %d (dealt %d); statuses", h->frame, h->card, h->hp, h->max_hp, h->raw, h->inst,
               h->flags, h->guard, h->pool[h->team & 1], h->pool_used ? " (used)" : "", want, got, dealt);
        for (int i = 0; i < h->nstat; i++) printf(" %02X:%d", h->op[i], h->mag[i]);
        printf("\n");
        fflush(stdout);
    }
}

void host_shadow_call(CPUState* ctx, u32 address, unsigned long long frame) {
    if (address == 0x8023E3C0u) {               /* PSO3_Battle_ComputeTeamCounter: the pool path ran */
        if (last_hit) last_hit->pool_used = 1;
        return;
    }
    if (address != 0x8024A940u) return;
    u32 c = ctx->gpr[4];
    if (c < GC_RAM_BASE || (u64)(c - GC_RAM_BASE) + 0x200 > ctx->ram_size) return;
    PendingHit* h = NULL;
    for (int i = 0; i < MAX_PENDING; i++)       /* a second hit on the same card settles the first */
        if (pend[i].live && pend[i].card == c) resolve(ctx, &pend[i]);
    for (int i = 0; i < MAX_PENDING; i++)
        if (!pend[i].live) { h = &pend[i]; break; }
    if (!h) return;
    u32 srv = rd32(ctx, c + 0x1D0);
    memset(h, 0, sizeof *h);
    h->live = 1; h->card = c; h->frame = frame;
    h->hp = (int)rd32(ctx, c + 0x20); h->max_hp = (int)rd32(ctx, c + 0x1C);
    h->raw = (int)rd32(ctx, ctx->gpr[5]);
    h->inst = ctx->gpr[6] & 0xFFFF;
    h->team = (int)(rd32(ctx, c + 0x44) & 1);
    h->flags = rd32(ctx, c + 0x50); h->guard = rd32(ctx, c + 0x164);
    h->pool[0] = (int)rd32(ctx, srv + 0x1B68); h->pool[1] = (int)rd32(ctx, srv + 0x1B6C);
    for (int i = 0; i < 9; i++) {
        u32 w0 = rd32(ctx, c + 0xCC + 0x10 * i), w8 = rd32(ctx, c + 0xCC + 0x10 * i + 8);
        if (w0 >> 24) { h->op[h->nstat] = (int)(w0 >> 24); h->mag[h->nstat] = (int16_t)(w8 >> 16); h->nstat++; }
    }
    last_hit = h;
}

void host_shadow_frame(CPUState* ctx) {
    for (int i = 0; i < MAX_PENDING; i++)
        if (pend[i].live) resolve(ctx, &pend[i]);
}

void host_shadow_report(void) {
    if (!host_shadow_on()) return;
    printf("pso_recomp: shadow mode: hit rule %llu checked, %llu mismatch(es)\n", n_ok + n_bad, n_bad);
}
