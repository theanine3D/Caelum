/* nkbig.c - net: the top-level server command dispatcher of PSO Ep.III (one port).
 * See port.h for the rules of a port. */

#include "port.h"

/* ---- the command table ---------------------------------------------------------------------
 * The dispatcher walks a table of 16-byte records at 0x804519CC:
 *     +0   s32  command id (a packet's first byte); 0 ends the table
 *     +4   the handler, a CodeWarrior pointer-to-member (see ptmf_target): {+4 this delta,
 *          +8 vtable offset (< 0: plain function), +12 function / vptr offset}
 * The ids sit in the game's data; the handler words (3 per record) are filled in the first time the
 * dispatcher runs, from a packed template of 93 pointer-to-member records (12 bytes each) just before the
 * table at 0x80451570, plus one more record (record 93) from a constant at 0x8042E9D8.
 * The handlers are the PSO3_Net_Cmd_* functions installed by PSO3_NetSession_Ctor, see
 * pso_ep3_net_commands.txt. */
static const u32 K_HandlerTemplate = G_HANDLER_TEMPLATE;               /* 93 packed ptmf records, 12 bytes each */
static const u32 K_CmdTable        = G_CMD_TABLE;               /* records of 16 bytes: id + ptmf */
static const u32 K_ExtraHandler    = G_GAME_ITEM_RENDER_PTMF_LAST;               /* the ptmf of the last (93rd) record */

enum {
    TEMPLATE_RECORDS   = 93,
    TEMPLATE_RECORD_SZ = 12,
    TABLE_RECORD_SZ    = 16,
    TABLE_PTMF_OFF     = 4,                 /* the ptmf inside a table record */
    EXTRA_RECORD       = TEMPLATE_RECORDS   /* the record that gets K_ExtraHandler */
};

/* the dispatcher's own frame (`stwu r1, -0x240(r1)`) and the slot holding its `this` argument */
enum { FRAME_SIZE = 0x240, FRAME_THIS = 8 };

/* the byte "handler table filled" (extsb: any non-zero value counts) */
#define SD_TABLE_READY (-0x5558)

/* the object's flag the dispatcher sets when no table record has the packet's command id */
enum { OBJ_UNKNOWN_CMD_FLAG = 0x2A };

/* The compiled original copies the template word by word through a software-pipelined sequence of
 * registers and also writes every word it passes to a stack slot. Those stack words are dead
 * temporaries, but they stay in guest memory below the caller's frame, where later uninitialised
 * stack reads can see them, so the port leaves the very same words. Six blocks: first one word at
 * `lead_slot` (a frame slot beyond the main run), then `RUN` consecutive words at
 * `run_slot`.. 4 bytes apart; every slot holds the template word at the given source offset. */
typedef struct { u16 lead_slot, lead_src, run_slot, run_src; } SpillBlock;
enum { SPILL_RUN = 19 };
static const SpillBlock kSpill[] = {
    { 0x1d4, 0x064, 0x00c, 0x068 },
    { 0x1d8, 0x118, 0x058, 0x11c },
    { 0x1dc, 0x1cc, 0x0a4, 0x1d0 },
    { 0x1e0, 0x280, 0x0f0, 0x284 },
    { 0x1e4, 0x334, 0x13c, 0x338 },
    { 0x1e8, 0x3e8, 0x188, 0x3ec },
};

/* The tail of __ptmf_scall for the handler record at `ptmf`: the handler is called on `this + delta`
 * (r3), the packet stays in r4, r5 = command id and r6 = the table record (what the loop left there). */
static u32 call_handler(CPUState* ctx, u32 self, u32 packet, u32 cmd, u32 record) {
    const u32 ptmf = record + TABLE_PTMF_OFF;
    const u32 delta = g_u32(ctx, ptmf), vtoff = g_u32(ctx, ptmf + 4), fn = g_u32(ctx, ptmf + 8);
    const u32 obj = self + delta;
    ctx->gpr[12] = (s32)vtoff < 0 ? fn : g_u32(ctx, g_u32(ctx, obj + fn) + vtoff);
    return guest_call(ctx, ctx->gpr[12], obj, packet, cmd, record);
}

/* Fill the command table's handler words from the template (first call only). */
static void fill_command_table(CPUState* ctx, u32 sp) {
    /* the template -> record i: three words 12 * i.. -> 16 * i + 4.. */
    for (u32 i = 0; i < TEMPLATE_RECORDS; i++)
        for (u32 w = 0; w < 3; w++)
            g_w32(ctx, K_CmdTable + i * TABLE_RECORD_SZ + TABLE_PTMF_OFF + 4 * w,
                  g_u32(ctx, K_HandlerTemplate + i * TEMPLATE_RECORD_SZ + 4 * w));
    for (u32 w = 0; w < 3; w++)
        g_w32(ctx, K_CmdTable + EXTRA_RECORD * TABLE_RECORD_SZ + TABLE_PTMF_OFF + 4 * w,
              g_u32(ctx, K_ExtraHandler + 4 * w));
    /* the compiler's stack temporaries (see kSpill) */
    for (u32 b = 0; b < sizeof kSpill / sizeof kSpill[0]; b++) {
        g_w32(ctx, sp + kSpill[b].lead_slot, g_u32(ctx, K_HandlerTemplate + kSpill[b].lead_src));
        for (u32 k = 0; k < SPILL_RUN; k++)
            g_w32(ctx, sp + kSpill[b].run_slot + 4 * k, g_u32(ctx, K_HandlerTemplate + kSpill[b].run_src + 4 * k));
    }
}

/* PSO3_TProtocol_DispatchServerCmd (original: 0x800F8070, 845 instructions, frame 0x240).
 * Hands a received top-level server packet to the handler of its command. The very first call
 * also fills the handler words of the command table (fill_command_table) and sets a ready byte at
 * SDA(-0x5558). The packet's first byte is the command id: the table (records of {id, ptmf}, ended by
 * id 0) is searched from the top; the first record with that id has its handler called
 * with this = the object plus the ptmf's delta, r4 = the packet, and the dispatcher returns 0.
 * An unknown command sets the byte at object+0x2A to 1 and returns 1.
 * Args: r3 = the protocol object (`this`), r4 = the packet (guest address). Result r3 = 0 handled, 1 unknown.
 * Host effects: whatever the handler does (network packets, UI); the loop ends at the table's id-0 record,
 * so it may run on without end only if the table is corrupt. */
void port_TProtocol_DispatchServerCmd(CPUState* ctx) {
    /* r3 = protocol object, r4 = packet; open the 0x240-byte frame and keep `this` in its slot */
    const u32 self = ctx->gpr[3];
    const u32 packet = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME_SIZE);
    g_w32(ctx, sp + FRAME_THIS, self);

    /* first call only: fill the handler words and set the ready byte (non-zero = already done) */
    if (g_s8(ctx, SMALL_DATA(SD_TABLE_READY)) == 0) {
        fill_command_table(ctx, sp);
        g_w8(ctx, SMALL_DATA(SD_TABLE_READY), 1);
    }

    /* the command id is the packet's first byte; result 1 = unknown until a record matches */
    const u32 cmd = g_u8(ctx, packet);
    u32 result = 1;
    for (u32 record = K_CmdTable; g_u32(ctx, record) != 0; record += TABLE_RECORD_SZ) {
        if (cmd == g_u32(ctx, record)) {
            call_handler(ctx, g_u32(ctx, sp + FRAME_THIS), packet, cmd, record);
            result = 0;
            break;
        }
    }
    /* no record matched: flag the unknown command on the object */
    if (result) g_w8(ctx, g_u32(ctx, sp + FRAME_THIS) + OBJ_UNKNOWN_CMD_FLAG, 1);

    /* r3 = 0 handled, 1 unknown */
    ctx->gpr[3] = result;
    port_frame_leave(ctx, FRAME_SIZE);
}
