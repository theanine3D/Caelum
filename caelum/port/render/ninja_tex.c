/* ninja_tex.c - Sega's Ninja library, texture management: the GVR file header, the texture slots
 * (NJ_TEX_SLOTS, 0x18 bytes each: +8 attribute, +0xC -> its image, +0x10 users, +0x14 size) and
 * images (NJ_TEX_IMAGES, 0x28 bytes each: +0 global index or -1 = free, +0x14 size, +0x1C memory,
 * +0x24 users), and the load status block NJ_TEX_STATUS (+8 = the error code). Rendering ports,
see port.h for the rules of a port, layout.h for the addresses. All names here are
 * unnamed in Ghidra and FLAGGED: inferred from what the code does. */
#include "port.h"
#include "layout.h"

/* ---- field offsets (the texture "slot" is what a texture list entry points to) ---- */
enum {
    NJSLOT_ATTR = 8,                /* u32: the palette attribute, or -1 */
    NJSLOT_IMAGE = 0xC,             /* u32 -> its image */
    NJSLOT_USERS = 0x10,            /* s32: how many textures use this slot */
    NJSLOT_SIZE = 0x14,             /* copy of the shared slot's +0x14 (set when it shares an image) */
    NJSLOT_STRIDE = 0x18,
    NJIMG_HEADER = 4,               /* the image header (TEXHDR_) starts here */
    NJIMG_USERS = 0x24,             /* s32: how many slots use this image */
    NJIMG_STRIDE = 0x28,
    TEXHDR_FORMAT = 0,              /* GX texture format */
    TEXHDR_WIDTH = 0xC,
    TEXHDR_HEIGHT = 0x10,
    TEXHDR_SIZE = 0x14,             /* buffer size in bytes */
    TEXHDR_FLAGS = 0x18,
    TEXHDR_MEMORY = 0x1C,           /* the image data allocated from NJ_TEX_HEAP */
    TEXENT_FLAGS = 4,               /* texture list entry: +4 flags */
    TEXENT_TEXTURE = 8,             /* +8: the attribute word, replaced by the slot once resolved */
    TEXENT_STRIDE = 0xC,
    TEXLIST_COUNT = 4,              /* texture list: +0 entries, +4 entry count */
    TEXCTX_LIST = 0x20,             /* texture list context: the texture list */
    TEXCTX_FIELD_14 = 0x14,         /* set to -1 when an image's memory is freed */
    DESC_FORMAT = 4,                /* in-memory image description: +0 data, +4 format word */
    DESC_WIDTH = 0x10,
    DESC_HEIGHT = 0x14,
    GVPL_FORMAT = 8,                /* GVPL palette file: u16 format (-> palette +4) */
    GVPL_FIELD_A = 0xA,             /* u16 -> palette +6 */
    GVPL_FIELD_C = 0xC,             /* u16 -> palette +8 */
    GVPL_FIELD_E = 0xE,             /* u16 -> palette +0xA */
    GVPL_ENTRIES = 0x10,            /* the palette entries */
    TEXENT_ATTR_SHIFT = 26,         /* the attribute is the entry word's top 6 bits */
};
/* texture list entry flags */
#define TEXENT_SHARES_PREV     0x10000u     /* shares entry n-1's image */
#define TEXENT_INDEX_ONLY      0x800000u    /* the word is the global index */
#define TEXENT_INDEX_AND_ATTR  0x1000000u   /* low 26 bits index, top 6 attribute */
#define TEXENT_INDEX_MASK      0x03FFFFFFu
/* the entry's load kind (bits of the flags) */
#define TEXENT_KIND_MASK       0x5C000000u
#define TEXENT_KIND_MEMORY     0x40000000u  /* a GVR file in memory */
#define TEXENT_KIND_EMPTY      0x04000000u  /* an empty image */
/* image header flags */
#define TEXHDR_MIPMAPPED       0x80000000u
#define TEXHDR_FLAG_8000       0x8000u      /* from load flag 0x200 */
#define TEXHDR_FLAG_40000000   0x40000000u  /* from load flag 0x800 */
/* the load flags passed to Nj_Tex_InitHeader */
#define TEXLOAD_MIPMAP         0x100
#define TEXLOAD_FLAG_200       0x200
#define TEXLOAD_FLAG_800       0x800
#define TEXLOAD_FORMAT_MASK    0xFF
#define TEX_NONE               0xFFFFFFFFu  /* -1: no index / no slot / error */

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static void tex_error(CPUState* ctx, u32 code) {
    ctx->gpr[0] = code; ctx->gpr[3] = NJ_TEX_STATUS;
    wr(ctx, NJ_TEX_STATUS + 8, code);
}

/* (original: 0x80388EC0) () - the load status: +0 / +4 = -1, +8..+0x10 = 0 */
void port_Nj_Tex_ResetStatus(CPUState* ctx) {
    ctx->gpr[3] = NJ_TEX_STATUS;
    wr(ctx, NJ_TEX_STATUS, TEX_NONE); wr(ctx, NJ_TEX_STATUS + 4, TEX_NONE);
    for (u32 o = 8; o <= 0x10; o += 4) wr(ctx, NJ_TEX_STATUS + o, 0);
    ctx->gpr[0] = 0;
}

/* (original: 0x80388320) (out header, &global index or 0, file) -> the image data, or 0 (error 4):
 * GBIX chunks (their first word = the global index) are skipped up to the GVRT chunk, whose 8 header
 * bytes after the size go to out; the magic words are compared byte-swapped, signed */
#define GVR_GBIX_SWAPPED 0x58494247u
#define GVR_GVRT_SWAPPED 0x54525647u
void port_Nj_Gvr_ParseHeader(CPUState* ctx) {
    const u32 out = ctx->gpr[3], attr = ctx->gpr[4];
    u32 p = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 31, at = 0x1C; r >= 28; r--, at -= 4) wr(ctx, f + at, ctx->gpr[r]);
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[31] = out; ctx->gpr[28] = attr; ctx->gpr[30] = GVR_GBIX_SWAPPED;
    if (attr) wr(ctx, attr, TEX_NONE);
    u32 result;
    for (;;) {
        ctx->gpr[29] = p;
        wr(ctx, f + 0xC, rd(ctx, p));
        guest_call(ctx, NJ_FN_SWAP_WORD, f + 0xC);
        const s32 magic = (s32)rd(ctx, f + 0xC);
        if ((u32)magic == GVR_GBIX_SWAPPED) {
            wr(ctx, f + 8, rd(ctx, p + 4));
            p += 8; ctx->gpr[29] = p;
            guest_call(ctx, NJ_FN_SWAP_WORD, f + 8);
            if (attr) wr(ctx, attr, rd(ctx, p));
            p += rd(ctx, f + 8) >> 2 << 2;
            continue;                                       /* never GVRT: look at the next chunk */
        }
        if (magic > (s32)GVR_GBIX_SWAPPED || (u32)magic != GVR_GVRT_SWAPPED) { tex_error(ctx, 4); result = 0; break; }
        guest_call(ctx, PSO3_Nj_MemCopy, out, p + 8, 8);
        result = p + 0x10;
        break;
    }
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x803888CC) (slots, count): NJ_TEX_SLOTS / NJ_TEX_SLOT_COUNT; each slot {0, 0, -1, 0, 0, 0} */
void port_Nj_Tex_InitSlots(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    const s32 n = (s32)ctx->gpr[4];
    wr(ctx, NJ_TEX_SLOTS, p); wr(ctx, NJ_TEX_SLOT_COUNT, (u32)n);
    for (s32 i = 0; i < n; i++, p += NJSLOT_STRIDE)
        for (u32 w = 0; w < 6; w++) wr(ctx, p + 4 * w, w == 2 ? TEX_NONE : 0);
    ctx->gpr[3] = p; ctx->gpr[7] = n > 0 ? (u32)n : 0;
}

/* (original: 0x80388A10) (images, count): NJ_TEX_IMAGES / NJ_TEX_IMAGE_COUNT; each image {-1, 0 x 9} */
void port_Nj_Tex_InitImages(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    const s32 n = (s32)ctx->gpr[4];
    wr(ctx, NJ_TEX_IMAGES, p); wr(ctx, NJ_TEX_IMAGE_COUNT, (u32)n);
    for (s32 i = 0; i < n; i++, p += NJIMG_STRIDE)
        for (u32 w = 0; w < 10; w++) wr(ctx, p + 4 * w, w == 0 ? TEX_NONE : 0);
    ctx->gpr[3] = p; ctx->gpr[7] = n > 0 ? (u32)n : 0;
}

/* (original: 0x80388DDC) (slots, slot count, images, image count) */
void port_Nj_Tex_Init(CPUState* ctx) {
    const u32 images = ctx->gpr[5], n = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x10);
    wr(ctx, f + 0xC, ctx->gpr[31]); wr(ctx, f + 8, ctx->gpr[30]);
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[30] = images; ctx->gpr[31] = n;
    guest_call(ctx, NJ_FN_TEX_INIT_SLOTS, ctx->gpr[3], ctx->gpr[4]);
    guest_call(ctx, NJ_FN_TEX_INIT_IMAGES, images, n);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* the slots in order: fn(slot address, index) != 0 stops the walk (count <= 0: none) */
static u32 slot_count(CPUState* ctx) { const s32 n = (s32)rd(ctx, NJ_TEX_SLOT_COUNT); return n > 0 ? (u32)n : 0; }

/* (original: 0x80388BE4) (global index) -> the slot whose image has it, or -1 */
void port_Nj_Tex_FindSlot(CPUState* ctx) {
    const u32 id = ctx->gpr[3], n = slot_count(ctx);
    u32 s = rd(ctx, NJ_TEX_SLOTS);
    for (u32 i = 0; i < n; i++, s += NJSLOT_STRIDE) {
        const u32 img = rd(ctx, s + NJSLOT_IMAGE);
        if (img && rd(ctx, img) == id) { ctx->gpr[3] = i; ctx->gpr[4] = s; return; }
    }
    ctx->gpr[3] = TEX_NONE;
}

/* (original: 0x80388D10) (global index, attribute) -> the slot with this attribute whose image has
 * the index, or -1 */
void port_Nj_Tex_FindSlotAttr(CPUState* ctx) {
    const u32 id = ctx->gpr[3], attr = ctx->gpr[4], n = slot_count(ctx);
    u32 s = rd(ctx, NJ_TEX_SLOTS);
    for (u32 i = 0; i < n; i++, s += NJSLOT_STRIDE) {
        if (rd(ctx, s + NJSLOT_ATTR) != attr) continue;
        const u32 img = rd(ctx, s + NJSLOT_IMAGE);
        if (img && rd(ctx, img) == id) { ctx->gpr[3] = i; ctx->gpr[7] = s; return; }
    }
    ctx->gpr[3] = TEX_NONE;
}

/* (original: 0x80388C30) (&slot, &image or 0) -> the first free slot's index (no image), and the
 * first free image (index -1) if asked; none free: error 7, -1 */
void port_Nj_Tex_AllocSlot(CPUState* ctx) {
    const u32 pslot = ctx->gpr[3], pimg = ctx->gpr[4];
    wr(ctx, pslot, 0);
    u32 idx = ctx->gpr[7], s = rd(ctx, NJ_TEX_SLOTS);
    const u32 n = slot_count(ctx);
    for (u32 i = 0; i < n; i++, s += NJSLOT_STRIDE)
        if (rd(ctx, s + NJSLOT_IMAGE) == 0) { wr(ctx, pslot, s); idx = i; break; }
    ctx->gpr[7] = idx;
    if (rd(ctx, pslot) == 0) { tex_error(ctx, 7); ctx->gpr[3] = TEX_NONE; return; }
    if (pimg) {
        wr(ctx, pimg, 0);
        u32 im = rd(ctx, NJ_TEX_IMAGES);
        const s32 m = (s32)rd(ctx, NJ_TEX_IMAGE_COUNT);
        for (s32 i = 0; i < m; i++, im += NJIMG_STRIDE)
            if (rd(ctx, im) == TEX_NONE) { wr(ctx, pimg, im); break; }
        if (rd(ctx, pimg) == 0) { tex_error(ctx, 7); ctx->gpr[3] = TEX_NONE; return; }
    }
    ctx->gpr[3] = idx;
}

/* (original: 0x80388D68) (slot): its image freed when it has no users left (index -1, the rest 0
 * but the user count; NJ_TEX_IMAGES_USED - 1), the slot freed when it has none */
void port_Nj_Tex_ReleaseSlot(CPUState* ctx) {
    const u32 s = ctx->gpr[3], img = rd(ctx, s + NJSLOT_IMAGE);
    ctx->gpr[4] = img;
    if ((s32)rd(ctx, img + NJIMG_USERS) <= 0) {
        wr(ctx, img, TEX_NONE);
        for (u32 o = 4; o <= 0x20; o += 4) wr(ctx, img + o, 0);
        ctx->gpr[4] = rd(ctx, NJ_TEX_IMAGES_USED);
        wr(ctx, NJ_TEX_IMAGES_USED, ctx->gpr[4] - 1);
    }
    ctx->gpr[0] = rd(ctx, s + NJSLOT_USERS);
    if ((s32)ctx->gpr[0] > 0) return;
    wr(ctx, s + NJSLOT_ATTR, TEX_NONE);
    wr(ctx, s, 0); wr(ctx, s + 4, 0); wr(ctx, s + NJSLOT_IMAGE, 0); wr(ctx, s + NJSLOT_SIZE, 0);
    ctx->gpr[0] = 0;
}

/* (original: 0x803884C0) NJ_FN_TEX_RESOLVE (list, n, &index, &attr) -> entry n of the texture
 * list (12 bytes: +4 flags, +8 the attribute word / texture): with flag 0x10000 (and n > 0) it
 * shares entry n-1's image - an existing slot with the same index and attribute gains a user,
 * else a new slot gets that image (NJ_FN_TEX_SLOT_SETUP) - and 1 is returned (-1 if no slot is
 * free). Otherwise index / attribute come from the entry (flag 0x800000: the word is the index,
 * attribute -1; 0x1000000: low 26 bits index, top 6 attribute; else index -1) and 0 is returned. */
void port_Nj_Tex_Resolve(CPUState* ctx) {
    const u32 list = ctx->gpr[3], n = ctx->gpr[4], pidx = ctx->gpr[5], pattr = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 31, at = 0x1C; r >= 29; r--, at -= 4) wr(ctx, f + at, ctx->gpr[r]);
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 entries = rd(ctx, list), e = entries + n * TEXENT_STRIDE, flags = rd(ctx, e + TEXENT_FLAGS);
    ctx->gpr[30] = pattr; ctx->gpr[31] = e;
    u32 result = 0;
    if ((flags & TEXENT_SHARES_PREV) && n) {
        /* shared entry: the attribute is the top bits of this entry's word; the image is entry n-1's */
        wr(ctx, pattr, rd(ctx, e + TEXENT_TEXTURE) >> TEXENT_ATTR_SHIFT);
        const u32 prev = rd(ctx, entries + (n - 1) * TEXENT_STRIDE + TEXENT_TEXTURE);
        ctx->gpr[29] = prev;
        wr(ctx, pidx, rd(ctx, rd(ctx, prev + NJSLOT_IMAGE)));
        const s32 found = (s32)guest_call(ctx, NJ_FN_TEX_FIND_SLOT_ATTR, rd(ctx, pidx), rd(ctx, pattr));
        /* an existing slot with the same image and attribute: one more user */
        if (found >= 0) {
            const u32 s = rd(ctx, NJ_TEX_SLOTS) + (u32)found * NJSLOT_STRIDE;
            wr(ctx, f + 8, s); wr(ctx, e + TEXENT_TEXTURE, s);
            const u32 img = rd(ctx, s + NJSLOT_IMAGE);
            wr(ctx, img + NJIMG_USERS, rd(ctx, img + NJIMG_USERS) + 1);
            wr(ctx, s + NJSLOT_USERS, rd(ctx, s + NJSLOT_USERS) + 1);
            result = 1;
        } else if ((s32)guest_call(ctx, NJ_FN_TEX_ALLOC_SLOT, f + 8, 0) < 0) {
            result = TEX_NONE;
        } else {
            const u32 s = rd(ctx, f + 8);
            wr(ctx, e + TEXENT_TEXTURE, s);
            wr(ctx, s + NJSLOT_ATTR, rd(ctx, pattr));
            wr(ctx, s + NJSLOT_IMAGE, rd(ctx, prev + NJSLOT_IMAGE));
            wr(ctx, s + NJSLOT_USERS, 1);
            const u32 img = rd(ctx, s + NJSLOT_IMAGE);
            wr(ctx, img + NJIMG_USERS, rd(ctx, img + NJIMG_USERS) + 1);
            wr(ctx, s + NJSLOT_SIZE, rd(ctx, prev + NJSLOT_SIZE));
            guest_call(ctx, NJ_FN_TEX_SLOT_SETUP, s);
            result = 1;
        }
    } else {
        const u32 w = rd(ctx, e + TEXENT_TEXTURE);
        if (flags & TEXENT_INDEX_ONLY) { wr(ctx, pidx, w); wr(ctx, pattr, TEX_NONE); }
        else if (flags & TEXENT_INDEX_AND_ATTR) { wr(ctx, pidx, w & TEXENT_INDEX_MASK); wr(ctx, pattr, rd(ctx, e + TEXENT_TEXTURE) >> TEXENT_ATTR_SHIFT); }
        else { wr(ctx, pidx, TEX_NONE); wr(ctx, pattr, rd(ctx, e + TEXENT_TEXTURE) >> TEXENT_ATTR_SHIFT); }
    }
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x803887B4) (image, ...) -> NJ_FN_TEX_LOAD_A(image, ...) if not 0, else NJ_FN_TEX_LOAD_B(image) */
void port_Nj_Tex_Load(CPUState* ctx) {
    const u32 img = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    wr(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = img;
    if (guest_call(ctx, NJ_FN_TEX_LOAD_A) == 0) guest_call(ctx, NJ_FN_TEX_LOAD_B, img);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80388430) (list, info {+0 data, +4 u16, +6 u16}) -> 1, or -1 (error 6) when
 * Nj_Tex_Load(list +0xC -> +4, the u16s, data) fails */
void port_Nj_Tex_LoadInfo(CPUState* ctx) {
    const u32 info = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[6] = info;
    const u32 r = guest_call(ctx, NJ_FN_TEX_LOAD, rd(ctx, ctx->gpr[3] + NJSLOT_IMAGE) + NJIMG_HEADER, mem_read16(ctx, info + 4),
                             mem_read16(ctx, info + 6), rd(ctx, info));
    if (r) { tex_error(ctx, 6); ctx->gpr[3] = TEX_NONE; }
    else ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038848C) NJ_FN_TEX_UPLOAD_WAIT () -> 1 if NJ_FN_TEX_BUSY gives 0, else -1 */
void port_Nj_Tex_UploadWait(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, NJ_FN_TEX_BUSY) == 0 ? 1 : TEX_NONE;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803886C0) NJ_FN_TEX_FILE_NAME (out, name, extension): out = name, plus the extension
 * unless the name's last 4 characters (case-mapped by NJ_FN_MAP_STRING) are already it */
void port_Nj_Tex_FileName(CPUState* ctx) {
    const u32 out = ctx->gpr[3], name = ctx->gpr[4], ext = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 31, at = 0x1C; r >= 29; r--, at -= 4) wr(ctx, f + at, ctx->gpr[r]);
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[29] = out; ctx->gpr[30] = name; ctx->gpr[31] = ext;
    const u32 len = guest_call(ctx, PSO3_strlen, name);
    ctx->gpr[0] = len;
    guest_call(ctx, PSO3_strcpy, f + 8, len + name - 4);
    guest_call(ctx, NJ_FN_MAP_STRING, f + 8);
    ctx->gpr[0] = (u32)(s32)(int8_t)mem_read8(ctx, f + 8);
    const bool has_ext = ctx->gpr[0] == 0x2E && guest_call(ctx, PSO3_strcmp, f + 8, ext) == 0;
    guest_call(ctx, PSO3_strcpy, out, name);
    if (!has_ext) guest_call(ctx, PSO3_strcat, out, ext);
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x80388E30) () -> the current texture list context's +0x20 */
void port_Nj_Tex_CurrentList(CPUState* ctx) { ctx->gpr[3] = rd(ctx, rd(ctx, NJ_TEXLIST_PTR) + TEXCTX_LIST); }

/* (original: 0x80388E74) (which) -> 0 / 1: OSCheckHeap(NJ_TEX_HEAP); 2: NJ_TEX_HEAP_INFO; else 0 */
void port_Nj_Tex_HeapInfo(CPUState* ctx) {
    const s32 which = (s32)ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    if (which == 2) ctx->gpr[3] = rd(ctx, NJ_TEX_HEAP_INFO);
    else if (which == 0 || which == 1) guest_call(ctx, PSO3_OSCheckHeap, rd(ctx, NJ_TEX_HEAP));
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80388EE8) (dst, src, size): Nj_MemCopy, then DCFlushRange(dst, size) */
void port_Nj_Tex_CopyFlush(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], size = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x10);
    wr(ctx, f + 0xC, ctx->gpr[31]); wr(ctx, f + 8, ctx->gpr[30]);
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[30] = dst; ctx->gpr[31] = size;
    guest_call(ctx, PSO3_Nj_MemCopy);
    guest_call(ctx, PSO3_DCFlushRange, dst, size);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80388F2C) (image, src, offset, size) -> 0, or 7 if the offset (4-aligned) is past
 * the image: src copied to its memory + offset, at most size (4-aligned) bytes and not past the end
 * (size 0: nothing, 0) */
void port_Nj_Tex_UpdateImage(CPUState* ctx) {
    const u32 hdr = ctx->gpr[3], off = ctx->gpr[5] & ~3u, size = ctx->gpr[6] & ~3u;
    port_frame_enter(ctx, 0x10);
    ctx->gpr[7] = off; ctx->gpr[6] = size;
    if (!size) ctx->gpr[3] = 0;
    else {
        const u32 total = rd(ctx, hdr + TEXHDR_SIZE);
        u32 n = total - off;
        ctx->gpr[0] = total;
        if (off >= total) ctx->gpr[3] = 7;
        else {
            if (n > size) n = size;
            ctx->gpr[0] = rd(ctx, hdr + TEXHDR_MEMORY);
            guest_call(ctx, NJ_FN_TEX_COPY_FLUSH, off + ctx->gpr[0], ctx->gpr[4], n);
            ctx->gpr[3] = 0;
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80388F94) (image, src) -> 0: src copied over the whole image memory */
void port_Nj_Tex_ReplaceImage(CPUState* ctx) {
    const u32 hdr = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, NJ_FN_TEX_COPY_FLUSH, rd(ctx, hdr + TEXHDR_MEMORY), ctx->gpr[4], rd(ctx, hdr + TEXHDR_SIZE));
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* _savegpr_<first> / _restgpr_<first>: r<first>..r31 below r11 */
static void save_gprs_tex(CPUState* ctx, u32 r11, u32 first) {
    for (u32 r = first; r <= 31; r++) wr(ctx, r11 - 4 * (32 - r), ctx->gpr[r]);
}
static void restore_gprs_tex(CPUState* ctx, u32 r11, u32 first) {
    for (u32 r = first; r <= 31; r++) ctx->gpr[r] = rd(ctx, r11 - 4 * (32 - r));
}

/* ---- the image header (an image's +4: +0 GX format, +0xC width, +0x10 height, +0x14 buffer size,
 * +0x18 flags - 0x80000000 mipmapped, 0x8000, 0x40000000 -, +0x1C memory) and the slot life cycle ---- */

/* (originals: 0x8038991C, 0x80389924 NJ_FN_TEX_BUSY) () -> 0 */
void port_Nj_Tex_Zero(CPUState* ctx) { ctx->gpr[3] = 0; }

/* (original: 0x80389404 NJ_FN_TEX_SLOT_SETUP) (slot) - empty */
void port_Nj_Tex_SlotSetup(CPUState* ctx) { (void)ctx; }

/* (original: 0x8038983C) (header) -> GXGetTexBufferSize(width, height, format, mipmapped, 100) */
void port_Nj_Tex_BufferSize(CPUState* ctx) {
    const u32 h = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[6] = h;
    ctx->gpr[0] = rd(ctx, h + TEXHDR_FLAGS) & TEXHDR_MIPMAPPED;
    guest_call(ctx, PSO3_GXGetTexBufferSize, rd(ctx, h + TEXHDR_WIDTH) & 0xFFFF, rd(ctx, h + TEXHDR_HEIGHT) & 0xFFFF, rd(ctx, h),
               ctx->gpr[0] ? 1 : 0, 0x64);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038978C NJ_FN_TEX_LOAD_A) (header, width, height, flags) -> 4 if mipmapped (flag
 * 0x100) but not square, else 0: the header's format (flags & 0xFF), size, flags (0x100 -> mipmapped,
 * 0x200 -> 0x8000, 0x800 -> 0x40000000) and buffer size */
void port_Nj_Tex_InitHeader(CPUState* ctx) {
    const u32 h = ctx->gpr[3], w = ctx->gpr[4], ht = ctx->gpr[5], fl = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x10);
    wr(ctx, f + 0xC, ctx->gpr[31]); wr(ctx, f + 8, ctx->gpr[30]);
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    wr(ctx, h, fl & TEXLOAD_FORMAT_MASK); wr(ctx, h + TEXHDR_WIDTH, w); wr(ctx, h + TEXHDR_HEIGHT, ht);
    const bool mip = (fl & TEXLOAD_MIPMAP) != 0;
    const u32 result = (mip && w != ht) ? 4 : 0;
    wr(ctx, h + TEXHDR_FLAGS, 0);
    u32 bits = 0;
    if (mip) bits |= TEXHDR_MIPMAPPED;
    if (fl & TEXLOAD_FLAG_200) bits |= TEXHDR_FLAG_8000;
    if (fl & TEXLOAD_FLAG_800) bits |= TEXHDR_FLAG_40000000;
    wr(ctx, h + TEXHDR_FLAGS, rd(ctx, h + TEXHDR_FLAGS) | bits);
    ctx->gpr[30] = h; ctx->gpr[31] = result;
    wr(ctx, h + TEXHDR_SIZE, guest_call(ctx, NJ_FN_TEX_BUFFER_SIZE, h));
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80389894 NJ_FN_TEX_LOAD_B) (header) -> 0, or 3 if OSAllocFromHeap(NJ_TEX_HEAP, size)
 * fails: the header's memory */
void port_Nj_Tex_AllocImage(CPUState* ctx) {
    const u32 h = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    wr(ctx, f + 0xC, ctx->gpr[31]); wr(ctx, f + 8, ctx->gpr[30]);
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[30] = h; ctx->gpr[31] = 0;
    const u32 mem = guest_call(ctx, PSO3_OSAllocFromHeap, rd(ctx, NJ_TEX_HEAP), rd(ctx, h + TEXHDR_SIZE));
    if (mem) wr(ctx, h + TEXHDR_MEMORY, mem);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = mem ? 0 : 3;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803898EC) (header) -> 0: OSFreeToHeap(NJ_TEX_HEAP, its memory) */
void port_Nj_Tex_FreeImage(CPUState* ctx) {
    const u32 h = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_OSFreeToHeap, rd(ctx, NJ_TEX_HEAP), rd(ctx, h + TEXHDR_MEMORY));
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038925C) (list, n, slot index): entry n's +8 = the slot */
void port_Nj_Tex_Link(CPUState* ctx) {
    const u32 s = rd(ctx, NJ_TEX_SLOTS) + ctx->gpr[5] * NJSLOT_STRIDE, e = rd(ctx, ctx->gpr[3]) + ctx->gpr[4] * TEXENT_STRIDE;
    ctx->gpr[5] = s; ctx->gpr[3] = e;
    wr(ctx, e + TEXENT_TEXTURE, s);
}

/* the slot at index i gains a user (and its image) */
static void slot_use(CPUState* ctx, u32 i) {
    const u32 s = rd(ctx, NJ_TEX_SLOTS) + i * NJSLOT_STRIDE;
    wr(ctx, s + NJSLOT_USERS, rd(ctx, s + NJSLOT_USERS) + 1);
    const u32 img = rd(ctx, s + NJSLOT_IMAGE);
    wr(ctx, img + NJIMG_USERS, rd(ctx, img + NJIMG_USERS) + 1);
}

/* (original: 0x80388FC4) (global index, attribute, format, &slot) -> 1 = an existing image is used,
 * 0 = none (to load), -1 = no slot free. Palette formats (8-10, NJ_FN_IS_PALETTE_FORMAT) also match
 * the attribute (the palette): an image with the index but another attribute gets a new slot that
 * shares it */
void port_Nj_Tex_Share(CPUState* ctx) {
    const u32 id = ctx->gpr[3], attr = ctx->gpr[4], fmt = ctx->gpr[5], pout = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x30);
    save_gprs_tex(ctx, f + 0x30, 27);
    ctx->gpr[27] = id; ctx->gpr[28] = attr; ctx->gpr[30] = fmt; ctx->gpr[31] = pout;
    /* is an image with this global index loaded at all? */
    const s32 any = (s32)guest_call(ctx, NJ_FN_TEX_FIND_SLOT, id);
    ctx->gpr[29] = (u32)any;
    u32 result;
    if (guest_call(ctx, NJ_FN_IS_PALETTE_FORMAT, fmt)) {
        if (any < 0) { wr(ctx, pout, TEX_NONE); result = 0; }
        else {
            const s32 same = (s32)guest_call(ctx, NJ_FN_TEX_FIND_SLOT_ATTR, id, attr);
            if (same >= 0) { wr(ctx, pout, (u32)same); slot_use(ctx, (u32)same); result = 1; }
            else {
                const s32 idx = (s32)guest_call(ctx, NJ_FN_TEX_ALLOC_SLOT, f + 8, 0);
                ctx->gpr[30] = (u32)idx;
                if (idx < 0) result = TEX_NONE;
                else {
                    const u32 s = rd(ctx, f + 8), src = rd(ctx, NJ_TEX_SLOTS) + (u32)any * NJSLOT_STRIDE;
                    wr(ctx, s + NJSLOT_ATTR, attr);
                    wr(ctx, s + NJSLOT_IMAGE, rd(ctx, src + NJSLOT_IMAGE));
                    const u32 img = rd(ctx, s + NJSLOT_IMAGE);
                    wr(ctx, img + NJIMG_USERS, rd(ctx, img + NJIMG_USERS) + 1);
                    wr(ctx, s + NJSLOT_USERS, 1);
                    wr(ctx, s + NJSLOT_SIZE, rd(ctx, rd(ctx, NJ_TEX_SLOTS) + (u32)any * NJSLOT_STRIDE + NJSLOT_SIZE));
                    guest_call(ctx, NJ_FN_TEX_SLOT_SETUP, s);
                    wr(ctx, pout, (u32)idx);
                    result = 1;
                }
            }
        }
    } else {
        wr(ctx, pout, (u32)any);
        if (any < 0) result = 0;
        else { slot_use(ctx, (u32)any); result = 1; }
    }
    restore_gprs_tex(ctx, f + 0x30, 27);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x30);
}

/* (original: 0x80389150) (global index or -1, attribute, info) -> a new slot's index with a new
 * image loaded from info (NJ_FN_TEX_LOAD_INFO), or -1: the image gets the index, the slot the
 * attribute if the format is a palette one (else -1), one user each; NJ_TEX_IMAGES_USED + 1 */
void port_Nj_Tex_NewImage(CPUState* ctx) {
    const u32 id = ctx->gpr[3], attr = ctx->gpr[4], info = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 31, at = 0x1C; r >= 28; r--, at -= 4) wr(ctx, f + at, ctx->gpr[r]);
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[28] = id; ctx->gpr[29] = attr; ctx->gpr[30] = info;
    /* take a free slot and a free image */
    const s32 idx = (s32)guest_call(ctx, NJ_FN_TEX_ALLOC_SLOT, f + 0xC, f + 8);
    ctx->gpr[31] = (u32)idx;
    u32 result = (u32)idx;
    if (idx < 0) result = TEX_NONE;
    else {
        wr(ctx, rd(ctx, f + 0xC) + NJSLOT_IMAGE, rd(ctx, f + 8));
        if (guest_call(ctx, NJ_FN_TEX_LOAD_INFO, rd(ctx, f + 0xC), info) != 1) {
            wr(ctx, rd(ctx, f + 0xC) + NJSLOT_IMAGE, 0);
            result = TEX_NONE;
        } else {
            if (id != TEX_NONE) wr(ctx, rd(ctx, rd(ctx, f + 0xC) + NJSLOT_IMAGE), id);
            const u32 pal = guest_call(ctx, NJ_FN_IS_PALETTE_FORMAT, rd(ctx, info));
            wr(ctx, rd(ctx, f + 0xC) + NJSLOT_ATTR, pal ? attr : TEX_NONE);
            guest_call(ctx, NJ_FN_TEX_SLOT_SETUP, rd(ctx, f + 0xC));
            wr(ctx, rd(ctx, f + 0xC) + NJSLOT_USERS, 1);
            wr(ctx, rd(ctx, rd(ctx, f + 0xC) + NJSLOT_IMAGE) + NJIMG_USERS, 1);
            wr(ctx, NJ_TEX_IMAGES_USED, rd(ctx, NJ_TEX_IMAGES_USED) + 1);
        }
    }
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x80389328 NJ_FN_TEX_SLOT_MAKE) (list, n, global index, attribute, info, &slot) -> 0 a
 * new image (to upload), 1 an existing one, -1 error: Nj_Tex_Share, else Nj_Tex_NewImage; entry n
 * linked to the slot */
void port_Nj_Tex_SlotMake(CPUState* ctx) {
    const u32 list = ctx->gpr[3], n = ctx->gpr[4], id = ctx->gpr[5], attr = ctx->gpr[6], info = ctx->gpr[7], pslot = ctx->gpr[8];
    const u32 f = port_frame_enter(ctx, 0x20);
    save_gprs_tex(ctx, f + 0x20, 26);
    ctx->gpr[26] = list; ctx->gpr[27] = n; ctx->gpr[28] = id; ctx->gpr[29] = attr; ctx->gpr[30] = info; ctx->gpr[31] = pslot;
    const s32 r = (s32)guest_call(ctx, NJ_FN_TEX_SHARE, id, attr, rd(ctx, info), pslot);
    u32 result;
    if (r == 0) {
        const s32 s = (s32)guest_call(ctx, NJ_FN_TEX_NEW_IMAGE, id, attr, info);
        wr(ctx, pslot, (u32)s);
        if (s < 0) result = TEX_NONE;
        else { guest_call(ctx, NJ_FN_TEX_LINK, list, n, (u32)s); result = 0; }
    } else if (r == 1) {
        guest_call(ctx, NJ_FN_TEX_LINK, list, n, rd(ctx, pslot));
        result = 1;
    } else result = r == -1 ? TEX_NONE : 0;
    restore_gprs_tex(ctx, f + 0x20, 26);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x8038927C NJ_FN_TEX_UPLOAD) (slot index, data) -> 1, or -1: error 1 (no image), error 8
 * (Nj_Tex_UpdateImage(image header, data, 0, its size) failed) */
void port_Nj_Tex_Upload(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 img = rd(ctx, rd(ctx, NJ_TEX_SLOTS) + ctx->gpr[3] * NJSLOT_STRIDE + NJSLOT_IMAGE);
    ctx->gpr[6] = img;
    if (!img) { tex_error(ctx, 1); ctx->gpr[3] = TEX_NONE; }
    else if (guest_call(ctx, NJ_FN_TEX_UPDATE_IMAGE, img + NJIMG_HEADER, ctx->gpr[4], 0, rd(ctx, img + NJIMG_HEADER + TEXHDR_SIZE)) != 0) {
        tex_error(ctx, 8); ctx->gpr[3] = TEX_NONE;
    } else ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803892FC NJ_FN_TEX_SLOT_FREE) (slot index) -> NJ_FN_RELEASE_TEX(the slot) */
void port_Nj_Tex_SlotFree(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, NJ_FN_RELEASE_TEX, rd(ctx, NJ_TEX_SLOTS) + ctx->gpr[3] * NJSLOT_STRIDE);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80389578 NJ_FN_RELEASE_TEX) (slot) -> 1, or -1 without an image: one user less on
 * the slot and its image; an image left with none has its memory freed (and the texture list
 * context's +0x14 = -1); then Nj_Tex_ReleaseSlot */
void port_Nj_Tex_Release(CPUState* ctx) {
    const u32 s = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    wr(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = s;
    if (!rd(ctx, s + NJSLOT_IMAGE)) ctx->gpr[3] = TEX_NONE;
    else {
        if ((s32)rd(ctx, s + NJSLOT_USERS) > 0) wr(ctx, s + NJSLOT_USERS, rd(ctx, s + NJSLOT_USERS) - 1);
        const u32 img = rd(ctx, s + NJSLOT_IMAGE);
        if ((s32)rd(ctx, img + NJIMG_USERS) > 0) {
            wr(ctx, img + NJIMG_USERS, rd(ctx, img + NJIMG_USERS) - 1);
            if (rd(ctx, rd(ctx, s + NJSLOT_IMAGE) + NJIMG_USERS) == 0) {
                guest_call(ctx, NJ_FN_TEX_FREE_IMAGE, rd(ctx, s + NJSLOT_IMAGE) + NJIMG_HEADER);
                wr(ctx, rd(ctx, NJ_TEXLIST_PTR) + TEXCTX_FIELD_14, TEX_NONE);
            }
        }
        guest_call(ctx, NJ_FN_TEX_RELEASE_SLOT, s);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80389464) (texture, data, partial) -> 1, or -1 (error 8): the image (texture +0xC)
 * replaced by data - mipmapped with partial set: NJ_FN_TEX_ZERO (does nothing) - then wait for
 * NJ_FN_TEX_BUSY to give 0 */
void port_Nj_Tex_Reload(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 img = rd(ctx, ctx->gpr[3] + NJSLOT_IMAGE);
    ctx->gpr[3] = img;
    const bool part = (rd(ctx, img + NJIMG_HEADER + TEXHDR_FLAGS) & TEXHDR_MIPMAPPED) && ctx->gpr[5];
    if (guest_call(ctx, part ? NJ_FN_TEX_ZERO : NJ_FN_TEX_REPLACE_IMAGE, img + NJIMG_HEADER) != 0) {
        tex_error(ctx, 8); ctx->gpr[3] = TEX_NONE;
    } else {
        while (guest_call(ctx, NJ_FN_TEX_BUSY) != 0) {}
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x803894FC NJ_FN_RELOAD_TEX) (n, data, partial): the status reset, Nj_Tex_Reload of
 * texture n of the current list; on failure the status +0 = n */
void port_Nj_Tex_ReloadNum(CPUState* ctx) {
    const u32 n = ctx->gpr[3], data = ctx->gpr[4], part = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x20);
    for (u32 r = 31, at = 0x1C; r >= 29; r--, at -= 4) wr(ctx, f + at, ctx->gpr[r]);
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[29] = n; ctx->gpr[30] = data; ctx->gpr[31] = part;
    guest_call(ctx, NJ_FN_TEX_RESET_STATUS);
    const u32 tex = rd(ctx, rd(ctx, rd(ctx, rd(ctx, NJ_TEXLIST_PTR) + TEXCTX_LIST)) + n * TEXENT_STRIDE + TEXENT_TEXTURE);
    if ((s32)guest_call(ctx, NJ_FN_TEX_RELOAD, tex, data, part) < 0) {
        ctx->gpr[4] = NJ_TEX_STATUS;
        wr(ctx, NJ_TEX_STATUS, n);
    }
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x80389648) (texture, value): texture +8 = value */
void port_Nj_Tex_SetWord8(CPUState* ctx) { wr(ctx, ctx->gpr[3] + NJSLOT_ATTR, ctx->gpr[4]); }

/* (original: 0x80389650) (n, value): texture n of the current list +8 = value */
void port_Nj_Tex_SetWord8Num(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 tex = rd(ctx, rd(ctx, rd(ctx, rd(ctx, NJ_TEXLIST_PTR) + TEXCTX_LIST)) + ctx->gpr[3] * TEXENT_STRIDE + TEXENT_TEXTURE);
    guest_call(ctx, NJ_FN_TEX_SET_WORD8, tex, ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x80389688) (GVPL palette file, palette {+0 -> data, +4 u16 format, +6, +8, +0xA}) -> 1, or -1
 * if the file is not a GVPL: the status reset, the palette entries (size - 8 bytes from file +0x10)
 * copied, the u16 fields from file +0xA / +0xC / +0xE / +8 */
#define GVR_GVPL_SWAPPED 0x4C505647u
void port_Nj_Tex_LoadPalette(CPUState* ctx) {
    const u32 file = ctx->gpr[3], pal = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    wr(ctx, f + 0x1C, ctx->gpr[31]); wr(ctx, f + 0x18, ctx->gpr[30]);
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[30] = file; ctx->gpr[31] = pal;
    guest_call(ctx, NJ_FN_TEX_RESET_STATUS);
    wr(ctx, f + 8, rd(ctx, file));
    guest_call(ctx, NJ_FN_SWAP_WORD2, f + 8);
    if (rd(ctx, f + 8) != GVR_GVPL_SWAPPED) ctx->gpr[3] = TEX_NONE;
    else {
        wr(ctx, f + 8, rd(ctx, file + 4));
        guest_call(ctx, NJ_FN_SWAP_WORD2, f + 8);
        guest_call(ctx, PSO3_Nj_MemCopy, rd(ctx, pal), file + GVPL_ENTRIES, rd(ctx, f + 8) - 8);
        mem_write16(ctx, pal + 6, mem_read16(ctx, file + GVPL_FIELD_A));
        mem_write16(ctx, pal + 8, mem_read16(ctx, file + GVPL_FIELD_C));
        mem_write16(ctx, pal + 0xA, mem_read16(ctx, file + GVPL_FIELD_E));
        ctx->gpr[0] = mem_read16(ctx, file + GVPL_FORMAT);
        mem_write16(ctx, pal + 4, ctx->gpr[0]);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* (original: 0x8038973C) (tlut name, format, entries, data): GXInitTlutObj(local, data, format,
 * entries & 0xFFFF), GXLoadTlut(local, name) */
void port_Nj_Tex_LoadTlut(CPUState* ctx) {
    const u32 name = ctx->gpr[3], fmt = ctx->gpr[4], n = ctx->gpr[5], data = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x20);
    wr(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = name;
    guest_call(ctx, PSO3_GXInitTlutObj, f + 8, data, fmt, n & 0xFFFF);
    guest_call(ctx, PSO3_GXLoadTlut, f + 8, name);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* ---- the texture loaders by kind, the chunk stream's leaves and the system heap wrappers
 * (unnamed in Ghidra, names FLAGGED: inferred) ---- */

/* the stw saves of r(lo)..r31, r31 at `at` and down */
static void save_gprs(CPUState* ctx, u32 at, u32 lo) { for (u32 r = 31; r >= lo; r--, at -= 4) wr(ctx, at, ctx->gpr[r]); }
static void restore_gprs(CPUState* ctx, const u32* s, u32 lo) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }
static void keep_gprs(CPUState* ctx, u32* s, u32 lo) { for (u32 r = lo; r <= 31; r++) s[r - lo] = ctx->gpr[r]; }

/* (original: 0x8038BE38) (list, n) - texture n loaded by the kind in its entry's attribute word (+4,
 * bits 0x5C000000) through NJ_TEX_LOADERS: 0 = its .GVR file from the disc (GVR_LoadFile),
 * 0x40000000 = a GVR file in memory, 0x04000000 = an empty image, 0x08000000 or anything else =
 * a slot only */
void port_Nj_Tex_LoadByKind(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* the loader kind: index into the NJ_TEX_LOADERS table */
    const u32 bits = rd(ctx, rd(ctx, ctx->gpr[3]) + ctx->gpr[4] * TEXENT_STRIDE + TEXENT_FLAGS) & TEXENT_KIND_MASK;
    const u32 kind = bits == 0 ? 0 : bits == TEXENT_KIND_MEMORY ? 1 : bits == TEXENT_KIND_EMPTY ? 3 : 2;
    ctx->gpr[0] = kind << 2;
    ctx->gpr[5] = NJ_TEX_LOADERS;
    ctx->gpr[12] = rd(ctx, NJ_TEX_LOADERS + (kind << 2));
    guest_call(ctx, ctx->gpr[12], ctx->gpr[3], ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038C078) (list, n) - kind 1: the GVR file is in memory - entry +0 points to it, or
 * to a pointer to it; with no GVR header at either, the pointed-to block describes the image itself
 * (+0 the data, +4 the format word, +0x10 / +0x14 width / height). A slot is made (the resolved
 * global index, if any, replaces the file's) and the image uploaded and waited for. Returns 1, -1
 * (the upload failed: the slot freed), or Nj_Tex_Resolve's / the slot make's non-zero result. */
void port_Nj_Tex_LoadMemory(CPUState* ctx) {
    const u32 list = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[4];
    save_gprs(ctx, f + 0x2C, 28); keep_gprs(ctx, s, 28);
    ctx->gpr[30] = list; ctx->gpr[31] = n;
    guest_call(ctx, NJ_FN_TEX_RESET_STATUS);
    guest_call(ctx, NJ_FN_TEX_RESOLVE, list, n, f + 0x10, f + 0xC);
    if (ctx->gpr[3]) goto out;                                          /* r3 as it is */
    const u32 at = n * TEXENT_STRIDE;
    ctx->gpr[29] = at;
    u32 body = guest_call(ctx, NJ_FN_GVR_PARSE_HEADER, f + 0x18, f + 0x14, rd(ctx, rd(ctx, list) + at));
    ctx->gpr[28] = body;
    if (!body) {
        body = guest_call(ctx, NJ_FN_GVR_PARSE_HEADER, f + 0x18, f + 0x14, rd(ctx, rd(ctx, rd(ctx, list) + at)));
        ctx->gpr[28] = body;
        if (!body) {
            const u32 d = rd(ctx, rd(ctx, list) + at);
            mem_write16(ctx, f + 0x1C, (u16)rd(ctx, d + DESC_WIDTH));
            mem_write16(ctx, f + 0x1E, (u16)rd(ctx, d + DESC_HEIGHT));
            wr(ctx, f + 0x18, rd(ctx, d + DESC_FORMAT));
            body = rd(ctx, d);
            ctx->gpr[28] = body;
        }
    }
    const u32 index = rd(ctx, f + 0x10);
    if (index != TEX_NONE) wr(ctx, f + 0x14, index);
    guest_call(ctx, NJ_FN_TEX_SLOT_MAKE, list, n, rd(ctx, f + 0x14), rd(ctx, f + 0xC), f + 0x18, f + 8);
    if (ctx->gpr[3]) goto out;                                          /* r3 as it is */
    guest_call(ctx, NJ_FN_TEX_UPLOAD, rd(ctx, f + 8), body);
    if ((s32)ctx->gpr[3] < 0) {
        guest_call(ctx, NJ_FN_TEX_SLOT_FREE, rd(ctx, f + 8));
        ctx->gpr[3] = TEX_NONE;
        goto out;
    }
    do guest_call(ctx, NJ_FN_TEX_UPLOAD_WAIT); while (ctx->gpr[3] != 1);
    ctx->gpr[3] = 1;
out:
    restore_gprs(ctx, s, 28);
    port_frame_leave(ctx, 0x30);
}

/* (original: 0x8038C1C4) (list, n) - kind 2: a slot only, for the image entry +0 describes (+4 the
 * format word, +0x10 / +0x14 width / height); the global index = entry +8, or the resolved one.
 * Returns 1, -1, or Nj_Tex_Resolve's non-zero result. */
void port_Nj_Tex_LoadSlotOnly(CPUState* ctx) {
    const u32 list = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[2];
    save_gprs(ctx, f + 0x2C, 30); keep_gprs(ctx, s, 30);
    ctx->gpr[30] = list; ctx->gpr[31] = n;
    guest_call(ctx, NJ_FN_TEX_RESET_STATUS);
    guest_call(ctx, NJ_FN_TEX_RESOLVE, list, n, f + 0x10, f + 0xC);
    if (ctx->gpr[3]) goto out;                                          /* r3 as it is */
    const u32 e = rd(ctx, list) + n * TEXENT_STRIDE, d = rd(ctx, e);
    mem_write16(ctx, f + 0x18, (u16)rd(ctx, d + DESC_WIDTH));
    mem_write16(ctx, f + 0x1A, (u16)rd(ctx, d + DESC_HEIGHT));
    wr(ctx, f + 0x14, rd(ctx, d + DESC_FORMAT));
    u32 id = rd(ctx, e + TEXENT_TEXTURE);
    const u32 index = rd(ctx, f + 0x10);
    if (index != TEX_NONE) id = index;
    guest_call(ctx, NJ_FN_TEX_SLOT_MAKE, list, n, id, rd(ctx, f + 0xC), f + 0x14, f + 8);
    ctx->gpr[3] = (s32)ctx->gpr[3] < 0 ? TEX_NONE : 1;
out:
    restore_gprs(ctx, s, 30);
    port_frame_leave(ctx, 0x30);
}

/* (original: 0x8038C290) (list, n) - kind 3: an empty image - shared with a loaded one of the same
 * global index and attribute if there is one (Nj_Tex_Share: -1 = error), else a free slot and image
 * taken, the image given the index (unless -1), NJ_TEX_IMAGES_USED counted and the slot linked to
 * the entry. Returns 1, -1, or Nj_Tex_Resolve's non-zero result. */
void port_Nj_Tex_LoadEmpty(CPUState* ctx) {
    const u32 list = ctx->gpr[3], n = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[3];
    save_gprs(ctx, f + 0x2C, 29); keep_gprs(ctx, s, 29);
    ctx->gpr[29] = list; ctx->gpr[30] = n;
    guest_call(ctx, NJ_FN_TEX_RESET_STATUS);
    guest_call(ctx, NJ_FN_TEX_RESOLVE, list, n, f + 0x18, f + 0x14);
    if (ctx->gpr[3]) goto out;                                          /* r3 as it is */
    u32 id = rd(ctx, rd(ctx, list) + n * 0xC + 8);
    const u32 index = rd(ctx, f + 0x18);
    if (index != TEX_NONE) id = index;
    ctx->gpr[31] = id;
    const s32 shared = (s32)guest_call(ctx, NJ_FN_TEX_SHARE, id, rd(ctx, f + 0x14), 0, f + 0x10);
    if (shared) { ctx->gpr[3] = shared == -1 ? TEX_NONE : 1; goto out; }
    const s32 slot_index = (s32)guest_call(ctx, NJ_FN_TEX_ALLOC_SLOT, f + 0xC, f + 8);
    wr(ctx, f + 0x10, (u32)slot_index);
    if (slot_index < 0) { ctx->gpr[3] = TEX_NONE; goto out; }
    wr(ctx, rd(ctx, f + 0xC) + NJSLOT_IMAGE, rd(ctx, f + 8));
    if (id != TEX_NONE) wr(ctx, rd(ctx, rd(ctx, f + 0xC) + NJSLOT_IMAGE), id);
    wr(ctx, NJ_TEX_IMAGES_USED, rd(ctx, NJ_TEX_IMAGES_USED) + 1);
    guest_call(ctx, NJ_FN_TEX_LINK, list, n, rd(ctx, f + 0x10));
    ctx->gpr[3] = 1;
out:
    restore_gprs(ctx, s, 29);
    port_frame_leave(ctx, 0x30);
}

/* (original: 0x8038C3AC) (list) - every texture of the list loaded by its kind (Nj_Tex_LoadByKind);
 * an empty list is error 1; a failure records its index in NJ_TEX_STATUS +0. Returns 1 or -1. */
void port_Nj_Tex_LoadList(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    save_gprs(ctx, f + 0xC, 30); keep_gprs(ctx, s, 30);
    ctx->gpr[30] = list;
    if (!rd(ctx, list + TEXLIST_COUNT)) { tex_error(ctx, 1); ctx->gpr[3] = TEX_NONE; goto out; }
    for (u32 i = 0; i < rd(ctx, list + TEXLIST_COUNT); i++) {
        ctx->gpr[31] = i;
        if ((s32)guest_call(ctx, NJ_FN_TEX_LOAD_BY_KIND, list, i) < 0) {
            ctx->gpr[3] = NJ_TEX_STATUS;
            wr(ctx, NJ_TEX_STATUS, i);
            ctx->gpr[3] = TEX_NONE;
            goto out;
        }
    }
    ctx->gpr[3] = 1;
out:
    restore_gprs(ctx, s, 30);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038CA54) (w) -> w byte-swapped */
void port_Nj_SwapValue(CPUState* ctx) {
    const u32 w = ctx->gpr[3];
    ctx->gpr[6] = w >> 24; ctx->gpr[5] = (w >> 8) & 0xFF00u; ctx->gpr[4] = (w & 0xFFu) << 24;
    ctx->gpr[0] = ctx->gpr[4] | ((w & 0xFF00u) << 8) | ctx->gpr[5];
    ctx->gpr[3] = ctx->gpr[6] | ctx->gpr[0];
}

/* the chunk stream (NJ_CHUNK_BASE / NJ_CHUNK_CURSOR): (original: 0x8038C47C) (p) - both set to p */
void port_Nj_Chunk_Begin(CPUState* ctx) { wr(ctx, NJ_CHUNK_BASE, ctx->gpr[3]); wr(ctx, NJ_CHUNK_CURSOR, ctx->gpr[3]); }

/* (original: 0x8038C488) (n) -> the position, then moved on n bytes */
void port_Nj_Chunk_Take(CPUState* ctx) {
    ctx->gpr[4] = rd(ctx, NJ_CHUNK_CURSOR);
    ctx->gpr[0] = ctx->gpr[4] + ctx->gpr[3];
    wr(ctx, NJ_CHUNK_CURSOR, ctx->gpr[0]);
    ctx->gpr[3] = ctx->gpr[4];
}

/* (original: 0x8038C49C) (offset, from) - from 1: the position moved by offset; 0: the position =
 * the base + offset; anything else: nothing */
void port_Nj_Chunk_Seek(CPUState* ctx) {
    const s32 from = (s32)ctx->gpr[4];
    if (from == 1) ctx->gpr[0] = rd(ctx, NJ_CHUNK_CURSOR) + ctx->gpr[3];
    else if (from == 0) ctx->gpr[0] = rd(ctx, NJ_CHUNK_BASE) + ctx->gpr[3];
    else return;
    wr(ctx, NJ_CHUNK_CURSOR, ctx->gpr[0]);
}

/* (originals: 0x8038C4D4, 0x8038C4F0) (dst, src) - 2 / 4 bytes copied */
static void copy_bytes(CPUState* ctx, u32 n) {
    for (u32 k = 0; k < n; k++) {
        ctx->gpr[0] = (u32)(s32)(int8_t)mem_read8(ctx, ctx->gpr[4] + k);
        mem_write8(ctx, ctx->gpr[3] + k, (u8)ctx->gpr[0]);
    }
}
void port_Nj_Copy2(CPUState* ctx) { copy_bytes(ctx, 2); }
void port_Nj_Copy4(CPUState* ctx) { copy_bytes(ctx, 4); }

/* (original: 0x8038C658) (GVM header flags) -> the size of an entry record: 2 (the global index),
 * 30 with a name (flag 1), +2 per flag 2 / 4, +4 with flag 8 */
void port_Nj_Gvm_RecordSize(CPUState* ctx) {
    const u32 flags = ctx->gpr[3] & 0xFFFF;
    u32 size = (flags & 1) ? 0x1E : 2;
    if (flags & 2) size += 2;
    if (flags & 4) size += 2;
    if (flags & 8) size += 4;
    ctx->gpr[0] = flags & 8;
    ctx->gpr[3] = ctx->gpr[4] = size;
}

/* (original: 0x8038C6A8) () - the chunk stream moved to the next GVRT chunk: each chunk tag
 * (byte-swapped) other than GVRT is skipped by its size word - COMM, GVPL, MDLN, CONV, PVMI, IMGC
 * and unknown tags alike; at a GVRT tag the position goes back onto it */
#define GVRT_TAG 0x54525647u
void port_Nj_Chunk_ToGvrt(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x20);
    wr(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = 0x4D4D4F43u;                                         /* "COMM" byte-swapped */
    do {
        wr(ctx, f + 0xC, rd(ctx, guest_call(ctx, NJ_FN_CHUNK_TAKE, 4)));
        guest_call(ctx, NJ_FN_SWAP_WORD3, f + 0xC);
        if (rd(ctx, f + 0xC) == GVRT_TAG) guest_call(ctx, NJ_FN_CHUNK_SEEK, (u32)-4, 1);
        else {
            wr(ctx, f + 8, rd(ctx, guest_call(ctx, NJ_FN_CHUNK_TAKE, 4)));
            guest_call(ctx, NJ_FN_SWAP_WORD3, f + 8);
            guest_call(ctx, NJ_FN_CHUNK_SEEK, rd(ctx, f + 8), 1);
        }
        ctx->gpr[3] = rd(ctx, f + 0xC);
        ctx->gpr[0] = ctx->gpr[3] - 0x54520000u;
    } while (ctx->gpr[3] != GVRT_TAG);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* memcpy / memset wrappers: (originals: 0x8038CEF4, 0x8038CF18) (dst, src, n) - n halfwords / words;
 * (0x8038CF3C) (p, byte, n) */
void port_Nj_MemCopy16(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_memcpy, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5] << 1);
    port_frame_leave(ctx, 0x10);
}
void port_Nj_MemCopy32(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_memcpy, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5] << 2);
    port_frame_leave(ctx, 0x10);
}
void port_Nj_MemSet(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_memset, ctx->gpr[3], ctx->gpr[4] & 0xFF, ctx->gpr[5]);
    port_frame_leave(ctx, 0x10);
}

/* the system heap: (original: 0x8038CF60) (start, size) - NJ_SYS_HEAP_HANDLE = the OS heap made on
 * [start, start + size) (0x803188C4, Ghidra's OSDestroyHeap - FLAGGED: likely OSCreateHeap), and
 * the interface NJ_SYS_HEAP = NJ_SYS_HEAP_FUNCS {alloc, free, calloc} */
void port_SysHeap_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    wr(ctx, NJ_SYS_HEAP_HANDLE, guest_call(ctx, PSO3_OSDestroyHeap, ctx->gpr[3], ctx->gpr[3] + ctx->gpr[4]));
    ctx->gpr[3] = NJ_SYS_HEAP_FUNCS & 0xFFFF0000u;
    ctx->gpr[0] = NJ_SYS_HEAP_FUNCS;
    wr(ctx, NJ_SYS_HEAP, NJ_SYS_HEAP_FUNCS);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038CFC0) (count, size) - through the interface's calloc (+8; r5 = the interface) */
void port_SysHeap_Calloc(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[5] = rd(ctx, NJ_SYS_HEAP);
    ctx->gpr[12] = rd(ctx, ctx->gpr[5] + 8);
    guest_call(ctx, ctx->gpr[12], ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038D018) (&a, &b): *a = OSCheckHeap(the heap), *b = 0 */
void port_SysHeap_Check(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    save_gprs(ctx, f + 0xC, 30); keep_gprs(ctx, s, 30);
    ctx->gpr[30] = a; ctx->gpr[31] = b;
    wr(ctx, a, guest_call(ctx, PSO3_OSCheckHeap, rd(ctx, NJ_SYS_HEAP_HANDLE)));
    ctx->gpr[0] = 0;
    wr(ctx, b, 0);
    restore_gprs(ctx, s, 30);
    port_frame_leave(ctx, 0x10);
}

/* the interface's functions: (original: 0x8038D060) (size) -> OSAllocFromHeap; (0x8038D088) (p)
 * OSFreeToHeap; (0x8038D0B0) (count, size) -> the block cleared (Nj_MemSet - also when the
 * allocation failed, as the original) */
void port_SysHeap_OsAlloc(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_OSAllocFromHeap, rd(ctx, NJ_SYS_HEAP_HANDLE), ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}
void port_SysHeap_OsFree(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_OSFreeToHeap, rd(ctx, NJ_SYS_HEAP_HANDLE), ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}
void port_SysHeap_OsCalloc(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    save_gprs(ctx, f + 0xC, 30); keep_gprs(ctx, s, 30);
    const u32 size = ctx->gpr[3] * ctx->gpr[4];
    ctx->gpr[0] = ctx->gpr[3];
    ctx->gpr[31] = size;
    const u32 p = guest_call(ctx, PSO3_OSAllocFromHeap, rd(ctx, NJ_SYS_HEAP_HANDLE), size);
    ctx->gpr[30] = p;
    guest_call(ctx, NJ_FN_MEMSET, p, 0, size);
    ctx->gpr[3] = p;
    restore_gprs(ctx, s, 30);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8038D104) (old, size) -> a new block of size bytes with old's first size bytes, old freed */
void port_SysHeap_Realloc(CPUState* ctx) {
    const u32 old = ctx->gpr[3], size = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x20);
    u32 s[3];
    save_gprs(ctx, f + 0x1C, 29); keep_gprs(ctx, s, 29);
    ctx->gpr[29] = old; ctx->gpr[30] = size;
    const u32 p = guest_call(ctx, PSO3_OSAllocFromHeap, rd(ctx, NJ_SYS_HEAP_HANDLE), size);
    ctx->gpr[31] = p;
    guest_call(ctx, PSO3_Nj_MemCopy, p, old, size);
    guest_call(ctx, PSO3_OSFreeToHeap, rd(ctx, NJ_SYS_HEAP_HANDLE), old);
    ctx->gpr[3] = p;
    restore_gprs(ctx, s, 29);
    port_frame_leave(ctx, 0x20);
}
