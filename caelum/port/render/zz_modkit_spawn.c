/* Map start-descriptor consumer. See pso_ep3_caelum_modkit_maps.md. */
#include "port.h"

/* PlayerSession fields. */
enum {
    SESSION_STORY_CHAR = 0x1C,  /* Story Character object (tile x/y/facing) */
    SESSION_SLOT = 0x40,        /* s16 player slot 0..3 */
    SESSION_TEAM = 0x48,        /* team id; non-zero selects the second team size */
    SESSION_FACING = 0x24D,     /* s8 start facing (0..3) */
    SESSION_SERVER = 0x1ED4,    /* server object holding all sessions */
    SESSION_RULES = 0x1ED8      /* rules / map header object */
};
/* Server: array of PlayerSession pointers, one per slot. */
enum { SERVER_SESSIONS = 0xE00 };
/* Rules object fields. */
enum {
    RULES_START_HEADER = 0x20,     /* start of the map header block */
    RULES_TEAM_SIZE_B = 0x130,     /* s8 */
    RULES_TEAM_SIZE_A = 0x134,     /* s8 */
    RULES_PACKED_FACINGS = 0x136   /* u16, 4 bits per slot */
};
/* Map header block (relative to RULES_START_HEADER). */
enum {
    HEADER_TILES = 4,             /* 16x16 marker tiles, row order */
    HEADER_DESCRIPTORS = 0x104    /* start descriptors: facing<<6 | marker */
};
/* Story Character object fields. */
enum { CHAR_TILE_X = 0x54, CHAR_TILE_Y = 0x55, CHAR_FACING = 0x56 };
/* Table of u32 offsets indexed by team size count. */
#define START_TABLE_OFFSETS G_START_TABLE_OFFSETS

/** 8023CDE4 PSO3_Session_GetTeamIndexDerived (93 instructions).
 * r3 = PlayerSession. Choose a start descriptor by team size and earlier same-team
 * sessions, split its facing/marker, and find the first matching tile in row order.
 * Updates session facing, packed rule facings and the Story Character's position.
 * Despite the historical name, this function has no integer return value.
 */
void port_Session_GetTeamIndexDerived(CPUState* ctx) {
    const u32 session = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* Team size of the rules: team 0 uses size A, otherwise size B minus size A. */
    u32 rules = mem_read32(ctx, session + SESSION_RULES);
    s32 count = (s8)mem_read8(ctx, rules + RULES_TEAM_SIZE_A);
    if (mem_read32(ctx, session + SESSION_TEAM) != 0)
        count = (s8)mem_read8(ctx, rules + RULES_TEAM_SIZE_B) - count;
    /* Count earlier slots on the same team: our ordinal inside the team. */
    u32 ordinal = 0;
    for (s32 i = 0; i < 4; i++) {
        if (i == (s16)mem_read16(ctx, session + SESSION_SLOT)) break;
        const u32 server = mem_read32(ctx, session + SESSION_SERVER);
        const u32 other = mem_read32(ctx, server + SERVER_SESSIONS + (u32)i * 4);
        if (other && guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, other) == mem_read32(ctx, session + SESSION_TEAM)) ordinal++;
    }
    /* Look up the start descriptor for (team, ordinal): facing in the top 2 bits, tile marker in the low 6. */
    rules = mem_read32(ctx, session + SESSION_RULES);
    const u32 header = rules + RULES_START_HEADER;
    const u32 offset = mem_read32(ctx, START_TABLE_OFFSETS + (u32)count * 4);
    const u32 descriptor = mem_read8(ctx, header + mem_read32(ctx, session + SESSION_TEAM) * 6 + ordinal + offset + HEADER_DESCRIPTORS);
    const u32 facing = (descriptor >> 6) & 3, marker = descriptor & 0x3F;
    /* Store the facing and merge it into the rule's packed facings (4 bits per slot). */
    mem_write8(ctx, session + SESSION_FACING, facing);
    rules = mem_read32(ctx, session + SESSION_RULES);
    const u32 shift = ((u32)(s32)(s16)mem_read16(ctx, session + SESSION_SLOT) << 2) & 63;
    const u32 packed = shift < 32 ? (u32)(s32)(s8)mem_read8(ctx, session + SESSION_FACING) << shift : 0;
    mem_write16(ctx, rules + RULES_PACKED_FACINGS, mem_read16(ctx, rules + RULES_PACKED_FACINGS) | packed);
    /* Find the first tile carrying the marker and place the Story Character there. */
    for (u32 y = 0; y < 16; y++) {
        for (u32 x = 0; x < 16; x++) {
            if ((s32)(s8)mem_read8(ctx, header + y * 16 + x + HEADER_TILES) != (s32)marker) continue;
            mem_write8(ctx, mem_read32(ctx, session + SESSION_STORY_CHAR) + CHAR_TILE_X, x);
            mem_write8(ctx, mem_read32(ctx, session + SESSION_STORY_CHAR) + CHAR_TILE_Y, y);
            mem_write8(ctx, mem_read32(ctx, session + SESSION_STORY_CHAR) + CHAR_FACING, facing);
            port_frame_leave(ctx, 0x20);
            return;
        }
    }
    port_frame_leave(ctx, 0x20);
    (void)sp;
}
