/* misc.c - render: 14 port(s), split out of hand_drwa.c, hand_drwc.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FMR(d, s)        (ctx->fpr[d] = ctx->fpr[s])

#define R_FMULS(d, a, b)   set_both(ctx, d, (f64)fm(ctx->fpr[a], ctx->fpr[b]))

#define R_FADDS(d, a, b)   set_both(ctx, d, (f64)fa(ctx->fpr[a], ctx->fpr[b]))

#define R_FSUBS(d, a, b)   set_both(ctx, d, (f64)fs(ctx->fpr[a], ctx->fpr[b]))

#define R_FDIVS(d, a, b)   set_both(ctx, d, (f64)fd(ctx->fpr[a], ctx->fpr[b]))

#define R_FMADDS(d, a, c, b) set_both(ctx, d, fmadds_x(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b]))

static const u32 K_Object_ProcessFlag  = PSO3_Object_ProcessFlag;

static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Render_CullOff      = PSO3_Render_CullOff_8009EBBC;

static const u32 K_Nj_SetTexList       = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_Fog_Enable          = PSO3_Fog_Enable_800FB95C;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Nj_DrawStrip        = 0x8038DD8Cu;

static const u32 K_Fog_ApplyGlobalEnable = PSO3_Fog_ApplyGlobalEnable;

   /* (0, ptr to 3 angles / floats) */
static const u32 K_BinModel_GetEntry   = PSO3_BinModel_GetEntry_8001B6B0;

static const u32 K_BinModel_GetEntryAux0C = PSO3_BinModel_GetEntryAux0C_8001B69C;

static const u32 K_Nj_EnvMapBegin2     = 0x80393D60u;

static const u32 K_Nj_EnvMapEnd2       = 0x80393D68u;

static const u32 K_Render_CullBackOn   = PSO3_Render_CullBackOn_8009EC04;

static const u32 K_Gfx_SetCullFront    = PSO3_Gfx_SetCullFront;

static const u32 K_Global5CF4_ActiveAndModeNot2or4 = PSO3_Global5CF4_ActiveAndModeNot2or4;

static const u32 K_Nj_Printf           = PSO3_Nj_Printf;

/* ---- skipped functions ----
 * 0x8002ABD0 PSO3_MemCardError_ShowBlocking (152 ins): a blocking per-frame loop (Pad_Update, ObjList_Draw,
 *            Disc_PollError, Frame_End until a frame count / disc error) - not portable as a one-shot.
 * Items worth a second look when proving: 0x80018288 (TAdDrawLineTask_Ctor: bias doubles assumed to be
 * 2^52+2^31 only through ints in -255..255), 0x80018618 / 0x80018A6C (end-text: per-glyph tables), 0x8003C8B4
 * (lightning bolt: reads f24/f25 left over from the caller when the point count is 0), 0x800334F8, 0x80032C04.
 * The brief's frame replay (generated/ports_frames.inc) is needed for every port that calls port_frame_enter here. */

static const u32 K_Fog_Disable = PSO3_Fog_Disable_800FB938;

static const u32 K_Global_Get58bc = PSO3_Global_Get58bc;

static const u32 K_Nj_RotateY = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_Scale = PSO3_Nj_Scale_803871E0;

static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Nj_TranslateV = PSO3_Nj_TranslateV_80387300;

static const u32 K_Stub_Nop_DS = PSO3_Stub_Nop_DS;

static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;

static const u32 K_TObjPlayer_IsFlag30_2000000 = PSO3_TObjPlayer_IsFlag30_2000000;

static const u32 K_TObject_IsAliveChain = PSO3_TObject_IsAliveChain_8013453C;

static const u32 K_TParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

static const u32 K_TPlyOnCountOver_Marker_GetColorIndex = PSO3_TPlyOnCountOver_Marker_GetColorIndex;

/* mine-display state (+0xA4): 0 = waiting for the owner to come near, 2 = following the owner's target */
enum { MINEDISP_STATE = 0xA4, MINEDISP_OWNER = 0x10, MINEDISP_SLOT = 0xA8, MINETRAP_SLOT = 0xAC };

/* vtables of the two display classes */
enum { VT_TOMINETRAPDISP = VTABLE_TOMineTrapDisp, VT_TOMINEDISP = VTABLE_TOMineDisp };

/* The chip objects draw `count` (+0x54) chips from the array at +0x70 (0x38 bytes each: position at
 * +0, rotation ints at +0x18..+0x20, alpha float at +0x30), model +0x64, uniform scale +0x60.
 * Flag +0x6C bit 4 = fade (per-chip constant-material colour from a 4-word table, alpha from +0x30
 * of the chip), bit 8 = environment-mapped. */
enum { CHIP_FLAGS = 0x6C, CHIP_COUNT = 0x54, CHIP_ARRAY = 0x70, CHIP_STRIDE = 0x38 };

/* the packet-handler table: 8-byte entries {u16 command, u16 scene mask, u32 handler}, ends at command 0;
 * the scene mask byte for the current scene is read from 0x80452008 + Scene_GetCurrentSub() */
enum { NET_CMD_TABLE = 0x8045202C, NET_SCENE_MASKS = G_NET_SCENE_MASKS };

/* ---- the quad-sprite classes: Base is the shared list owner; Col / Normal / Scl differ only in how the
 * sprites are projected and when they are drawn (see quad_sprite_render) ---- */
enum { QS_VT_COL = VTABLE_TQuadSpriteCol, QS_VT_NORMAL = VTABLE_TQuadSpriteNormal, QS_VT_SCL = VTABLE_TQuadSpriteScl,
       QS_VT_SCLCOL = VTABLE_TQuadSpriteSclCol, QS_VT_SCLCOLROT = VTABLE_TQuadSpriteSclColRot };

enum { QS_COL = 0, QS_NORMAL = 1, QS_SCL = 2 };

/* shared by the two scene model walkers: one node's start (fog / flag bits) and end */
enum { SCN_FOG = 1, SCN_FLAG2 = 2, SCN_SHADOW = 0x10 };

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* open a 0x10 frame saving r31 at +0xC; r31 = v while the callees run */
static u32 frame31(CPUState* ctx, u32 v) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    return s31;
}

static void leave31(CPUState* ctx, u32 s31) { ctx->gpr[31] = s31; port_frame_leave(ctx, 0x10); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

static f32 fm(f64 a, f64 b) { return (f32)(a * b); }

static f32 fa(f64 a, f64 b) { return (f32)(a + b); }

/* ---- the equipped item's model draw, the 2D animation timeline ---- */

static f32 fd(f64 a, f64 b) { return (f32)(a / b); }

/* ---- the animation-element tracks and transform, element lookups, the colour lerp ---- */

/* fmadds through the recompiler's own fused multiply-add (single rounding, as the original) */
static f64 fmadds_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

/* ---- the projected-shadow setup ---- */

static f64 lfd_at(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } m = { ((u64)rd(ctx, a) << 32) | rd(ctx, a + 4) };
    return m.d;
}

/* ---- sprite clipping, light colours, the SJIS glyph map, layout number / sprite callbacks ---- */

/* fnmsubs through the recompiler's fused multiply-add: -(a x c - b), single rounding */
static f64 fnmsubs_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, true, true, &r)) r = (f64)(f32)-(a * c - b);
    return r;
}

/* ---- the first particle element's step ---- */

/* fctiwz fpr[r] in place (ps0 only), the double stored at `at`; the low word */
static u32 fctiwz_to(CPUState* ctx, u32 r, u32 at) {
    u64 v = 0;
    if (!ppc_fctiw(ctx, ctx->fpr[r], true, &v)) port_branch("fctiwz_to: float conversion refused");
    mem_write32(ctx, at, (u32)(v >> 32)); mem_write32(ctx, at + 4, (u32)v);
    return (u32)v;
}

/* ---- the card frame renderer (target selector) update ---- */

/* the battle client / player object: vtable pointer at +8, slot 0x48 = pad test(obj, mask, 0, 0); an Ae object / clip
 * player (vtable at +0): slot 0xC = update, slot 8 = delete(obj, 1); TCAeFrm layout (Ae object) */
enum { CL_VTABLE = 0x8, VT_PAD_TEST = 0x48, AEVT_UPDATE = 0xC, AEVT_DELETE = 0x8, CAEFRM_LAYOUT = 0x90 };

/* the anim-script float pair (a UV scroller): u / v accumulators, their steps, the mesh whose UVs are shifted;
 * the frame u16 at +2; an item's handle pointer (list A / B) and pair pointer; the handle: tick s16, frame u16,
 * countdown s32 */
enum { UVPAIR_FRAME = 2, UVPAIR_U = 4, UVPAIR_V = 8, UVPAIR_STEP_U = 0xC, UVPAIR_STEP_V = 0x10, UVPAIR_MESH = 0x14,
       ANIMITEM_A_HANDLE = 8, ANIMITEM_B_HANDLE = 0x18, ANIMITEM_A_PAIR = 4, ANIMITEM_B_PAIR = 0x14,
       UVHANDLE_FRAME = 4, UVHANDLE_TICK = 6, UVHANDLE_COUNTDOWN = 8 };

/* virtual +0x48 of the player: is the button `bit` pressed (args bit, 0, 1) */
static u32 cfr_button(CPUState* ctx, u32 pl, u32 bit) {
    ctx->gpr[12] = rd(ctx, rd(ctx, pl + CL_VTABLE) + VT_PAD_TEST);
    return guest_call(ctx, ctx->gpr[12], pl, bit, 0, 1);
}

/* a one-shot clip `clip` from battle resource 0xC (BattleRes_GetLazy) into the slot at `slot`, unless
 * the slot at `guard` is already taken (TAeAnimClipPlayer_Ctor2 on a 0x88-byte SysAlloc) */
static void cfr_clip(CPUState* ctx, u32 guard, u32 slot, u32 clip) {
    const u32 res = guest_call(ctx, PSO3_BattleRes_GetLazy, 0xC, 1);
    ctx->gpr[26] = res;
    if (res == 0 || rd(ctx, guard) != 0) return;
    u32 m = guest_call(ctx, PSO3_SysAlloc, 0x88);
    if (m) m = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2, m, res, clip, 0, 1);
    mem_write32(ctx, slot, m);
}

/* a clip player in `slot` updated (virtual +0xC) at speed r2-0x2C50 (Ae_SetF20); `done`: once it
 * finished (Ae_Get4 bit 0x100) it is deleted (virtual +8, 1) and the slot cleared */
static void cfr_tick(CPUState* ctx, u32 slot, int done) {
    u32 o = rd(ctx, slot);
    if (o == 0) return;
    ctx->gpr[12] = rd(ctx, rd(ctx, o) + AEVT_UPDATE);
    guest_call(ctx, ctx->gpr[12], o);
    R_LFS(1, GUEST_R2 - 0x2C50);
    guest_call(ctx, PSO3_Ae_SetF20, rd(ctx, slot));
    if (!done) return;
    o = rd(ctx, slot);
    if (o == 0 || !(guest_call(ctx, PSO3_Ae_Get4, o) & 0x100)) return;
    o = rd(ctx, slot);
    if (o) { ctx->gpr[12] = rd(ctx, rd(ctx, o) + AEVT_DELETE); guest_call(ctx, ctx->gpr[12], o, 1); }
    mem_write32(ctx, slot, 0);
}

/* is the layout's animation (+0x90) at its end (Ae_Get4 bit 0x100) */
static int cfr_anim_done(CPUState* ctx, u32 r) {
    return rd(ctx, r + CAEFRM_LAYOUT) != 0 && (guest_call(ctx, PSO3_Ae_Get4, rd(ctx, r + CAEFRM_LAYOUT)) & 0x100);
}

/* ---- the card range overlay ---- */

/* a range-grid glyph (TCardModTex_DrawCardSprite, sheet 0xE, glyph `g`, scale r2-0x425C) at `pos`
 * with the stack arguments (size pointer `sz`, 1, 0) */
static void ro_glyph(CPUState* ctx, u32 f, u32 pos, u32 rgba, u32 g, u32 w, u32 h, u32 sz) {
    mem_write32(ctx, f + 8, sz); mem_write32(ctx, f + 0xC, 1); mem_write32(ctx, f + 0x10, 0);
    R_LFS(1, GUEST_R2 - 0x425C); R_FMR(2, 1);
    guest_call(ctx, PSO3_TCardModTex_DrawCardSprite, pos, rgba, 0xE, g, 1, 1, w, h);
}

/* ---- the anim scripts' UV float pair (animation-script manager) ---- */

/* the EVAL_AND_CALL_PAIR float pair (at `pair`: floats +4 / +8 grown by +0xC / +0x10, the mesh
 * pointer at +0x14): if EITHER grown value reaches the pool r2-0x6654 epsilon the pair's mesh UVs
 * are shifted by the (fctiwz) whole parts and both accumulators keep their fraction afterwards.
 * LIST 1 takes |value| >= eps (fabsf 0x80013FE8); LIST 2 (raw) compares the raw value >= eps - list
 * 2's original has NO fabsf call (fcmpo directly), only cror cr0eq, cr0gt, cr0eq turning it into
 * ">=". Register- and scratch-exact: f0 / f1 / f2 end as the original leaves them (list 2 keeps eps
 * in f1 and the value in f2; the fraction is fsubs(f, fsubs(0x4330 magic double - 0x803F03F8))),
 * and the fctiwz / magic-double words land in the CALLER'S 0x50 frame `f` at the original's r1
 * offsets (list 1: 8 / 0x10 for the mesh call, magic at 8 and 0x20, ints at 0x10 / 0x18; list 2:
 * 0x20 / 0x18, magic at 0x18 and 8, ints at 0x20 / 0x10). */
static void as_fctiwz(CPUState* ctx, u32 d, u32 s) {
    u64 v = 0;
    if (ppc_fctiw(ctx, ctx->fpr[s], true, &v)) { union { u64 u; f64 f; } x = { v }; ctx->fpr[d] = x.f; }
}
static void as_stfd(CPUState* ctx, u32 s, u32 a) {
    union { f64 f; u64 u; } x = { ctx->fpr[s] };
    mem_write32(ctx, a, (u32)(x.u >> 32)); mem_write32(ctx, a + 4, (u32)x.u);
}
static void as_lfd(CPUState* ctx, u32 d, u32 a) {           /* lfd: ps0 only */
    union { u64 u; f64 f; } x = { ((u64)mem_read32(ctx, a) << 32) | mem_read32(ctx, a + 4) };
    ctx->fpr[d] = x.f;
}
static void as_fsubs(CPUState* ctx, u32 d, u32 a, u32 b) { set_both(ctx, d, (f64)(f32)(ctx->fpr[a] - ctx->fpr[b])); }

static void as_pair_tick(CPUState* ctx, u32 f, u32 pair, int raw) {
    u32 ma, mb, h1, h2, s1, s2;
    if (!raw) {
        R_LFS(1, pair + UVPAIR_U); R_LFS(0, pair + UVPAIR_STEP_U); R_FADDS(0, 1, 0); R_STFS(0, pair + UVPAIR_U);
        R_LFS(1, pair + UVPAIR_V); R_LFS(0, pair + UVPAIR_STEP_V); R_FADDS(0, 1, 0); R_STFS(0, pair + UVPAIR_V);
        R_LFS(1, pair + UVPAIR_U);
        guest_call(ctx, PSO3_fabsf);
        R_LFS(0, GUEST_R2 - 0x6654);
        if (!(ctx->fpr[1] >= ctx->fpr[0])) {
            R_LFS(1, pair + UVPAIR_V);
            guest_call(ctx, PSO3_fabsf);
            R_LFS(0, GUEST_R2 - 0x6654);
            if (!(ctx->fpr[1] >= ctx->fpr[0])) return;
        }
        ma = 8; mb = 0x10; h1 = 8; h2 = 0x20; s1 = 0x10; s2 = 0x18;
    } else {
        R_LFS(1, GUEST_R2 - 0x6654);
        R_LFS(2, pair + UVPAIR_U); R_LFS(0, pair + UVPAIR_STEP_U); R_FADDS(0, 2, 0); R_STFS(0, pair + UVPAIR_U);
        R_LFS(2, pair + UVPAIR_V); R_LFS(0, pair + UVPAIR_STEP_V); R_FADDS(0, 2, 0); R_STFS(0, pair + UVPAIR_V);
        R_LFS(2, pair + UVPAIR_U);
        if (!(ctx->fpr[2] >= ctx->fpr[1])) {
            R_LFS(0, pair + UVPAIR_V);
            if (!(ctx->fpr[0] >= ctx->fpr[1])) return;
        }
        ma = 0x20; mb = 0x18; h1 = 0x18; h2 = 8; s1 = 0x20; s2 = 0x10;
    }
    const u32 mesh = rd(ctx, pair + UVPAIR_MESH);
    if (mesh) {
        if (!raw) { R_LFS(1, pair + UVPAIR_U); R_LFS(0, pair + UVPAIR_V); as_fctiwz(ctx, 1, 1); }
        else      { R_LFS(0, pair + UVPAIR_V); as_fctiwz(ctx, 1, 2); }
        as_fctiwz(ctx, 0, 0);
        as_stfd(ctx, 1, f + ma); as_stfd(ctx, 0, f + mb);
        guest_call(ctx, PSO3_Mesh_OffsetUVArrays_Thunk, mesh, rd(ctx, f + ma + 4), rd(ctx, f + mb + 4));
    }
    R_LFS(1, pair + UVPAIR_U);
    mem_write32(ctx, f + h1, 0x43300000u);
    as_fctiwz(ctx, 0, 1);
    as_lfd(ctx, 2, G_F64_I2D_BIAS_03F8);
    mem_write32(ctx, f + h2, 0x43300000u);
    as_stfd(ctx, 0, f + s1);
    mem_write32(ctx, f + h1 + 4, rd(ctx, f + s1 + 4) ^ 0x80000000u);
    as_lfd(ctx, 0, f + h1); as_fsubs(ctx, 0, 0, 2); as_fsubs(ctx, 0, 1, 0); R_STFS(0, pair + UVPAIR_U);
    R_LFS(1, pair + UVPAIR_V);
    as_fctiwz(ctx, 0, 1);
    as_stfd(ctx, 0, f + s2);
    mem_write32(ctx, f + h2 + 4, rd(ctx, f + s2 + 4) ^ 0x80000000u);
    as_lfd(ctx, 0, f + h2); as_fsubs(ctx, 0, 0, 2); as_fsubs(ctx, 0, 1, 0); R_STFS(0, pair + UVPAIR_V);
}

/* one entry of either list (the item at `it`, `f` = the caller's 0x50 frame): the flags word
 * (list 1: +0xC, list 2: +0x1C) with bit 14 (0x20000: skip, also the done mark) and bit 5
 * (0x4000000: skip), bit 26 (0x20) = the pair's tick, bit 25 (0x40) = the FindFrames handle (the
 * handle POINTER at list-1 item+8 / list-2 item+0x18; its s32 counter at +8 counts down EVERY
 * evaluation; only when it drops below 0: its s16 at +6 ticks up, AnimScript_FindFrames(this,
 * handle), Pair_CallBoth(obj +4, handle's +4 u16) and (list 1 only, bit 26 still set) the handle's
 * frame written into the pair object's +2 - the original's `bge 0x8011BED0` / `bge 0x8011C058`
 * skips all three, Pair_CallBoth included). Finally the done bit (`oris 2`). r31 = the object
 * returned by the deref (PSO3_GetPtrOrDoubleDeref / PSO3_Object_GetIndirect); the pair fields sit
 * at list 1's item+4 / list 2's item+0x14. */
static void as_item(CPUState* ctx, u32 self, u32 f, u32 it, int dbg, u32 flags_off, u32 pair_off, u32 deref) {
    u32 fl = mem_read32(ctx, it + flags_off);
    if (fl & 0x00020000u) return;                       /* bit 14 */
    if (fl & 0x04000000u) return;                       /* bit 5 */
    const u32 obj = guest_call(ctx, deref, self, it);
    fl = mem_read32(ctx, it + flags_off);
    const int l2 = deref == PSO3_Object_GetIndirect;
    if (dbg != 2 && (fl & 0x20u))                       /* bit 26: the pair */
        as_pair_tick(ctx, f, mem_read32(ctx, it + pair_off), l2);
    if (dbg != 3 && (mem_read32(ctx, it + flags_off) & 0x40u)) {  /* bit 25: the handle */
        const u32 hp = it + (l2 ? ANIMITEM_B_HANDLE : ANIMITEM_A_HANDLE);            /* the handle POINTER (re-read like the original) */
        mem_write32(ctx, rd(ctx, hp) + UVHANDLE_COUNTDOWN, rd(ctx, rd(ctx, hp) + UVHANDLE_COUNTDOWN) - 1);
        const u32 h = rd(ctx, hp);
        if ((s32)rd(ctx, h + UVHANDLE_COUNTDOWN) < 0) {
            mem_write16(ctx, h + UVHANDLE_TICK, (u16)(mem_read16(ctx, h + UVHANDLE_TICK) + 1));
            guest_call(ctx, PSO3_AnimScript_FindFrames, self, rd(ctx, hp));
            guest_call(ctx, PSO3_Pair_CallBoth, rd(ctx, obj + 4), (u32)mem_read16(ctx, rd(ctx, hp) + UVHANDLE_FRAME));
            /* bit 26 again, list 1 only: list 2 has no such store (0x8011C054 goes straight to the done bit) */
            if (dbg != 4 && !l2 && (mem_read32(ctx, it + flags_off) & 0x20u))
                mem_write16(ctx, mem_read32(ctx, it + pair_off) + UVPAIR_FRAME, mem_read16(ctx, rd(ctx, hp) + UVHANDLE_FRAME));
        }
    }
    if (dbg != 5) mem_write32(ctx, it + flags_off, mem_read32(ctx, it + flags_off) | 0x20000u);
}

/* ---- field offsets and constants of the objects drawn below ---- */

/* TRecordBuffer: entry count and the start of the vertex buffer */
enum { RECBUF_COUNT = 0x1C, RECBUF_VERTS = 0x20 };

/* TActiveSlotHost: variant bit word and the marker model position */
enum { SLOTHOST_VARIANT = 0x36C, SLOTHOST_POS = 0x38 };

/* TPlyOnCountOver marker: slot of the player it hangs over, extra yaw; the player's marker position;
 * the camera object's yaw; pool constant r2-0x6918 = f32 1.3 (uniform marker scale) */
enum { MARKER_SLOT = 0x1E, MARKER_YAW = 0x20, PLAYER_MARKER_POS = 0x84C, CAMERA_YAW = 0x194,
       MARKER_SCALE_POOL = 0x6918 };
/* render-mode flag bits */
#define RENDER_ENVMAP_FLAG 0x00400000u

/* TTypewriterText fields: flags, offset from the window origin, string, characters shown, scale,
 * maximum wrap width */
enum { TW_FLAGS = 0x02, TW_OFFSET_X = 0x0C, TW_OFFSET_Y = 0x10, TW_SCALE = 0x1C, TW_MAX_WIDTH = 0x20,
       TW_STRING = 0x24, TW_SHOWN = 0x28 };
/* TTypewriterText flag bits: 4 = clipped glyph sprites, 0x10 = did not fit, 0x40 = fixed spacing,
 * 0x80 / 0x100 = text style, 0x200 = second wrap mode */
enum { TW_F_CLIPPED = 0x04, TW_F_OVERFLOW = 0x10, TW_F_FIXED_SPACING = 0x40, TW_F_STYLE_80 = 0x80,
       TW_F_STYLE_100 = 0x100 };
/* window fields used by the typewriter text: origin, glyph-height base, wrap column, grid width, spacing */
enum { WIN_ORIGIN_X = 0x10, WIN_ORIGIN_Y = 0x14, WIN_COLUMN_UNIT = 0x18, WIN_WIDTH_UNITS = 0x30,
       WIN_ROW_HEIGHT = 0x38, WIN_SPACING = 0x44 };
/* typewriter pool constants (r2-x): 0x5DC0 f32 -1.0, 0x5DBC f32 0.299, 0x5DD8 f32 1e7 (no-wrap spacing),
 * 0x5DB8 f32 21.0, 0x5DB4 f32 7.5, 0x5DB0 f32 17.0, 0x5DDC f32 0.0 */
enum { TW_POOL_NEG_ONE = 0x5DC0, TW_POOL_ROW_SCALE = 0x5DBC, TW_POOL_NO_WRAP = 0x5DD8, TW_POOL_21 = 0x5DB8,
       TW_POOL_7_5 = 0x5DB4, TW_POOL_17 = 0x5DB0, TW_POOL_ZERO = 0x5DDC };

/* expire effects: owner (+0x20) with its flags byte at +0x88, age +0x58, target +0x70, position +0x30;
 * pool r2-0x7A38 f32 0.0 (arrival distance), r2-0x7A34 / r2-0x7A08 f32 1.0 (maximum age) */
enum { EXPIRE_OWNER = 0x20, EXPIRE_OWNER_FLAGS = 0x88, EXPIRE_AGE = 0x58, EXPIRE_TARGET = 0x70,
       EXPIRE_POS = 0x30, EXPIRE_POOL_ARRIVED = 0x7A38, EXPIRE_POOL_A_MAX_AGE = 0x7A34,
       EXPIRE_POOL_B_MAX_AGE = 0x7A08 };
/* CardGlyph_GetSize: pool r2-0x4210 f32 0.0 (cleared size) */
enum { CARDGLYPH_POOL_ZERO = 0x4210 };

/* ---- pass 2: names for the functions below ---- */

/* card font glyph tables, offsets from GAME_SJIS_GLYPH_TABLES (u32 glyph index per code) */
enum { GLYPH_TBL_ASCII = 0xA64, GLYPH_TBL_HIRAGANA = 0xD64, GLYPH_TBL_KATAKANA = 0xEEC };

/* the object word tested by TestFlagsAt30 */
enum { OBJ_FLAGS_30 = 0x30 };

/* TOwnerStateSync: slot (u16), position, yaw, scale vector, active word */
enum { OWNSYNC_SLOT = 0x1C, OWNSYNC_POS = 0x38, OWNSYNC_YAW = 0x60, OWNSYNC_SCALE = 0xDBC, OWNSYNC_ACTIVE = 0xDC8 };

/* ChrModel_DrawEnvMapTinted: pool r2-0x57A8 u32 0x81C (render mode bits set), r2-0x57AC f32 1.0 (alpha limit),
 * r2-0x57A4 f32 1/255 (colour scale); the record's three s16 colour halves start at +0x42; stack: the
 * constant material (alpha f32 at +8, then the three colour f32) */
enum { ENVTINT_POOL_MODE = 0x57A8, ENVTINT_POOL_ALPHA_LIMIT = 0x57AC, ENVTINT_POOL_COLOR_SCALE = 0x57A4,
       ENVTINT_REC_COLOR = 0x42, ENVTINT_CONST_ATTR_FLAG = 0x800, ENVTINT_STK_MATERIAL = 8 };

/* TCardAeFrmRenderer fields: sprite id, tint, layout, tick, selector open, clip players (back, forward, +E8, +EC,
 * rise), battle counters A / B, "counted in the open selectors" flag */
enum { CAEFRM_SPRITE = 0x4C, CAEFRM_TINT = 0x58, CAEFRM_TICK = 0xD8, CAEFRM_OPEN = 0xDC,
       CAEFRM_CLIP_BACK = 0xE0, CAEFRM_CLIP_FWD = 0xE4, CAEFRM_CLIP_E8 = 0xE8, CAEFRM_CLIP_EC = 0xEC,
       CAEFRM_CLIP_RISE = 0xF0, CAEFRM_COUNT_A = 0xF4, CAEFRM_COUNT_B = 0xF8, CAEFRM_COUNTED = 0xFC };
/* its stack: the two counters returned by Battle_GetCounters and the list of active seats */
enum { CAEFRM_STK_COUNT_B = 8, CAEFRM_STK_COUNT_A = 0xC, CAEFRM_STK_SEATS = 0x10 };
/* its sprite ids, buttons, sound, clips, layout slots and texts */
enum { CAEFRM_SPR_OPEN = 0x405, CAEFRM_SPR_CLOSED = 0x410, CAEFRM_BTN_FWD = 0x80, CAEFRM_BTN_BACK = 0x40,
       CAEFRM_SE_TOGGLE = 0x5144F, CAEFRM_CLIP_RISE_ID = 0x41B, CAEFRM_CLIP_FWD_ID = 0x421,
       CAEFRM_CLIP_BACK_ID = 0x41E, CAEFRM_SLOT_COUNT_A = 0x42C, CAEFRM_SLOT_COUNT_B = 0x42A,
       CAEFRM_TEXT_SLOT = 0x42E, CAEFRM_TEXT_PARTICIPANT = 0x92, CAEFRM_TEXT_SEAT_BASE = 0x8A };
/* its pool constants: r2-0x2C58 f32 -1.0 (closed layout speed), r2-0x2C54 f32 1.0 (open layout speed) */
enum { CAEFRM_POOL_CLOSED_SPEED = 0x2C58, CAEFRM_POOL_OPEN_SPEED = 0x2C54 };

/* Board_DrawRangeOverlay: the layout element (point table, height, colour), a layout point's size, the point
 * whose overlay is bottom-aligned, pool constants r2-0x4258 f32 255.0, r2-0x4260 f32 0.0, r2-0x425C f32 1.0,
 * r2-0x4254 f32 8.0 (cell size), r2-0x4250 f32 0.0005 (height offset) */
enum { RNGOVL_ELEM_POINTS = 4, RNGOVL_ELEM_HEIGHT = 0xC, RNGOVL_ELEM_R = 0x14, RNGOVL_ELEM_G = 0x18,
       RNGOVL_ELEM_B = 0x1C, RNGOVL_ELEM_A = 0x20, RNGOVL_POINT_SIZE = 0x3C, RNGOVL_POINT_HEIGHT = 0xC,
       RNGOVL_POINT_BOTTOM = 0xF7, RNGOVL_POOL_255 = 0x4258, RNGOVL_POOL_ZERO = 0x4260,
       RNGOVL_POOL_ONE = 0x425C, RNGOVL_POOL_CELL = 0x4254, RNGOVL_POOL_Z_EPS = 0x4250 };
/* its stack: range-mask query (shape, flag, ...), glyph size h / w, glyph position x / y / z, origin x / y /
 * height, CardDraw state, the 9 x 9 mask */
enum { RNGOVL_STK_QUERY = 0x20, RNGOVL_STK_SIZE_H = 0x18, RNGOVL_STK_SIZE_W = 0x1C, RNGOVL_STK_GLYPH = 0x24,
       RNGOVL_STK_GLYPH_Y = 0x28, RNGOVL_STK_GLYPH_Z = 0x2C, RNGOVL_STK_ORIGIN = 0x30,
       RNGOVL_STK_ORIGIN_Y = 0x34, RNGOVL_STK_ORIGIN_H = 0x38, RNGOVL_STK_STATE = 0x3C, RNGOVL_STK_MASK = 0x50 };
/* its card glyphs (kind 0xE): 0x154 empty cell, 0x155 front-rows strip, 0x156 backing, 0x157 own cell, 0x158 in range */
enum { RNGOVL_KIND = 0xE, RNGOVL_GLYPH_EMPTY = 0x154, RNGOVL_GLYPH_STRIP = 0x155, RNGOVL_GLYPH_BACK = 0x156,
       RNGOVL_GLYPH_SELF = 0x157, RNGOVL_GLYPH_IN_RANGE = 0x158 };

/* AnimScript manager (GAME_ANIM_SCRIPT_MGR): record count (s16) and record table; record: its two item lists
 * and counts; item flags word offsets; done bit */
enum { ANIMMGR_COUNT = 8, ANIMMGR_RECORDS = 0x10, ANIMREC_SIZE = 0x34, ANIMREC_LIST_A = 0x20,
       ANIMREC_LIST_B = 0x24, ANIMREC_COUNT_A = 0x28, ANIMREC_COUNT_B = 0x2C, ANIMITEM_A_SIZE = 0x10,
       ANIMITEM_A_FLAGS = 0xC, ANIMITEM_B_SIZE = 0x20, ANIMITEM_B_FLAGS = 0x1C };
#define ANIM_DONE_BIT 0x20000u

/* PSO3_TRecordBuffer_Render(this) (original: 0x8003D330, 22 ins): unless Object_ProcessFlag(this)
 * is set, with more than one entry (+0x1c) sets the default alpha blend and draws the vertex
 * buffer at this+0x20 (0x8038DD8C(buf, 2 * count, 1)).  Host-side effect: draws. */
void port_TRecordBuffer_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_Object_ProcessFlag, self) != 0) return;
    const s32 n = g_s32(ctx, self + RECBUF_COUNT);
    if (n <= 1) return;
    guest_call(ctx, K_Nj_SetAlphaBlendDefault);
    guest_call(ctx, K_Nj_DrawStrip, self + RECBUF_VERTS, (u32)n << 1, 1);
}

/* PSO3_TActiveSlotHost_Render(this) (original: 0x8004838C, 69 ins): draws the slot host's marker
 * model.  When Global5CF4_ActiveAndModeNot2or4 is non-zero: prints a debug string
 * (Nj_Printf(0x130020, 0x803E8C08, table[0x80437AA8 + 4 * (+0x36c & 1)])), fog global enable,
 * matrix at +0x38, texture list of model entry table2[0x80437AB0 + ...] of SMALL_DATA(-0x5c68), then draws
 * it env-mapped: with ProcessFlag set (render-flag bit 0x400000 during the draw, env-map mode 1),
 * else mode 2 with back-face culling on, then front-face culling, then culling off.  PopMatrix, fog
 * on.  Host-side effect: draws / debug print. */
void port_TActiveSlotHost_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 pf = guest_call(ctx, K_Object_ProcessFlag, self);
    if (guest_call(ctx, K_Global5CF4_ActiveAndModeNot2or4) == 0) return;
    const u32 sel = (g_u32(ctx, self + SLOTHOST_VARIANT) << 2) & 4u;
    guest_call(ctx, K_Nj_Printf, 0x130020u, G_STR_TYPE_0_1_PCT_S, g_u32(ctx, G_ACTIVE_SLOT_TYPE_NAMES + sel));
    guest_call(ctx, K_Fog_ApplyGlobalEnable);
    guest_call(ctx, K_Nj_PushMatrix);
    const u32 model = g_u32(ctx, G_ACTIVE_SLOT_MODEL_IDS + sel);
    guest_call(ctx, K_Nj_Translate, self + SLOTHOST_POS);
    const u32 bin = g_u32(ctx, G_ACTIVE_SLOT_BIN_MODEL);
    guest_call(ctx, K_Nj_SetTexList, guest_call(ctx, K_BinModel_GetEntryAux0C, bin, model));
    if (pf != 0) {
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | RENDER_ENVMAP_FLAG);
        guest_call(ctx, K_Nj_EnvMapBegin2, 1);
        guest_call(ctx, K_Nj_DrawObjectEnvMap, guest_call(ctx, K_BinModel_GetEntry, bin, model));
        guest_call(ctx, K_Nj_EnvMapEnd2);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & ~RENDER_ENVMAP_FLAG);
    } else {
        guest_call(ctx, K_Nj_EnvMapBegin2, 2);
        guest_call(ctx, K_Render_CullBackOn);
        guest_call(ctx, K_Nj_DrawObjectEnvMap, guest_call(ctx, K_BinModel_GetEntry, bin, model));
        guest_call(ctx, K_Gfx_SetCullFront);
        guest_call(ctx, K_Nj_DrawObjectEnvMap, guest_call(ctx, K_BinModel_GetEntry, bin, model));
        guest_call(ctx, K_Render_CullOff);
        guest_call(ctx, K_Nj_EnvMapEnd2);
    }
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Fog_Enable);
}

/* PSO3_TPlyOnCountOver_Marker_Draw(this) (original: 0x800DDD0C, 78 ins): the marker above a player:
 * the player of slot (+0x1E) must exist, be alive in the object chain, the marker's colour index must
 * be non-zero and the player must not have flag 0x2000000 set.  Drawn with fog off, the particle RGBA
 * pair swapped, texture list 0x80436138, render flags |= 0x11, at the player's marker position
 * (player +0x84C via the DS stub), rotated Y by camera +0x194 + marker +0x20, uniform scale (pool
 * -0x6918), constant material = colour table 0x803ED4D0 + (index << 4 & 0xFF0), model Global_Get58bc
 * env-mapped. */
void port_TPlyOnCountOver_Marker_Draw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 p = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u16(ctx, self + MARKER_SLOT));
    if (p == 0) return;
    if (guest_call(ctx, K_TObject_IsAliveChain, p) == 0) return;
    const u32 ci = guest_call(ctx, K_TPlyOnCountOver_Marker_GetColorIndex, self);
    if ((ci & 0xFF) == 0) return;
    if (guest_call(ctx, K_TObjPlayer_IsFlag30_2000000, p) != 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Fog_Disable);
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
    guest_call(ctx, K_TParticleCtrl_CopyRgba, G_GAME_RSTATE_BASE, G_NJ_ENV_VALUE);
    guest_call(ctx, K_Nj_SetTexList, G_EFFECT_TEXMEM_PTR);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 0x11);
    const u32 pos = guest_call(ctx, K_Stub_Nop_DS, p + PLAYER_MARKER_POS);
    guest_call(ctx, K_Nj_TranslateV, 0, pos);
    const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    const u32 yaw = g_u32(ctx, cam + CAMERA_YAW) + g_u32(ctx, self + MARKER_YAW);
    guest_call(ctx, K_Nj_RotateY, 0, yaw);
    const f64 s = pl(ctx, MARKER_SCALE_POOL);
    setf(ctx, 1, s); setf(ctx, 2, s); setf(ctx, 3, s);
    guest_call(ctx, K_Nj_Scale, 0);
    const u32 ci2 = guest_call(ctx, K_TPlyOnCountOver_Marker_GetColorIndex, self);
    guest_call(ctx, K_Nj_SetConstantMaterial, G_PLYONCOUNT_MARKER_MATERIAL_TABLE + ((ci2 << 4) & 0xFF0u));
    const u32 mdl = guest_call(ctx, K_Global_Get58bc);
    guest_call(ctx, K_Nj_DrawObjectEnvMap, mdl);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, G_NJ_ENV_VALUE, G_GAME_RSTATE_BASE);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* ---- typewriter text, the font-10 UI text sprite, the card glyph size ---- */

/* PSO3_TTypewriterText_DrawTypewriterText(tw, win) (original: 0x80161D80): a typewriter text (+0x24
 * string, +0x28 length shown) drawn at the window origin (+0x10 / +0x14) + its offset (+0xC / +0x10).
 * The glyph height (pool r2-0x5DC0 / (r2-0x5DBC x +0x1C + win +0x38)), the spacing (r2-0x5DD8 for
 * flag 0x40, else win +0x44) and a wrap width ((win +0x30 - (+0x10 / r2-0x5DB8 + +0xC / win +0x18) x
 * r2-0x5DB4) x r2-0x5DB0, at most +0x20) are left in f1 / f2 / f31 as the original computes them;
 * the style is set (UI_SetPending4F98: flag 0x100 clear, flag 0x80), then the text drawn clipped
 * (flag 4: Font_DrawClippedGlyphSprite) or wrapped (Font_DrawText, flag 0x200 = the second mode).
 * Flag 0x10 = the text did not fit (the draw returned non-zero). */
void port_TTypewriterText_DrawTypewriterText(CPUState* ctx) {
    const u32 tw = ctx->gpr[3], win = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, f + 0x20, 31);
    const f64 s31f = ctx->fpr[31];
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = tw;
    const u32 str = rd(ctx, tw + TW_STRING);
    if (str && mem_read8(ctx, str) != 0) {
        R_LFS(1, win + WIN_ORIGIN_X); R_LFS(0, tw + TW_OFFSET_X); R_LFS(2, GUEST_R2 - TW_POOL_ROW_SCALE); R_FADDS(0, 1, 0);
        R_LFS(3, GUEST_R2 - TW_POOL_NEG_ONE); R_STFS(0, f + 8);
        R_LFS(1, win + WIN_ORIGIN_Y); R_LFS(0, tw + TW_OFFSET_Y); R_FADDS(0, 1, 0); R_STFS(0, f + 0xC);
        R_LFS(1, tw + TW_SCALE); R_LFS(0, win + WIN_ROW_HEIGHT);
        u32 fl = mem_read16(ctx, tw + TW_FLAGS);
        R_FMADDS(0, 2, 1, 0); R_FDIVS(1, 3, 0);
        if (fl & TW_F_FIXED_SPACING) R_LFS(2, GUEST_R2 - TW_POOL_NO_WRAP); else R_LFS(2, win + WIN_SPACING);
        R_LFS(5, tw + TW_OFFSET_Y); R_LFS(4, GUEST_R2 - TW_POOL_21); R_LFS(3, tw + TW_OFFSET_X); R_FDIVS(7, 5, 4);
        R_LFS(0, win + WIN_COLUMN_UNIT);
        const u32 n = rd(ctx, win + WIN_WIDTH_UNITS);
        mem_write32(ctx, f + 0x10, 0x43300000u);
        R_LFS(5, GUEST_R2 - TW_POOL_7_5); R_FDIVS(6, 3, 0);
        mem_write32(ctx, f + 0x14, n ^ 0x80000000u);
        { union { u64 u; f64 d; } m = { ((u64)rd(ctx, GAME_MAGIC_S32) << 32) | rd(ctx, GAME_MAGIC_S32 + 4) }; ctx->fpr[3] = m.d; }
        { union { u64 u; f64 d; } m = { ((u64)rd(ctx, f + 0x10) << 32) | rd(ctx, f + 0x14) }; ctx->fpr[0] = m.d; }
        R_LFS(4, GUEST_R2 - TW_POOL_17); R_LFS(8, tw + TW_MAX_WIDTH);
        R_FADDS(6, 7, 6); R_FSUBS(0, 0, 3); R_FMULS(6, 6, 5); R_FSUBS(0, 0, 6); R_FMULS(31, 4, 0);
        if (ctx->fpr[31] > ctx->fpr[8]) R_FMR(31, 8);
        guest_call(ctx, PSO3_UI_SetPending4F98, win, (fl & TW_F_STYLE_100) ? 0 : 1, fl & TW_F_STYLE_80);
        fl = mem_read16(ctx, tw + TW_FLAGS);
        u32 r;
        if (fl & TW_F_CLIPPED) {
            R_FMR(1, 31);
            r = guest_call(ctx, PSO3_Font_DrawClippedGlyphSprite, f + 8, rd(ctx, tw + TW_STRING), rd(ctx, tw + TW_SHOWN), fl);
        } else {
            R_FMR(1, 31);
            R_LFS(2, GUEST_R2 - TW_POOL_ZERO);
            r = guest_call(ctx, PSO3_Font_DrawText, f + 8, rd(ctx, tw + TW_STRING), rd(ctx, tw + TW_SHOWN), (fl >> 9) & 1);
        }
        const u32 now = mem_read16(ctx, tw + TW_FLAGS);
        mem_write16(ctx, tw + TW_FLAGS, (u16)(r != 0 ? (now | TW_F_OVERFLOW) : (now & ~(u32)TW_F_OVERFLOW)));
    }
    ctx->ps1[31] = g_f32(ctx, f + 0x2C); ctx->fpr[31] = s31f;
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x30);
}

/* PSO3_CardGlyph_GetSize(kind, id, *w, *h) (original: 0x802246C4): the sprite's size through
 * BattleRes_GetSpriteUV (its other outputs into the frame, no texture argument or time); *w / *h
 * cleared first. Returns 1. */
void port_CardGlyph_GetSize(CPUState* ctx) {
    const u32 kind = ctx->gpr[3], id = ctx->gpr[4], pw = ctx->gpr[5], ph = ctx->gpr[6];
    const u32 f = port_frame_enter(ctx, 0x40);
    u32 s[2];
    stmw(ctx, f + 0x38, 30, s);
    ctx->gpr[31] = ph; ctx->gpr[30] = pw;
    R_LFS(0, GUEST_R2 - CARDGLYPH_POOL_ZERO);
    R_STFS(0, pw); R_STFS(0, ph);
    mem_write32(ctx, f + 8, f + 0x1C); mem_write32(ctx, f + 0xC, 0); mem_write32(ctx, f + 0x10, 0);
    guest_call(ctx, PSO3_BattleRes_GetSpriteUV, kind, id, f + 0x18, f + 0x30, f + 0x2C, f + 0x28, f + 0x24, f + 0x20);
    R_LFS(0, f + 0x20); R_STFS(0, pw);
    R_LFS(0, f + 0x1C); R_STFS(0, ph);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = 1;
}

/* PSO3_TExpireEffectA_CheckExpire(e) (original: 0x80037BBC): the effect marked for delete when, with
 * its owner's (+0x20) flag 8 (+0x88), it has reached its target (+0x70 less +0x30, Nj_Vec3_LengthSq,
 * equal to r2-0x7A38), or when its age (+0x58) is at least r2-0x7A34 */
void port_TExpireEffectA_CheckExpire(CPUState* ctx) {
    const u32 e = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + 0x1C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = e;
    int done = 0;
    if (mem_read8(ctx, rd(ctx, e + EXPIRE_OWNER) + EXPIRE_OWNER_FLAGS) & 8) {
        for (u32 i = 0; i < 0xC; i += 4) { R_LFS(1, e + EXPIRE_TARGET + i); R_LFS(0, e + EXPIRE_POS + i); R_FSUBS(0, 1, 0); R_STFS(0, f + 8 + i); }
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq, f + 8);
        R_LFS(0, GUEST_R2 - EXPIRE_POOL_ARRIVED);
        if (ctx->fpr[0] == ctx->fpr[1]) { guest_call(ctx, PSO3_UIObject_MarkForDelete, e); done = 1; }
    }
    if (!done) {
        R_LFS(1, e + EXPIRE_AGE); R_LFS(0, GUEST_R2 - EXPIRE_POOL_A_MAX_AGE);
        if (ctx->fpr[1] >= ctx->fpr[0]) guest_call(ctx, PSO3_UIObject_MarkForDelete, e);
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TExpireEffectB_CheckExpire(e) (original: 0x800393D8): marked for delete once its age (+0x58)
 * is at least r2-0x7A08 */
void port_TExpireEffectB_CheckExpire(CPUState* ctx) {
    const u32 e = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    R_LFS(0, GUEST_R2 - EXPIRE_POOL_B_MAX_AGE); R_LFS(1, e + EXPIRE_AGE);
    if (ctx->fpr[1] >= ctx->fpr[0]) guest_call(ctx, PSO3_UIObject_MarkForDelete, e);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_CardFont_SjisToGlyph(code) (original: 0x80224740): a Shift-JIS code's card-font glyph: six
 * punctuation codes direct (0x8148 '?' becomes 0x3F and goes on as ASCII - the original's missing
 * return), hiragana 0x829E-0x82FD, katakana 0x8340-0x839D, ASCII 0x20-0xDF, the full-width digits and
 * letters 0x824F-0x825F / 0x8260-0x827F / 0x8281-0x829F through the tables at GAME_SJIS_GLYPH_TABLES;
 * else -1 */
void port_CardFont_SjisToGlyph(CPUState* ctx) {
    u32 c = ctx->gpr[3];
    const u32 B = GAME_SJIS_GLYPH_TABLES;
    ctx->gpr[4] = B;   /* r4 = the table base, as the original leaves it */
    /* six punctuation codes map straight to a glyph */
    switch (c) {
    case 0x815B: ctx->gpr[3] = 0x21B; return;
    case 0x8145: ctx->gpr[3] = 0x222; return;
    case 0x815E: ctx->gpr[3] = 0x15C; return;
    case 0x817C: ctx->gpr[3] = 0x15A; return;
    case 0x817B: ctx->gpr[3] = 0x15B; return;
    case 0x8148: c = 0x3F; break;
    }
    u32 at;
    /* the table slot of the code (the constants fold the code range base and the table-relative shift) */
    if (c >= 0x829E && c < 0x82FE) at = B + GLYPH_TBL_HIRAGANA - 0x20000 + (c << 2) - 0xA78;
    else if (c >= 0x8340 && c < 0x839E) at = B + GLYPH_TBL_KATAKANA - 0x20000 + (c << 2) - 0xD00;
    else if (c >= 0x20 && c <= 0xDF) at = B + GLYPH_TBL_ASCII + (c << 2) - 0x80;
    else if (c >= 0x824F && c <= 0x825F) at = B + GLYPH_TBL_ASCII - 0x20000 + (c << 2) - 0x8FC;
    else if (c >= 0x8260 && c < 0x8280) at = B + GLYPH_TBL_ASCII - 0x20000 + (c << 2) - 0x8FC;
    else if (c >= 0x8281 && c < 0x82A0) at = B + GLYPH_TBL_ASCII - 0x20000 + (c << 2) - 0x900;
    else { ctx->gpr[3] = (u32)-1; return; }
    ctx->gpr[0] = c << 2;   /* r0 = the byte offset into the table, as the original leaves it */
    ctx->gpr[3] = rd(ctx, at);
}

/* PSO3_TestFlagsAt30(obj, mask) (original: 0x8000EFEC): +0x30 & mask */
void port_TestFlagsAt30(CPUState* ctx) { ctx->gpr[0] = rd(ctx, ctx->gpr[3] + OBJ_FLAGS_30); ctx->gpr[3] = ctx->gpr[0] & ctx->gpr[4]; }

/* PSO3_TOwnerStateSync_Render(obj) (original: 0x801F4BA4): while active (+0xDC8): at +0x38, scaled by
 * +0xDBC, turned by +0x60 (yaw): the body and the model drawn - in the special camera area only with
 * the local player's scissor (and closed after) */
void port_TOwnerStateSync_Render(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    const u32 s31 = frame31(ctx, o);
    /* nothing is drawn while the object is not active */
    if (rd(ctx, o + OWNSYNC_ACTIVE) != 0) {
        /* sc: the special camera object has bit 0x20 set (a split scissor view) */
        const int sc = (guest_call(ctx, PSO3_Obj_Get1C, GAME_SPECIALCAM_OBJ) & 0x20) != 0;
        if (!sc || (guest_call(ctx, PSO3_Scene_IsSpecialCameraArea) != 0
                    && guest_call(ctx, PSO3_SpecialCam_SetupScissorForLocalPlayer, (u32)mem_read16(ctx, o + OWNSYNC_SLOT), 1) != 0)) {
            /* place the object: position, scale, yaw; draw the body, then the model */
            guest_call(ctx, PSO3_Nj_PushMatrix);
            guest_call(ctx, PSO3_Nj_TranslateV, 0, o + OWNSYNC_POS);
            guest_call(ctx, PSO3_Nj_ScaleV, o + OWNSYNC_SCALE);
            guest_call(ctx, PSO3_Nj_RotateY, 0, rd(ctx, o + OWNSYNC_YAW));
            guest_call(ctx, PSO3_TCFigureHumor_DrawBody, o);
            guest_call(ctx, PSO3_TCFigurePlayer_DrawModel, o);
            guest_call(ctx, PSO3_Nj_PopMatrix);
            if (sc) guest_call(ctx, PSO3_SpecialCam_EndDraw, 1);
        }
    }
    leave31(ctx, s31);
}

/* PSO3_ChrModel_DrawEnvMapTinted(obj, rec, white, f1 alpha) (original: 0x801865A0): the object drawn
 * env-mapped with the render mode / constant attributes saved (GAME_SAVED_RENDER_MODE, +4, +8) and put
 * back after: render mode -0x20 | the pool word r2-0x57A8; below r2-0x57AC alpha the constant attribute
 * 0x800; a white material, or the record's colour halves (+0x42 / +0x44 / +0x46 x r2-0x57A4) with the
 * alpha as constant material */
void port_ChrModel_DrawEnvMapTinted(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], rec = ctx->gpr[4], white = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, f + 0x40, 31);
    const f64 s31f = ctx->fpr[31];
    u32 s[3];
    stmw(ctx, f + 0x34, 29, s);
    R_FMR(31, 1);
    ctx->gpr[31] = obj; ctx->gpr[29] = rec; ctx->gpr[30] = white;
    /* save the render mode and constant attributes, then clear bit 0x20 and add the pool mode bits */
    {
        const u32 rm = rd(ctx, NJ_RENDER_MODE), a = rd(ctx, NJ_CONST_ATTR_A), b = rd(ctx, NJ_CONST_ATTR_B);
        const u32 cleared = rm & ~0x20u;
        mem_write32(ctx, NJ_RENDER_MODE, cleared);
        mem_write32(ctx, GAME_SAVED_RENDER_MODE, rm);
        mem_write32(ctx, GAME_SAVED_RENDER_MODE + 4, a);
        mem_write32(ctx, GAME_SAVED_RENDER_MODE + 8, b);
        mem_write32(ctx, NJ_RENDER_MODE, cleared | rd(ctx, GUEST_R2 - ENVTINT_POOL_MODE));
    }
    /* below the alpha limit (f32 1.0) the draw gets constant attribute 0x800 */
    R_LFS(0, GUEST_R2 - ENVTINT_POOL_ALPHA_LIMIT);
    if (!(ctx->fpr[31] >= ctx->fpr[0])) guest_call(ctx, PSO3_Nj_SetConstantAttr, (u32)-1, ENVTINT_CONST_ATTR_FLAG);
    /* material: white, or alpha + the record colours x 1/255 */
    if (white) guest_call(ctx, PSO3_Nj_SetWhiteMaterial);
    else {
        R_STFS(31, f + ENVTINT_STK_MATERIAL);
        const f64 k = g_f32(ctx, GUEST_R2 - ENVTINT_POOL_COLOR_SCALE), magic = lfd_at(ctx, GAME_MAGIC_S32_I);
        for (u32 i = 0; i < 3; i++) {
            mem_write32(ctx, f + 0x18 + 8 * i, 0x43300000u);
            mem_write32(ctx, f + 0x1C + 8 * i, (u32)(s32)(s16)mem_read16(ctx, rec + ENVTINT_REC_COLOR + 2 * i) ^ 0x80000000u);
            st_f32(ctx, f + 0xC + 4 * i, (f32)(k * (f64)fs(lfd_at(ctx, f + 0x18 + 8 * i), magic)));
        }
        guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + ENVTINT_STK_MATERIAL);
    }
    /* draw, then put the saved attributes and render mode back */
    guest_call(ctx, PSO3_Nj_DrawObjectEnvMap, obj);
    mem_write32(ctx, NJ_CONST_ATTR_A, rd(ctx, GAME_SAVED_RENDER_MODE + 4));
    mem_write32(ctx, NJ_CONST_ATTR_B, rd(ctx, GAME_SAVED_RENDER_MODE + 8));
    mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, GAME_SAVED_RENDER_MODE));
    ctx->ps1[31] = g_f32(ctx, f + 0x4C); ctx->fpr[31] = s31f;
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TCardAeFrmRenderer_Update(r) (original: 0x8030C504): the frame update (TCAeFrm_Update), tick
 * (+0xD8) counted; the player as for the icon list (GAME_HUD_SEAT, else the frame item's object), none
 * - nothing more. With the seat's queued player in a card battle: the battle counters (Battle_GetCounters)
 * into +0xF4 / +0xF8 (at least 1), +0xF4 rising noted; buttons 4 / 2 toggle the selector (+0xDC, sound
 * 0x5144F), counted open in GAME_TARGET_SELECTORS_OPEN (+0xFC: this one counted); the sprite is 0x405
 * open (kept, or once a 0x410 animation ended), else 0x410 (-1 closed once one was gone or ended).
 * Otherwise the sprite is -1. The tint (+0x58) is 0xFFFFFF while the frame item animates, else -1.
 * With a target (GAME_TARGET_SEAT >= 0) and a layout (+0x90): slots 0x42C / 0x42A get the counters and
 * a rise plays clip 0x41B (+0xF0); text 0x42E is 0x92 for a participant, else 0x8A + 2 x seat. A sprite
 * change rebuilds it (flags 0x10 for 0x410, else 1) and sets the layout mode / speed (open: 0,
 * r2-0x2C54; closed: r2-0x2C58, 1). While open, the target cycles over the active seats (the original
 * tests its own player rather than each seat's object): button 0x80 forward (clip 0x421 into +0xE4),
 * 0x40 back (clip 0x41E into +0xE0 - guarded by +0xE4, as in the original), each with the sound. The
 * clip players +0xE4 / +0xE0 / +0xE8 / +0xEC / +0xF0 are updated, +0xE4 / +0xE0 / +0xF0 deleted when done */
void port_TCardAeFrmRenderer_Update(CPUState* ctx) {
    const u32 r = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x40);
    u32 s[6];
    stmw(ctx, f + 0x28, 26, s);
    ctx->gpr[31] = r;
    /* the frame update, then count this tick */
    guest_call(ctx, PSO3_TCAeFrm_Update, r);
    mem_write32(ctx, r + CAEFRM_TICK, rd(ctx, r + CAEFRM_TICK) + 1);
    /* the player: the HUD seat's battle player in a card battle, else the frame item's object */
    u32 pl = 0;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle) != 0) {
        const s32 seat = (s32)rd(ctx, GAME_HUD_SEAT);
        if (seat < 4 && seat >= 0) pl = guest_call(ctx, PSO3_Battle_GetPlayerObj, (u32)seat);
    }
    if (pl == 0) pl = guest_call(ctx, PSO3_TObject_CallVf12, guest_call(ctx, PSO3_TCFrameItem_Get_20, r), 0xFFFFFFFFu);
    ctx->gpr[30] = pl;
    if (pl == 0) goto out;
    /* queued: the player is in the battle queue; then counters, selector toggle and sprite choice */
    int open = 1, rose = 0, queued = 0;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle) != 0 &&
        guest_call(ctx, PSO3_Battle_PlayerQueryIfPresent, (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex, pl)) != 0)
        queued = 1;
    s32 sprite;
    if (queued) {
        mem_write32(ctx, f + CAEFRM_STK_COUNT_A, 0); mem_write32(ctx, f + CAEFRM_STK_COUNT_B, 0);
        const s32 old = (s32)rd(ctx, r + CAEFRM_COUNT_A);
        guest_call(ctx, PSO3_Battle_GetCounters, guest_call(ctx, PSO3_TCFrameItem_Get_20, r), f + CAEFRM_STK_COUNT_A, f + CAEFRM_STK_COUNT_B);
        mem_write32(ctx, r + CAEFRM_COUNT_B, rd(ctx, f + CAEFRM_STK_COUNT_B));
        mem_write32(ctx, r + CAEFRM_COUNT_A, rd(ctx, f + CAEFRM_STK_COUNT_A));
        if ((s32)rd(ctx, r + CAEFRM_COUNT_A) <= 0) mem_write32(ctx, r + CAEFRM_COUNT_A, 1);
        if ((s32)rd(ctx, r + CAEFRM_COUNT_B) <= 0) mem_write32(ctx, r + CAEFRM_COUNT_B, 1);
        rose = old < (s32)rd(ctx, r + CAEFRM_COUNT_A);
        if (cfr_button(ctx, pl, 4) != 0 || cfr_button(ctx, pl, 2) != 0) {
            mem_write32(ctx, r + CAEFRM_OPEN, rd(ctx, r + CAEFRM_OPEN) == 0 ? 1 : 0);
            guest_call(ctx, PSO3_SE_Play, CAEFRM_SE_TOGGLE, 0, 0, 0);
        }
        if (rd(ctx, r + CAEFRM_OPEN) != 0) {
            if (rd(ctx, r + CAEFRM_COUNTED) == 0) {
                mem_write32(ctx, GAME_TARGET_SELECTORS_OPEN, rd(ctx, GAME_TARGET_SELECTORS_OPEN) + 1);
                mem_write32(ctx, r + CAEFRM_COUNTED, 1);
            }
        } else if (rd(ctx, r + CAEFRM_COUNTED) != 0) {
            mem_write32(ctx, GAME_TARGET_SELECTORS_OPEN, rd(ctx, GAME_TARGET_SELECTORS_OPEN) - 1);
            mem_write32(ctx, r + CAEFRM_COUNTED, 0);
        }
        const s32 cur = (s32)rd(ctx, r + CAEFRM_SPRITE);
        if (rd(ctx, r + CAEFRM_OPEN) != 0) {
            open = 1;
            sprite = (cur == CAEFRM_SPR_OPEN || (cur == CAEFRM_SPR_CLOSED && cfr_anim_done(ctx, r))) ? CAEFRM_SPR_OPEN : CAEFRM_SPR_CLOSED;
        } else {
            open = 0;
            sprite = (cur < 0 || (cur == CAEFRM_SPR_CLOSED && cfr_anim_done(ctx, r))) ? -1 : CAEFRM_SPR_CLOSED;
        }
    } else sprite = -1;
    /* tint: white while the frame item animates, else -1 */
    ctx->gpr[28] = (u32)open; ctx->gpr[29] = (u32)sprite; ctx->gpr[27] = (u32)rose;
    mem_write32(ctx, r + CAEFRM_TINT,
                guest_call(ctx, PSO3_AnimCtl_IsPlaying,
                           guest_call(ctx, PSO3_Obj_GetSub20, guest_call(ctx, PSO3_TCFrameItem_Get_20, r)),
                           0xFFFFFFFFu) != 0 ? 0xFFFFFF : 0xFFFFFFFFu);
    /* counters, rise clip and text into the layout */
    if ((s32)rd(ctx, GAME_TARGET_SEAT) >= 0 && rd(ctx, r + CAEFRM_LAYOUT) != 0) {
        if ((s32)rd(ctx, r + CAEFRM_COUNT_A) >= 0 && (s32)rd(ctx, r + CAEFRM_COUNT_B) >= 0) {
            guest_call(ctx, PSO3_CardDraw_RegisterSlotB, rd(ctx, r + CAEFRM_LAYOUT), CAEFRM_SLOT_COUNT_A, rd(ctx, r + CAEFRM_COUNT_A));
            guest_call(ctx, PSO3_CardDraw_RegisterSlotB, rd(ctx, r + CAEFRM_LAYOUT), CAEFRM_SLOT_COUNT_B, rd(ctx, r + CAEFRM_COUNT_B));
            if (rose) cfr_clip(ctx, r + CAEFRM_CLIP_RISE, r + CAEFRM_CLIP_RISE, CAEFRM_CLIP_RISE_ID);
        }
        if (guest_call(ctx, PSO3_Battle_IsPlayerParticipating, pl) != 0)
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, r + CAEFRM_LAYOUT), CAEFRM_TEXT_SLOT, CAEFRM_TEXT_PARTICIPANT);
        else {
            const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex, pl);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex, rd(ctx, r + CAEFRM_LAYOUT), CAEFRM_TEXT_SLOT, (u32)(seat * 2 + CAEFRM_TEXT_SEAT_BASE));
        }
    }
    /* a sprite change: rebuild it and set the layout mode / speed */
    if ((s32)rd(ctx, r + CAEFRM_SPRITE) != sprite) {
        mem_write32(ctx, r + CAEFRM_SPRITE, (u32)sprite);
        guest_call(ctx, PSO3_TCAeFrm_RebuildSprite, r, sprite == CAEFRM_SPR_CLOSED ? 0x10 : 1);
        if (rd(ctx, r + CAEFRM_LAYOUT) != 0) {
            if (!open) {
                R_LFS(1, GUEST_R2 - CAEFRM_POOL_CLOSED_SPEED);
                guest_call(ctx, PSO3_Ae_SetF30, rd(ctx, r + CAEFRM_LAYOUT));
                guest_call(ctx, PSO3_AeAnim_SetMode, rd(ctx, r + CAEFRM_LAYOUT), 1);
            } else {
                guest_call(ctx, PSO3_AeAnim_SetMode, rd(ctx, r + CAEFRM_LAYOUT), 0);
                R_LFS(1, GUEST_R2 - CAEFRM_POOL_OPEN_SPEED);
                guest_call(ctx, PSO3_Ae_SetF30, rd(ctx, r + CAEFRM_LAYOUT));
            }
        }
    }
    /* selector open: cycle the target over the active seats with the forward / back buttons */
    if (rd(ctx, r + CAEFRM_OPEN) != 0) {
        const u32 buf = f + CAEFRM_STK_SEATS;
        s32 n = 0;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[26] = i;
            guest_call(ctx, PSO3_Battle_GetPlayerObj, i);
            if (pl != 0 && guest_call(ctx, PSO3_Battle_IsPlayerActive, i) != 0) { mem_write32(ctx, buf + 4 * n, i); n++; }
        }
        ctx->gpr[27] = (u32)n;
        if (n > 0) {
            s32 at = -1;
            for (s32 i = 0; i < n; i++)
                if (rd(ctx, GAME_TARGET_SEAT) == rd(ctx, buf + 4 * i)) { at = i; break; }
            if (at < 0) { at = 0; mem_write32(ctx, GAME_TARGET_SEAT, rd(ctx, buf)); }
            ctx->gpr[28] = (u32)at;
            if (cfr_button(ctx, pl, CAEFRM_BTN_FWD) != 0) {
                const s32 k = at + 1;
                mem_write32(ctx, GAME_TARGET_SEAT, rd(ctx, buf + 4 * (u32)(k - port_div(k, n) * n)));
                cfr_clip(ctx, r + CAEFRM_CLIP_FWD, r + CAEFRM_CLIP_FWD, CAEFRM_CLIP_FWD_ID);
                guest_call(ctx, PSO3_SE_Play, CAEFRM_SE_TOGGLE, 0, 0, 0);
            }
            if (cfr_button(ctx, pl, CAEFRM_BTN_BACK) != 0) {
                const s32 k = at + n - 1;
                mem_write32(ctx, GAME_TARGET_SEAT, rd(ctx, buf + 4 * (u32)(k - port_div(k, n) * n)));
                cfr_clip(ctx, r + CAEFRM_CLIP_FWD, r + CAEFRM_CLIP_BACK, CAEFRM_CLIP_BACK_ID);
                guest_call(ctx, PSO3_SE_Play, CAEFRM_SE_TOGGLE, 0, 0, 0);
            }
        }
    }
    /* update the clip players, deleting those that finished */
    cfr_tick(ctx, r + CAEFRM_CLIP_FWD, 1);
    cfr_tick(ctx, r + CAEFRM_CLIP_BACK, 1);
    cfr_tick(ctx, r + CAEFRM_CLIP_E8, 0);
    cfr_tick(ctx, r + CAEFRM_CLIP_EC, 0);
    cfr_tick(ctx, r + CAEFRM_CLIP_RISE, 1);
out:
    lmw(ctx, 26, s);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Board_DrawRangeOverlay(el, i, card) (original: 0x8021ED8C): the attack range of `card` drawn at
 * layout point i (+4, 0x3C each: height +0xC), tinted by the element's colour (+0x14..+0x20 x
 * r2-0x4258). Board_BuildRangeMask fills a 9 x 9 grid (shape 4 x 4, flag 1); the rows with any cell in
 * the middle three columns bound it. A range of just the two front rows reaching row 8 is drawn as one
 * glyph (0x155, aligned to the bottom for point 0xF7). Otherwise rows `first` (at most 3) to `last` (at
 * least 5), columns 3..5, cells r2-0x4254 apart (bottom-aligned for 0xF7): a backing glyph (0x156) per
 * cell beyond row 2 or in range, then the cell glyph offset by GAME_RANGE_GLYPH_OFFSET - in range 0x158,
 * the user's own cell (4, 4) 0x157, else 0x154 - within one CardDraw state (Vec4i_Zero / EndState) */
void port_Board_DrawRangeOverlay(CPUState* ctx) {
    const u32 el = ctx->gpr[3], idx = ctx->gpr[4];
    const u32 card = (u32)(s32)(s16)ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x120);
    f64 sv[3];
    for (u32 i = 0; i < 3; i++) { port_save_fpr(ctx, f + 0xF0 + 0x10 * i, 29 + i); sv[i] = ctx->fpr[29 + i]; }
    u32 s[8];
    stmw(ctx, f + 0xD0, 24, s);
    ctx->gpr[29] = el; ctx->gpr[28] = idx;
    R_LFS(4, GUEST_R2 - RNGOVL_POOL_255);
    R_LFS(1, el + RNGOVL_ELEM_R); R_LFS(0, el + RNGOVL_ELEM_G); R_LFS(2, el + RNGOVL_ELEM_B); R_LFS(3, el + RNGOVL_ELEM_A);
    R_FMULS(1, 4, 1); R_FMULS(0, 4, 0); R_FMULS(2, 4, 2); R_FMULS(3, 4, 3);
    /* the element colour x 255 as four bytes: r, g, b, a */
    mem_write8(ctx, f + RNGOVL_STK_QUERY, 4);
    const u32 cr = fctiwz_to(ctx, 1, f + 0xB8);
    mem_write8(ctx, f + RNGOVL_STK_QUERY + 1, 4);
    const u32 cg = fctiwz_to(ctx, 0, f + 0xC0);
    const u32 cb = fctiwz_to(ctx, 2, f + 0xB0);
    const u32 ca = fctiwz_to(ctx, 3, f + 0xA8);
    mem_write8(ctx, f + RNGOVL_STK_QUERY + 2, 1);
    const u32 rgba = (cr << 24) | ((cg << 16) & 0xFFFF0000u) | ((cb << 8) & 0xFFFFFF00u) | ca;
    ctx->gpr[27] = rgba;
    /* the range mask of the card: 9 x 9 cells, 9 bytes per row */
    const u32 mask = f + RNGOVL_STK_MASK;
    guest_call(ctx, PSO3_Board_BuildRangeMask, mask, card, f + RNGOVL_STK_QUERY, 0);
    /* the first / last row with a cell in the middle three columns */
    s32 first = -1, last = -1;
    for (s32 r = 0; r < 9; r++)
        for (u32 k = 0; k < 3; k++)
            if ((int8_t)mem_read8(ctx, mask + 9 * (u32)r + 3 + k) != 0) { if (first == -1) first = r; last = r; break; }
    /* the layout point: its height in f29, the origin and height on the stack */
    R_LFS(29, rd(ctx, el + RNGOVL_ELEM_POINTS) + idx * RNGOVL_POINT_SIZE + RNGOVL_POINT_HEIGHT);
    R_LFS(0, GUEST_R2 - RNGOVL_POOL_ZERO); R_STFS(0, f + RNGOVL_STK_ORIGIN); R_STFS(0, f + RNGOVL_STK_ORIGIN_Y);
    R_LFS(0, el + RNGOVL_ELEM_HEIGHT); R_STFS(0, f + RNGOVL_STK_ORIGIN_H);
    /* a range of just the two front rows reaching row 8: one strip glyph */
    if (last == 8 && first >= 0 && first <= 1) {
        guest_call(ctx, PSO3_CardGlyph_GetSize, RNGOVL_KIND, RNGOVL_GLYPH_STRIP, f + RNGOVL_STK_SIZE_W, f + RNGOVL_STK_SIZE_H);
        if (idx == RNGOVL_POINT_BOTTOM) { R_LFS(0, f + RNGOVL_STK_SIZE_H); R_FSUBS(0, 29, 0); R_STFS(0, f + RNGOVL_STK_ORIGIN_Y); }
        mem_write32(ctx, f + 8, 0); mem_write32(ctx, f + 0xC, 1); mem_write32(ctx, f + 0x10, 0);
        R_LFS(1, GUEST_R2 - RNGOVL_POOL_ONE); R_FMR(2, 1);
        guest_call(ctx, PSO3_TCardModTex_DrawCardSprite, f + RNGOVL_STK_ORIGIN, rgba, RNGOVL_KIND, RNGOVL_GLYPH_STRIP, 1, 1, f + RNGOVL_STK_SIZE_W, f + RNGOVL_STK_SIZE_H);
        goto out;
    }
    /* otherwise the cell grid: rows first (at most 3) to last (at least 5) */
    if (first < 0) first = 3;
    if (last < 5) last = 5;
    ctx->gpr[26] = (u32)first; ctx->gpr[25] = (u32)last;
    if (idx == RNGOVL_POINT_BOTTOM) {
        mem_write32(ctx, f + 0xC0, 0x43300000u); mem_write32(ctx, f + 0xC4, (u32)(last - first + 1) ^ 0x80000000u);
        ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_Q);
        R_LFS(2, GUEST_R2 - RNGOVL_POOL_CELL);
        ctx->fpr[0] = lfd_at(ctx, f + 0xC0);
        R_FSUBS(0, 0, 1);
        ctx->fpr[0] = fnmsubs_x(ctx, ctx->fpr[2], ctx->fpr[0], ctx->fpr[29]);
        R_STFS(0, f + RNGOVL_STK_ORIGIN_Y);
    }
    /* one CardDraw state for all the glyphs */
    guest_call(ctx, PSO3_Vec4i_Zero, f + RNGOVL_STK_STATE);
    R_LFS(30, GUEST_R2 - RNGOVL_POOL_CELL);
    ctx->fpr[31] = lfd_at(ctx, GAME_MAGIC_S32_Q);
    /* the backing glyphs */
    for (s32 j = 3; j <= 5; j++) {
        mem_write32(ctx, f + 0xC0, 0x43300000u); mem_write32(ctx, f + 0xC4, (u32)(5 - j) ^ 0x80000000u);
        ctx->fpr[0] = lfd_at(ctx, f + 0xC0); R_FSUBS(0, 0, 31); R_FMULS(29, 30, 0);
        for (s32 r = first; r <= last; r++) {
            if (!(r > 2 || (int8_t)mem_read8(ctx, mask + 9 * (u32)r + (u32)j) != 0)) continue;
            mem_write32(ctx, f + 0xC4, (u32)(r - first) ^ 0x80000000u); mem_write32(ctx, f + 0xC0, 0x43300000u);
            R_LFS(0, f + RNGOVL_STK_ORIGIN); R_FADDS(5, 29, 0);
            R_LFS(4, GUEST_R2 - RNGOVL_POOL_CELL);
            ctx->fpr[0] = lfd_at(ctx, f + 0xC0); ctx->fpr[1] = lfd_at(ctx, GAME_MAGIC_S32_Q);
            R_LFS(2, f + RNGOVL_STK_ORIGIN_Y); R_FSUBS(3, 0, 1);
            R_LFS(1, f + RNGOVL_STK_ORIGIN_H); R_LFS(0, GUEST_R2 - RNGOVL_POOL_Z_EPS);
            R_STFS(5, f + RNGOVL_STK_GLYPH);
            R_FSUBS(0, 1, 0);
            R_FMADDS(2, 4, 3, 2); R_STFS(2, f + RNGOVL_STK_GLYPH_Y); R_STFS(0, f + RNGOVL_STK_GLYPH_Z);
            ro_glyph(ctx, f, f + RNGOVL_STK_GLYPH, rgba, RNGOVL_GLYPH_BACK, 0, 0, f + RNGOVL_STK_STATE);
        }
    }
    /* the cell glyphs: in range, own cell or empty */
    for (s32 j = 3; j <= 5; j++) {
        for (s32 r = first; r <= last; r++) {
            const int in = (int8_t)mem_read8(ctx, mask + 9 * (u32)r + (u32)j) != 0;
            if (!(r > 2 || in)) continue;
            const u32 g = in ? RNGOVL_GLYPH_IN_RANGE : (j == 4 && r == 4 ? RNGOVL_GLYPH_SELF : RNGOVL_GLYPH_EMPTY);
            mem_write32(ctx, f + 0xC0, 0x43300000u); mem_write32(ctx, f + 0xC4, (u32)(5 - j) ^ 0x80000000u);
            mem_write32(ctx, f + 0xB8, 0x43300000u); mem_write32(ctx, f + 0xBC, (u32)(r - first) ^ 0x80000000u);
            R_LFS(0, f + RNGOVL_STK_ORIGIN_H);
            ctx->fpr[5] = lfd_at(ctx, GAME_MAGIC_S32_Q);
            ctx->fpr[1] = lfd_at(ctx, f + 0xC0); R_FSUBS(4, 1, 5);
            R_LFS(6, GUEST_R2 - RNGOVL_POOL_CELL); R_LFS(3, f + RNGOVL_STK_ORIGIN);
            ctx->fpr[2] = lfd_at(ctx, f + 0xB8);
            R_FMADDS(4, 6, 4, 3);
            R_LFS(1, f + RNGOVL_STK_ORIGIN_Y); R_FSUBS(2, 2, 5);
            R_STFS(0, f + RNGOVL_STK_GLYPH_Z);
            R_LFS(5, GAME_RANGE_GLYPH_OFFSET); R_LFS(3, GAME_RANGE_GLYPH_OFFSET + 4);
            R_FMADDS(0, 6, 2, 1);
            R_FADDS(4, 5, 4); R_FADDS(0, 3, 0);
            R_STFS(4, f + RNGOVL_STK_GLYPH); R_STFS(0, f + RNGOVL_STK_GLYPH_Y);
            ro_glyph(ctx, f, f + RNGOVL_STK_GLYPH, rgba, g, 0, 0, f + RNGOVL_STK_STATE);
        }
    }
    /* close the CardDraw state */
    guest_call(ctx, PSO3_CardDraw_EndState, f + RNGOVL_STK_STATE);
out:
    for (u32 i = 0; i < 3; i++) { ctx->ps1[29 + i] = g_f32(ctx, f + 0xF0 + 0x10 * i + 0xC); ctx->fpr[29 + i] = sv[i]; }
    lmw(ctx, 24, s);
    port_frame_leave(ctx, 0x120);
}

/* PSO3_AnimScript_EvalAndCallPair(self) (original: 0x8011BC84): the per-frame evaluation of the
 * animation scripts, over GAME_ANIM_SCRIPT_MGR only while GAME_ANIM_SCRIPT_MGR_ON. The manager:
 * the s16 count at +0x8 and the record table pointer at +0x10 (records 0x34 apart). First a reset
 * pass over every record's two item lists (record+0x20, the 0x10-byte entries, count record+0x28,
 * a flags word at entry+0xC; record+0x24, the 0x20-byte entries, count record+0x2C, flags at
 * entry+0x1C) clears ONLY the done bit (value 0x20000) from each flags word - the mask
 * rlwinm r0, r0, 0, 0xf, 0xd is WRAPPED (mb 15 > me 13), it does not keep "bits 15..29".
 * Then the evaluation pass over the same two lists through as_item (the deref 0x8011B92C for the
 * first list, 0x8011B90C for the second). The function ends with PPCSync (a no-op barrier in the
 * SDK; not re-issued here - the ports never write cache-incoherent memory). r3 at return = the
 * manager pointer of the last loop test (0 for a null manager, `self` with the gate off); f0-f2 as
 * the last pair tick / callee left them. Fixed 2026-11-17: the handle path called Pair_CallBoth on
 * every evaluation, the original only when the handle's counter drops below 0 (verified 0 of 67
 * calls differing, card lobby 1 teleport; ports ON/OFF GX digests equal for 0F000F and 010009). */
void port_AnimScript_EvalAndCallPair(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x50);
    u32 s[7];
    stmw(ctx, f + 0x34, 25, s);
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("PSO_ANIM_DEBUG") ? (int)strtol(getenv("PSO_ANIM_DEBUG"), 0, 0) : 0;
    if (rd(ctx, GAME_ANIM_SCRIPT_MGR_ON) != 0 && rd(ctx, GAME_ANIM_SCRIPT_MGR) != 0) {
        /* as the original: the record table base is read once per pass (r4 / r30 step by 0x34), but the
         * manager pointer and its count are re-read at every loop test (0x8011BD20, 0x8011C080) - what an
         * item's calls do to the manager changes how many records the pass visits */
        #define AS_MCOUNT() ((s32)(s16)mem_read16(ctx, rd(ctx, GAME_ANIM_SCRIPT_MGR) + ANIMMGR_COUNT))
        u32 base = rd(ctx, rd(ctx, GAME_ANIM_SCRIPT_MGR) + ANIMMGR_RECORDS);
        /* pass 1: clear the done bit of every item of every record */
        if (dbg != 1)
        for (s32 i = 0; i < AS_MCOUNT(); i++) {
            const u32 rec = base + (u32)i * ANIMREC_SIZE;
            u32 list = rd(ctx, rec + ANIMREC_LIST_A);
            for (s32 j = 0; j < (s32)rd(ctx, rec + ANIMREC_COUNT_A); j++, list += ANIMITEM_A_SIZE)
                mem_write32(ctx, list + ANIMITEM_A_FLAGS, mem_read32(ctx, list + ANIMITEM_A_FLAGS) & ~ANIM_DONE_BIT);
            list = rd(ctx, rec + ANIMREC_LIST_B);
            for (s32 j = 0; j < (s32)rd(ctx, rec + ANIMREC_COUNT_B); j++, list += ANIMITEM_B_SIZE)
                mem_write32(ctx, list + ANIMITEM_B_FLAGS, mem_read32(ctx, list + ANIMITEM_B_FLAGS) & ~ANIM_DONE_BIT);
        }
        base = rd(ctx, rd(ctx, GAME_ANIM_SCRIPT_MGR) + ANIMMGR_RECORDS);
        /* pass 2: evaluate the items of both lists of every record */
        if (dbg != 6)
        for (s32 i = 0; i < AS_MCOUNT(); i++) {
            const u32 rec = base + (u32)i * ANIMREC_SIZE;
            {
                u32 list = rd(ctx, rec + ANIMREC_LIST_A);
                for (s32 j = 0; j < (s32)rd(ctx, rec + ANIMREC_COUNT_A); j++, list += ANIMITEM_A_SIZE)
                    as_item(ctx, self, f, list, dbg, ANIMITEM_A_FLAGS, ANIMITEM_A_PAIR, PSO3_GetPtrOrDoubleDeref);
            }
            {
                u32 list = rd(ctx, rec + ANIMREC_LIST_B);
                for (s32 j = 0; j < (s32)rd(ctx, rec + ANIMREC_COUNT_B); j++, list += ANIMITEM_B_SIZE)
                    as_item(ctx, self, f, list, dbg, ANIMITEM_B_FLAGS, ANIMITEM_B_PAIR, PSO3_Object_GetIndirect);
            }
        }
        #undef AS_MCOUNT
        /* r3 at return = the manager pointer of the last loop test (0x8011C080; PPCSync's `sc` keeps it) */
        ctx->gpr[3] = rd(ctx, GAME_ANIM_SCRIPT_MGR);
    } else if (rd(ctx, GAME_ANIM_SCRIPT_MGR_ON) != 0) {
        ctx->gpr[3] = 0;                                 /* the null manager it tested */
    }
    lmw(ctx, 25, s);
    port_frame_leave(ctx, 0x50);
}
