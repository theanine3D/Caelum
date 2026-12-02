/* hit_cli.c - the core's hit and attack-total rules on REAL data logged by the game (session 27).
 *
 * tools/cardlog.py builds the stdin lines from PSO_CARDLOG logs:
 *
 *   H hp max_hp raw_damage team_pool flags50 guard164 n  op1 mag1 ... opN magN
 *     one hit (PSO3_Card_ApplyOneHit's target as it entered PSO3_Combat_ApplyDamageModifiers):
 *     pso_apply_damage_modifiers + pso_apply_one_hit (pso_attack_resolve.h) on a one-target
 *     PsoFxBattle -> "damage hp_after"
 *
 *   P hp ap tp nstatus op1..opN linked_ap linked_tp nmag (hp ap tp)*nmag have_owner owner_ap_total
 *     owner_tp_total owner_ap_bonus owner_tp_bonus atk_flags in_ap_total in_tp_total
 *     an attacker's stat totals (steps 1-4 of PSO3_Card_ComputeAttackPower): the stat mode from
 *     its statuses (pso_ap_stat_mode: 0x71/0x75), the friendly Mags' selected stats
 *     (pso_select_attack_stats) and pso_attack_totals (pso_assist_power.h) -> "ap_total tp_total"
 *
 *   S duration condition_holds
 *     one status slot at a turn start: pso_status_next_duration (pso_status.h) -> "next_duration"
 *     (0 = the slot expires)
 *
 * cardlog.py compares the results with what the game left in the cards. Not part of the runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pso_attack_resolve.h"
#include "pso_attack_power.h"
#include "pso_status.h"

static char* tok;
static int next_int(void) {
    char* t = strtok(tok, " \t\r\n");
    tok = NULL;
    return t ? (int)strtol(t, NULL, 0) : 0;
}

static void hit_line(void) {
    PsoFxBattle b;
    PsoFxCard* t;
    int hp = next_int(), maxh = next_int(), raw = next_int(), pool = next_int();
    int flags = (int)strtoul(strtok(NULL, " \t\r\n"), NULL, 16);
    int guard = (int)strtoul(strtok(NULL, " \t\r\n"), NULL, 16);
    int n = next_int(), shields[2], dealt = 0, i;
    memset(&b, 0, sizeof b);
    b.card_count = 1;
    b.player_valid[0] = 1; b.team[0] = 0; b.sc[0] = 0;
    for (i = 0; i < 8; i++) b.board[0][i] = PSO_FX_NONE;
    for (i = 1; i < 4; i++) b.sc[i] = PSO_FX_NONE;
    t = &b.cards[0];
    t->owner = 0; t->cur_hp = hp; t->max_hp = maxh; t->flags = flags; t->guard_flags = guard;
    for (i = 0; i < n; i++) {
        int op = next_int(), mag = next_int();
        if (i < PSO_FX_MAX_STATUS) { t->status[i].opcode = op; t->status[i].mag = mag; t->status_count++; }
    }
    shields[0] = pool; shields[1] = 0;
    raw = pso_apply_damage_modifiers(&b, 0, raw);
    pso_apply_one_hit(&b, PSO_FX_NONE, 0, raw, shields, &dealt);
    printf("%d %d\n", dealt, t->cur_hp);
}

static void power_line(void) {
    PsoFxCard c;
    int hp = next_int(), ap = next_int(), tp = next_int(), n = next_int(), i, mode;
    int lap, ltp, nmag, sap = 0, stp = 0, have, oat, ott, oab, otb, af, iat, itt, oa, ot;
    memset(&c, 0, sizeof c);
    for (i = 0; i < n; i++) {
        int op = next_int();
        if (i < PSO_FX_MAX_STATUS) { c.status[i].opcode = op; c.status_count++; }
    }
    mode = pso_ap_stat_mode(&c);
    lap = next_int(); ltp = next_int(); nmag = next_int();
    for (i = 0; i < nmag; i++) {
        int mh = next_int(), ma = next_int(), mt = next_int(), p, s;
        pso_ap_select_stats(mode, mh, ma, mt, &p, &s);
        sap += p; stp += s;
    }
    have = next_int(); oat = next_int(); ott = next_int(); oab = next_int(); otb = next_int();
    af = next_int(); iat = next_int(); itt = next_int();
    pso_attack_totals(mode, hp, ap, tp, lap, ltp, sap, stp, have, oat, ott, oab, otb,
                      (unsigned)af, iat, itt, &oa, &ot);
    printf("%d %d\n", oa, ot);
}

int main(void) {
    char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        char* kind = strtok(line, " \t\r\n");
        tok = NULL;
        if (!kind) continue;
        if (!strcmp(kind, "H")) hit_line();
        else if (!strcmp(kind, "P")) power_line();
        else if (!strcmp(kind, "S")) {
            unsigned d = (unsigned)next_int();
            int holds = next_int();
            printf("%u\n", pso_status_next_duration(d, holds));
        }
        else printf("? ?\n");
    }
    return 0;
}
