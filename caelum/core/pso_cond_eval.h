/* pso_cond_eval.h - readable core: the ability condition DSL interpreter.
 *
 * Faithful C port of PSO3_CardCond_Evaluate (0x80248968), mirroring
 * tools/rules.py: eval_condition()/_cond_n()/_dec(). An ability slot's condition
 * (slot+0x16) is short ASCII; the first byte is the opcode and the operands are
 * packed digits (byte-0x30) or a leading decimal parsed by _dec.
 *
 * Opcodes: C/c owner card-slot tag, b plan card power <= n, d dice range,
 * h/i subject HP <=/>= n, m plan card power >= n, n sub-predicate (0..0x16),
 * o effect-0x78 status query (n%10 picks the source/extra), r arg < n,
 * s subject record cost in [lo,hi], t turn-counter divisibility.
 *
 * The engine state is supplied through function pointers so the DSL logic stays
 * readable and unit-testable without the battle model. A "card" is an opaque
 * handle; -1 means none. Callbacks return what the engine would read.
 */
#ifndef PSO_COND_EVAL_H
#define PSO_COND_EVAL_H

typedef struct PsoCondCtx PsoCondCtx;

struct PsoCondCtx {
    void* user;                 /* opaque, passed to every callback */

    int subject;                /* the card the ability acts on (-1 = none) */
    int source;                 /* the ability's provider card handle */
    int other;                  /* a second card handle */

    int plan_valid;             /* plan queries are meaningful */
    int plan_handle;            /* the card the plan targets ('b'/'m') */

    int dice;                   /* the current die value */
    int arg;                    /* param_8 */
    int mode;                   /* param_9 */
    int suppressed;             /* the 0x1b-silence pre-check */
    int dice_ctx_missing;       /* no battle RNG context */

    int dice_consulted;         /* OUT: set when 'd' fired */

    /* --- card queries --- */
    int (*card_valid)(void* u, int card);
    int (*card_cur_hp)(void* u, int card);
    int (*card_power)(void* u, int card);
    int (*card_type)(void* u, int card);              /* record.type */
    int (*card_species)(void* u, int card);           /* record.species */
    int (*card_cost)(void* u, int card);              /* record.cost */
    int (*card_turn_counter)(void* u, int card);
    int (*card_combo_depth)(void* u, int card);
    int (*card_defence_count)(void* u, int card);
    int (*card_pass_through)(void* u, int card);
    int (*card_cur_ap)(void* u, int card);
    int (*card_flag_test)(void* u, int card, unsigned mask);
    int (*card_player_index)(void* u, int card);      /* -1 = none */
    int (*card_find_status)(void* u, int card, int code, int source, int extra); /* -1 none */

    /* 'c': does player `player_index` have any board card whose ability slot's
     * condition starts with 'c'/'C' and whose second char equals `digit`? */
    int (*player_has_cond_digit)(void* u, int player_index, int digit);

    /* plan queries */
    int (*plan_has_target_flag)(void* u, unsigned flag_mask);          /* n==2 */
    int (*plan_has_slot_species)(void* u, const int* species, int n);  /* n==3 */
    int (*plan_has_target_type)(void* u, unsigned type_mask);          /* n==0x12 */

    /* n==0x15/0x16: the subject's flag mask for (n, other's player index) */
    unsigned (*player_mask)(void* u, int n, int player_index);
};

/* leading decimal (0 if none), mirroring rules.py _dec */
static inline int pso_cond_dec(const char* s) {
    int v = 0, any = 0;
    if (!s) return 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; any = 1; }
    return any ? v : 0;
}

static inline int pso_cond_digit(char c) { return c - '0'; }

/* The 'n' sub-predicate codes, named after what pso_cond_n() tests (see the
 * reference in tools/rules.py: _cond_n, and the 0x80248968 decompile). Codes
 * 6..12 are the species selectors 0x0A..0x1A; 0x15/0x16 are the player-mask
 * variants. These are documentation-in-code for callers building conditions. */
enum {
    PSO_COND_N_ALWAYS              = 0x00,
    PSO_COND_N_CREATURE            = 0x01,
    PSO_COND_N_PLAN_TARGET_FLAG2   = 0x02,  /* a declared target has card flags & 2 */
    PSO_COND_N_PLAN_SLOT_SPECIES   = 0x03,  /* a plan slot's species in {0x20,0x24,0x21} */
    PSO_COND_N_FLAG_1E000          = 0x04,
    PSO_COND_N_FLAG_1E00           = 0x05,
    PSO_COND_N_SPECIES_0A          = 0x06,  /* species 0x0A (bio) */
    PSO_COND_N_SPECIES_0B          = 0x07,
    PSO_COND_N_SPECIES_0C          = 0x08,
    PSO_COND_N_SPECIES_0D          = 0x09,
    PSO_COND_N_SPECIES_18          = 0x0A,
    PSO_COND_N_SPECIES_19          = 0x0B,
    PSO_COND_N_SPECIES_1A          = 0x0C,
    PSO_COND_N_SILENCED            = 0x0D,  /* species 0x15/0x17 or status 0x43 */
    PSO_COND_N_CREATURE_OR_SC      = 0x0E,
    PSO_COND_N_UNDEFENDED          = 0x0F,  /* combo_depth 0 and defence_count 0 */
    PSO_COND_N_PASS_THROUGH        = 0x10,
    PSO_COND_N_SAME_AP             = 0x11,  /* other.cur_ap == subject.cur_ap */
    PSO_COND_N_PLAN_TARGET_TYPE    = 0x12,  /* a declared target is creature/SC */
    PSO_COND_N_HAS_STATUS_0B       = 0x13,
    PSO_COND_N_HAS_STATUS_1C       = 0x14,
    PSO_COND_N_PLAYER_MASK_15      = 0x15,
    PSO_COND_N_PLAYER_MASK_16      = 0x16
};

/* top-level opcodes (the first byte of a condition string); 'C' is the retarget
 * prefix that turns into 'c'. Operands are DECIMAL digits. */
enum {
    PSO_COND_OP_OWNER_TAG   = 'c',
    PSO_COND_OP_OWNER_RETGT = 'C',
    PSO_COND_OP_POWER_LE    = 'b',
    PSO_COND_OP_DICE        = 'd',
    PSO_COND_OP_HP_GE       = 'h',
    PSO_COND_OP_HP_LE       = 'i',
    PSO_COND_OP_POWER_GE    = 'm',
    PSO_COND_OP_SUBPRED     = 'n',
    PSO_COND_OP_STATUS_78   = 'o',
    PSO_COND_OP_ARG_LT      = 'r',
    PSO_COND_OP_COST_RANGE  = 's',
    PSO_COND_OP_TURNS       = 't'
};

static int pso_cond_n(int n, PsoCondCtx* cx);

/* Evaluate a condition string; false when cond is NULL/empty or unmatched. */
static inline int pso_cond_eval(const char* cond, PsoCondCtx* cx) {
    char op;
    int subj;
    if (!cond || !cond[0]) return 0;
    op = cond[0];
    subj = cx->subject;

    if (op == 'C') {                       /* retarget to source/other, then 'c' */
        int tgt = cx->source >= 0 ? cx->source : cx->other;
        if (tgt < 0) return 0;
        subj = tgt;
        op = 'c';
    }
    if (op == 'c') {
        int d1, d2, p;
        if (!cond[1] || !cond[2]) return 0;
        d1 = pso_cond_digit(cond[1]);
        d2 = pso_cond_digit(cond[2]);
        if (!(d1 >= 0 && d1 <= 9 && d2 >= 0 && d2 <= 9)) return 0;
        if (subj < 0) return 0;
        p = cx->card_player_index(cx->user, subj);
        if (p < 0) return 0;
        return cx->player_has_cond_digit(cx->user, p, d2);
    }
    if (op == 'b') {
        if (!cx->plan_valid) return 0;
        if (!cx->card_valid(cx->user, cx->plan_handle)) return 0;
        return cx->card_power(cx->user, cx->plan_handle) <= pso_cond_dec(cond + 1);
    }
    if (op == 'd') {
        int lo, hi;
        if (cx->dice_ctx_missing || cx->suppressed) return 0;
        if (!cond[1] || !cond[2]) return 0;
        lo = pso_cond_digit(cond[1]);
        hi = pso_cond_digit(cond[2]);
        if (!(lo >= 0 && lo <= 9 && hi >= 0 && hi <= 9)) return 0;
        if (hi < lo) { int t = lo; lo = hi; hi = t; }
        cx->dice_consulted = 1;
        return cx->dice >= lo && cx->dice <= hi;
    }
    if (op == 'h') {
        if (subj < 0) return 0;
        return pso_cond_dec(cond + 1) <= cx->card_cur_hp(cx->user, subj);
    }
    if (op == 'i') {
        if (subj < 0) return 0;
        return cx->card_cur_hp(cx->user, subj) <= pso_cond_dec(cond + 1);
    }
    if (op == 'm') {
        if (!cx->plan_valid) return 0;
        if (!cx->card_valid(cx->user, cx->plan_handle)) return 0;
        return pso_cond_dec(cond + 1) <= cx->card_power(cx->user, cx->plan_handle);
    }
    if (op == 'n') {
        return pso_cond_n(pso_cond_dec(cond + 1), cx);
    }
    if (op == 'o') {
        int n;
        if (subj < 0) return 0;
        n = pso_cond_dec(cond + 1);
        if (n / 10 == 1) {
            int tgt = cx->source >= 0 ? cx->source : cx->other;
            if (tgt >= 0) subj = tgt;
        }
        if (n % 10 == 0)
            return cx->card_find_status(cx->user, subj, 0x78, cx->source, -1) >= 0;
        return cx->card_find_status(cx->user, subj, 0x78, cx->source, n % 10) >= 0;
    }
    if (op == 'r') {
        if (cx->suppressed) return 0;
        return cx->arg < pso_cond_dec(cond + 1);
    }
    if (op == 's') {
        int lo, hi;
        if (subj < 0) return 0;
        if (!cond[1] || !cond[2]) return 0;
        lo = pso_cond_digit(cond[1]);
        hi = pso_cond_digit(cond[2]);
        return lo <= cx->card_cost(cx->user, subj) && cx->card_cost(cx->user, subj) <= hi;
    }
    if (op == 't') {
        int n = pso_cond_dec(cond + 1);
        int card = cx->source;
        int turns;
        if (card < 0) return 0;
        turns = cx->card_turn_counter(cx->user, card);
        if (cx->mode == 4) {
            int m = turns & ~1, d = n & ~1;
            return turns > 0 && d != 0 && (m % d) == 0;
        }
        return turns > 0 && (turns % (n + 1)) == 0;
    }
    return 0;
}

/* the 'n' sub-predicate family (0..0x16) */
static int pso_cond_n(int n, PsoCondCtx* cx) {
    int subj = cx->subject;
    if (n == 0) return 1;
    if (n == 1) return subj < 0 || cx->card_type(cx->user, subj) == 0;
    if (n == 2) {
        if (!cx->plan_valid) return 0;
        return cx->plan_has_target_flag(cx->user, 2u);
    }
    if (n == 3) {
        static const int species[3] = { 0x20, 0x24, 0x21 };
        if (!cx->plan_valid) return 0;
        return cx->plan_has_slot_species(cx->user, species, 3);
    }
    if (n == 4) return subj >= 0 && cx->card_flag_test(cx->user, subj, 0x1e000u);
    if (n == 5) return subj >= 0 && cx->card_flag_test(cx->user, subj, 0x1e00u);
    if (n >= 6 && n <= 0xc) {
        static const int map[7] = { 10, 11, 12, 13, 0x18, 0x19, 0x1a };
        return subj >= 0 && cx->card_species(cx->user, subj) == map[n - 6];
    }
    if (n == 0xd) {
        int s;
        if (subj < 0) return 0;
        s = cx->card_species(cx->user, subj);
        if (s == 0x15 || s == 0x17) return 1;
        return cx->card_find_status(cx->user, subj, 0x43, -1, -1) >= 0;
    }
    if (n == 0xe) {
        int t;
        if (subj < 0) return 0;
        t = cx->card_type(cx->user, subj);
        return t == 0 || t == 1;
    }
    if (n == 0xf)
        return subj >= 0 && cx->card_combo_depth(cx->user, subj) == 0 &&
               cx->card_defence_count(cx->user, subj) == 0;
    if (n == 0x10) return subj >= 0 && cx->card_pass_through(cx->user, subj);
    if (n == 0x11) {
        if (subj < 0 || cx->other < 0) return 0;
        return cx->card_cur_ap(cx->user, cx->other) == cx->card_cur_ap(cx->user, subj);
    }
    if (n == 0x12) {
        if (!cx->plan_valid) return 0;
        return cx->plan_has_target_type(cx->user, (1u << 0) | (1u << 1));
    }
    if (n == 0x13) return subj >= 0 && cx->card_find_status(cx->user, subj, 0x0b, -1, -1) >= 0;
    if (n == 0x14) return subj >= 0 && cx->card_find_status(cx->user, subj, 0x1c, -1, -1) >= 0;
    if (n == 0x15 || n == 0x16) {
        int p = cx->card_player_index(cx->user, cx->other);
        if (p < 0) return 0;
        return subj >= 0 && cx->card_flag_test(cx->user, subj, cx->player_mask(cx->user, n, p));
    }
    return 0;
}

#endif /* PSO_COND_EVAL_H */
