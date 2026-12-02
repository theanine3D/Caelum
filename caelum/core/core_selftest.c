/* core_selftest.c - self-test for the readable core modules.
 *
 * Build target `pso_core_selftest` (see caelum/CMakeLists.txt). The struct
 * offsets are checked at compile time by pso_card.h's _Static_asserts; this
 * executable checks the runtime helpers and prints a single OK/FAIL line so it
 * can be wired into a check suite.
 */
#include <stdio.h>
#include <string.h>

#include "pso_card.h"
#include "pso_effect_table.h"
#include "pso_battle.h"
#include "pso_status.h"
#include "pso_magnitude.h"
#include "pso_magnitude_eval.h"
#include "pso_cond_eval.h"
#include "pso_damage.h"
#include "pso_livecard.h"
#include "pso_range.h"
#include "pso_dice.h"
#include "pso_lfg.h"
#include "pso_move.h"
#include "pso_effects.h"
#include "pso_target.h"
#include "pso_effect_apply.h"
#include "pso_model.h"
#include "pso_turn.h"
#include "pso_ai.h"
#include "pso_ai_plan.h"
#include "pso_rng.h"
#include "pso_assist_power.h"
#include "pso_attack_resolve.h"
#include "pso_attack_power.h"
#include "pso_pathfind.h"
#include "pso_board.h"
#include "pso_abilities.h"
#include "pso_status_revert.h"

static int test_varfn(int token_index, void* user) {
    (void)user;
    return token_index == 4 ? 5 : 0;   /* 'hp' = 5 */
}

/* --- minimal mock battle for the condition DSL --- */
typedef struct {
    int valid, cur_hp, power, type, species, cost, turn_counter;
    int combo_depth, defence_count, pass_through, cur_ap, player_index;
    unsigned flags;
} MockCard;
static MockCard g_cards[3];
static int g_player_has_digit;
static unsigned g_player_mask;

static int mc_valid(void* u, int c) { (void)u; return c >= 0 && c < 3 && g_cards[c].valid; }
static int mc_hp(void* u, int c) { (void)u; return g_cards[c].cur_hp; }
static int mc_power(void* u, int c) { (void)u; return g_cards[c].power; }
static int mc_type(void* u, int c) { (void)u; return g_cards[c].type; }
static int mc_species(void* u, int c) { (void)u; return g_cards[c].species; }
static int mc_cost(void* u, int c) { (void)u; return g_cards[c].cost; }
static int mc_turns(void* u, int c) { (void)u; return g_cards[c].turn_counter; }
static int mc_combo(void* u, int c) { (void)u; return g_cards[c].combo_depth; }
static int mc_defcnt(void* u, int c) { (void)u; return g_cards[c].defence_count; }
static int mc_pass(void* u, int c) { (void)u; return g_cards[c].pass_through; }
static int mc_cur_ap(void* u, int c) { (void)u; return g_cards[c].cur_ap; }
static int mc_flag(void* u, int c, unsigned m) { (void)u; return (g_cards[c].flags & m) != 0; }
static int mc_player(void* u, int c) { (void)u; return g_cards[c].player_index; }
static int mc_status(void* u, int c, int code, int src, int extra) {
    (void)u; (void)c; (void)src; (void)extra;
    if (code == 0x0b || code == 0x78) return 0;   /* present */
    return -1;                                     /* absent */
}
static int mc_has_digit(void* u, int p, int d) { (void)u; (void)p; return d == g_player_has_digit; }
static int mc_plan_flag(void* u, unsigned m) { (void)u; return (m & 2u) != 0; }
static int mc_plan_species(void* u, const int* sp, int n) {
    int i; (void)u;
    for (i = 0; i < n; i++) if (sp[i] == 0x20) return 1;
    return 0;
}
static int mc_plan_type(void* u, unsigned m) { (void)u; return (m & 1u) != 0; }
static unsigned mc_mask(void* u, int n, int p) { (void)u; (void)n; (void)p; return g_player_mask; }

static void mk_cond_ctx(PsoCondCtx* cx) {
    memset(cx, 0, sizeof(*cx));
    cx->subject = 0; cx->source = 1; cx->other = 2;
    cx->plan_valid = 1; cx->plan_handle = 0;
    cx->dice = 5; cx->arg = 3; cx->mode = 0;
    cx->card_valid = mc_valid; cx->card_cur_hp = mc_hp; cx->card_power = mc_power;
    cx->card_type = mc_type; cx->card_species = mc_species; cx->card_cost = mc_cost;
    cx->card_turn_counter = mc_turns; cx->card_combo_depth = mc_combo;
    cx->card_defence_count = mc_defcnt; cx->card_pass_through = mc_pass;
    cx->card_cur_ap = mc_cur_ap; cx->card_flag_test = mc_flag;
    cx->card_player_index = mc_player; cx->card_find_status = mc_status;
    cx->player_has_cond_digit = mc_has_digit;
    cx->plan_has_target_flag = mc_plan_flag;
    cx->plan_has_slot_species = mc_plan_species;
    cx->plan_has_target_type = mc_plan_type;
    cx->player_mask = mc_mask;
}

static int failures = 0;

static void check(int cond, const char* what) {
    if (!cond) {
        printf("core_selftest: FAIL %s\n", what);
        failures++;
    }
}

/* --- mock battle for the target resolver --- */
static int set_eq(const int* out, int n, const int* exp, int m) {
    int i;
    if (n != m) return 0;
    for (i = 0; i < n; i++) if (out[i] != exp[i]) return 0;
    return 1;
}

static void set_card(PsoTcard* c, int owner, int slot, int id, int type, int species,
                     int hp, int max_hp, int x, int y) {
    memset(c, 0, sizeof(*c));
    c->owner = owner; c->slot = slot; c->card_id = id; c->type = type;
    c->species = species; c->cur_hp = hp; c->max_hp = max_hp; c->x = x; c->y = y;
}

static void mk_target_battle(PsoTbattle* b) {
    int i, j;
    memset(b, 0, sizeof(*b));
    b->card_count = 8;
    for (i = 0; i < 4; i++)
        for (j = 0; j < PSO_T_BOARD_SLOTS; j++) b->players[i].board[j] = PSO_T_NONE;
    /* P0: SC 0, board {1,2};  P1: SC 3, board {4};  P2: SC 5, board {6,7} */
    b->players[0].valid = 1; b->players[0].team = 0; b->players[0].sc = 0;
    b->players[0].board[0] = 1; b->players[0].board[1] = 2;
    b->players[1].valid = 1; b->players[1].team = 0; b->players[1].sc = 3;
    b->players[1].board[0] = 4;
    b->players[2].valid = 1; b->players[2].team = 1; b->players[2].sc = 5;
    b->players[2].board[0] = 6; b->players[2].board[1] = 7;
    b->players[3].valid = 0;
    set_card(&b->cards[0], 0, 0, 0x10, 0, 0x00, 20, 20, 2, 2);   /* P0 SC, range sel 2 */
    b->cards[0].range_sel = 2;
    set_card(&b->cards[1], 0, 1, 0x11, 3, 0x0A, 10, 12, 3, 3);   /* wounded, pass-through */
    b->cards[1].pass_through = 1; b->cards[1].cost = 5;
    set_card(&b->cards[2], 0, 2, 0x12, 2, 0x00, 5, 5, 2, 3);     /* action, whole-field range */
    b->cards[2].range_sel = 6;
    set_card(&b->cards[3], 1, 0, 0x20, 0, 0x00, 15, 15, 8, 8);
    set_card(&b->cards[4], 1, 1, 0x21, 3, 0x0B, 4, 4, 9, 8);
    b->cards[4].cost = 1;
    set_card(&b->cards[5], 2, 0, 0x30, 0, 0x01, 18, 18, 12, 12);
    set_card(&b->cards[6], 2, 1, 0x31, 3, 0x0A, 8, 8, 11, 12);   /* status 0x0B */
    b->cards[6].status[0] = 0x0B; b->cards[6].status_count = 1; b->cards[6].cost = 4;
    set_card(&b->cards[7], 2, 2, 0x32, 2, 0x00, 6, 6, 12, 11);   /* action, pass-through */
    b->cards[7].pass_through = 1;
}

/* --- minimal mutable battle for the effect dispatcher --- */
static void fx_card(PsoFxCard* c, int owner, int inst, int species, int hp, int max_hp) {
    memset(c, 0, sizeof(*c));
    c->owner = owner; c->instance_id = inst; c->species = species;
    c->cur_hp = hp; c->max_hp = max_hp;
}

static void mk_fx_battle(PsoFxBattle* b) {
    int p, i;
    memset(b, 0, sizeof(*b));
    b->card_count = 4;
    for (p = 0; p < 4; p++) {
        b->player_valid[p] = (p != 3);
        b->team[p] = p / 2;
        b->sc[p] = PSO_FX_NONE;
        for (i = 0; i < 8; i++) b->board[p][i] = PSO_FX_NONE;
    }
    b->sc[0] = 0; b->board[0][0] = 1; b->board[0][1] = 2; b->board[1][0] = 3;
    b->team_shield[0] = 10; b->team_shield[1] = 4;
    fx_card(&b->cards[0], 0, 0x0000, 0x0A, 20, 20);
    fx_card(&b->cards[1], 0, 0x0001, 0x0B, 12, 20);
    b->cards[1].card_id = 0x21; b->cards[1].cur_ap = 7; b->cards[1].cur_tp = 3;
    fx_card(&b->cards[2], 0, 0x0002, 0x0B, 10, 10);
    b->cards[2].attack_mode = 1; b->cards[2].cur_ap = 9; b->cards[2].cur_tp = 8;
    fx_card(&b->cards[3], 1, 0x0100, 0x0A, 15, 15);
}

/* deterministic rand01 stubs for the dice tests */
static double g_rand_seq[4];
static int g_rand_i;
static double fx_rand_half(void* u) { (void)u; return 0.5; }
static double seq_rand01(void* u) { (void)u; return g_rand_seq[g_rand_i++]; }


int main(void) {
    /* Known answers from PAL unpack instructions, including the two variable
     * modes that matching Python/C implementations previously both reversed. */
    {
        const int packed[] = {0, 1007, 2005, 3003, 4004, 1999, 2999, 3999, 4999};
        const int modes[] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
        const int values[] = {0, 7, 5, -3, 4, 0, 0, 0, 0};
        for (unsigned i = 0; i < sizeof packed / sizeof packed[0]; i++) {
            int mode, value;
            pso_card_unpack_stat(packed[i], &mode, &value);
            check(mode == modes[i] && value == values[i], "card stat unpack: PAL known answer");
        }
    }
    /* BE card id round-trip through the accessor. */
    PsoCardDef d;
    memset(&d, 0, sizeof(d));
    d.id[0] = 0x01; d.id[1] = 0x23; d.id[2] = 0x45; d.id[3] = 0x67;
    check(pso_card_id(&d) == 0x01234567u, "big-endian card id");

    /* base stats land on the documented bytes. */
    d.hp = 12; d.ap = 3; d.tp = 4; d.mv = 2;
    d.card_type = PSO_CARD_TYPE_ARKZ_SC; d.cost = 3; d.rarity = 5; d.species[1] = 0x0B;
    check(pso_card_hp(&d) == 12, "hp");
    check(pso_card_ap(&d) == 3, "ap");
    check(pso_card_tp(&d) == 4, "tp");
    check(pso_card_mv(&d) == 2, "mv");
    check(pso_card_type(&d) == PSO_CARD_TYPE_ARKZ_SC && pso_card_is_sc(&d), "card_type");
    check(pso_card_cost(&d) == 3, "cost");
    check(pso_card_rarity(&d) == 5, "rarity");
    check(pso_card_species(&d) == 0x0B, "species");

    /* ability slot field offsets (same numbers the exploit/doc uses). */
    d.ability[1][0x01] = 0x2A;   /* opcode */
    d.ability[1][0x11] = 0x03;   /* trigger */
    d.ability[1][0x1B] = 0x09;   /* operand */
    check(pso_slot_opcode(&d, 1) == 0x2A, "slot opcode");
    check(pso_slot_trigger(&d, 1) == 0x03, "slot trigger");
    check(pso_slot_operand(&d, 1) == 0x09, "slot operand");

    /* SC HP rule: (rules > 0 ? rules : 15) + signed record, clamped [1, 99]. */
    check(pso_sc_effective_hp(0, 10) == 25, "SC hp floor 15");
    check(pso_sc_effective_hp(20, 10) == 30, "SC hp uses rules>15");
    check(pso_sc_effective_hp(100, 50) == 99, "SC hp clamps to 99");
    check(pso_sc_effective_hp(-5, 0) == 15, "SC hp base 15 when rules <= 0");
    check(pso_sc_effective_hp(10, 4) == 14, "SC hp uses a rules base below 15 (real ch.4 state)");
    check(pso_sc_effective_hp(15, -1) == 14, "SC hp signed record (real ch.2 state)");
    d.hp = -3;
    check(pso_card_hp(&d) == -3, "signed record hp");

    /* effect-opcode table (generated from pso_ep3_effect_table.txt). */
    check(PSO_EFFECT_COUNT == 120, "effect table has 120 opcodes");
    check(pso_effect_semantics(0x00)[0] == '\0', "opcode 0x00 is the unused tail");
    check(strstr(pso_effect_semantics(0x01), "AP bonus") != NULL, "opcode 0x01 semantics");
    check(pso_effect_handler(0x01) != 0, "opcode 0x01 has a handler");
    check(pso_effect_semantics(0xFF)[0] == '\0', "out-of-range opcode is safe");
    check(pso_effect_gate(0x01) == 1, "effect gate 0x01 = attack-power");
    check(pso_effect_gate(0x02) == 0, "effect gate 0x02 passive");
    check(pso_effect_gate(0x09) == 4, "effect gate 0x09 = state change");
    check(pso_effect_applies(0x01, 1) == 1, "effect 0x01 applies under mask 1");
    check(pso_effect_applies(0x01, 2) == 0, "effect 0x01 not under mask 2");
    check(pso_effect_applies(0x09, 4) == 1, "effect 0x09 applies under mask 4");
    check(pso_effect_applies(0x02, 0xFFFFFFFFu) == 0, "passive effect never applies");

    /* battle cascade: fewer SC losses, then more SC HP / kills / damage. */
    {
        PsoTeamScore a = { 0, 30, 5, 100 };
        PsoTeamScore b = { 1, 99, 9, 999 };
        check(pso_battle_decide(&a, &b) == PSO_TEAM_A, "fewer SC losses wins first");
        b.sc_losses = 0;                       /* -> SC HP decides */
        check(pso_battle_decide(&a, &b) == PSO_TEAM_B, "more SC HP next");
        b.sc_hp_total = 30;                    /* -> kills decide */
        check(pso_battle_decide(&a, &b) == PSO_TEAM_B, "more kills next");
        b.kills_dealt = 5;                     /* -> damage decides */
        check(pso_battle_decide(&a, &b) == PSO_TEAM_B, "more damage next");
        b.damage_dealt = 100;                  /* all equal -> dice-off */
        check(pso_battle_decide(&a, &b) == PSO_TIE, "tie needs the dice-off");
    }
    {
        int wa = 0, wb = 0;
        pso_first_player_weights(10, 4, &wa, &wb);
        check(wa == 6 && wb == 4, "first-player weights from rules");
        check(pso_weighted_dice_off(5, 6, 6, 4) == 0, "weighted dice-off team A");
        check(pso_weighted_dice_off(5, 10, 6, 4) == 1, "weighted dice-off team B");
        check(pso_weighted_dice_off(4, 6, 6, 4) == -1, "weighted dice-off tie re-rolls");
    }

    /* status-slot duration model. */
    {
        PsoStatusSlot s;
        memset(&s, 0, sizeof(s));
        s.src_card_be[0] = 0x01; s.src_card_be[1] = 0x23;
        s.param_be[0] = 0xFF; s.param_be[1] = 0xFE;  /* -2 */
        check(pso_status_src_card(&s) == 0x0123, "status src card big-endian");
        check(pso_status_param(&s) == -2, "status param signed big-endian");

        check(pso_status_next_duration(5, 1) == 4, "countdown decrements");
        check(pso_status_next_duration(1, 1) == 0, "countdown expires at 0");
        check(pso_status_next_duration(5, 0) == 1, "lapse forces one final turn");
        check(pso_status_next_duration(1, 0) == 0, "lapsed last turn expires");
        check(pso_status_next_duration(PSO_STATUS_PERMANENT, 0) == PSO_STATUS_PERMANENT,
              "99 'c' never decrements");
        check(pso_status_next_duration(PSO_STATUS_PERMANENT_SURVIVE, 0) == PSO_STATUS_PERMANENT_SURVIVE,
              "100 'd' never decrements");
        check(pso_status_is_permanent(PSO_STATUS_CONDITIONAL), "102 'f' is permanent");
    }

    /* status-slot query (PSO3_Card_QueryAbility): mode 0 max rank, mode 1 max
     * param (first wins ties), optional param sum. */
    {
        PsoStatusSlot slots[9];
        PsoStatusSlot winner;
        int sum = 0, hit;
        memset(slots, 0, sizeof(slots));
        slots[0].opcode = 0x05; slots[0].rank = 3; slots[0].param_be[1] = 10;
        slots[1].opcode = 0x05; slots[1].rank = 7; slots[1].param_be[1] = 5;
        slots[2].opcode = 0x05; slots[2].rank = 7; slots[2].param_be[1] = 20;
        slots[3].opcode = 0x06; slots[3].rank = 9; slots[3].param_be[1] = 99;
        hit = pso_status_query(slots, 9, 0x05, 0, &winner, &sum);
        check(hit == 1, "query mode0 max rank, first tie wins");
        check(sum == 35, "query mode0 sums params 10+5+20");
        hit = pso_status_query(slots, 9, 0x05, 1, &winner, &sum);
        check(hit == 2, "query mode1 max param");
        check(pso_status_param(&winner) == 20, "query winner copied out");
        check(pso_status_query(slots, 9, 0x99, 0, NULL, NULL) == -1, "query no match");
    }

    /* status-slot installation matching (PSO3_Card_ApplyStatusSlot). */
    {
        PsoStatusSlot slots[9];
        int k;
        memset(slots, 0, sizeof(slots));
        slots[0].opcode = 0x05; slots[0].src_slot_index = 1;
        slots[0].src_card_be[0] = 0x12; slots[0].src_card_be[1] = 0x34;
        slots[1].opcode = 0x0a;
        check(pso_status_find_slot(slots, 9, 0x05, 1, 0x1234) == 0, "slot match opcode+source");
        check(pso_status_find_slot(slots, 9, 0x05, 2, 0x1234) == 2, "slot falls back to first empty");
        slots[3].opcode = 0x6a;
        check(pso_status_find_slot(slots, 9, 0x6a, 9, 9) == 3, "slot 0x6a matches opcode alone");
        for (k = 0; k < 9; k++) slots[k].opcode = 0x01;
        check(pso_status_find_slot(slots, 9, 0x77, 0, 0) == -1, "slot full and no match -> -1");
    }

    /* status-slot application (PSO3_Card_ApplyStatusSlot). */
    {
        PsoStatusSlot slots[9];
        int idx, k;
        memset(slots, 0, sizeof(slots));
        idx = pso_status_apply_slot(slots, 9, 0x05, 2, 0x0123, 0x0456, 7, 9, 't', 3, 4, 0);
        check(idx == 0 && slots[0].opcode == 0x05 && slots[0].duration == 3,
              "status apply writes opcode + duration");
        check(pso_status_src_card(&slots[0]) == 0x0123 &&
              pso_status_related(&slots[0]) == 0x0456, "status apply writes source + related");
        check(pso_status_param(&slots[0]) == 7 && slots[0]._pad0c[0] == 9 &&
              slots[0]._pad02[1] == 4, "status apply writes param/extra/dice");
        check(slots[0].rank == 10, "status apply rank 10");

        memset(slots, 0, sizeof(slots));
        pso_status_apply_slot(slots, 9, 0x6A, 1, 0x0100, 0, 40, 0, 't', 2, 0, 0);
        idx = pso_status_apply_slot(slots, 9, 0x6A, 1, 0x0100, 0, 30, 0, 't', 2, 0, 0);
        check(idx == 0 && pso_status_param(&slots[0]) == 70, "status 0x6a stacks param");
        memset(slots, 0, sizeof(slots));
        pso_status_apply_slot(slots, 9, 0x6A, 1, 0x0100, 0, 99, 0, 't', 2, 0, 0);
        pso_status_apply_slot(slots, 9, 0x6A, 1, 0x0100, 0, 99, 0, 't', 2, 0, 0);
        check(pso_status_param(&slots[0]) == 198, "status 0x6a accumulator clamp caps only the carry");

        memset(slots, 0, sizeof(slots));
        pso_status_apply_slot(slots, 9, 0x01, 1, 1, 0, 0, 0, 'e', 0, 0, 0);
        check(slots[0].duration == PSO_STATUS_PERMANENT, "status mode 'e' = 99");
        memset(slots, 0, sizeof(slots));
        pso_status_apply_slot(slots, 9, 0x01, 1, 1, 0, 0, 0, 'f', 0, 0, 0);
        check(slots[0].duration == PSO_STATUS_PERMANENT_SURVIVE, "status mode 'f' = 100");
        memset(slots, 0, sizeof(slots));
        pso_status_apply_slot(slots, 9, 0x01, 1, 1, 0, 0, 0, 'r', 0, 0, 0);
        check(slots[0].duration == PSO_STATUS_CONDITIONAL, "status mode 'r' = 102");
        memset(slots, 0, sizeof(slots));
        pso_status_apply_slot(slots, 9, 0x01, 1, 1, 0, 0, 0, 'a', 5, 0, 0);
        check(slots[0].duration == 0 && slots[0]._pad02[0] == 5, "status mode 'a' writes magnitude");
        memset(slots, 0, sizeof(slots));
        pso_status_apply_slot(slots, 9, 0x01, 1, 1, 0, 0, 0, 't', 9, -1, 4);
        check(slots[0]._pad02[1] == 4, "status negative duration rolls the dice");

        for (k = 0; k < 9; k++) { memset(&slots[k], 0, sizeof(slots[k])); slots[k].opcode = 0x01; }
        check(pso_status_apply_slot(slots, 9, 0x77, 0, 0, 0, 0, 0, 't', 1, 0, 0) == -1,
              "status apply full -> -1");

        /* rank sort: occupied slots get sequential ranks in slot order */
        memset(slots, 0, sizeof(slots));
        slots[0].opcode = 1; slots[0].rank = 5;
        slots[2].opcode = 2; slots[2].rank = 3;
        slots[5].opcode = 3; slots[5].rank = 9;
        check(pso_status_sort_by_rank(slots, 9) == 3 && slots[0].rank == 0 &&
              slots[2].rank == 1 && slots[5].rank == 2, "status rank sort renumbers in slot order");
        check(slots[1].opcode == 0, "status rank sort leaves empty slots");
    }

    /* duration-mode letters. */
    {
        unsigned dur = 0;
        int mag = 0;
        check(pso_duration_mode('t', 3, &dur, &mag) == 1 && dur == 3, "duration 't' = N");
        check(pso_duration_mode('e', 0, &dur, &mag) == 1 && dur == PSO_STATUS_PERMANENT, "duration 'e' = 99");
        check(pso_duration_mode('f', 0, &dur, &mag) == 1 && dur == PSO_STATUS_PERMANENT_SURVIVE, "duration 'f' = 100");
        check(pso_duration_mode('r', 0, &dur, &mag) == 1 && dur == PSO_STATUS_CONDITIONAL, "duration 'r' = 102");
        check(pso_duration_mode('a', 7, &dur, &mag) == 0 && mag == 7, "duration 'a' writes magnitude");
        check(pso_duration_mode('z', 0, &dur, &mag) == -1, "duration unknown letter");
    }

    /* magnitude-variable vocabulary (table at 0x8047B278). */
    check(PSO_MAG_TOKEN_COUNT == 39, "39 magnitude tokens");
    check(pso_mag_token_index("hp") == 4, "token 'hp' index");
    check(pso_mag_token_index("ehp") == 38, "token 'ehp' index");
    check(pso_mag_token_index("ff") == 19, "token 'ff' index");
    check(pso_mag_token_index("zz") == -1, "unknown token");
    check(strcmp(pso_mag_tokens[30].token, "adm") == 0, "token 30 is 'adm'");

    /* magnitude-expression evaluator (left-to-right, one-token operator delay). */
    check(pso_mag_eval("3+4", test_varfn, 0).value == 7, "mag 3+4");
    check(pso_mag_eval("10-3", test_varfn, 0).value == 7, "mag 10-3");
    check(pso_mag_eval("2*5", test_varfn, 0).value == 10, "mag 2*5");
    check(pso_mag_eval("6/4", test_varfn, 0).value == 2, "mag 6/4 rounds half-up");
    check(pso_mag_eval("7//2", test_varfn, 0).value == 3, "mag 7//2 floors");
    check(pso_mag_eval("5/0", test_varfn, 0).value == 0, "mag divide by zero -> 0");
    check(pso_mag_eval("3+4*2", test_varfn, 0).value == 14, "mag 3+4*2 is left-to-right");
    check(pso_mag_eval("hp", test_varfn, 0).value == 5, "mag variable hp");
    check(pso_mag_eval("hp+2", test_varfn, 0).value == 7, "mag hp+2");
    check(pso_mag_eval("7-10", test_varfn, 0).value == -3, "mag negative result");
    check(pso_mag_eval("zz", test_varfn, 0).value == 0, "mag unknown identifier ignored");
    check(pso_mag_eval("dc", test_varfn, 0).dice_dependent == 1, "mag dc is dice-dependent");
    check(pso_mag_eval("hp", test_varfn, 0).dice_dependent == 0, "mag hp is not dice-dependent");

    /* condition DSL (PSO3_CardCond_Evaluate) against a mock battle. */
    {
        PsoCondCtx cx;
        memset(g_cards, 0, sizeof(g_cards));
        g_cards[0].valid = 1; g_cards[0].cur_hp = 5; g_cards[0].power = 7;
        g_cards[0].type = 0; g_cards[0].species = 10; g_cards[0].cost = 3;
        g_cards[0].turn_counter = 4; g_cards[0].combo_depth = 0;
        g_cards[0].defence_count = 0; g_cards[0].pass_through = 1;
        g_cards[0].cur_ap = 2; g_cards[0].player_index = 0; g_cards[0].flags = 0x1e000u;
        g_cards[1].valid = 1; g_cards[1].turn_counter = 4;   /* the 't' opcode reads source */
        g_cards[2].valid = 1; g_cards[2].cur_ap = 2;
        g_player_has_digit = 3; g_player_mask = 0x1e000u;

        mk_cond_ctx(&cx);
        check(!pso_cond_eval("", &cx), "cond empty");
        check(pso_cond_eval("n0", &cx), "cond n0 true");
        check(pso_cond_eval("n1", &cx), "cond n1 creature");
        check(pso_cond_eval("h5", &cx), "cond h5");
        check(!pso_cond_eval("h6", &cx), "cond h6 false");
        check(pso_cond_eval("i5", &cx), "cond i5");
        check(!pso_cond_eval("i4", &cx), "cond i4 false");
        check(pso_cond_eval("b10", &cx), "cond b10");
        check(!pso_cond_eval("b5", &cx), "cond b5 false");
        check(pso_cond_eval("m5", &cx), "cond m5");
        check(!pso_cond_eval("m8", &cx), "cond m8 false");
        check(pso_cond_eval("s35", &cx), "cond s35");
        check(!pso_cond_eval("s12", &cx), "cond s12 false");
        check(pso_cond_eval("d46", &cx) && cx.dice_consulted, "cond d46 in range");
        cx.dice = 7;
        check(!pso_cond_eval("d46", &cx), "cond d46 out of range");
        cx.dice = 5;
        check(pso_cond_eval("t3", &cx), "cond t3 turns%4==0");
        check(pso_cond_eval("n2", &cx), "cond n2 plan target flag");
        check(pso_cond_eval("n3", &cx), "cond n3 plan slot species");
        check(pso_cond_eval("n6", &cx), "cond n6 species 0x0a");
        check(pso_cond_eval("n14", &cx), "cond n14 creature-or-SC");
        check(pso_cond_eval("n16", &cx), "cond n16 pass-through");
        check(pso_cond_eval("n18", &cx), "cond n18 plan target type");
        check(pso_cond_eval("n19", &cx), "cond n19 status 0x0b");
        check(!pso_cond_eval("n20", &cx), "cond n20 status 0x1c absent");
        check(pso_cond_eval("n21", &cx), "cond n21 player mask");
        check(pso_cond_eval("c03", &cx), "cond c03 owner tag digit");
        check(pso_cond_eval("o0", &cx), "cond o0 effect 0x78 present");
        check(pso_cond_eval("r5", &cx), "cond r5 arg<5");
        check(!pso_cond_eval("r2", &cx), "cond r2 arg<2 false");
        check(!pso_cond_eval("x", &cx), "cond unknown opcode");
        cx.suppressed = 1;
        check(!pso_cond_eval("d46", &cx), "cond d suppressed");
        check(!pso_cond_eval("r5", &cx), "cond r suppressed");
        cx.suppressed = 0;
        {
            char buf[8];
            snprintf(buf, sizeof(buf), "n%d", (int)PSO_COND_N_CREATURE_OR_SC);
            check(pso_cond_eval(buf, &cx), "cond named N_CREATURE_OR_SC");
            buf[0] = (char)PSO_COND_OP_HP_GE; buf[1] = '5'; buf[2] = 0;
            check(pso_cond_eval(buf, &cx), "cond named OP_HP_GE");
        }
    }

    /* damage / attack-stat arithmetic. */
    {
        unsigned char fx1[2] = { 0x71, 0x00 };
        unsigned char fx2[2] = { 0x71, 0x71 };
        unsigned char fx3[2] = { 0x71, 0x75 };
        unsigned char fx4[1] = { 0x75 };
        int prim = 0, sec = 0;

        check(pso_compute_damage(10, 3, 2) == 5, "damage 10-3-2");
        check(pso_compute_damage(3, 10, 0) == 0, "damage clamped at 0");
        check(pso_compute_damage(3, 10, 5) == -5, "damage can go negative (quirk)");
        check(pso_attack_stat_mode(fx1, 1) == 1, "stat mode 0x71 -> 1");
        check(pso_attack_stat_mode(fx2, 2) == 0, "stat mode 0x71 twice cancels");
        check(pso_attack_stat_mode(fx3, 2) == 2, "stat mode 0x71 then 0x75 -> 2");
        check(pso_attack_stat_mode(fx4, 1) == 2, "stat mode 0x75 -> 2");
        pso_select_attack_stats(0, 11, 22, 33, &prim, &sec);
        check(prim == 22 && sec == 33, "attack stats mode 0 = AP,TP");
        pso_select_attack_stats(1, 11, 22, 33, &prim, &sec);
        check(prim == 33 && sec == 22, "attack stats mode 1 = TP,AP");
        pso_select_attack_stats(2, 11, 22, 33, &prim, &sec);
        check(prim == 11 && sec == 33, "attack stats mode 2 = HP,TP");
        check(pso_is_combatant(0) && pso_is_combatant(1) && pso_is_combatant(3), "combatant 0/1/3");
        check(!pso_is_combatant(2), "action is not a combatant");
        check(pso_clamp99(100) == 99, "clamp99 ceiling");
        check(pso_clamp99(50) == 50, "clamp99 pass-through");
        check(pso_clamp99(-1) == -1, "clamp99 -1 wraps to -1");
        check(pso_clamp99(-200) == 56, "clamp99 -200 wraps to 56");
        {
            int mx = 10;
            check(pso_card_set_hp(&mx, 15, 0) == 15 && mx == 15, "setHP mode0 raises max");
            mx = 10;
            check(pso_card_set_hp(&mx, 15, 1) == 10 && mx == 10, "setHP mode1 clamps to max");
            mx = 10;
            check(pso_card_set_hp(&mx, -5, 0) == 0, "setHP negative -> 0");
            mx = 10;
            check(pso_card_set_hp(&mx, -5, 1) == 0, "setHP negative -> 0 (clamp mode)");
        }
        check(pso_intercept_pick(4, 5, 3) == 0, "intercept pick (4+5)%3");
        check(pso_intercept_pick(2, 2, 4) == 0, "intercept pick (2+2)%4");
        check(pso_intercept_pick(3, 3, 5) == 1, "intercept pick (3+3)%5");
        check(pso_intercept_pick(1, 1, 0) == 0, "intercept pick empty list");
        check(pso_final_attack_power(1, 10, 2, 0, 0, 1, 0) == 12, "final power physical AP+bonus");
        check(pso_final_attack_power(1, 10, 2, 0, 0, 2, 0) == 24, "final power multiplier");
        check(pso_final_attack_power(2, 0, 0, 5, 3, 1, 0) == 8, "final power technique TP+bonus");
        check(pso_final_attack_power(0, 50, 50, 50, 50, 1, 0) == 0, "final power mode 0 = 0");
        check(pso_final_attack_power(1, 100, 0, 0, 0, 1, 0) == 99, "final power clamp 99");
        check(pso_final_attack_power(1, 98, 0, 0, 0, 1, 0) == 98, "final power below cap unchanged");
        check(pso_final_attack_power(1, 98, 0, 0, 0, 1, 1) == 99, "final power +5 clamp");
        check(pso_final_attack_power(1, 90, 0, 0, 0, 1, 1) == 95, "final power flag 0x100 +5");
        check(pso_damage_modifier(3, 'n', 5) == 0, "modifier n small-hit immune");
        check(pso_damage_modifier(7, 'n', 5) == 7, "modifier n big hit passes");
        check(pso_damage_modifier(7, 's', 5) == 0, "modifier s big-hit immune");
        check(pso_damage_modifier(3, 's', 5) == 3, "modifier s small hit passes");
        check(pso_damage_modifier(7, 'r', 5) == 3, "modifier r halves");
        check(pso_damage_modifier(8, 'q', 5) == 4, "modifier q halves");
        check(pso_damage_modifier(3, 'r', 5) == 3, "modifier r below threshold");
        check(pso_damage_modifier(7, 'x', 5) == 7, "modifier unknown unchanged");
        {
            int pool = 6;
            check(pso_shield_absorb(10, &pool) == 4 && pool == 0, "shield absorb exhausts pool");
            pool = 6;
            check(pso_shield_absorb(4, &pool) == 0 && pool == 2, "shield absorb partial");
        }
        check(pso_power_override('`', 5, 5, 0, 12) == 12, "override ` matches source card");
        check(pso_power_override('`', 5, 6, 0, 12) == -1, "override ` no match");
        check(pso_power_override('_', 5, 0, 5, 7) == 7, "override _ matches related card");
        check(pso_power_override('_', 5, 0, 6, 7) == -1, "override _ no match");
        check(pso_power_override('a', 5, 5, 5, 7) == -1, "override unknown opcode");
    }

    /* live card layout + big-endian accessors (offsets are _Static_assert'd). */
    {
        PsoLiveCard c;
        memset(&c, 0, sizeof(c));
        c.max_hp[0] = 0; c.max_hp[1] = 0; c.max_hp[2] = 0; c.max_hp[3] = 25;
        c.cur_hp[3] = 20;
        c.card_id[0] = 0x01; c.card_id[1] = 0x23;
        c.instance_id[0] = 0x00; c.instance_id[1] = 0x05;
        c.sc_id[0] = 0x00; c.sc_id[1] = 0x05;
        c.team[3] = 2;
        c.flags[3] = 0x04;
        c.ap[0] = 0xFF; c.ap[1] = 0xF6;  /* ap = -10 */
        c.tp[1] = 7;                     /* tp = 7 */
        check(pso_live_max_hp(&c) == 25, "live max_hp BE");
        check(pso_live_cur_hp(&c) == 20, "live cur_hp BE");
        check(pso_live_card_id(&c) == 0x0123, "live card_id BE");
        check(pso_live_instance_id(&c) == 5, "live instance_id BE");
        check(pso_live_sc_id(&c) == 5, "live sc_id BE");
        check(pso_live_team(&c) == 2, "live team BE");
        check(pso_live_flags(&c) == 4, "live flags BE");
        check(pso_live_ap(&c) == -10, "live ap signed BE");
        check(pso_live_tp(&c) == 7, "live tp signed BE");
        check(((uint8_t*)pso_live_status(&c, 1)) - ((uint8_t*)&c) == 0xDC, "live status stride");
        check(sizeof(PsoLiveCard) == 0x1DC, "live card size");
        memset(&c, 0, sizeof(c));
        pso_lc_put32(c.max_hp, 20); pso_lc_put32(c.cur_hp, 20);
        check(pso_live_set_hp(&c, 30, 0) == 30 && pso_live_max_hp(&c) == 30, "live setHP raises max");
        check(pso_live_set_hp(&c, 40, 1) == 30 && pso_live_cur_hp(&c) == 30, "live setHP clamps to max");
        check(pso_live_set_hp(&c, -5, 1) == 0, "live setHP negative -> 0");
    }

    /* attack-range templates + BuildRangeMask expansion. */
    {
        unsigned char g[PSO_RANGE_GRID];
        int n, i;
        pso_range_build_mask(1, g);
        n = 0; for (i = 0; i < 81; i++) n += (g[i] != 0);
        check(n == 1 && g[3 * 9 + 4] == 1, "range sel1 single cell at (3,4)");
        pso_range_build_mask(2, g);
        n = 0; for (i = 0; i < 81; i++) n += (g[i] != 0);
        check(n == 3 && g[3 * 9 + 3] && g[3 * 9 + 4] && g[3 * 9 + 5], "range sel2 horizontal 3");
        pso_range_build_mask(3, g);
        n = 0; for (i = 0; i < 81; i++) n += (g[i] != 0);
        check(n == 3 && g[1 * 9 + 4] && g[2 * 9 + 4] && g[3 * 9 + 4], "range sel3 vertical 3");
        pso_range_build_mask(4, g);
        n = 0; for (i = 0; i < 81; i++) n += (g[i] != 0);
        check(n == 8 && g[4 * 9 + 4] == 0, "range sel4 hollow 3x3");
        pso_range_build_mask(5, g);
        n = 0; for (i = 0; i < 81; i++) n += (g[i] != 0);
        check(n == 2, "range sel5 vertical 2");
        pso_range_build_mask(6, g);
        check(pso_range_is_whole_field(6), "range sel6 whole-field flag");
        n = 0; for (i = 0; i < 81; i++) n += (g[i] == 2);
        check(n == 81, "range sel6 all cells = 2");
        pso_range_build_mask(8, g);
        n = 0; for (i = 0; i < 81; i++) n += (g[i] != 0);
        check(n == 9, "range sel8 filled 3x3");
        pso_range_build_mask(9, g);
        n = 0; for (i = 0; i < 81; i++) n += (g[i] != 0);
        check(n == 0, "range sel9 empty");
        check(!pso_range_is_whole_field(1), "range sel1 not whole field");
    }

    /* target resolver (PSO3_CardAbility_ResolveTargets) + the Select* helpers. */
    {
        PsoTbattle b;
        PsoTplan plan;
        int out[PSO_T_MAX_TARGETS];
        int n;

        mk_target_battle(&b);

        /* range machinery: card0 sel2 = horizontal-3; rules.py maps template row
         * r -> dy = 4-r, so the pattern sits one square in front (y+1) and
         * covers (1,3),(2,3),(3,3); subject card0 is at (2,2). */
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 3, 0, out);
        { int e[2] = { 1, 2 }; check(set_eq(out, n, e, 2), "target mode 3 horizontal-3 range"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 9, 0, out);
        { int e[2] = { 1, 2 }; check(set_eq(out, n, e, 2), "target mode 9 side-filtered range"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 0x23, 0, out);
        { int e[2] = { 1, 2 }; check(set_eq(out, n, e, 2), "target mode 0x23 gifoie range"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 0x17, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 0x17 gifoie no side, no actions"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 0x16, 0, out);
        { int e[2] = { 1, 0 }; check(set_eq(out, n, e, 2), "target mode 0x16 range + subject"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 0x26, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 0x26 gifoie side, no subject"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 0x29, 0, out);
        { int e[2] = { 1, 2 }; check(set_eq(out, n, e, 2), "target mode 0x29 creatures/actions + own"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, 4, NULL, 0x30, 0, out);
        { int e[3] = { 1, 2, 4 }; check(set_eq(out, n, e, 3), "target mode 0x30 range + target"); }

        /* simple selectors */
        n = pso_resolve_targets(&b, PSO_T_NONE, 1, PSO_T_NONE, NULL, 1, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 1 = subject"); }
        n = pso_resolve_targets(&b, 1, PSO_T_NONE, PSO_T_NONE, NULL, 0x11, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 0x11 = source"); }
        n = pso_resolve_targets(&b, 1, PSO_T_NONE, PSO_T_NONE, NULL, 8, 0, out);
        { int e[1] = { 0 }; check(set_eq(out, n, e, 1), "target mode 8 = source player SC"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, NULL, 0x13, 0, out);
        { int e[2] = { 0, 3 }; check(set_eq(out, n, e, 2), "target mode 0x13 SCs species 0"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, NULL, 0x14, 0, out);
        { int e[1] = { 5 }; check(set_eq(out, n, e, 1), "target mode 0x14 SCs species 1"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, NULL, 0x15, 0, out);
        check(n == 0, "target mode 0x15 SCs species 2 empty");
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, NULL, 0x1B, 0, out);
        { int e[2] = { 1, 6 }; check(set_eq(out, n, e, 2), "target mode 0x1B species 0x0a"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, NULL, 0x18, 0, out);
        { int e[1] = { 6 }; check(set_eq(out, n, e, 1), "target mode 0x18 status 0x0b"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, NULL, 0x1A, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 0x1A wounded margin 1"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, NULL, 0x19, 0, out);
        { int e[2] = { 1, 7 }; check(set_eq(out, n, e, 2), "target mode 0x19 pass-through"); }

        /* post-pass filtered selectors (subject card2 = whole-field range on the
         * subject's own player, per Battle.filter_targets_post_pass) */
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0xF, 0, out);
        { int e[2] = { 1, 2 }; check(set_eq(out, n, e, 2), "target mode 0xF all board -> own player"); }
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0x10, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 0x10 hp >= 8"); }
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0x25, 0, out);
        check(n == 0, "target mode 0x25 opposite-team -> not subject's player");
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 10, 0, out);
        { int e[2] = { 1, 2 }; check(set_eq(out, n, e, 2), "target mode 0x0A same-team"); }
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0xB, 0, out);
        { int e[2] = { 1, 2 }; check(set_eq(out, n, e, 2), "target mode 0x0B allied creatures"); }
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0xC, 0, out);
        { int e[1] = { 2 }; check(set_eq(out, n, e, 1), "target mode 0x0C non-pass-through"); }
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0x27, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 0x27 cost >= 4"); }
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0x28, 0, out);
        { int e[1] = { 2 }; check(set_eq(out, n, e, 1), "target mode 0x28 cost <= 3"); }

        /* plan-driven modes (plan handles are card indices here) */
        memset(&plan, 0, sizeof(plan));
        plan.handle = 2;
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, &plan, 7, 0, out);
        { int e[1] = { 2 }; check(set_eq(out, n, e, 1), "target mode 7 action/assist"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, &plan, 6, 0, out);
        { int e[2] = { 0, 2 }; check(set_eq(out, n, e, 2), "target mode 6 item -> owner SC + item"); }

        memset(&plan, 0, sizeof(plan));
        plan.handle = PSO_T_NONE;
        plan.targets[0] = 1; plan.targets[1] = 3; plan.target_count = 2;
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, &plan, 2, 0, out);
        { int e[2] = { 1, 3 }; check(set_eq(out, n, e, 2), "target mode 2 declared targets"); }

        plan.targets[0] = 0; plan.targets[1] = 1; plan.targets[2] = 3; plan.target_count = 3;
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, &plan, 0x22, 0, out);
        { int e[1] = { 1 }; check(set_eq(out, n, e, 1), "target mode 0x22 creature/action filter"); }
        n = pso_resolve_targets(&b, PSO_T_NONE, PSO_T_NONE, PSO_T_NONE, &plan, 0x24, 0, out);
        { int e[2] = { 0, 3 }; check(set_eq(out, n, e, 2), "target mode 0x24 SC filter"); }

        /* mode 4: plan.slots from the source card onward */
        memset(&plan, 0, sizeof(plan));
        plan.handle = PSO_T_NONE;
        plan.slots[0] = 1; plan.slots[1] = 2; plan.slots[2] = 5; plan.slot_count = 3;
        n = pso_resolve_targets(&b, 1, PSO_T_NONE, PSO_T_NONE, &plan, 4, 0, out);
        { int e[3] = { 1, 2, 5 }; check(set_eq(out, n, e, 3), "target mode 4 plan slots from handle A"); }

        /* the filter_flag condition hook + mode 0 */
        n = pso_resolve_targets(&b, 2, PSO_T_NONE, PSO_T_NONE, NULL, 0xF, 1, out);
        check(n == 2, "filter_flag with no callback keeps all (n00 model)");
        n = pso_resolve_targets(&b, 1, PSO_T_NONE, PSO_T_NONE, NULL, 0, 0, out);
        check(n == 0, "target mode 0 empty");

        /* instance helper (still the documented encoding) */
        check(pso_t_instance(&b.cards[4]) == 0x0101, "instance = owner<<8|slot");
        check(!pso_t_has_assist(&b, 0, PSO_T_ASSIST_HEAVY_FOG), "no heavy fog by default");
        b.assist_codes[0][0] = PSO_T_ASSIST_HEAVY_FOG; b.assist_count[0] = 1;
        n = pso_resolve_targets(&b, PSO_T_NONE, 0, PSO_T_NONE, NULL, 3, 0, out);
        check(n == 0, "heavy fog assist hides the range");
    }

    /* effect dispatcher (PSO3_CardEffect_Apply). */
    {
        PsoFxBattle fb;
        PsoFxStatus slot;
        int ret;

        /* opcode 0x01 AP bonus under mask 1 */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].ap_bonus = 2;
        ret = pso_fx_apply(&fb, &slot, 1, 5, 0, 0x01, 1, 2);
        check(ret == 1 && fb.cards[1].ap_bonus == 7, "fx 0x01 AP bonus +5");
        check(slot.mag_applied == 5, "fx records mag_applied");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].ap_bonus = 2;
        pso_fx_apply(&fb, &slot, 1, 5, 0, 0x01, 4, 2);
        check(fb.cards[1].ap_bonus == 2, "fx 0x01 needs mask bit 0");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].ap_bonus = 50;
        pso_fx_apply(&fb, &slot, 1, 200, 0, 0x01, 1, 2);
        check(fb.cards[1].ap_bonus == 99, "fx c99 clamps +200 to 99");

        /* opcode 0x09 direct damage (mask 4) floors at 0 */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        pso_fx_apply(&fb, &slot, 1, 100, 0, 0x09, 4, 2);
        check(fb.cards[1].cur_hp == 0, "fx 0x09 damage floors at 0");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        pso_fx_apply(&fb, &slot, 1, -5, 0, 0x09, 4, 2);
        check(fb.cards[1].cur_hp == 12, "fx 0x09 negative mag is a no-op");

        /* opcode 0x04 sets power under mask 2 */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        ret = pso_fx_apply(&fb, &slot, 1, 8, 0, 0x04, 2, 2);
        check(ret == 1 && fb.cards[1].power == 8, "fx 0x04 power");

        /* opcode 0x1A guard flag / power-block zeroing */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].ap_total = 9; fb.cards[1].tp_bonus = 8;
        pso_fx_apply(&fb, &slot, 1, 1, 0, 0x1A, 4, 2);
        check((fb.cards[1].guard_flags & 0x40) != 0, "fx 0x1A guard flag");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].ap_total = 9; fb.cards[1].tp_bonus = 8;
        pso_fx_apply(&fb, &slot, 1, 1, 0, 0x1A, 3, 2);
        check(fb.cards[1].ap_total == 0 && fb.cards[1].tp_bonus == 0, "fx 0x1A zeroes power block");

        /* opcode 0x32 nullify-vs-species 0x0B under mask 2 */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].ap_total = 9;
        ret = pso_fx_apply(&fb, &slot, 1, 1, 0, 0x32, 2, 2);
        check(ret == 1 && fb.cards[1].ap_total == 0, "fx 0x32 nullify vs species");

        /* global guards */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].flags = 1; fb.cards[1].ap_bonus = 2;
        ret = pso_fx_apply(&fb, &slot, 1, 5, 0, 0x01, 1, 2);
        check(ret == 0 && fb.cards[1].ap_bonus == 2, "fx flags bit0 aborts");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].flags = 2;
        ret = pso_fx_apply(&fb, &slot, 1, 100, 0, 0x09, 4, 2);
        check(ret == 0 && fb.cards[1].cur_hp == 12, "fx destroyed clears phase 4");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].guard_flags = 0x10; slot.src_card = 0x0999; slot.related = 0x0999;
        ret = pso_fx_apply(&fb, &slot, 1, 100, 0, 0x09, 4, 2);
        check(ret == 0 && fb.cards[1].cur_hp == 12, "fx guard 0x10 clears phase 4");

        /* incoming-power opcodes */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].incoming_power = 5;
        pso_fx_apply(&fb, &slot, 1, 3, 0, 0x59, 0x20, 2);
        check(fb.cards[1].incoming_power == 8, "fx 0x59 incoming += a");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].incoming_power = 5;
        pso_fx_apply(&fb, &slot, 1, 3, 0, 0x67, 0x40, 2);
        check(fb.cards[1].incoming_power == 0, "fx 0x67 incoming = 0");
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].incoming_power = 5;
        pso_fx_apply(&fb, &slot, 1, 7, 0, 0x66, 0x40, 2);
        check(fb.cards[1].incoming_power == 7, "fx 0x66 incoming = m1");

        /* opcode 0x2B raises max HP (c99 clamps the result) */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        pso_fx_apply(&fb, &slot, 1, 100, 0, 0x2B, 4, 2);
        check(fb.cards[1].max_hp == 99 && fb.cards[1].cur_hp == 99, "fx 0x2B raises max HP");

        /* opcode 0x1D cleanse strips the 13 codes; returns 0 */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[1].status[0].opcode = 0x05;
        fb.cards[1].status[1].opcode = 0x01;
        fb.cards[1].status_count = 2;
        pso_fx_apply(&fb, &slot, 1, 1, 0, 0x1D, 4, 2);
        check(fb.cards[1].status_count == 1 && fb.cards[1].status[0].opcode == 0x01, "fx 0x1D cleanse");
        check(pso_fx_apply(&fb, &slot, 1, 1, 0, 0x1D, 4, 2) == 0, "fx 0x1D returns 0");

        /* opcode 0x49 steals the source's status list */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        fb.cards[2].status[0].opcode = 0x09; fb.cards[2].status[0].mag = 5;
        fb.cards[2].status_count = 1;
        fb.cards[1].status[0].opcode = 0x77; fb.cards[1].status_count = 1;
        pso_fx_apply(&fb, &slot, 1, 1, 0, 0x49, 4, 2);
        check(fb.cards[1].status_count == 1 && fb.cards[1].status[0].opcode == 0x09 &&
              fb.cards[1].status[0].mag == 5 && fb.cards[1].status[0].src_card == 1,
              "fx 0x49 status steal");

        /* return conventions */
        mk_fx_battle(&fb); memset(&slot, 0, sizeof(slot));
        check(pso_fx_apply(&fb, &slot, 1, 1, 0, 0x2A, 0x7F, 2) == 0, "fx 0x2A returns 0");
        check(pso_fx_apply(&fb, &slot, 1, 1, 0, 0x02, 0x7F, 2) == 0, "fx passive returns 0");
        check(pso_fx_apply(&fb, &slot, 1, 1, 0, 0x3F, 0x7F, 2) == 1, "fx 0x3F returns 1");
        check(pso_fx_apply(&fb, &slot, 1, 1, 0, 0x99, 0x7F, 2) == 0, "fx unknown opcode 0");
    }

    /* randomness: the C-runtime LCG (CRand) + the turn-dice roller. */
    {
        PsoCRand a, c;
        int i, ok, seen[12];

        a = pso_crand_init(0xDEADBEEFu);
        c = pso_crand_init(0xDEADBEEFu);
        ok = 1;
        for (i = 0; i < 16; i++) if (pso_crand_rand(&a) != pso_crand_rand(&c)) ok = 0;
        check(ok, "crand deterministic for a seed");

        c = pso_crand_init(1);
        ok = 1;
        for (i = 0; i < 32; i++) { int v = pso_crand_rand(&c); if (v < 0 || v > 0x7FFF) ok = 0; }
        check(ok, "crand output in [0,0x7FFF]");

        c = pso_crand_init(7);
        for (i = 0; i < 12; i++) seen[i] = 0;
        {
            int sh[12];
            pso_crand_shuffled_indices(&c, 12, sh);
            ok = 1;
            for (i = 0; i < 12; i++) { if (sh[i] < 0 || sh[i] >= 12 || seen[sh[i]]) ok = 0; seen[sh[i]] = 1; }
            check(ok, "shuffled_indices is a permutation");
        }

        /* a constant rand01 = 0.5 -> rand_below(6) = 3 -> dice start at 4 */
        {
            PsoDice d = pso_dice_init(fx_rand_half, NULL);
            pso_dice_roll_turn(&d, 1, 6, 0, NULL, 0, 0, 0);
            check(d.last_d1 == 4 && d.last_d2 == 4, "dice base 4/4");
            d = pso_dice_init(fx_rand_half, NULL);
            { static const int m[1] = { 1 }; pso_dice_roll_turn(&d, 1, 6, 0, m, 1, 0, 0); }
            check(d.last_d1 == 2 && d.last_d2 == 2, "dice halve-up modifier");
            d = pso_dice_init(fx_rand_half, NULL);
            { static const int m[1] = { 0x49 }; pso_dice_roll_turn(&d, 1, 6, 0, m, 1, 0, 0); }
            check(d.last_d1 == 6 && d.last_d2 == 6, "dice force-6 modifier");
            d = pso_dice_init(fx_rand_half, NULL);
            pso_dice_roll_turn(&d, 1, 6, 0, NULL, 0, 1, 0);
            check(d.last_d1 == 5 && d.last_d2 == 4, "dice plus-one hits d1 only");
            d = pso_dice_init(fx_rand_half, NULL);
            pso_dice_roll_turn(&d, 1, 6, 0, NULL, 0, 0, 20);
            check(d.last_d1 == 9 && d.last_d2 == 9, "dice clamp at 9");
        }
        /* two different rolls via a stateful rand01: d1 from 0.0, d2 from 0.99 */
        g_rand_seq[0] = 0.0; g_rand_seq[1] = 0.99; g_rand_i = 0;
        {
            PsoDice d = pso_dice_init(seq_rand01, NULL);
            pso_dice_roll_turn(&d, 1, 6, 0, NULL, 0, 0, 0);
            check(d.last_d1 == 1 && d.last_d2 == 6, "dice two independent draws");
            g_rand_i = 0;
            d = pso_dice_init(seq_rand01, NULL);
            pso_dice_roll_turn(&d, 1, 6, 1, NULL, 0, 0, 0);
            check(d.last_d1 == 6 && d.last_d2 == 1, "dice swap makes d2 primary");
            check(d.draws == 2, "dice counts draws");
        }

        /* AI weighted gate + roulette pick. */
        {
            static const int wts[4] = { 10, 20, 30, 40 };
            static const int zero[2] = { 0, 0 };
            g_rand_seq[0] = 0.0; g_rand_i = 0;
            check(pso_weighted_roll(0, seq_rand01, NULL) == 0, "gate weight 0 never");
            g_rand_seq[0] = 0.99; g_rand_i = 0;
            check(pso_weighted_roll(200, seq_rand01, NULL) == 1, "gate weight 200 always");
            g_rand_seq[0] = 0.4; g_rand_i = 0;
            check(pso_weighted_roll(50, seq_rand01, NULL) == 1, "gate 50% below");
            g_rand_seq[0] = 0.6; g_rand_i = 0;
            check(pso_weighted_roll(50, seq_rand01, NULL) == 0, "gate 50% above");
            g_rand_seq[0] = 0.0; g_rand_i = 0;
            check(pso_weighted_pick(wts, 4, seq_rand01, NULL) == 0, "pick bucket 0");
            g_rand_seq[0] = 0.35; g_rand_i = 0;
            check(pso_weighted_pick(wts, 4, seq_rand01, NULL) == 2, "pick bucket 2");
            g_rand_seq[0] = 0.99; g_rand_i = 0;
            check(pso_weighted_pick(wts, 4, seq_rand01, NULL) == 3, "pick bucket 3");
            g_rand_seq[0] = 0.0; g_rand_i = 0;
            check(pso_weighted_pick(zero, 2, seq_rand01, NULL) == 0, "pick total 0");
        }
    }

    /* assist AP/TP bonus table + final attack power. */
    {
        PsoAssistCard c;
        int ap, tp, codes[1];
        c.type = 3; c.species = 0x0A; c.cost = 5; c.attack_mode = 1;
        c.team_count = 5; c.team_loss_count = 6; c.adjacent_allies = 1;
        codes[0] = 6;  pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == -2 && tp == 0, "assist 6 physical AP -2");
        codes[0] = 7;  pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == 2, "assist 7 physical AP +2");
        codes[0] = 0x10; pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == 2, "assist 0x10 team_count/2");
        codes[0] = 0x36; pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(tp == 2, "assist 0x36 combatant TP +2");
        codes[0] = 0x1C; pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(tp == 0, "assist 0x1c needs mode 2");
        c.attack_mode = 2; pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(tp == 2, "assist 0x1c technique TP +2");
        c.attack_mode = 1;
        codes[0] = 0x37; pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == 2, "assist 0x37 species 0x0a AP +2");
        codes[0] = 0x3E; pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == 2, "assist 0x3e non-SC cost>3 AP +2");
        codes[0] = 0x43; pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == 2, "assist 0x43 non-SC losses/3");
        c.type = 0; codes[0] = 0x40;
        pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == 3, "assist 0x40 adjacent ally AP +3");
        c.type = 3; c.cost = 2; codes[0] = 0x3F;
        pso_assist_stat_bonus(&c, codes, 1, &ap, &tp);
        check(ap == 2, "assist 0x3f non-SC cost<4 AP +2");

        c.type = 3; c.cost = 5; c.attack_mode = 1; codes[0] = 0x99;
        check(pso_attack_power_final(&c, 7, 2, 4, 0, 1, codes, 1) == 9, "final power AP total+bonus");
        check(pso_attack_power_final(&c, 7, 2, 4, 0, 2, codes, 1) == 18, "final power multiplier");
        check(pso_attack_power_final(&c, 7, 0, 4, 3, 1, codes, 1) == 7, "final power mode1 uses AP");
        c.attack_mode = 2;
        check(pso_attack_power_final(&c, 7, 0, 4, 3, 1, codes, 1) == 7, "final power mode2 uses TP");
        c.attack_mode = 0;
        check(pso_attack_power_final(&c, 7, 0, 4, 3, 1, codes, 1) == 0, "final power mode0 = 0");
        c.attack_mode = 1;
        check(pso_attack_power_final(&c, 100, 0, 0, 0, 1, codes, 1) == 99, "final power clamp 99");
        codes[0] = 0x1C;
        check(pso_attack_power_final(&c, 7, 0, 0, 0, 1, codes, 1) == 0, "override 0x1c physical -> 0");
        codes[0] = 8;
        check(pso_attack_power_final(&c, 7, 0, 0, 0, 1, codes, 1) == 0, "override 8 power>6 -> 0");
        check(pso_attack_power_final(&c, 6, 0, 0, 0, 1, codes, 1) == 6, "override 8 leaves power<=6");
        codes[0] = 0x26; c.type = 3;
        check(pso_attack_power_final(&c, 7, 0, 0, 0, 1, codes, 1) == 2, "override 0x26 non-SC -> 2");
        c.type = 0;
        check(pso_attack_power_final(&c, 7, 0, 0, 0, 1, codes, 1) == 7, "override 0x26 leaves SC");

        {
            int apt, tpt;
            pso_attack_totals(0, 10, 7, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, &apt, &tpt);
            check(apt == 7 && tpt == 4, "totals mode0 = AP,TP");
            pso_attack_totals(1, 10, 7, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, &apt, &tpt);
            check(apt == 4 && tpt == 7, "totals mode1 = TP,AP");
            pso_attack_totals(2, 10, 7, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, &apt, &tpt);
            check(apt == 10 && tpt == 4, "totals mode2 = HP,TP");
            pso_attack_totals(0, 10, 7, 4, 3, 2, 5, 1, 0, 0, 0, 0, 0, 0, 0, 0, &apt, &tpt);
            check(apt == 15 && tpt == 7, "totals adds linked + support");
            pso_attack_totals(0, 10, 7, 4, 0, 0, 0, 0, 1, 20, 30, 2, 3, 0, 0, 0, &apt, &tpt);
            check(apt == 29 && tpt == 37, "totals inherits owner SC");
            pso_attack_totals(0, 10, 200, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10u, 11, 4, &apt, &tpt);
            check(apt == 11 && tpt == 4, "totals freeze AP keeps incoming");
            pso_attack_totals(0, 10, 7, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x20u, 0, 22, &apt, &tpt);
            check(apt == 7 && tpt == 22, "totals freeze TP keeps incoming");
            pso_attack_totals(0, 10, 100, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, &apt, &tpt);
            check(apt == 99, "totals clamps at 99");
        }
    }

    /* one-hit resolution + incoming-power flush. */
    {
        PsoFxBattle fb;
        int shields[2], dmg, destroyed;
        mk_fx_battle(&fb);
        fb.cards[1].cur_hp = 10; fb.cards[1].max_hp = 20;
        shields[0] = 4; shields[1] = 0;
        destroyed = pso_apply_one_hit(&fb, 2, 1, 7, shields, &dmg);
        check(dmg == 3 && shields[0] == 0 && fb.cards[1].cur_hp == 7, "one-hit shield absorbs");
        mk_fx_battle(&fb); fb.cards[1].guard_flags = 0x10; shields[0] = 0;
        destroyed = pso_apply_one_hit(&fb, 2, 1, 5, shields, &dmg);
        check(dmg == 0 && !destroyed && fb.cards[1].last_damage == 0, "one-hit guard 0x10 invuln");
        /* card+0x50 bit 0x10 (freeze AP) is not the no-damage guard (PSO3_Card_ApplyOneHit) */
        mk_fx_battle(&fb); fb.cards[1].flags = 0x10; shields[0] = 0;
        destroyed = pso_apply_one_hit(&fb, 2, 1, 5, shields, &dmg);
        check(dmg == 5, "one-hit ignores flags 0x10");
        mk_fx_battle(&fb); fb.cards[1].cur_hp = 3; fb.cards[1].max_hp = 20; shields[0] = 0;
        destroyed = pso_apply_one_hit(&fb, 2, 1, 5, shields, &dmg);
        check(destroyed && fb.cards[1].cur_hp == 0 && fb.stats_kills[0] == 1 &&
              fb.stats_damage[0] == 5, "one-hit destruction + stats");

        mk_fx_battle(&fb);
        fb.cards[1].status[0].opcode = 0x6E; fb.cards[1].status[0].mag = 5; fb.cards[1].status_count = 1;
        check(pso_apply_damage_modifiers(&fb, 1, 3) == 0, "modifier n small-hit immune");
        check(pso_apply_damage_modifiers(&fb, 1, 6) == 6, "modifier n big hit passes");
        mk_fx_battle(&fb);
        fb.cards[1].status[0].opcode = 0x72; fb.cards[1].status[0].mag = 5; fb.cards[1].status_count = 1;
        check(pso_apply_damage_modifiers(&fb, 1, 6) == 3, "modifier r halves");

        mk_fx_battle(&fb);
        fb.cards[0].status[0].opcode = 0x60; fb.cards[0].status[0].extra = 1;
        fb.cards[0].status[0].mag = 8; fb.cards[0].status_count = 1;
        check(pso_apply_power_overrides(&fb, 1, 3) == 8, "override 0x60 extra");
        check(pso_apply_power_overrides(&fb, 3, 3) == 3, "override no match");
        mk_fx_battle(&fb);
        fb.cards[0].status[0].opcode = 0x5F; fb.cards[0].status[0].related = 1;
        fb.cards[0].status[0].mag = 2; fb.cards[0].status_count = 1;
        check(pso_apply_power_overrides(&fb, 1, 3) == 2, "override 0x5f related");

        mk_fx_battle(&fb);
        fb.cards[1].incoming_power = 6; fb.cards[1].defence_value = 1;
        fb.cards[1].cur_hp = 12; fb.cards[1].max_hp = 20;
        fb.cards[3].incoming_power = 0; fb.cards[3].guard_flags = 0x20;   /* the +0x15C guard bit */
        shields[0] = 0; shields[1] = 0;
        {
            int ci[8], cd[8], ck[8];
            int n = pso_flush_incoming_power(&fb, 2, shields, ci, cd, ck);
            check(n == 2, "flush hits channel + vulnerable flag");
            check(ci[0] == 1 && cd[0] == 5 && fb.cards[1].cur_hp == 7, "flush damage applies");
            check(fb.cards[1].incoming_power == 0, "flush clears the channel");
            check(ci[1] == 3 && cd[1] == 0, "flush flag-0x20 card takes 0");
        }

        /* interception + a full attack. */
        mk_fx_battle(&fb);
        fb.cards[3].status[0].opcode = 0x39; fb.cards[3].status_count = 1;
        check(pso_resolve_interceptor(&fb, 2, 1, 0, 0) == 3, "interceptor picks the 0x39 card");
        mk_fx_battle(&fb);
        check(pso_resolve_interceptor(&fb, 2, 1, 0, 0) == PSO_FX_NONE, "no interceptor");
        mk_fx_battle(&fb);
        fb.cards[0].status[0].opcode = 0x39; fb.cards[0].status_count = 1;
        fb.cards[3].status[0].opcode = 0x39; fb.cards[3].status_count = 1;
        check(pso_resolve_interceptor(&fb, 2, 1, 1, 1) == 0, "interceptor dice picks index 0");
        mk_fx_battle(&fb);
        fb.cards[0].status[0].opcode = 0x39; fb.cards[0].status_count = 1;
        fb.cards[3].status[0].opcode = 0x39; fb.cards[3].status[1].opcode = 0x39;
        fb.cards[3].status_count = 2;
        check(pso_resolve_interceptor(&fb, 2, 1, 1, 1) == 3,
              "interceptor counts a card once per matching slot");

        mk_fx_battle(&fb);
        fb.cards[3].status[0].opcode = 0x39; fb.cards[3].status_count = 1;
        {
            int tgt = 1, sh[2], n;
            PsoHitResult lg[4];
            sh[0] = 0; sh[1] = 0;
            n = pso_simulate_attack(&fb, 2, &tgt, 2, 0, 0, 2, 5, 0, sh, lg, 4);
            check(tgt == 3, "simulate attack retargets to the interceptor");
            check(n == 2 && lg[0].damage == 3 && lg[1].damage == 3, "simulate attack logs hits");
            check(fb.cards[3].cur_hp == 9, "simulate attack applies damage");
        }
        mk_fx_battle(&fb);
        fb.cards[2].power = 7;
        fb.cards[0].status[0].opcode = 0x5F; fb.cards[0].status[0].mag = 4;
        fb.cards[0].status[0].related = fb.cards[1].instance_id; fb.cards[0].status_count = 1;
        {
            int tgt = 1, sh[2], n;
            PsoHitResult lg[4];
            sh[0] = 0; sh[1] = 0;
            n = pso_simulate_attack(&fb, 2, &tgt, 0, 0, 0, 1, PSO_FX_POWER_NONE, 0, sh, lg, 4);
            check(n == 1 && lg[0].damage == 4, "simulate attack applies the power override");
        }

        /* full attack-power computation. */
        mk_fx_battle(&fb);
        fb.cards[0].type = 3; fb.cards[0].attack_mode = 1; fb.cards[0].multiplier = 1;
        fb.cards[0].cur_ap = 7; fb.cards[0].cur_tp = 4;
        check(pso_compute_attack_power(&fb, 0, 0, 0) == 7 &&
              fb.cards[0].ap_total == 7 && fb.cards[0].tp_total == 4, "attack power plain");
        mk_fx_battle(&fb);
        fb.cards[0].type = 3; fb.cards[0].attack_mode = 1; fb.cards[0].multiplier = 1;
        fb.cards[0].cur_ap = 7; fb.cards[0].cur_tp = 4;
        fb.cards[0].status[0].opcode = 0x71; fb.cards[0].status_count = 1;
        check(pso_compute_attack_power(&fb, 0, 0, 0) == 4 &&
              fb.cards[0].ap_total == 4 && fb.cards[0].tp_total == 7, "attack power mode 1 swaps");
        mk_fx_battle(&fb);
        fb.cards[0].type = 3; fb.cards[0].attack_mode = 1; fb.cards[0].multiplier = 2;
        fb.cards[0].cur_ap = 7; fb.cards[0].cur_tp = 4;
        fb.cards[1].base_ap = 3; fb.cards[1].base_tp = 5;
        fb.cards[0].linked[0] = 1; fb.cards[0].linked_count = 1;
        check(pso_compute_attack_power(&fb, 0, 0, 0) == 20 &&
              fb.cards[0].ap_total == 10, "attack power combos x multiplier");
        mk_fx_battle(&fb);
        fb.cards[0].type = 0; fb.cards[0].attack_mode = 1; fb.cards[0].multiplier = 1;
        fb.cards[0].cur_ap = 7; fb.cards[0].cur_tp = 4;
        fb.cards[1].species = 0x17; fb.cards[1].cur_ap = 2; fb.cards[1].cur_tp = 3;
        check(pso_compute_attack_power(&fb, 0, 0, 0) == 9 &&
              fb.cards[0].ap_total == 9 && fb.cards[0].tp_total == 7, "attack power support Mag");
        mk_fx_battle(&fb);
        fb.cards[0].type = 3; fb.cards[0].attack_mode = 1; fb.cards[0].multiplier = 1;
        fb.cards[0].cur_ap = 7; fb.cards[0].cur_tp = 4;
        fb.assist_codes[0][0] = 7; fb.assist_count[0] = 1;
        check(pso_compute_attack_power(&fb, 0, 0, 0) == 9 &&
              fb.cards[0].ap_bonus == 2, "attack power assist 7");
        mk_fx_battle(&fb);
        fb.cards[0].type = 3; fb.cards[0].attack_mode = 1; fb.cards[0].multiplier = 1;
        fb.cards[0].cur_ap = 7; fb.cards[0].cur_tp = 4;
        fb.assist_codes[0][0] = 8; fb.assist_count[0] = 1;
        check(pso_compute_attack_power(&fb, 0, 0, 0) == 0, "attack power override 8");

        /* movement flood (pathfind). */
        {
            static unsigned char tiles[81], occ[81];
            PsoPathCtx pc;
            memset(tiles, 1, sizeof(tiles));
            memset(occ, 0, sizeof(occ));
            memset(&pc, 0, sizeof(pc));
            pc.width = 9; pc.height = 9; pc.tiles = tiles; pc.occupied = occ;
            pc.sx = 4; pc.sy = 4; pc.allow = 2; pc.budget = 2;
            check(pso_pathfind_flood(&pc) == 12, "flood allow 2 = 12 squares");
            check(pc.reached[4 * 9 + 4] == 0, "flood never marks the start");
            check(pc.reached[4 * 9 + 5] == 1 && pc.reached[5 * 9 + 4] == 1, "flood marks neighbours");
            check(pc.reached[4 * 9 + 7] == 0, "flood respects the allowance");

            memset(occ, 0, sizeof(occ));
            occ[5 * 9 + 4] = 1;   /* (4,5) occupied */
            memset(&pc.reached, 0, sizeof(pc.reached));
            pc.allow = 1; pc.budget = 1; pc.enter_occupied = 0; pc.pass_through = 0;
            check(pso_pathfind_flood(&pc) == 3, "flood blocks an occupied square");
            check(pc.reached[5 * 9 + 4] == 0, "occupied square is never a destination");
            memset(&pc.reached, 0, sizeof(pc.reached));
            pc.allow = 1; pc.budget = 1; pc.enter_occupied = 1;
            check(pso_pathfind_flood(&pc) == 3 && pc.reached[5 * 9 + 4] == 0,
                  "enter_occupied traverses but does not mark");

            memset(occ, 0, sizeof(occ));
            memset(&pc, 0, sizeof(pc));
            pc.width = 9; pc.height = 9; pc.tiles = tiles; pc.occupied = occ;
            pc.sx = 1; pc.sy = 1; pc.allow = 3; pc.budget = 3;
            pso_pathfind_flood(&pc);
            check(pc.reached[0] == 0 && pc.reached[0 * 9 + 1] == 0, "outer ring impassable");

            /* movement_range BFS (rules.py reference model). */
            memset(tiles, 1, sizeof(tiles));
            memset(occ, 0, sizeof(occ));
            memset(&pc, 0, sizeof(pc));
            pc.width = 9; pc.height = 9; pc.tiles = tiles; pc.occupied = occ;
            pc.sx = 4; pc.sy = 4; pc.allow = 2;
            check(pso_movement_range(&pc) == 12, "movement_range allow 2 = 12");
            check(pc.reached[4 * 9 + 4] == 0, "movement_range excludes the start");
            occ[5 * 9 + 4] = 1;
            pc.allow = 1; pc.pass_through = 0;
            check(pso_movement_range(&pc) == 3, "movement_range blocks occupied");
            pc.pass_through = 1;
            check(pso_movement_range(&pc) == 4 && pc.reached[5 * 9 + 4] == 1,
                  "movement_range reaches occupied with pass-through");
        }

        /* board square test + placement validator. */
        {
            static unsigned char bt[81];
            PsoPlacement pl;
            memset(bt, 1, sizeof(bt));
            bt[0] = 0;
            check(pso_board_is_valid_square(9, 9, 1, 1) && pso_board_is_valid_square(9, 9, 7, 7),
                  "board inner rectangle valid");
            check(!pso_board_is_valid_square(9, 9, 0, 0) && !pso_board_is_valid_square(9, 9, 8, 8),
                  "board outer ring invalid");
            check(pso_board_is_free(bt, 9, 9, 3, 3), "board square type 1 free");
            check(!pso_board_is_free(bt, 9, 9, 0, 0), "board square type 0 not free");

            memset(&pl, 0, sizeof(pl));
            pl.in_list = 1; pl.handle_slot_index = 2; pl.has_record = 1;
            pl.record_type = 2; pl.set_slot = 7; pl.slots = (const int[]){ -1, -1, -1, -1, -1, -1, -1, -1 };
            check(pso_board_validate_placement(&pl) == PSO_PLACE_OK, "placement item ok");
            pl.set_slot = 8;
            {
                static const int occ[8] = { -1, 0x1234, -1, -1, -1, -1, -1, -1 };
                pl.slots = occ;
            }
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_SLOT, "placement occupied slot");
            pl.set_slot = 6;
            pl.slots = (const int[]){ -1, -1, -1, -1, -1, -1, -1, -1 };
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_SLOT, "placement out-of-range slot");
            pl.record_type = 3; pl.set_slot = 7; pl.square_free = 0;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_SQUARE, "placement creature needs free square");
            pl.square_free = 1;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_OK, "placement creature ok");
            pl.record_type = 0;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_CARD, "placement SC rejected");
            pl.record_type = 4;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_CARD, "placement type 4 rejected");
            pl.record_type = 5; pl.set_slot = 15;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_OK, "placement type 5 slot 15 ok");
            pl.set_slot = 14;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_SLOT, "placement type 5 other slot rejected");
            pl.record_type = 2; pl.set_slot = 7; pl.in_list = 0;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_LIST, "placement not in list");
            pl.in_list = 1; pl.handle_slot_index = 1;
            check(pso_board_validate_placement(&pl) == PSO_PLACE_ERR_CARD, "placement wrong handle slot");
            pl.handle_slot_index = 2; pl.validate_set_rc = 5;
            check(pso_board_validate_placement(&pl) == 5, "placement ValidateSet passthrough");
        }

        /* movement ability predicates. */
        {
            PsoAbilityCtx ac;
            static const int none[1] = { 0 };
            static const int a24[1] = { 0x24 };
            static const int a27[1] = { 0x27 };
            static const int as15[1] = { 0x15 };
            memset(&ac, 0, sizeof(ac));
            ac.live = none; ac.record = none; ac.assists = none;
            check(!pso_ab_pass_through(&ac) && !pso_ab_can_enter_occupied(&ac), "abilities none");
            ac.live = a24; ac.nlive = 1;
            check(pso_ab_pass_through(&ac) && pso_ab_can_enter_occupied(&ac), "abilities live 0x24");
            ac.live = a27; ac.nlive = 1;
            check(!pso_ab_pass_through(&ac) && pso_ab_can_enter_occupied(&ac), "abilities live 0x27");
            memset(&ac, 0, sizeof(ac));
            ac.live = none; ac.record = none; ac.assists = as15; ac.nassist = 1;
            check(pso_ab_pass_through(&ac) && pso_ab_can_enter_occupied(&ac), "abilities assist 0x15");
            memset(&ac, 0, sizeof(ac));
            ac.live = none; ac.record = a24; ac.nrec = 1; ac.assists = none;
            check(pso_ab_pass_through(&ac), "abilities record 0x24");
            ac.record = none; ac.nrec = 0; ac.is_item = 1; ac.owner_sc_has_0x24 = 1;
            check(pso_ab_pass_through(&ac), "abilities item inherits the SC 0x24");
            ac.owner_sc_has_0x24 = 0;
            check(!pso_ab_pass_through(&ac), "abilities item without SC 0x24");
            ac.is_item = 0; ac.owner_sc_has_0x24 = 1;
            check(!pso_ab_pass_through(&ac), "abilities non-item ignores the owner SC");
        }

        /* home-edge step + start pose. */
        {
            int dx, dy, x, y, ext;
            pso_board_home_edge_to_step(0, &dx, &dy);
            check(dx == 1 && dy == 0, "home edge 0 step");
            pso_board_home_edge_to_step(1, &dx, &dy);
            check(dx == 0 && dy == -1, "home edge 1 step");
            pso_board_home_edge_to_step(2, &dx, &dy);
            check(dx == -1 && dy == 0, "home edge 2 step");
            pso_board_home_edge_to_step(9, &dx, &dy);
            check(dx == 0 && dy == 1, "home edge other step");
            pso_board_player_start_pose(10, 8, 0, &x, &y, &ext);
            check(x == 1 && y == 0 && ext == 7, "start pose edge 0");
            pso_board_player_start_pose(10, 8, 1, &x, &y, &ext);
            check(x == 0 && y == 1 && ext == 5, "start pose edge 1");
            pso_board_player_start_pose(10, 8, 2, &x, &y, &ext);
            check(x == 8 && y == 0 && ext == 7, "start pose edge 2");
            pso_board_player_start_pose(10, 8, 3, &x, &y, &ext);
            check(x == 0 && y == 6 && ext == 5, "start pose edge 3");
            {
                unsigned char at[9];
                memset(at, 0, sizeof(at));
                pso_board_set_square_type(at, 3, 2, 1, 5);
                check(pso_board_get_square_type(at, 3, 2, 1) == 5, "board set/get square type");
            }
        }

        /* integration: one attack through the shared readable pipeline
         * (compute power -> simulate -> flush). */
        {
            PsoHitResult lg[4];
            int tgt = 3, n, ci[8], cd[8], ck[8], pw;
            mk_fx_battle(&fb);
            fb.cards[2].type = 3; fb.cards[2].attack_mode = 1; fb.cards[2].multiplier = 1;
            fb.cards[2].cur_ap = 7; fb.cards[2].cur_tp = 4;
            pw = pso_compute_attack_power(&fb, 2, 0, 0);
            check(pw == 7, "integration: attacker power 7");
            shields[0] = 0; shields[1] = 0;
            n = pso_simulate_attack(&fb, 2, &tgt, 0, 0, 0, 1, pw, 0, shields, lg, 4);
            check(n == 1 && lg[0].damage == 7 && fb.cards[3].cur_hp == 8,
                  "integration: attack deals 7 to the enemy SC");
            fb.cards[1].incoming_power = 5; fb.cards[1].defence_value = 1;
            n = pso_flush_incoming_power(&fb, 3, shields, ci, cd, ck);
            check(n == 1 && fb.cards[1].cur_hp == 8, "integration: incoming power flushes onto card 1");
        }
    }

    /* status-slot tick (PSO3_Card_TickStatusEffects). */
    {
        PsoStatusSlot s;
        memset(&s, 0, sizeof(s));
        s.opcode = 0x05; s.duration = 5;
        check(pso_status_tick_slot(&s, 0, 1) == 0 && s.duration == 4, "tick decrements");
        check(pso_status_tick_slot(&s, 0, 1) == 0 && s.duration == 3, "tick decrements again");
        s.duration = 1;
        check(pso_status_tick_slot(&s, 0, 1) == 1 && s.opcode == 0, "tick clears at 0");
        memset(&s, 0, sizeof(s)); s.opcode = 0x05; s.duration = 5;
        check(pso_status_tick_slot(&s, 0, 0) == 1 && s.opcode == 0, "tick lapse forces final turn");
        memset(&s, 0, sizeof(s)); s.opcode = 0x05; s.duration = 8;
        check(pso_status_tick_slot(&s, 1, 1) == 1 && s.opcode == 0, "tick destroyed clears");
        memset(&s, 0, sizeof(s)); s.opcode = 0x05; s.duration = PSO_STATUS_PERMANENT;
        check(pso_status_tick_slot(&s, 0, 1) == 0 && s.duration == PSO_STATUS_PERMANENT,
              "tick leaves 'c' permanent");
        memset(&s, 0, sizeof(s));
        check(pso_status_tick_slot(&s, 0, 0) == 0, "tick ignores an empty slot");

        /* whole-card tick driver. */
        {
            PsoStatusSlot cs[3];
            int tc = 5, holds[3], removed;
            memset(cs, 0, sizeof(cs));
            holds[0] = 1; holds[1] = 0; holds[2] = 1;
            cs[0].opcode = 1; cs[0].duration = 5;
            cs[1].opcode = 2; cs[1].duration = 5;
            cs[2].opcode = 3; cs[2].duration = 5;
            removed = pso_status_tick_card(cs, 3, &tc, 0, holds);
            check(tc == 6, "tick card bumps the turn counter");
            check(cs[0].duration == 4 && cs[2].duration == 4, "tick card decrements held slots");
            check(cs[1].opcode == 0, "tick card lapses a broken-condition slot");
            check(removed == 1, "tick card reports one removal");
            memset(cs, 0, sizeof(cs));
            cs[0].opcode = 1; cs[0].duration = 5;
            removed = pso_status_tick_card(cs, 3, NULL, 1, NULL);
            check(removed == 1 && cs[0].opcode == 0, "tick card destroyed clears a slot");
        }

        /* status-delta revert (PSO3_CardAbility_RemoveEffect). */
        {
            PsoFxCard c;
            memset(&c, 0, sizeof(c)); c.cur_ap = 10; c.cur_tp = 4; c.cur_hp = 12; c.max_hp = 20;
            pso_status_revert_delta(&c, 0x62, 5, 2);
            check(c.cur_ap == 5, "revert 0x62 AP -= mag");
            memset(&c, 0, sizeof(c)); c.cur_ap = 3;
            pso_status_revert_delta(&c, 0x62, 20, 2);
            check(c.cur_ap == 0, "revert 0x62 clamps at 0");
            memset(&c, 0, sizeof(c)); c.cur_ap = 10;
            pso_status_revert_delta(&c, 0x6F, 5, 2);
            check(c.cur_ap == 15, "revert 0x6F AP += mag");
            memset(&c, 0, sizeof(c)); c.cur_tp = 9;
            pso_status_revert_delta(&c, 0x55, 4, 2);
            check(c.cur_tp == 5, "revert 0x55 TP -= mag");
            memset(&c, 0, sizeof(c)); c.cur_tp = 9;
            pso_status_revert_delta(&c, 0x70, 3, 2);
            check(c.cur_tp == 12, "revert 0x70 TP += mag");
            memset(&c, 0, sizeof(c)); c.cur_tp = 6;
            pso_status_revert_delta(&c, 0x63, 2, 2);
            check(c.cur_tp == 4, "revert 0x63 TP -= mag");
            memset(&c, 0, sizeof(c)); c.cur_ap = 7; c.cur_tp = 2;
            pso_status_revert_delta(&c, 0x0C, 0, 2);
            check(c.cur_ap == 2 && c.cur_tp == 7, "revert 0x0C swaps AP/TP");
            memset(&c, 0, sizeof(c)); c.cur_ap = 7; c.cur_hp = 12; c.max_hp = 20;
            pso_status_revert_delta(&c, 0x0D, 0, 2);
            check(c.cur_hp == 7 && c.cur_ap == 12, "revert 0x0D swaps HP/AP");
            memset(&c, 0, sizeof(c)); c.cur_ap = 10;
            pso_status_revert_delta(&c, 0x62, 5, 0);
            check(c.cur_ap == 10, "revert without flags bit1 is a no-op");
            memset(&c, 0, sizeof(c)); c.cur_ap = 10;
            pso_status_revert_delta(&c, 0x99, 5, 2);
            check(c.cur_ap == 10, "revert unknown opcode unchanged");
        }
    }

    /* dice modifiers. */
    check(pso_dice_apply_modifier(5, 1) == 3, "dice halve-up 5 -> 3");
    check(pso_dice_apply_modifier(4, 1) == 2, "dice halve-up 4 -> 2");
    check(pso_dice_apply_modifier(5, 2) == 6, "dice +1");
    check(pso_dice_apply_modifier(5, 3) == 5, "dice force 5");
    check(pso_dice_apply_modifier(5, 0x49) == 6, "dice force 6");
    check(pso_dice_apply_modifier(0, 3) == 0, "dice modifier skips zero");
    check(pso_dice_apply_modifier(5, 0) == 5, "dice unknown code unchanged");
    check(pso_dice_clamp(10) == 9 && pso_dice_clamp(9) == 9, "dice clamp at 9");
    check(pso_dice_clamp(-1) == -1, "dice clamp leaves negatives");

    /* V2 stream + LFG save cipher. */
    {
        static uint8_t buf[0x2000];
        static uint8_t orig[0x2000];
        PsoV2 a, b;
        uint8_t S[256], INV[256];
        int i, ok;
        pso_v2_init(&a, 0x12345678u);
        pso_v2_init(&b, 0x12345678u);
        ok = 1;
        for (i = 0; i < 64; i++) if (pso_v2_next(&a) != pso_v2_next(&b)) ok = 0;
        check(ok, "v2 deterministic for a seed");
        pso_v2_init(&a, 0x12345678u);
        check(pso_v2_next(&a) == 0xDAE88B96u, "v2 known word 0");
        check(pso_v2_next(&a) == 0xCB3060B9u, "v2 known word 1");
        check(pso_v2_next(&a) == 0xAE4C4E68u, "v2 known word 2");
        for (i = 0; i < (int)sizeof(buf); i++) buf[i] = (uint8_t)(i * 7 + 3);
        memcpy(orig, buf, sizeof(buf));
        pso_v2_init(&a, 0xDEADBEEFu); pso_v2_crypt_inplace(&a, buf, sizeof(buf));
        pso_v2_init(&a, 0xDEADBEEFu); pso_v2_crypt_inplace(&a, buf, sizeof(buf));
        check(memcmp(buf, orig, sizeof(buf)) == 0, "v2 XOR round-trip");
        pso_v2_init(&b, 0x9ABCDEF0u); pso_lfg_init(&b, S, INV);
        ok = 1;
        for (i = 0; i < 256; i++) if (INV[S[i]] != (uint8_t)i) ok = 0;
        check(ok, "lfg S is a permutation with inverse");
        for (i = 0; i < (int)sizeof(buf); i++) buf[i] = (uint8_t)(i * 7 + 3);
        /* last u32 = the tail key, which PSO3_EncryptBlock stores in the block */
        buf[sizeof(buf) - 4] = 0x0F; buf[sizeof(buf) - 3] = 0x1E;
        buf[sizeof(buf) - 2] = 0x2D; buf[sizeof(buf) - 1] = 0x3C;
        memcpy(orig, buf, sizeof(buf));
        pso_save_encrypt(buf, sizeof(buf), 0x12345678u, 0x9ABCDEF0u, 0x0F1E2D3Cu);
        check(memcmp(buf, orig, sizeof(buf)) != 0, "lfg encrypt changes the buffer");
        pso_save_decrypt(buf, sizeof(buf), 0x12345678u, 0x9ABCDEF0u, 0x0F1E2D3Cu);
        check(memcmp(buf, orig, sizeof(buf)) == 0, "lfg save-crypt round-trip");
        check(pso_v2_seed_from_time(0x0000000100000000ull) == (1u << 26), "seed_from_time high half");
        check(pso_v2_seed_from_time(0x40ull) == 1u, "seed_from_time low half");
    }

    /* movement allowance + step cost. */
    {
        int pin1[1] = { 0x35 };
        int force9[1] = { 0x1b };
        PsoStatusSlot slots[9];
        check(pso_move_points(4, 0, 0, 0, 0, NULL, 0) == 4, "move base MV");
        check(pso_move_points(4, 3, 1, 0, 0, NULL, 0) == 7, "move +0x6a bonus");
        check(pso_move_points(4, 0, 0, 2, 1, NULL, 0) == 2, "move 0x40 override");
        check(pso_move_points(20, 0, 0, 0, 0, NULL, 0) == 9, "move hard cap 9");
        check(pso_move_points(4, 0, 0, 0, 0, pin1, 1) == 1, "move assist 0x35 pins to 1");
        check(pso_move_points(4, 0, 0, 0, 0, force9, 1) == 9, "move assist 0x1b forces 9");
        check(pso_move_points(4, 0, 0, -5, 1, NULL, 0) == 0, "move clamps negatives to 0");

        check(pso_step_cost(NULL, 0, 5, 3) == 5, "step cost adds nothing without slots");
        memset(slots, 0, sizeof(slots));
        slots[0].opcode = 0x12;
        check(pso_step_cost(slots, 9, 5, 2) == 2, "step cost 0x12 zeroes then +extra");
        memset(slots, 0, sizeof(slots));
        slots[0].opcode = 0x15;
        check(pso_step_cost(slots, 9, 5, 2) == 8, "step cost 0x15 +1");
        memset(slots, 0, sizeof(slots));
        slots[0].opcode = 0x28; slots[0].param_be[1] = 3;
        check(pso_step_cost(slots, 9, 2, 2) == 8, "step cost 0x28 multiply");
        memset(slots, 0, sizeof(slots));
        check(pso_step_cost(slots, 9, 98, 5) == 99, "step cost clamps to 99");
    }

    /* effect 0x1D cleanse filter + effect 0x08 double threshold. */
    {
        static const unsigned strippable[13] = { 0x05,0x06,0x07,0x0A,0x0B,0x13,0x14,0x15,0x18,0x1A,0x1C,0x1E,0x2E };
        int i, ok = 1;
        for (i = 0; i < 13; i++) if (!pso_effect_1d_strippable(strippable[i])) ok = 0;
        check(ok, "cleanse strips the 13 strippable codes");
        check(!pso_effect_1d_strippable(0x01), "cleanse leaves 0x01");
        check(!pso_effect_1d_strippable(0x00), "cleanse leaves empty code");
        check(pso_effect08_blocks_power(7) && !pso_effect08_blocks_power(6), "effect08 power threshold >6");
        check(pso_effect08_blocks_damage_after_defense(7) && !pso_effect08_blocks_damage_after_defense(6),
              "effect08 damage threshold >6");
        check(pso_intercept_opcode(']') && pso_intercept_opcode('C') && pso_intercept_opcode(':') &&
              pso_intercept_opcode('9') && pso_intercept_opcode(';') && pso_intercept_opcode('v'),
              "intercept opcode set");
        check(!pso_intercept_opcode('a'), "non-intercept opcode");
    }

    /* ability trigger roles: trigger = event_base + role*10 (families 1/2/3/5). */
    check(pso_trigger_role_index(0x02, 0x02) == PSO_TRIG_ROLE_ACTING, "trigger base+0");
    check(pso_trigger_role_index(0x0C, 0x02) == PSO_TRIG_ROLE_ACTING_2ND, "trigger base+0x0A");
    check(pso_trigger_role_index(0x16, 0x02) == PSO_TRIG_ROLE_AFFECTED, "trigger base+0x14");
    check(pso_trigger_role_index(0x20, 0x02) == PSO_TRIG_ROLE_OWNER_SC, "trigger base+0x1E");
    check(pso_trigger_role_index(0x03, 0x03) == PSO_TRIG_ROLE_ACTING, "base 3 family");
    check(pso_trigger_role_index(0x05, 0x02) == -1, "non-strided code is not a role");
    check(pso_trigger_role_index(0x01, 0x02) == -1, "below the family base");

    /* --- unified battle model: materialize both verified views (step (a)) --- */
    {
        PsoModelBattle m;
        PsoTbattle t;
        PsoFxBattle f;
        int pi, bj;
        memset(&m, 0, sizeof(m));
        m.card_count = 2;
        for (pi = 0; pi < 4; pi++)
            for (bj = 0; bj < PSO_MODEL_BOARD_SLOTS; bj++)
                m.players[pi].board[bj] = PSO_T_NONE;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[0].board[0] = 1;
        m.players[1].valid = 1; m.players[1].team = 1; m.players[1].sc = PSO_T_NONE;

        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0x0000;
        m.cards[0].card_id = 7; m.cards[0].type = 2; m.cards[0].species = 0x0b; m.cards[0].cost = 3;
        m.cards[0].cur_hp = m.cards[0].max_hp = 5; m.cards[0].cur_ap = 2; m.cards[0].flags = 0x1e000u;
        m.cards[0].x = 4; m.cards[0].y = 4; m.cards[0].facing = 0; m.cards[0].pass_through = 1;
        m.cards[0].range_sel = 0; m.cards[0].range_grid[4] = 0x0F00u;   /* centre cell */
        m.cards[0].status_count = 2;
        m.cards[0].status[0].opcode = 0x0b; m.cards[0].status[0].src_card = 0x0001;
        m.cards[0].status[1].opcode = 0x43;

        m.cards[1].owner = 0; m.cards[1].slot = 1; m.cards[1].instance_id = 0x0001;
        m.cards[1].cur_hp = m.cards[1].max_hp = 8; m.cards[1].cur_ap = 2;
        m.cards[1].type = 0; m.cards[1].card_id = 8; m.cards[1].x = 4; m.cards[1].y = 4;

        pso_model_to_targets(&m, &t);
        check(t.card_count == 2, "model->targets card count");
        check(t.cards[0].cur_hp == 5 && t.cards[0].x == 4 && t.cards[0].y == 4, "model->targets card0 fields");
        check(t.cards[0].status_count == 2 && t.cards[0].status[0] == 0x0b &&
              t.cards[0].status[1] == 0x43, "model->targets status codes");
        check(t.players[0].valid == 1 && t.players[0].team == 0 && t.players[0].board[0] == 1,
              "model->targets player0 board");
        check(pso_t_team(&t, 0) == 0 && pso_t_team(&t, 1) == 1, "model->targets team lookup");
        check(pso_t_has_status_mode(&t.cards[0], 0x0b) == 1, "model->targets status query");
        check(pso_model_status_code(&m.cards[0], 1) == 0x43, "model status code accessor");
        {
            int out[PSO_T_MAX_TARGETS], n = 0;
            pso_model_resolve_targets(&m, 0, PSO_T_NONE, -1, 0, 0,
                                      PSO_T_NONE, PSO_T_NONE, out, &n);
            check(n == 1 && out[0] == 1, "model->targets drives the range resolver");
        }

        pso_model_to_fx(&m, &f);
        check(f.card_count == 2, "model->fx card count");
        check(f.cards[0].cur_hp == 5 && f.cards[0].cur_ap == 2 && f.cards[0].flags == 0x1e000, "model->fx card0 fields");
        check(f.cards[0].status_count == 2 && f.cards[0].status[1].opcode == 0x43, "model->fx status slots");
        check(f.team[0] == 0 && f.team[1] == 1 && f.sc[1] == PSO_FX_NONE, "model->fx players");
        check(pso_fx_set_hp(&f.cards[0], 3, 0) == 0 && f.cards[0].cur_hp == 3, "model->fx drives effect (set_hp)");
        check(pso_model_find(&m, 0x0001) == &m.cards[1], "model find by instance id");
    }

    /* --- unified model drives one attack: model -> fx -> resolve -> model --- */
    {
        PsoModelBattle m;
        PsoHitResult log[4];
        int ti = 1, shields[2] = {0, 0}, hits;
        memset(&m, 0, sizeof(m));
        m.card_count = 2;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[1].valid = 1; m.players[1].team = 1; m.players[1].sc = 1;
        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0x0000;
        m.cards[0].cur_hp = 5; m.cards[0].max_hp = 5; m.cards[0].power = 10;
        m.cards[1].owner = 1; m.cards[1].slot = 0; m.cards[1].instance_id = 0x0100;
        m.cards[1].cur_hp = 8; m.cards[1].max_hp = 8;

        hits = pso_model_attack(&m, 0, &ti, 0, 0, 0, 1, 10, 0, shields, log, 4);
        check(hits == 1 && ti == 1, "pso_model_attack resolves one hit");
        check(m.cards[1].cur_hp == 0 && m.cards[1].last_damage == 10,
              "pso_model_attack writes the hit back to the model");
        check(m.stats_damage[0] == 10, "pso_model_attack records the battle damage stat");

        m.cards[1].cur_hp = 5;
        m.cards[1].incoming_power = 10;
        {
            int cards[PSO_FX_MAX_CARDS], dmg[PSO_FX_MAX_CARDS], dst[PSO_FX_MAX_CARDS], flushed;
            flushed = pso_model_flush(&m, 0, shields, cards, dmg, dst);
            check(flushed == 1 && m.cards[1].cur_hp == 0 && m.cards[1].incoming_power == 0,
                  "pso_model_flush applies pending damage and clears the channel");
        }
    }

    /* --- model target resolver honors exclude_type / kinds filters --- */
    {
        PsoModelBattle m;
        int out[PSO_T_MAX_TARGETS], n, i, j, kinds[1];
        int m5[PSO_T_MAX_TARGETS], n5;
        memset(&m, 0, sizeof(m));
        m.card_count = 3;
        for (i = 0; i < 4; i++)
            for (j = 0; j < PSO_MODEL_BOARD_SLOTS; j++)
                m.players[i].board[j] = PSO_T_NONE;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[0].board[0] = 1; m.players[0].board[1] = 2;
        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0;
        m.cards[0].x = 4; m.cards[0].y = 4; m.cards[0].range_grid[4] = 0x0F00u;
        m.cards[1].owner = 0; m.cards[1].slot = 1; m.cards[1].instance_id = 1;
        m.cards[1].type = 1; m.cards[1].x = 4; m.cards[1].y = 4;
        m.cards[2].owner = 0; m.cards[2].slot = 2; m.cards[2].instance_id = 2;
        m.cards[2].type = 0; m.cards[2].x = 4; m.cards[2].y = 4;

        n = 0;
        pso_model_resolve_targets(&m, 0, PSO_T_NONE, -1, 0, 0, 1, PSO_T_NONE, out, &n);
        check(n == 1 && out[0] == 2, "model target resolver honors exclude_type");
        kinds[0] = 0;
        n = 0;
        pso_model_resolve_targets(&m, 0, PSO_T_NONE, -1, kinds, 1, PSO_T_NONE, PSO_T_NONE, out, &n);
        check(n == 1 && out[0] == 2, "model target resolver honors the kinds allow-list");
        n5 = pso_model_resolve(&m, PSO_T_NONE, 2, PSO_T_NONE, 0, 1, 0, m5);
        check(n5 == 1 && m5[0] == 2, "model 49-mode resolver (mode 1) selects the subject");
    }

    /* --- model effect dispatcher wrapper: damage (0x09) / heal (0x10) --- */
    {
        PsoModelBattle m;
        memset(&m, 0, sizeof(m));
        m.card_count = 2;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[1].valid = 1; m.players[1].team = 1; m.players[1].sc = 1;
        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0;
        m.cards[1].owner = 1; m.cards[1].slot = 0; m.cards[1].instance_id = 1;
        m.cards[1].cur_hp = 10; m.cards[1].max_hp = 10;

        check(pso_model_apply_effect(&m, 1, 0, 6, 0, 0x09, 4, 0) == 1 &&
              m.cards[1].cur_hp == 4, "pso_model_apply_effect applies HP damage (0x09)");
        check(pso_model_apply_effect(&m, 1, 0, 3, 0, 0x10, 4, 0) == 1 &&
              m.cards[1].cur_hp == 7, "pso_model_apply_effect applies HP heal (0x10)");
        m.cards[1].cur_ap = 3; m.cards[1].cur_tp = 8;
        check(pso_model_apply_effect(&m, 1, 0, 0, 0, 0x0C, 4, 0) == 1 &&
              m.cards[1].cur_ap == 8 && m.cards[1].cur_tp == 3,
              "pso_model_apply_effect writes back the AP/TP swap (0x0C)");
    }

    /* --- turn step: power -> attack -> flush -> DetermineWinner --- */
    {
        PsoModelBattle m;
        PsoTurnAction a;
        PsoFxBattle f;
        int power;
        memset(&m, 0, sizeof(m));
        m.card_count = 2;
        m.players[0].valid = 1; m.players[0].team = 0; m.players[0].sc = 0;
        m.players[1].valid = 1; m.players[1].team = 1; m.players[1].sc = 1;
        m.cards[0].owner = 0; m.cards[0].slot = 0; m.cards[0].instance_id = 0;
        m.cards[0].cur_hp = 5; m.cards[0].max_hp = 5; m.cards[0].cur_ap = 6; m.cards[0].type = 0;
        m.cards[0].attack_mode = 1; m.cards[0].multiplier = 1;
        m.cards[1].owner = 1; m.cards[1].slot = 0; m.cards[1].instance_id = 1;
        m.cards[1].cur_hp = 4; m.cards[1].max_hp = 4;

        pso_model_to_fx(&m, &f);
        power = pso_compute_attack_power(&f, 0, 1, 0);
        check(power > 0, "turn: attacker power computed > 0");

        memset(&a, 0, sizeof(a));
        a.attacker = 0; a.targets[0] = 1; a.target_count = 1;
        a.hits = 1; a.power = PSO_FX_POWER_NONE; a.reduction = 0;
        check(pso_turn_attack(&m, &a) == 1, "pso_turn_attack lands one hit");
        check(m.cards[1].cur_hp == 0, "pso_turn_attack destroys the target");
        check(m.stats_damage[0] == power, "pso_turn_attack records team damage");
        check(pso_turn_winner(&m) == PSO_TEAM_A, "pso_turn_winner picks the team with more SC HP");
        check(pso_turn_team_sc_lost(&m, 1) == 1 && pso_turn_team_sc_lost(&m, 0) == 0,
              "turn: a destroyed SC marks that team's sc_lost");

        m.cards[1].cur_hp = 4;
        {
            int tg[PSO_T_MAX_TARGETS], nt, shields2[2] = {0, 0};
            pso_turn_attack_mode(&m, 0, PSO_T_NONE, 1, PSO_T_NONE, 0, 1, 0,
                                 0, 0, 0, 1, PSO_FX_POWER_NONE, 0, shields2, tg, &nt);
            check(nt == 1 && tg[0] == 1 && m.cards[1].cur_hp == 0,
                  "pso_turn_attack_mode resolves (mode 1) then attacks the subject");
        }

        m.cards[1].cur_hp = 4; m.cards[1].max_hp = 20;
        {
            int tg[PSO_T_MAX_TARGETS], nt;
            pso_turn_ability(&m, 0, 1, PSO_T_NONE, 0, 1, 0, 0, 5, 0, 0x10, 4, tg, &nt);
            check(nt == 1 && tg[0] == 1 && m.cards[1].cur_hp == 9,
                  "pso_turn_ability resolves (mode 1) then heals the subject");
        }

        m.cards[1].cur_hp = 10; m.cards[1].species = 0x0A;
        {
            int tg[PSO_T_MAX_TARGETS], nt, shields3[2] = {0, 0}, total;
            total = pso_turn_attack_mode(&m, 0, PSO_T_NONE, 1, PSO_T_NONE, 0, 0x1B, 0,
                                         0, 0, 0, 1, PSO_FX_POWER_NONE, 0, shields3, tg, &nt);
            check(nt == 1 && tg[0] == 1 && total == 1 && m.cards[1].cur_hp < 10,
                  "pso_turn_attack_mode cross-team targeting (mode 0x1B) hits the enemy SC");
        }

        /* multi-step: alternate attackers over several turn steps */
        m.cards[0].cur_hp = 5; m.cards[0].max_hp = 5;
        m.cards[1].cur_hp = 20; m.cards[1].max_hp = 20;
        m.cards[1].cur_ap = 3; m.cards[1].attack_mode = 1; m.cards[1].multiplier = 1;
        {
            PsoTurnAction at;
            int k;
            memset(&at, 0, sizeof(at));
            at.attacker = 0; at.targets[0] = 1; at.target_count = 1; at.hits = 1;
            at.power = PSO_FX_POWER_NONE; at.reduction = 0;
            for (k = 0; k < 3; k++) pso_turn_attack(&m, &at);
            check(m.cards[1].cur_hp == 2, "multi-step: 3 attacks drop the target to 2 HP");
            memset(&at, 0, sizeof(at));
            at.attacker = 1; at.targets[0] = 0; at.target_count = 1; at.hits = 1;
            at.power = PSO_FX_POWER_NONE; at.reduction = 0;
            pso_turn_attack(&m, &at);
            check(m.cards[0].cur_hp == 2, "multi-step: the reply drops the attacker to 2 HP");
        }

        /* scripted mini-battle: alternate turn steps until one SC falls */
        m.cards[0].cur_hp = 5; m.cards[0].max_hp = 5;
        m.cards[1].cur_hp = 12; m.cards[1].max_hp = 20;
        {
            PsoTurnAction at;
            int guard = 0;
            while (m.cards[0].cur_hp > 0 && m.cards[1].cur_hp > 0 && guard++ < 40) {
                memset(&at, 0, sizeof(at));
                at.attacker = 0; at.targets[0] = 1; at.target_count = 1; at.hits = 1;
                at.power = PSO_FX_POWER_NONE;
                pso_turn_attack(&m, &at);
                if (m.cards[1].cur_hp <= 0) break;
                memset(&at, 0, sizeof(at));
                at.attacker = 1; at.targets[0] = 0; at.target_count = 1; at.hits = 1;
                at.power = PSO_FX_POWER_NONE;
                pso_turn_attack(&m, &at);
            }
            check(m.cards[1].cur_hp == 0 && m.cards[0].cur_hp == 2,
                  "mini-battle: the stronger SC wins, the other is at 2 HP");
            check(pso_turn_winner(&m) == PSO_TEAM_A,
                  "mini-battle: TEAM_A wins the DetermineWinner cascade");
        }
    }

    /* --- model <-> fx copy coverage (guards materializer/write-back drift) --- */
    {
        PsoModelBattle m, m2;
        PsoFxBattle f;
        PsoModelCard* c;
        memset(&m, 0, sizeof(m));
        m.card_count = 1;
        c = &m.cards[0];
        c->owner = 1; c->slot = 3; c->instance_id = 0x0103; c->card_id = 42;
        c->type = 2; c->species = 0x0c; c->cost = 7;
        c->x = 5; c->y = 6; c->flags = 0x1e0u;
        c->guard_flags = 0x15; c->cur_hp = 11; c->max_hp = 13;
        c->cur_ap = 21; c->cur_tp = 22; c->base_ap = 3; c->base_tp = 4;
        c->ap_bonus = 5; c->tp_bonus = 6; c->ap_total = 27; c->tp_total = 28;
        c->power = 31; c->hit_count = 2; c->attack_mode = 1; c->multiplier = 3;
        c->owner_flag = 1; c->incoming_power = 7;
        c->defence_value = 8; c->defence_bonus = 9; c->last_damage = 10; c->defence_count = 11;
        c->linked_count = 2; c->linked[0] = 1; c->linked[1] = 2;
        c->rec_opcode_count = 2; c->rec_opcodes[0] = 0x09; c->rec_opcodes[1] = 0x10;
        c->status_count = 1; c->status[0].opcode = 0x0b; c->status[0].src_card = 0x0103; c->status[0].mag = 4;
        c->target_count = 2; c->targets[0] = 1; c->targets[1] = 2;

        pso_model_to_fx(&m, &f);
        check(f.cards[0].owner == 1 && f.cards[0].slot == 3 &&
              f.cards[0].instance_id == 0x0103 && f.cards[0].card_id == 42,
              "to_fx: identity");
        check(f.cards[0].type == 2 && f.cards[0].species == 0x0c && f.cards[0].cost == 7 &&
              f.cards[0].x == 5 && f.cards[0].y == 6 && f.cards[0].flags == 0x1e0,
              "to_fx: record/position");
        check(f.cards[0].guard_flags == 0x15 && f.cards[0].cur_hp == 11 && f.cards[0].max_hp == 13 &&
              f.cards[0].cur_ap == 21 && f.cards[0].cur_tp == 22, "to_fx: hp/ap/tp");
        check(f.cards[0].ap_total == 27 && f.cards[0].tp_total == 28 &&
              f.cards[0].power == 31 && f.cards[0].hit_count == 2 &&
              f.cards[0].attack_mode == 1 && f.cards[0].multiplier == 3, "to_fx: combat");
        check(f.cards[0].incoming_power == 7 && f.cards[0].defence_value == 8 &&
              f.cards[0].last_damage == 10 && f.cards[0].defence_count == 11, "to_fx: defence");
        check(f.cards[0].linked_count == 2 && f.cards[0].linked[0] == 1 && f.cards[0].linked[1] == 2 &&
              f.cards[0].rec_opcode_count == 2 && f.cards[0].rec_opcodes[0] == 0x09, "to_fx: linked/rec_opcodes");
        check(f.cards[0].status_count == 1 && f.cards[0].status[0].opcode == 0x0b &&
              f.cards[0].status[0].mag == 4 && f.cards[0].target_count == 2 &&
              f.cards[0].targets[1] == 2, "to_fx: status/targets");

        memset(&m2, 0, sizeof(m2)); m2.card_count = 1;
        pso_model_from_fx(&m2, &f);
        c = &m2.cards[0];
        check(c->guard_flags == 0x15 && c->cur_hp == 11 && c->max_hp == 13 &&
              c->cur_ap == 21 && c->cur_tp == 22 && c->base_ap == 3 && c->base_tp == 4,
              "from_fx: hp/ap/tp/base");
        check(c->ap_bonus == 5 && c->tp_bonus == 6 && c->ap_total == 27 && c->tp_total == 28 &&
              c->power == 31 && c->hit_count == 2 && c->attack_mode == 1 &&
              c->multiplier == 3 && c->owner_flag == 1, "from_fx: combat totals/bonuses");
        check(c->incoming_power == 7 && c->defence_value == 8 && c->defence_bonus == 9 &&
              c->last_damage == 10 && c->defence_count == 11 && c->x == 5 && c->y == 6,
              "from_fx: defence/position");
        check(c->linked_count == 2 && c->linked[1] == 2 && c->status_count == 1 &&
              c->status[0].opcode == 0x0b && c->status[0].mag == 4, "from_fx: linked/status");
    }

    /* --- pure AI-planner helpers --- */
    {
        int Wt[256], i;
        for (i = 0; i < 256; i++) Wt[i] = (i * 7 + 3) % 11;
        check(pso_ai_behaviour_flag(0, 2, 1) == 2, "ai: behaviour flag is max(F,G,H)");
        check(pso_ai_effective_move_range(3, 5) == 3, "ai: move range is min(cap, mv)");
        check(pso_ai_select_plan_mode(1, 0, 7, 8, 9) == 7, "ai: own-SC step uses the self chooser");
        check(pso_ai_select_plan_mode(0, 2, 7, 8, 9) == 8, "ai: param 0/2 uses the area chooser");
        check(pso_ai_select_plan_mode(0, 7, 7, 8, 9) == 5, "ai: out-of-range param stops");
        check(pso_ai_plan_executor_for_mode(3) == 3 && pso_ai_plan_executor_for_mode(2) == 0,
              "ai: plan-executor mode map");
        {
            int reach[3] = {10, 11, 12}, th[3] = {3, 2, 2}, co[3] = {1, 5, 2};
            check(pso_ai_choose_escape_square(reach, 3, 100, th, co) == 12,
                  "ai: escape square (lowest threat, then lowest cost)");
        }
        check(pso_ai_hp_tier(20, 100) == 1, "ai: HP tier uses the float32-vs-double compare");
        check(pso_ai_self_state_hunter(1, 20, 100, Wt) == Wt[0] + Wt[6],
              "ai: self-state hunter sums the count and ratio terms");
        check(pso_ai_target_hunter(1, 5, 0, 0, 4, 1, 0, 9, 10, 0, Wt) ==
              Wt[0x20] + Wt[0x26] + Wt[0x24] + Wt[0x1F] + Wt[0x25],
              "ai: target scorer sums its terms");
        {
            int present[5] = {1, 1, 1, 1, 1}, out[5];
            pso_ai_picker_weights_hunter(present, 1, 1, 1, 0, Wt, out);
            check(out[0] == Wt[0x55] && out[4] == Wt[0x59], "ai: hunter picker weights");
        }
    }

    /* --- AI plan-step builders + combo record --- */
    {
        PsoAiPlanStep s;
        PsoAiCombo cb, cb2;
        pso_ai_build_escape_step(&s, 1, 3, 0x101, 9, 4, 5, 2);
        check(s.action_type == 3 && s.kind == 1 && s.label == PSO_AI_LABEL_ESCAPE &&
              s.move_cost == 2 && s.target_x == 4 && s.target_y == 5, "ai-plan: escape step");
        pso_ai_build_approach_step(&s, 1, 3, 0x101, 9, 4, 5, 2);
        check(s.kind == 3 && s.label == PSO_AI_LABEL_APPROCH, "ai-plan: approach step");
        pso_ai_build_guard_step(&s, 1, 3, 0x101, 9, 4, 5, 2);
        check(s.kind == 4 && s.label == PSO_AI_LABEL_GUARD, "ai-plan: guard step");
        pso_ai_build_attack_step(&s, 0, 1, 0, 0x10, 7, 2, 3, 4, 0, 0, 0, 0, 0, 0);
        check(s.action_type == 3 && s.kind == 2 && s.label == PSO_AI_LABEL_ATTACK &&
              s.source_field == 0 && s.move_cost == 4, "ai-plan: attack-move step");
        {
            int tids[2] = {6, 9}, cids[2] = {2, 3};
            pso_ai_build_attack_step(&s, 1, 0, 5, 0x20, 6, 0, 0, 0, 3, tids, 2, cids, 2, 4);
            check(s.action_type == 4 && s.kind == 3 && s.target_n == 2 && s.target_ids[1] == 9 &&
                  s.combo_n == 2 && s.combo_ids[0] == 2 && s.best_slot == 4 && s.in_place_flag == 1,
                  "ai-plan: attack-in-place step");
        }
        pso_ai_make_combo(&cb);
        check(cb.cards[0] == -1 && cb.valid == 0 && cb.tag == 0, "ai-plan: blank combo");
        cb.sum_stat = 10; cb.count = 3; cb.tag = 0x19; cb.cards[0] = 1;
        pso_ai_copy_combo(&cb2, &cb);
        check(cb2.sum_stat == 10 && cb2.count == 3 && cb2.tag == 0x19 && cb2.cards[0] == 1,
              "ai-plan: combo copy");
    }

    if (failures == 0) {
        printf("core_selftest: OK (%u-byte record, %u ability slots)\n",
               PSO_CARD_RECORD_SIZE, PSO_CARD_ABILITY_SLOTS);
        return 0;
    }
    printf("core_selftest: %d failure(s)\n", failures);
    return 1;
}
