/* os1 - the Dolphin OS heap allocator (OSAlloc.c) and the arena accessors, plus DCFlushRangeNoSync, as readable C,
 * 2026-11-22 (priority 2 of pso_ep3_builder_plan.md).
 *
 * The game allocates through the SDK's simple first-fit heaps: OSInitAlloc carves a heap table out of the arena,
 * OSCreateHeap turns a block into a heap, OSAllocFromHeap / OSFreeToHeap take and return cells (a 32-byte header:
 * prev, next, size), and freed cells are merged with their neighbours by DLInsert. ~9 500 allocations / frees in a
 * two-minute battle. Everything is guest memory, so the port keeps the original's data structures exactly; registers
 * the original leaves behind that a caller or the verifier can see (r3, ctr) are mirrored.
 *
 *   0x80318620 DLInsert            0x803186CC OSAllocFromHeap   0x803187C8 OSFreeToHeap    0x80318844 OSSetCurrentHeap
 *   0x80318854 OSInitAlloc         0x803188C4 OSCreateHeap      0x80318930 OSCheckHeap
 *   0x80318C90 OSGetArenaHi        0x80318C98 OSGetArenaLo      0x80318CA0 OSSetArenaHi    0x80318CA8 OSSetArenaLo
 *   0x80318FE4 DCFlushRangeNoSync
 * (The builder inventory's name "OSDestroyHeap" for 0x803188C4 is wrong: the code is OSCreateHeap.)
 */
#include "port.h"

/* the allocator's globals (r13-relative, r13 = 0x80581F20) */
static const u32 G_HEAP_ARRAY = SMALL_DATA_BELOW(14616);  /* HeapDesc* HeapArray: { s32 size; Cell* free; Cell* allocated; } x NumHeaps */
static const u32 G_NUM_HEAPS = SMALL_DATA_BELOW(14612);
static const u32 G_ARENA_START = SMALL_DATA_BELOW(14608); /* the allocator's own copy of the arena, after OSInitAlloc */
static const u32 G_ARENA_END = SMALL_DATA_BELOW(14604);
static const u32 G_ARENA_HI = SMALL_DATA_BELOW(14600);    /* OSGetArenaHi / OSSetArenaHi */
static const u32 G_CURR_HEAP = SMALL_DATA_BELOW(25672);   /* __OSCurrHeap */
static const u32 G_ARENA_LO = SMALL_DATA_BELOW(25664);    /* OSGetArenaLo / OSSetArenaLo */
static const u32 FN_DLINSERT = 0x80318620u, FN_OSREPORT = SDK_OSReport;
static const u32 CHECK_MSGS = G_CHECK_MSGS;   /* OSCheckHeap's OSReport format strings */

/* a free / allocated cell: prev +0, next +4, size +8 (the size includes the 32-byte header) */
enum { CELL_PREV = 0, CELL_NEXT = 4, CELL_SIZE = 8, HEADER = 32, MIN_CELL = 64 };
/* a heap descriptor: size +0 (< 0: slot unused), free list +4, allocated list +8 */
enum { HD_SIZE = 0, HD_FREE = 4, HD_ALLOC = 8, HD_BYTES = 12 };
/* OSFreeToHeap's stack frame: the caller's r31 is saved at sp + 20; DLInsert returns to OSFreeToHeap + 0x64 */
enum { STK_SAVED_R31 = 20, FREE_RET_OFFSET = 0x64 };
/* OSCheckHeap's OSReport messages (byte offsets from G_CHECK_MSGS, "OSCheckHeap: Failed <test> in %d") */
enum {
    MSG_HEAP_ARRAY = 0,         /* HeapArray */
    MSG_HEAP_RANGE = 36,        /* 0 <= heap && heap < NumHeaps */
    MSG_HD_SIZE = 92,           /* 0 <= hd->size */
    MSG_ALLOC_HEAD_PREV = 132,  /* hd->allocated == NULL || hd->allocated->prev == NULL */
    MSG_IN_ARENA = 212,         /* InRange(cell, ArenaStart, ArenaEnd) */
    MSG_ALIGNED = 276,          /* OFFSET(cell, ALIGNMENT) == 0 */
    MSG_BACK_LINK = 332,        /* cell->next == NULL || cell->next->prev == cell */
    MSG_MIN_SIZE = 408,         /* MINOBJSIZE <= cell->size */
    MSG_SIZE_ALIGNED = 460,     /* OFFSET(cell->size, ALIGNMENT) == 0 */
    MSG_TOTAL_RANGE = 524,      /* 0 < total && total <= hd->size */
    MSG_FREE_HEAD_PREV = 584,   /* hd->free == NULL || hd->free->prev == NULL */
    MSG_OVERLAP = 656,          /* cell->next == NULL || cell + cell->size < cell->next */
    MSG_TOTAL_EQUALS = 752      /* total == hd->size */
};

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline u32 heap_desc(CPUState* ctx, u32 heap) { return rd(ctx, G_HEAP_ARRAY) + heap * HD_BYTES; }

/** DLInsert(list, cell) -> list - insert `cell` into the address-ordered free list and merge it with an adjacent
 * next and / or previous cell. Returns the new list head (cell when it became the head). Original 0x80318620. */
void port_DLInsert(CPUState* ctx)
{
    /* find the first cell at a higher address (prev = the cell before the insertion point) */
    const u32 list = ctx->gpr[3], cell = ctx->gpr[4];
    u32 prev = 0, next = list;
    for (; next != 0; prev = next, next = rd(ctx, next + CELL_NEXT))
        if (cell <= next) break;
    /* link the cell in between prev and next */
    wr(ctx, cell + CELL_NEXT, next);
    wr(ctx, cell + CELL_PREV, prev);
    if (next != 0) {
        wr(ctx, next + CELL_PREV, cell);
        const u32 size = rd(ctx, cell + CELL_SIZE);
        if (cell + size == next) {                           /* merge with the next cell */
            wr(ctx, cell + CELL_SIZE, size + rd(ctx, next + CELL_SIZE));
            next = rd(ctx, next + CELL_NEXT);
            wr(ctx, cell + CELL_NEXT, next);
            if (next != 0) wr(ctx, next + CELL_PREV, cell);
        }
    }
    if (prev == 0) { ctx->gpr[3] = cell; return; }           /* new head */
    wr(ctx, prev + CELL_NEXT, cell);
    const u32 psize = rd(ctx, prev + CELL_SIZE);
    if (prev + psize != cell) return;                        /* r3 = list */
    wr(ctx, prev + CELL_SIZE, psize + rd(ctx, cell + CELL_SIZE));   /* merge with the previous cell */
    wr(ctx, prev + CELL_NEXT, next);
    if (next != 0) wr(ctx, next + CELL_PREV, prev);
}

/** OSAllocFromHeap(heap, size) -> pointer or 0 - first fit: the request plus the header, rounded up to 32 bytes;
 * a cell that would leave less than 64 bytes is taken whole, otherwise it is split and the tail stays free. The
 * cell goes to the front of the allocated list; the pointer is just past its header. Original 0x803186CC. */
void port_OSAllocFromHeap(CPUState* ctx)
{
    /* round request + header up to 32 bytes, then find the first free cell that is big enough */
    const u32 hd = heap_desc(ctx, ctx->gpr[3]);
    const u32 size = (ctx->gpr[4] + HEADER + 31u) & ~31u;
    u32 cell = rd(ctx, hd + HD_FREE);
    for (; cell != 0; cell = rd(ctx, cell + CELL_NEXT))
        if ((s32)size <= (s32)rd(ctx, cell + CELL_SIZE)) break;
    if (cell == 0) { ctx->gpr[3] = 0; return; }
    const u32 leftover = rd(ctx, cell + CELL_SIZE) - size;
    if (leftover < MIN_CELL) {                               /* take the whole cell: unlink it from the free list */
        const u32 next = rd(ctx, cell + CELL_NEXT);
        u32 head = rd(ctx, hd + HD_FREE);
        if (next != 0) wr(ctx, next + CELL_PREV, rd(ctx, cell + CELL_PREV));
        const u32 prev = rd(ctx, cell + CELL_PREV);
        if (prev == 0) head = rd(ctx, cell + CELL_NEXT);
        else wr(ctx, prev + CELL_NEXT, rd(ctx, cell + CELL_NEXT));
        wr(ctx, hd + HD_FREE, head);
    } else {                                                 /* split: the tail replaces the cell in the free list */
        wr(ctx, cell + CELL_SIZE, size);
        const u32 tail = cell + size;
        wr(ctx, tail + CELL_SIZE, leftover);
        wr(ctx, tail + CELL_PREV, rd(ctx, cell + CELL_PREV));
        wr(ctx, tail + CELL_NEXT, rd(ctx, cell + CELL_NEXT));
        const u32 tnext = rd(ctx, tail + CELL_NEXT);
        if (tnext != 0) wr(ctx, tnext + CELL_PREV, tail);
        const u32 tprev = rd(ctx, tail + CELL_PREV);
        if (tprev != 0) wr(ctx, tprev + CELL_NEXT, tail);
        else wr(ctx, hd + HD_FREE, tail);
    }
    const u32 alloc = rd(ctx, hd + HD_ALLOC);                /* add to the front of the allocated list */
    wr(ctx, cell + CELL_NEXT, alloc);
    wr(ctx, cell + CELL_PREV, 0);
    if (alloc != 0) wr(ctx, alloc + CELL_PREV, cell);
    wr(ctx, hd + HD_ALLOC, cell);
    ctx->gpr[3] = cell + HEADER;
}

/** OSFreeToHeap(heap, ptr) - unlink the cell from the allocated list and DLInsert it into the free list (merging
 * neighbours). r31 holds the heap descriptor across the DLInsert call, as in the original. Original 0x803187C8
 * (24-byte frame). */
void port_OSFreeToHeap(CPUState* ctx)
{
    /* the cell header sits right before the user pointer */
    const u32 cell = ctx->gpr[4] - HEADER;
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 24);
    wr(ctx, sp + STK_SAVED_R31, s31);                         /* save the caller's r31 */
    const u32 hd = heap_desc(ctx, ctx->gpr[3]);
    ctx->gpr[31] = hd;
    /* unlink the cell from the allocated list */
    u32 head = rd(ctx, hd + HD_ALLOC);
    const u32 next = rd(ctx, cell + CELL_NEXT);
    if (next != 0) wr(ctx, next + CELL_PREV, rd(ctx, cell + CELL_PREV));
    const u32 prev = rd(ctx, cell + CELL_PREV);
    if (prev == 0) head = rd(ctx, cell + CELL_NEXT);
    else wr(ctx, prev + CELL_NEXT, rd(ctx, cell + CELL_NEXT));
    wr(ctx, hd + HD_ALLOC, head);
    /* return the cell to the free list (DLInsert merges neighbours) */
    const u32 list = guest_call(ctx, FN_DLINSERT, rd(ctx, hd + HD_FREE), cell);
    ctx->lr = SDK_OSFreeToHeap + FREE_RET_OFFSET;
    wr(ctx, hd + HD_FREE, list);
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 24);
}

/** OSSetCurrentHeap(heap) -> the previous current heap. Original 0x80318844. */
void port_OSSetCurrentHeap(CPUState* ctx)
{
    const u32 old = rd(ctx, G_CURR_HEAP);
    wr(ctx, G_CURR_HEAP, ctx->gpr[3]);
    ctx->gpr[0] = old;
    ctx->gpr[3] = old;
}

/** OSInitAlloc(arenaStart, arenaEnd, maxHeaps) -> the new arena start - the heap table (maxHeaps descriptors, all
 * unused) at arenaStart; no current heap; the allocator's arena is what follows the table, 32-byte aligned.
 * Original 0x80318854. */
void port_OSInitAlloc(CPUState* ctx)
{
    const u32 start = ctx->gpr[3], end = ctx->gpr[4], max = ctx->gpr[5];
    /* the heap table starts at arenaStart; mark every descriptor unused (size -1) */
    wr(ctx, G_HEAP_ARRAY, start);
    wr(ctx, G_NUM_HEAPS, max);
    for (s32 i = 0; i < (s32)rd(ctx, G_NUM_HEAPS); i++) {
        const u32 hd = rd(ctx, G_HEAP_ARRAY) + (u32)i * HD_BYTES;
        wr(ctx, hd + HD_SIZE, 0xFFFFFFFFu);
        wr(ctx, hd + HD_ALLOC, 0);
        wr(ctx, hd + HD_FREE, 0);
    }
    /* no current heap yet; the allocator's arena is what follows the table */
    wr(ctx, G_ARENA_END, end & ~31u);
    wr(ctx, G_CURR_HEAP, 0xFFFFFFFFu);
    const u32 arena = (rd(ctx, G_HEAP_ARRAY) + max * HD_BYTES + 31u) & ~31u;
    wr(ctx, G_ARENA_START, arena);
    ctx->gpr[3] = arena;
}

/** OSCreateHeap(start, end) -> heap index or -1 - the first unused descriptor gets the 32-byte aligned block as one
 * free cell. ctr is left as the original's search loop leaves it. Original 0x803188C4. */
void port_OSCreateHeap(CPUState* ctx)
{
    const u32 cell = (ctx->gpr[3] + 31u) & ~31u, end = ctx->gpr[4] & ~31u;
    const s32 n = (s32)rd(ctx, G_NUM_HEAPS);
    u32 hd = rd(ctx, G_HEAP_ARRAY);
    ctx->ctr = (u32)n;
    if (n <= 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    for (s32 i = 0;; i++) {                                  /* find the first unused descriptor */
        if ((s32)rd(ctx, hd + HD_SIZE) < 0) {
            wr(ctx, hd + HD_SIZE, end - cell);
            wr(ctx, cell + CELL_PREV, 0);
            wr(ctx, cell + CELL_NEXT, 0);
            wr(ctx, cell + CELL_SIZE, rd(ctx, hd + HD_SIZE));
            wr(ctx, hd + HD_FREE, cell);
            wr(ctx, hd + HD_ALLOC, 0);
            ctx->gpr[3] = (u32)i;
            return;
        }
        hd += HD_BYTES;
        if (--ctx->ctr == 0) break;
    }
    ctx->gpr[3] = 0xFFFFFFFFu;
}

/* OSCheckHeap's failure report: OSReport(fmt, line) (crxor 6,6,6: no float arguments in registers) */
static void check_fail(CPUState* ctx, u32 msg_off, u32 line, u32 ret)
{
    ctx->cr &= ~(1u << (31 - 6));
    guest_call(ctx, FN_OSREPORT, CHECK_MSGS + msg_off, line);
    ctx->lr = ret;
    ctx->gpr[3] = 0xFFFFFFFFu;
}

/** OSCheckHeap(heap) -> the free bytes, or -1 after reporting the first inconsistency (OSAlloc.c line numbers):
 * no heap table, bad index, unused heap, list heads with a prev, cells outside the arena / misaligned / with a broken
 * back link / smaller than 64 / not a multiple of 32, free cells overlapping the next, and the cell sizes not adding
 * up to the heap size. Original 0x80318930 (8-byte frame). */
void port_OSCheckHeap(CPUState* ctx)
{
    const s32 heap = (s32)ctx->gpr[3];
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, 8);
    s32 total = 0;
    u32 free_bytes = 0;
    const u32 table = rd(ctx, G_HEAP_ARRAY);
    #define FAIL(off, line, ret) do { check_fail(ctx, off, line, ret); goto done; } while (0)
    if (table == 0) FAIL(MSG_HEAP_ARRAY, 893, 0x80318968u);
    if (heap < 0 || heap >= (s32)rd(ctx, G_NUM_HEAPS)) FAIL(MSG_HEAP_RANGE, 894, 0x80318994u);
    const u32 hd = table + (u32)heap * HD_BYTES;
    if ((s32)rd(ctx, hd + HD_SIZE) < 0) FAIL(MSG_HD_SIZE, 897, 0x803189C0u);
    {
        const u32 a = rd(ctx, hd + HD_ALLOC);
        if (a != 0 && rd(ctx, a + CELL_PREV) != 0) FAIL(MSG_ALLOC_HEAD_PREV, 899, 0x803189F0u);
    }
    const u32 lo = rd(ctx, G_ARENA_START), hi = rd(ctx, G_ARENA_END);
    for (u32 cell = rd(ctx, hd + HD_ALLOC); cell != 0;) {    /* the allocated list */
        if (lo > cell || !(cell < hi)) FAIL(MSG_IN_ARENA, 902, 0x80318A28u);
        if (cell & 31u) FAIL(MSG_ALIGNED, 903, 0x80318A48u);
        const u32 next = rd(ctx, cell + CELL_NEXT);
        if (next != 0 && rd(ctx, next + CELL_PREV) != cell) FAIL(MSG_BACK_LINK, 904, 0x80318A78u);
        const u32 size = rd(ctx, cell + CELL_SIZE);
        if (size < MIN_CELL) FAIL(MSG_MIN_SIZE, 905, 0x80318A9Cu);
        if (size & 31u) FAIL(MSG_SIZE_ALIGNED, 906, 0x80318ABCu);
        total += (s32)size;
        if (total <= 0 || total > (s32)rd(ctx, hd + HD_SIZE)) FAIL(MSG_TOTAL_RANGE, 909, 0x80318AE8u);
        cell = next;
    }
    {
        const u32 f = rd(ctx, hd + HD_FREE);
        if (f != 0 && rd(ctx, f + CELL_PREV) != 0) FAIL(MSG_FREE_HEAD_PREV, 917, 0x80318B24u);
    }
    for (u32 cell = rd(ctx, hd + HD_FREE); cell != 0;) {     /* the free list */
        if (lo > cell || !(cell < hi)) FAIL(MSG_IN_ARENA, 920, 0x80318B50u);
        if (cell & 31u) FAIL(MSG_ALIGNED, 921, 0x80318B70u);
        const u32 next = rd(ctx, cell + CELL_NEXT);
        if (next != 0 && rd(ctx, next + CELL_PREV) != cell) FAIL(MSG_BACK_LINK, 922, 0x80318BA0u);
        const u32 size = rd(ctx, cell + CELL_SIZE);
        if (size < MIN_CELL) FAIL(MSG_MIN_SIZE, 923, 0x80318BC4u);
        if (size & 31u) FAIL(MSG_SIZE_ALIGNED, 924, 0x80318BE4u);
        if (next != 0 && !(cell + size < next)) FAIL(MSG_OVERLAP, 925, 0x80318C10u);
        total += (s32)size;
        free_bytes += size - HEADER;
        if (total <= 0 || total > (s32)rd(ctx, hd + HD_SIZE)) FAIL(MSG_TOTAL_RANGE, 929, 0x80318C44u);
        cell = next;
    }
    if (total != (s32)rd(ctx, hd + HD_SIZE)) FAIL(MSG_TOTAL_EQUALS, 936, 0x80318C74u);
    ctx->gpr[3] = free_bytes;
    #undef FAIL
done:
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 8);
}

/** OSGetArenaHi() / OSGetArenaLo() / OSSetArenaHi(p) / OSSetArenaLo(p). Originals 0x80318C90 / 98 / A0 / A8. */
void port_OSGetArenaHi(CPUState* ctx) { ctx->gpr[3] = rd(ctx, G_ARENA_HI); }
void port_OSGetArenaLo(CPUState* ctx) { ctx->gpr[3] = rd(ctx, G_ARENA_LO); }
void port_OSSetArenaHi(CPUState* ctx) { wr(ctx, G_ARENA_HI, ctx->gpr[3]); }
void port_OSSetArenaLo(CPUState* ctx) { wr(ctx, G_ARENA_LO, ctx->gpr[3]); }

/** DCFlushRangeNoSync(addr, size) - a data-cache flush: nothing to do on the host (coherent memory; the recompiler
 * makes dcbf a no-op too). The registers are left as the original's dcbf loop leaves them (r3 past the last line,
 * r4 the line count, r5 the start offset, ctr 0). Original 0x80318FE4. */
void port_DCFlushRangeNoSync(CPUState* ctx)
{
    const u32 addr = ctx->gpr[3], size = ctx->gpr[4];
    if (size == 0) return;
    const u32 lines = (size + (addr & 31u) + 31u) >> 5;
    ctx->gpr[5] = addr & 31u;
    ctx->gpr[4] = lines;
    ctx->gpr[3] = addr + 32u * lines;
    ctx->ctr = 0;
}
