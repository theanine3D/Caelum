/* snap_cli.c - checks the readable core against REAL battle states (session 27).
 *
 *   pso_snap_cli <save state> [...]
 *
 * Reads recomp save states (pso_recomp PSO_SNAPSHOT files: "PSOSNAP1", u32 CPU-state size,
 * CPU state, u64 blocks, u64 batches, u32 RAM size, RAM (big-endian guest memory), ...), finds
 * the card server (TCardServer, vtable 0x8047B208 at +0x18) and every live card of that battle
 * (vtable 0x8047ACC8 at +0x18 whose battle-context pointer +0x1D0 is the server) and runs the
 * core's live-card accessors (pso_livecard.h), the definition-record accessors (pso_card.h),
 * the Story Character HP rule (pso_sc_effective_hp) and the status-slot rules (pso_status.h)
 * on them. Unlike the other *_cli cross-checks - which compare C against Python written from
 * the same reading of the decompile - the expected values here come from the game itself.
 *
 * Output: one "card ..." line per live card, then one "check <name> <pass> <fail>" line per
 * check and "fail <name> ..." lines for each failure. tools/snapcheck.py runs it over a folder
 * of save states. Not part of the game runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pso_livecard.h"
#include "pso_card.h"
#include "pso_status.h"

#define RAM_BASE      0x80000000u
#define VT_SERVER     0x8047B208u
#define VT_LIVECARD   0x8047ACC8u
#define SRV_RULES     0xDDCu          /* server +0xDDC -> rules object */
#define SRV_PLAYERS   0xE00u          /* server +0xE00: 4 player pointers */
#define RULES_SC_HP   0x14Bu          /* rules +0x14B: SC HP base (pso_sc_effective_hp) */
#define PLAYER_SC     0x1Cu           /* player +0x1C -> the SC's live card */
#define PLAYER_TEAM   0x48u           /* player +0x48: team index */
#define LC_BATTLE     0x1D0u          /* live card +0x1D0 -> battle context (the server) */
#define LC_DESTROYED  0x2u            /* live card +0x50 bit 1: destroyed (CheckMatchOver's mask) */

static unsigned char* ram;
static unsigned ram_size;

static int in_ram(unsigned a, unsigned len) {
    return a >= RAM_BASE && a - RAM_BASE + len <= ram_size;
}
static unsigned rd32(unsigned a) { return in_ram(a, 4) ? pso_lc_u32(ram + (a - RAM_BASE)) : 0; }
static unsigned char rd8(unsigned a) { return in_ram(a, 1) ? ram[a - RAM_BASE] : 0; }

enum { C_RECID, C_HPRANGE, C_SCHP, C_SCLINK, C_TEAM, C_DEAD, C_STATUS, C_N };
static const char* cname[C_N] = {
    "record_id_matches_live_id", "hp_in_0_max", "sc_max_hp_rule", "player_sc_is_sc_record",
    "card_team_is_owner_team", "destroyed_flag_iff_hp0", "status_slot_sane"
};
static int npass[C_N], nfail[C_N];

static void result(int c, int ok, const char* snap, unsigned addr, const char* why) {
    if (ok) { npass[c]++; return; }
    nfail[c]++;
    printf("fail %s %s card@%08X %s\n", cname[c], snap, addr, why);
}

static int check_state(const char* path) {
    FILE* f = fopen(path, "rb");
    unsigned char hdr[12];
    unsigned cb, rs, i, srv = 0, rules;
    long off;
    char why[160];
    if (!f) { printf("error cannot open %s\n", path); return 1; }
    if (fread(hdr, 1, 12, f) != 12 ||
        (memcmp(hdr, "PSOSNAP1", 8) != 0 && memcmp(hdr, "PSOSNAP2", 8) != 0)) {
        printf("error %s: not a recomp save state\n", path); fclose(f); return 1;
    }
    cb = hdr[8] | hdr[9] << 8 | hdr[10] << 16 | (unsigned)hdr[11] << 24;     /* little-endian */
    off = 12L + (long)cb + 16L;                                              /* + blocks, batches */
    fseek(f, off, SEEK_SET);
    if (fread(hdr, 1, 4, f) != 4) { printf("error %s: short file\n", path); fclose(f); return 1; }
    rs = hdr[0] | hdr[1] << 8 | hdr[2] << 16 | (unsigned)hdr[3] << 24;
    free(ram);
    ram = (unsigned char*)malloc(rs);
    ram_size = rs;
    if (!ram || fread(ram, 1, rs, f) != rs) { printf("error %s: short RAM\n", path); fclose(f); return 1; }
    fclose(f);

    for (i = 0x18; i + 4 <= ram_size; i += 4)
        if (pso_lc_u32(ram + i) == VT_SERVER) { srv = RAM_BASE + i - 0x18; break; }
    if (!srv) { printf("state %s: no card server (not in a battle)\n", path); return 0; }
    rules = rd32(srv + SRV_RULES);
    printf("state %s server %08X rules %08X sc_hp_base %d\n", path, srv, rules, rd8(rules + RULES_SC_HP));

    for (i = 0x18; i + 4 <= ram_size; i += 4) {
        unsigned addr = RAM_BASE + i - 0x18, rec, p, s;
        const PsoLiveCard* c;
        const PsoCardDef* d;
        int maxh, cur, type, owner_team = -1, is_player_sc = 0, occupied = 0;
        if (pso_lc_u32(ram + i) != VT_LIVECARD) continue;
        if (!in_ram(addr, sizeof(PsoLiveCard)) || rd32(addr + LC_BATTLE) != srv) continue;
        c = (const PsoLiveCard*)(ram + (addr - RAM_BASE));
        rec = pso_live_record_ptr(c);
        if (!in_ram(rec, PSO_CARD_RECORD_SIZE)) continue;
        d = (const PsoCardDef*)(ram + (rec - RAM_BASE));
        maxh = pso_live_max_hp(c); cur = pso_live_cur_hp(c);
        type = pso_card_type(d);
        for (p = 0; p < 4; p++) {
            unsigned pl = rd32(srv + SRV_PLAYERS + 4 * p);
            if (!pl) continue;
            if (pl == pso_lc_u32(c->player_obj)) owner_team = (int)rd32(pl + PLAYER_TEAM);
            if (rd32(pl + PLAYER_SC) == addr) is_player_sc = 1;
        }
        for (s = 0; s < PSO_LIVE_STATUS_SLOTS; s++) occupied += pso_live_status(c, s)->opcode != 0;
        printf("card %08X id %d type %d slot %d inst %04X team %d hp %d/%d ap %d tp %d flags %X "
               "rec hp %d ap %d tp %d mv %d status %d%s\n",
               addr, pso_live_card_id(c), type, pso_live_player_slot(c), pso_live_instance_id(c),
               pso_live_team(c), cur, maxh, pso_live_ap(c), pso_live_tp(c), pso_live_flags(c),
               pso_card_hp(d), pso_card_ap(d), pso_card_tp(d), pso_card_mv(d), occupied,
               is_player_sc ? " (player SC)" : "");

        sprintf(why, "record id %u live id %d", pso_card_id(d), pso_live_card_id(c));
        result(C_RECID, (int)(pso_card_id(d) & 0xFFFF) == pso_live_card_id(c), path, addr, why);
        sprintf(why, "hp %d/%d", cur, maxh);
        result(C_HPRANGE, cur >= 0 && cur <= maxh, path, addr, why);
        if (is_player_sc) {
            int want = pso_sc_effective_hp((signed char)rd8(rules + RULES_SC_HP), pso_card_hp(d));
            sprintf(why, "card %d max hp %d, rule gives %d (base %d + record %d)", pso_live_card_id(c),
                    maxh, want, rd8(rules + RULES_SC_HP), pso_card_hp(d));
            result(C_SCHP, maxh == want, path, addr, why);
            sprintf(why, "record type %d", type);
            result(C_SCLINK, pso_card_is_sc(d), path, addr, why);
        }
        if (owner_team >= 0) {
            sprintf(why, "card team %d, owner's team %d", pso_live_team(c), owner_team);
            result(C_TEAM, pso_live_team(c) == owner_team, path, addr, why);
        }
        if (is_player_sc) {                 /* creatures are removed from the board when destroyed */
            int dead = (pso_live_flags(c) & LC_DESTROYED) != 0;
            sprintf(why, "flags %X hp %d", pso_live_flags(c), cur);
            result(C_DEAD, dead == (cur == 0), path, addr, why);
        }
        for (s = 0; s < PSO_LIVE_STATUS_SLOTS; s++) {
            const PsoStatusSlot* st = pso_live_status(c, s);
            if (!st->opcode) continue;
            /* an occupied slot has a duration the core's rules know: N turns (1..98), one of the
               sentinels 99 'c' / 100 'd' / 102 'f' (pso_status.h), or duration 0 with a live second
               counter (slot+2 >= 1): the 'a' mode, which counts actions on that counter and is
               removed when it runs out (PSO3_CardAbility_ResolvePersistenceAndPower, port/status.c).
               Duration 0 with no counter, 101 or > 102 is unknown. */
            sprintf(why, "slot %u opcode %02X duration %u counter %d rank %d", s, st->opcode, st->duration,
                    (signed char)st->_pad02[0], st->rank);
            result(C_STATUS, (st->duration >= 1 && st->duration < PSO_STATUS_PERMANENT) ||
                             st->duration == PSO_STATUS_PERMANENT || st->duration == PSO_STATUS_PERMANENT_SURVIVE ||
                             st->duration == PSO_STATUS_CONDITIONAL ||
                             (st->duration == 0 && (signed char)st->_pad02[0] >= 1), path, addr, why);
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    int i, rc = 0;
    if (argc < 2) { fprintf(stderr, "usage: pso_snap_cli <save state> [...]\n"); return 2; }
    for (i = 1; i < argc; i++) rc |= check_state(argv[i]);
    for (i = 0; i < C_N; i++) printf("check %s %d %d\n", cname[i], npass[i], nfail[i]);
    free(ram);
    return rc;
}
