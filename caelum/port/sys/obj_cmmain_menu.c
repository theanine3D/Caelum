#include "enhance_ar.h"
/* Batch77 readable ports: Options control update, window entry builder, snapshot, character-create menus and updates (last batch of the 1108 queue) (pso_ep3_ports_batch77.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static u32 q77_g1_fctiwz_stfd(CPUState* ctx, unsigned src, u32 at) {
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[src], true, &converted)) {
        union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
    }
    union {double d; u64 u;} bits = {ctx->fpr[0]};
    g_w32(ctx, at, (u32)(bits.u >> 32)); g_w32(ctx, at + 4, (u32)bits.u);
    return g_u32(ctx, at + 4);
}

/* helper from draft 4 */
static void q77_g4_restfpr(CPUState* c, unsigned r, double f, double p) { c->fpr[r] = f; c->ps1[r] = p; }

/* helper from draft 4 */
static u64 q77_g4_fctiwz(CPUState* c, double v) {
    u64 bits;
    if (ppc_fctiw(c, v, true, &bits)) return bits;
    union { double d; u64 u; } x = { v };
    return x.u;
}
static double q77_g4_fma(CPUState* c, double a, double b, double add, double old) {
    double v;
    return ppc_fma(c, a, b, add, true, false, false, &v) ? v : old;
}
/* one of the three random 8-bit color components at self+off (the rand/bias/fctiwz sequence) */
static void q77_g4_rnd8(CPUState* ctx, u32 sp, u32 field, u32 randOff, u32 hiOff, u32 valOff, u32 hi2Off, u32 outOff) {
    const u32 rnd = guest_call(ctx, SDK_rand);
    const s32 cur = g_s16(ctx, field);
    g_w32(ctx, sp + randOff, rnd ^ 0x80000000u);
    const u32 r0 = (u32)(cur + 0x40);
    const double f4 = read_f64(ctx, G_AUTOMK_I2D_MAGIC);   /* lis -0x7fc0; lfd 0x7e10 */
    g_w32(ctx, sp + hiOff, 0x43300000u);
    double f2 = g_f32(ctx, GUEST_R2 - 0x5650);
    double f0 = read_f64(ctx, sp + hiOff);
    g_w32(ctx, sp + valOff, r0 ^ 0x80000000u);
    const double f3 = (float)(f0 - f4);
    const double f1 = g_f32(ctx, GUEST_R2 - 0x564C);
    g_w32(ctx, sp + hi2Off, 0x43300000u);
    f0 = read_f64(ctx, sp + hi2Off);
    f2 = (float)(f2 * f3);
    f0 = (float)(f0 - f4);
    f0 = q77_g4_fma(ctx, f1, f2, f0, f0);
    const u64 bits = q77_g4_fctiwz(ctx, f0);
    g_w32(ctx, sp + outOff, (u32)(bits >> 32)); g_w32(ctx, sp + outOff + 4, (u32)bits);
    g_w16(ctx, field, (u16)((u32)bits & 0xFF));
}
/* one float drift at self+field (0x30 / 0x34); returns f1 constant as left in the register */
static void q77_g4_drift(CPUState* ctx, u32 sp, u32 field) {
    const u32 rnd = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + 0x5C, rnd ^ 0x80000000u);
    const double f1 = read_f64(ctx, G_AUTOMK_I2D_MAGIC);
    g_w32(ctx, sp + 0x58, 0x43300000u);
    double f4 = g_f32(ctx, GUEST_R2 - 0x5650);
    double f0 = read_f64(ctx, sp + 0x58);
    const double f3 = g_f32(ctx, GUEST_R2 - 0x567C);
    const double f5 = (float)(f0 - f1);
    double f2 = g_f32(ctx, GUEST_R2 - 0x5648);
    f0 = g_f32(ctx, field);
    const double lim = g_f32(ctx, GUEST_R2 - 0x56D4);
    set_fpr(ctx, 1, lim);
    f4 = (float)(f4 * f5);
    f2 = q77_g4_fma(ctx, f3, f4, f2, f2);
    f0 = (float)(f0 + f2);
    write_f32(ctx, field, f0);
    if (f0 >= lim) {   /* cror eq,gt,eq ; bne */
        f0 = g_f32(ctx, field);
        f0 = (float)(f0 - lim);
        write_f32(ctx, field, f0);
    }
}

/* helper from draft 5 */
/* ---- group 5 helpers ---- */
/* TObject: the vtable pointer sits at +0x18; vtable slots (byte offsets into the vtable) */
enum {
    TOBJ_VTABLE = 0x18,
    TVT_DESTROY = 0x08,   /* destroy(obj, delete_flag) */
    TVT_UPDATE = 0x0C,
    TVT_RENDER = 0x10,
    NETVT_SEND = 0x28     /* network object: send(obj, data, size) */
};
/* call vtable method `off` of the object (vtable at obj+0x18) with r3 = obj, r4 = a4 */
static u32 q77_g5_vc(CPUState* c, u32 obj, u32 off, u32 a4) {
    const u32 method = g_u32(c, g_u32(c, obj + TOBJ_VTABLE) + off);
    c->gpr[12] = method; c->ctr = method;
    return guest_call(c, method, obj, a4);
}
/* same, r4 left as it is (the original does not set it) */
static u32 q77_g5_vc0(CPUState* c, u32 obj, u32 off) {
    const u32 method = g_u32(c, g_u32(c, obj + TOBJ_VTABLE) + off);
    c->gpr[12] = method; c->ctr = method;
    return guest_call(c, method, obj);
}
static void q77_g5_ls(CPUState* c, unsigned r, u32 a) { set_fpr(c, r, g_f32(c, a)); }                    /* lfs */
static void q77_g5_fadds(CPUState* c, unsigned d, unsigned a, unsigned b) { set_fpr(c, d, (float)(c->fpr[a] + c->fpr[b])); }
static void q77_g5_fsubs(CPUState* c, unsigned d, unsigned a, unsigned b) { set_fpr(c, d, (float)(c->fpr[a] - c->fpr[b])); }
static void q77_g5_fmuls(CPUState* c, unsigned d, unsigned a, unsigned b) { set_fpr(c, d, (float)(c->fpr[a] * c->fpr[b])); }
static void q77_g5_restore_f(CPUState* c, unsigned r, double v, double paired) { c->fpr[r] = v; c->ps1[r] = (float)paired; }

/* helper from draft 5 */
/* TObjPlayer fields (offsets from the player object) used by the PK editor action checks */
enum {
    PKE_PLY_TECHS = 0x428,   /* player: technique level list */
    PKE_PLY_FLAGS_4AC = 0x4AC,
    PKE_PLY_TP = 0x32E,      /* s16 current technique points */
    PLAYER_INVENTORY = 0xD00 /* -> inventory object */
};
static u32 q77_g5_isvalid(CPUState* ctx, u32 self, u32 arg4, u32 arg5, u32 sp) {
    u32 r3;
    const u32 kind = arg4 & 0xFF;
    const u32 sub = arg5 & 0xFF;
    enum { L_DEFAULT, L_FLAGCHK };
    int next = L_DEFAULT;
    switch (kind) {
    case 0: return 0;
    case 1: return 1;
    case 2:
        if (sub == 2) {
            const u32 k = guest_call(ctx, PSO3_Item_GetSlotKind6, self);
            if (k == 0) return 0;
            if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_Thunk, k) == 0) return 0;
        }
        next = L_FLAGCHK;
        break;
    case 3:
        if (guest_call(ctx, PSO3_PlySlotList10_GetFirstTechIfNotFF2, self + PKE_PLY_TECHS, sub) != 0) return 0;
        next = L_FLAGCHK;
        break;
    case 4: {
        guest_call(ctx, PSO3_ClearCardEventData, sp + 8);
        const u32 r31 = sub;
        g_w8(ctx, sp + 8, 3);
        if (r31 <= 0xC) {
            switch (r31) {
            case 0: g_w8(ctx, sp + 9, 0); g_w8(ctx, sp + 0xA, 0); break;
            case 1: g_w8(ctx, sp + 9, 0); g_w8(ctx, sp + 0xA, 1); break;
            case 2: g_w8(ctx, sp + 9, 0); g_w8(ctx, sp + 0xA, 2); break;
            case 3: if (guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) return 0; g_w8(ctx, sp + 9, 1); g_w8(ctx, sp + 0xA, 0); break;
            case 4: if (guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) return 0; g_w8(ctx, sp + 9, 1); g_w8(ctx, sp + 0xA, 1); break;
            case 5: if (guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) return 0; g_w8(ctx, sp + 9, 1); g_w8(ctx, sp + 0xA, 2); break;
            case 6: if (guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) return 0; g_w8(ctx, sp + 9, 6); g_w8(ctx, sp + 0xA, 0); break;
            case 7: if (guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) return 0; g_w8(ctx, sp + 9, 6); g_w8(ctx, sp + 0xA, 1); break;
            case 8: g_w8(ctx, sp + 9, 3); break;
            case 9: g_w8(ctx, sp + 9, 4); break;
            case 10: g_w8(ctx, sp + 9, 5); break;
            case 11: g_w8(ctx, sp + 9, 7); break;
            case 12: if (guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) return 0; g_w8(ctx, sp + 9, 8); break;
            }
        }
        int to_flag = 0;
        if (sub < 0xD || sub > 0x10) {
            r3 = guest_call(ctx, PSO3_TObjPlayer_SetGlobal5580AndUpdate1C4, g_u32(ctx, self + PLAYER_INVENTORY), sp + 8);
            if (r3 == 0) return 0;
            to_flag = 1;
        } else {
            if (guest_call(ctx, PSO3_Scene_IsSubInList803f02e4) != 0) return 0;
            u32 q = 0xFFFFFFFFu;                  /* class table query index, 0xFFFFFFFF: goto flag check */
            if (r31 == 0xF) q = 2;
            else if (r31 >= 0xF) { if (r31 < 0x11) q = 3; }
            else if (r31 == 0xD) q = 0;
            else if (r31 > 0xD) q = 1;
            if (q != 0xFFFFFFFFu) {
                if (guest_call(ctx, PSO3_TPlyPKEditor_ClassTable_Query, self, q) != 0) return 0;
                r3 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
                if (guest_call(ctx, PSO3_ShortCut_Invoke_ThunkD, r3 & 0xFFFF) == 0) return 0;
            }
            to_flag = 1;
        }
        (void)to_flag;
        next = L_FLAGCHK;
        break;
    }
    case 5: {
        const s8 want = (s8)guest_call(ctx, PSO3_Global_ReturnMinus1C);
        const s8 have = (s8)guest_call(ctx, PSO3_Object_GetByteAt44, self + PKE_PLY_FLAGS_4AC, sub);
        if (have == want) return 0;
        next = L_DEFAULT;
        break;
    }
    case 6: next = L_DEFAULT; break;
    case 7: return 1;
    default: next = L_DEFAULT; break;
    }
    if (next == L_FLAGCHK) {
        if (guest_call(ctx, PSO3_TObj_HasFlag334_100, self) != 0) return 1;
    }
    r3 = guest_call(ctx, PSO3_TPlyPKEditor_ActionEntry_IsUsableNow, self, arg4, arg5);
    return r3 != 0;
}

/* Snapshot: globals, float constants, addresses and stack slots (frame 0x120 bytes). */
#define SNAP_REQUEST_FLAGS SMALL_DATA(-0x5D38)    /* byte: 1 / 2 = the shortcut was pressed with pad bit 0x4 / 0x400 last frame (pending capture) */
#define SNAP_COOLDOWN SMALL_DATA(-0x5D2C)         /* s32: frames until the next snapshot is allowed (0x12C = 300 after a press) */
#define SNAP_PAD_STATE G_SNAP_PAD_STATE                /* pad record the shortcut buttons are tested on */
#define SNAP_CAPTURE_TEX G_SNAP_CAPTURE_TEX              /* texture the framebuffer is captured into */
#define SNAP_TMPBUF_KEY G_SNAP_TMPBUF_KEY               /* key of the temporary 0x181A0-byte save buffer */
#define SNAP_STR_GAME_NAME G_SNAP_STR_GAME_NAME            /* "PSO EPISODE III": memory-card file title */
#define SNAP_STR_FILE_COMMENT G_SNAP_STR_FILE_COMMENT         /* "SNAPSHOT_FILE": memory-card file comment */
#define SNAP_BANNER_DATA G_SNAP_BANNER_DATA              /* 0x10 bytes copied into the card file info */
#define SNAP_STR_CARD_FILE G_SNAP_STR_CARD_FILE            /* "PSO3_SCREEN": memory-card file name */
#define SNAP_PROGRESS_START (GUEST_R2 - 0x7CA4)   /* f32 0.0: progress overlay start */
#define SNAP_PROGRESS_MAX (GUEST_R2 - 0x7CA0)     /* f32 60.0: progress overlay end */
#define SNAP_F32_192 (GUEST_R2 - 0x7CB4)          /* f32 192.0 */
#define SNAP_F32_144 (GUEST_R2 - 0x7CB0)          /* f32 144.0 */
#define SNAP_F32_256 (GUEST_R2 - 0x7C98)          /* f32 256.0 */
#define SNAP_PROGRESS_STEP (GUEST_R2 - 0x7C9C)    /* f32 1.0: progress added per frame */
enum {
    SNAP_STK_ERR_PAD_400 = 0x8,     /* out: memory-card error code from ScreenShot_CheckCard (pad bit 0x400 path) */
    SNAP_STK_ERR_PAD_4 = 0xC,       /* same (pad bit 0x4 path) */
    SNAP_STK_SIZE_A_W = 0x10,       /* f32 256.0 (with +4: 192.0): size of the quad drawn from the capture */
    SNAP_STK_SIZE_A_H = 0x14,
    SNAP_STK_SIZE_B_W = 0x18,       /* f32 192.0 (with +4: 144.0) */
    SNAP_STK_SIZE_B_H = 0x1C,
    SNAP_STK_NET_REC = 0x20,        /* small record sent to the server (kind 0xB2) */
    SNAP_STK_NET_SCENE = 0x24,
    SNAP_STK_NET_PAD = 0x25,
    SNAP_STK_NET_SEAT = 0x26,
    SNAP_STK_NET_CODE = 0x28,
    SNAP_STK_FILE_INFO = 0x2C,      /* memory-card file info: title (0x12 bytes) ... */
    SNAP_STK_FILE_COMMENT = 0x3E,   /* ... then the comment string */
    SNAP_STK_FILE_BANNER = 0x60,    /* 0x10 bytes of banner data */
    SNAP_STK_DATA_PTR = 0x84,       /* pointer to the file data */
    SNAP_STK_DATA_SIZE = 0x88,      /* size of the file data (0x1818C) */
    SNAP_STK_FCTIW_HI = 0x90,       /* scratch for the float -> int conversion */
    SNAP_STK_FCTIW_LO = 0x94
};

/** 8002B534 PSO3_Snapshot_CaptureAndSave (434 instructions). Takes a screenshot on the pad shortcut. Phase 1 (button seen): remembers which button in SNAP_REQUEST_FLAGS and checks the card. Phase 2 (next frame): captures the framebuffer, builds the save file (image, player list, ratings), sends a notice to the server, writes the file to the memory card and shows a progress overlay while the write runs. Returns 1 when the capture was written (or the player is in a counter), else 0. */
void port_Snapshot_CaptureAndSave(CPUState* ctx) {
    u32 savedGpr[10];
    f64 savedFpr[6], savedPs1[6];
    for (unsigned i = 0; i < 10; i++) savedGpr[i] = ctx->gpr[22 + i];
    for (unsigned i = 0; i < 6; i++) { savedFpr[i] = ctx->fpr[26 + i]; savedPs1[i] = ctx->ps1[26 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x120);
    u32 ret = 0;
    u32 r22, r23, r24, r25, r26, r27, r28, r29, r30, r31;
    u32 scene, flag;

    /* Step 1: refuse (return 0) while a snapshot makes no sense: some lobby states, the cooldown, a battle stage, or while the card or screen is busy. */
    scene = guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8);
    if ((s32)scene == 0xF) {
        if (guest_call(ctx, PSO3_Scene_IsSubInList803f02e4) != 0) goto out;
        if (guest_call(ctx, PSO3_GetGlobal54A8_8001FAA0) != 0) goto out;
        if (guest_call(ctx, PSO3_Global_Get5454) != 0) goto out;
    }
    if (g_u8(ctx, SNAP_REQUEST_FLAGS) == 0) {
        const s32 cnt = g_s32(ctx, SNAP_COOLDOWN);
        if (cnt > 0) { g_w32(ctx, SNAP_COOLDOWN, (u32)(cnt - 1)); goto out; }
    }
    if (g_u32(ctx, G_STORY_MODE_WORD_EZ) == 1) {
        if ((s32)guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) goto out;
    }
    r22 = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
    if (r22 != 0) {
        if ((s32)guest_call(ctx, PSO3_Lobby_IsCounterFree, r22) == 1) { ret = 1; goto out; }
    }
    if ((s32)guest_call(ctx, PSO3_MemCard_Probe, 0) == 0) goto out;
    if (guest_call(ctx, PSO3_Global_Get5190) != 0) goto out;
    if ((s32)guest_call(ctx, PSO3_Global_TestBit10) != 0) goto out;
    if ((s32)guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) goto out;
    if ((s32)guest_call(ctx, PSO3_MemCard_GetOpState) != 0) goto out;
    /* Step 2: read the shortcut. While the held-test passes, animate the capture hint; otherwise nothing is pending. */
    r29 = guest_call(ctx, PSO3_Nj_GetPeripheral_8038D318, 0x12);
    if ((s32)guest_call(ctx, PSO3_Pad_IsHeld, SNAP_PAD_STATE /* lis -0x7fb6; addi 0x2ac8; addi 0x110 */, 0x20000u) != 0) {
        if (g_u8(ctx, SNAP_REQUEST_FLAGS) == 0) {
            guest_call(ctx, PSO3_Snapshot_UpdateAnimOffsets);
            guest_call(ctx, PSO3_Ui_DrawBlendedSprite);
        }
    } else {
        if (g_u8(ctx, SNAP_REQUEST_FLAGS) == 0) goto out;
    }
    /* Step 3: no pending request yet: look at the pad buttons, start the cooldown, check the card and remember the button. */
    flag = g_u8(ctx, SNAP_REQUEST_FLAGS);
    if (flag == 0) {
        const u32 pad = g_u32(ctx, r29 + 8);
        if (pad & 4) {
            g_w32(ctx, SNAP_COOLDOWN, 0x12C);
            if ((s32)guest_call(ctx, PSO3_ScreenShot_CheckCard, 0, sp + SNAP_STK_ERR_PAD_4) == 0) {
                guest_call(ctx, PSO3_MemCardError_ShowBlocking, g_u32(ctx, sp + SNAP_STK_ERR_PAD_4));
                goto out;
            }
            if ((s32)guest_call(ctx, PSO3_Loading_WaitWithProgressFrames) != 0) g_w8(ctx, SNAP_REQUEST_FLAGS, g_u8(ctx, SNAP_REQUEST_FLAGS) | 1);
            else g_w8(ctx, SNAP_REQUEST_FLAGS, 0);
        } else if (pad & 0x400) {
            g_w32(ctx, SNAP_COOLDOWN, 0x12C);
            if ((s32)guest_call(ctx, PSO3_ScreenShot_CheckCard, 0, sp + SNAP_STK_ERR_PAD_400) == 0) {
                guest_call(ctx, PSO3_MemCardError_ShowBlocking, g_u32(ctx, sp + SNAP_STK_ERR_PAD_400));
                goto out;
            }
            if ((s32)guest_call(ctx, PSO3_Loading_WaitWithProgressFrames) != 0) g_w8(ctx, SNAP_REQUEST_FLAGS, g_u8(ctx, SNAP_REQUEST_FLAGS) | 2);
            else g_w8(ctx, SNAP_REQUEST_FLAGS, 0);
        } else {
            g_w8(ctx, SNAP_REQUEST_FLAGS, 0);
        }
        goto out;
    }
    /* Step 4: a request is pending: capture the framebuffer into the texture (copy filter off meanwhile) and end the frame. */
    r28 = (flag & 1) ^ 1;
    g_w8(ctx, SNAP_REQUEST_FLAGS, 0);
    r29 = guest_call(ctx, PSO3_Global_Get6730_802E931C);
    guest_call(ctx, PSO3_Gx_SetCopyFilterMode, 0);
    guest_call(ctx, PSO3_Gx_CaptureFramebufferToTexture, r28, SNAP_CAPTURE_TEX /* lis -0x7fbd; addi 0x5a9c */);
    guest_call(ctx, PSO3_Gx_SetCopyFilterMode, r29);
    guest_call(ctx, PSO3_Frame_End_800FC81C);
    if ((s32)guest_call(ctx, PSO3_GetGlobal5DDC_8001B7E0) == 0) goto out;

    /* Step 5: build the save file in a temporary buffer: header + image (0x18000 bytes) + player names and ratings. */
    r31 = guest_call(ctx, PSO3_TmpBuf_Alloc, SNAP_TMPBUF_KEY /* lis -0x7fbd; addi 0x5aa4 */);
    r28 = r31;
    g_w32(ctx, r28, 0);
    r29 = r28;
    r30 = r28;
    g_w16(ctx, r31 + 4, 0x100);
    r28 += 8;
    g_w16(ctx, r31 + 6, 0xC0);
    {
        const u32 src = guest_call(ctx, PSO3_Global_GetNested20);
        guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, r28, src, 0x18000u /* lis 2; addi -0x8000 */);
    }
    r28 += 0x20000;
    g_w8(ctx, r28 - 0x8000, 0x18);
    g_w8(ctx, r28 - 0x7FFF, 4);
    r28 -= 0x7FFE;
    r24 = r28 + 0x62;
    r27 = r28;
    r28 += 2;
    r26 = r28;
    r25 = r28 + 0x30;
    guest_call(ctx, SDK_memset, r24, 0, 0x120);
    r23 = guest_call(ctx, PSO3_FieldObjRegistry_CountLow) & 0xFFFFu;
    r22 = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, g_u32(ctx, G_GAME_HUD_SEAT));
    if (r22 != 0) {
        r26 = r28 + 4;
        g_w32(ctx, r28, 0);
        g_w32(ctx, r25, guest_call(ctx, PSO3_Status_GetRatingDisplay, r22));
        r25 += 4;
        {
            const u32 name = guest_call(ctx, PSO3_PlayerBattleCtx_GetName, r22);
            guest_call(ctx, SDK_strncpy, r24, name, 0x18);
        }
        r24 += 0x18;
    }
    for (r22 = 0; (s32)r22 < (s32)r23; r22++) {
        if ((s32)r22 == (s32)g_u32(ctx, G_GAME_HUD_SEAT)) continue;
        r28 = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, r22);
        if (r28 == 0) continue;
        g_w32(ctx, r26, 0);
        r26 += 4;
        g_w32(ctx, r25, guest_call(ctx, PSO3_Status_GetRatingDisplay, r28));
        r25 += 4;
        {
            const u32 name = guest_call(ctx, PSO3_PlayerBattleCtx_GetName, r28);
            guest_call(ctx, SDK_strncpy, r24, name, 0x18);
        }
        r24 += 0x18;
    }
    g_w16(ctx, r27, r23);   /* number of players listed */
    /* Step 6: fill in the card file info (title, comment, banner) and the checksum, then build the file. */
    guest_call(ctx, SDK_memset, sp + SNAP_STK_FILE_INFO, 0, 0x60);
    guest_call(ctx, SDK_strcpy, sp + SNAP_STK_FILE_INFO, SNAP_STR_GAME_NAME /* lis -0x7fbb; addi 0x5304 */);
    guest_call(ctx, SDK_strcpy, sp + SNAP_STK_FILE_COMMENT, SNAP_STR_FILE_COMMENT /* lis -0x7fc2; addi 0x73b8 */);
    guest_call(ctx, SDK_memmove, sp + SNAP_STK_FILE_BANNER, SNAP_BANNER_DATA /* lis -0x7fc2; addi 0x73dc */, 0x10);
    guest_call(ctx, PSO3_MemCard_SetFileBannerIcon, sp + SNAP_STK_FILE_INFO, 4);
    g_w16(ctx, sp + 0x78, 1);
    g_w16(ctx, sp + 0x7A, 1);
    g_w32(ctx, sp + 0x7C, 0);
    g_w16(ctx, sp + 0x80, 0);
    g_w32(ctx, sp + SNAP_STK_DATA_PTR, r30);
    g_w32(ctx, sp + SNAP_STK_DATA_SIZE, 0x1818Cu /* lis 2; addi -0x7e74 */);
    g_w32(ctx, r29, guest_call(ctx, PSO3_CRC32, r30, 0x1818Cu));
    guest_call(ctx, PSO3_MemCard_BuildFile, r31 + 0x181A0u /* addis 2; addi -0x7e60 */, sp + SNAP_STK_FILE_INFO, 0);
    guest_call(ctx, PSO3_Stub_Nop_CE, sp + SNAP_STK_FILE_INFO);
    /* Step 7: tell the server a snapshot was taken (scene, seat). */
    guest_call(ctx, PSO3_Record_InitKindB2, sp + SNAP_STK_NET_REC);
    {
        const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
        const u32 slot = g_u32(ctx, G_GAME_HUD_SEAT);
        g_w8(ctx, sp + SNAP_STK_NET_SCENE, sub);
        g_w8(ctx, sp + SNAP_STK_NET_PAD, 0);
        g_w16(ctx, sp + SNAP_STK_NET_SEAT, slot);
        g_w32(ctx, sp + SNAP_STK_NET_CODE, 0x51720u /* lis 5; addi 0x1720 */);
        guest_call(ctx, PSO3_Net_SendSwappedViaDispatch9, sp + SNAP_STK_NET_REC, 0, slot);
    }
    /* Step 8: write the file to the card; on failure show the card error. */
    if ((s32)guest_call(ctx, PSO3_ScreenShot_CheckCard, 0, 0) == 0) goto release;
    if ((s32)guest_call(ctx, PSO3_MemCard_WriteFileWithDate, 1, SNAP_STR_CARD_FILE /* lis -0x7fc2; addi 0x7398 */, r31 + 0x181A0u, 0xF) != 0) {
        guest_call(ctx, PSO3_MemCardError_ShowBlocking, (u32)-2);
        goto release;
    }
    {
        /* Step 9: progress overlay: redraw the captured picture every frame (with the progress bar) until the card write finishes. */
        f64 f26, f27, f28, f29, f30, f31;
        set_fpr(ctx, 26, g_f32(ctx, SNAP_PROGRESS_START));
        r22 = guest_call(ctx, PSO3_TDLGraph_Create);
        scene = guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8);
        if ((s32)scene == 0xF) guest_call(ctx, PSO3_TLobby_BeginPendingAction, 1);
        set_fpr(ctx, 27, g_f32(ctx, SNAP_PROGRESS_MAX));
        set_fpr(ctx, 29, g_f32(ctx, SNAP_F32_192));
        r29 = G_GAME_SPECIALCAM_OBJ; /* lis -0x7fb5; addi -0x5d6c */
        {
            u64 bits = 0;
            if (ppc_fctiw(ctx, ctx->fpr[27], true, &bits)) {
                union { u64 u; double d; } x = { bits };
                ctx->fpr[0] = ctx->ps1[0] = x.d;
                g_w32(ctx, sp + SNAP_STK_FCTIW_HI, (u32)(bits >> 32));
                g_w32(ctx, sp + SNAP_STK_FCTIW_LO, (u32)bits);
            }
        }
        set_fpr(ctx, 30, g_f32(ctx, SNAP_F32_144));
        set_fpr(ctx, 31, g_f32(ctx, SNAP_F32_256));
        set_fpr(ctx, 28, g_f32(ctx, SNAP_PROGRESS_STEP));
        r30 = g_u32(ctx, sp + SNAP_STK_FCTIW_LO);
        for (;;) {
            set_fpr(ctx, 26, (float)(ctx->fpr[26] + ctx->fpr[28]));
            if (ctx->fpr[26] > ctx->fpr[27]) ctx->fpr[26] = ctx->fpr[27];   /* fmr f26, f27 */
            guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            guest_call(ctx, PSO3_ObjLayer5070_UpdateLocked, r29);
            write_f32(ctx, sp + SNAP_STK_SIZE_B_W, ctx->fpr[29]);
            write_f32(ctx, sp + SNAP_STK_SIZE_B_H, ctx->fpr[30]);
            write_f32(ctx, sp + SNAP_STK_SIZE_A_W, ctx->fpr[31]);
            write_f32(ctx, sp + SNAP_STK_SIZE_A_H, ctx->fpr[29]);
            guest_call(ctx, PSO3_Fog_Disable_800FB938);
            guest_call(ctx, PSO3_Gx_DrawFramebufferTexQuad, (u32)-1, sp + SNAP_STK_SIZE_B_W, sp + SNAP_STK_SIZE_A_W, 1);
            if (r22 != 0) {
                u64 bits = 0;
                u32 m;
                if (ppc_fctiw(ctx, ctx->fpr[26], true, &bits)) {
                    union { u64 u; double d; } x = { bits };
                    ctx->fpr[0] = ctx->ps1[0] = x.d;
                    g_w32(ctx, sp + SNAP_STK_FCTIW_HI, (u32)(bits >> 32));
                    g_w32(ctx, sp + SNAP_STK_FCTIW_LO, (u32)bits);
                }
                guest_call(ctx, PSO3_TDLGraph_ReportProgress, g_u32(ctx, sp + SNAP_STK_FCTIW_LO), r30);
                m = g_u32(ctx, g_u32(ctx, r22 + TOBJ_VTABLE) + TVT_UPDATE);
                ctx->gpr[12] = m; ctx->ctr = m;
                guest_call(ctx, m, r22);
                m = g_u32(ctx, g_u32(ctx, r22 + TOBJ_VTABLE) + TVT_RENDER);
                ctx->gpr[12] = m; ctx->ctr = m;
                guest_call(ctx, m, r22);
            }
            guest_call(ctx, PSO3_ScreenFlash_UpdatePulse, 1);
            guest_call(ctx, PSO3_ScreenFlash_Draw);
            guest_call(ctx, PSO3_Fog_Enable_800FB95C);
            guest_call(ctx, PSO3_Frame_End_800FC81C);
            if (guest_call(ctx, PSO3_MemCard_FinishAndClose, 1) != 0xFFFFFFFFu) break;
        }
        (void)f26; (void)f27; (void)f28; (void)f29; (void)f30; (void)f31;
        if (guest_call(ctx, PSO3_MemCard_GetLastStatus, 1) == 0xFFFFFF81u) guest_call(ctx, PSO3_MemCardError_ShowBlocking, (u32)-2);
        if (r22 != 0) {
            const u32 m = g_u32(ctx, g_u32(ctx, r22 + TOBJ_VTABLE) + TVT_DESTROY);
            ctx->gpr[12] = m; ctx->ctr = m;
            guest_call(ctx, m, r22, 1);
        }
        scene = guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8);
        if ((s32)scene == 0xF) guest_call(ctx, PSO3_TLobby_ResolvePendingAction);
        guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    }
    /* Step 10: release the temporary buffer; return 1 (snapshot handled). */
release:
    guest_call(ctx, PSO3_TmpBuf_ReleaseByKey, SNAP_TMPBUF_KEY);
    ret = 1;
out:
    ctx->gpr[3] = ret;
    for (unsigned i = 0; i < 10; i++) ctx->gpr[22 + i] = savedGpr[i];
    for (unsigned i = 0; i < 6; i++) { ctx->fpr[26 + i] = savedFpr[i]; ctx->ps1[26 + i] = savedPs1[i]; }
    port_frame_leave(ctx, 0x120);
}

/* TObjControl: fields of the control object, of the controlled object and of its action record. */
enum {
    CTRL_TARGET = 0x14,          /* the controlled object (0: this control deletes itself) */
    CTRL_ACTION_STATE = 0x1C,    /* s16: 0 = the object has an action record, 2 = it has none */
    CTRLOBJ_FLAGS = 0x30,
    CTRLOBJ_POS = 0x38,          /* position (radar marker) */
    CTRLOBJ_ACTION_REC = 0x314,  /* current action record (0 = none) */
    CTRLREC_FLAGS = 0x8,         /* bit 4: the action calls vtable slot 0xF0 directly */
    CTRLREC_VALUE = 0x24         /* f32 compared with 0.1 to choose slot 0xE8 / 0xEC */
};
#define CTRLOBJ_BUSY_FLAGS 0x00600000u   /* flag bits that keep the object from starting a new action */
#define CTRL_RADAR_MARKER_ID 0xFFFFA24Cu /* radar marker kind added when a state method reports "done" */
#define CTRL_F32_0_1 (GUEST_R2 - 0x76B8) /* f32 0.1 */

/** 80049A58 PSO3_TObjControl_Update (213 instructions). Per-frame update of a control object: runs the controlled object's state methods (vtable calls through q77_g5_vc0, slot offsets as in the game) and then picks the next action method from the object's action record. */
void port_TObjControl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    const u32 obj = g_u32(ctx, self + CTRL_TARGET);
    ctx->gpr[31] = obj;
    /* No controlled object any more: this control deletes itself. */
    if (obj == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else if (guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) != 0) {
        /* global state active and mode not 2 or 4: leave the object alone this frame */
    } else if (q77_g5_vc0(ctx, obj, 0x84) != 0) {
        /* object is finished (slot 0x84): clear flag 8 and call its finish method (slot 0xFC) */
        guest_call(ctx, PSO3_TObjControl_ClearFlag8, obj);
        q77_g5_vc0(ctx, obj, 0xFC);
    } else {
        /* run the object's per-frame state methods; if none of the "trigger" methods fires, clear flag 8 */
        q77_g5_vc0(ctx, obj, 0xA4);
        q77_g5_vc0(ctx, obj, 0xA8);
        int finished = 0;
        if (q77_g5_vc0(ctx, obj, 0xAC) == 0) {
            q77_g5_vc0(ctx, obj, 0x98);
            int mark = 0;
            if (q77_g5_vc0(ctx, obj, 0x90) != 0) mark = 1;
            else if (q77_g5_vc0(ctx, obj, 0xA0) != 0) mark = 1;
            else if (q77_g5_vc0(ctx, obj, 0x9C) != 0) mark = 1;
            if (mark) {
                guest_call(ctx, PSO3_TObjFieldBase_NotifyAllPlayerSlots, obj, 0xFFFFFFFFu);
                guest_call(ctx, PSO3_Radar_AddMarker, obj + CTRLOBJ_POS, CTRL_RADAR_MARKER_ID, 1, 0);
                q77_g5_vc0(ctx, obj, 0x70);
                guest_call(ctx, PSO3_TObjControl_SetFlag8, obj);
                finished = 1;
            } else {
                guest_call(ctx, PSO3_TObjControl_ClearFlag8, obj);
            }
        }
        /* not finished this frame: pick the action method (slots 0xE8 / 0xEC / 0xF0 / 0xF4 / 0xF8) */
        if (!finished) {
            if (q77_g5_vc0(ctx, obj, 0x80) != 0) {
                q77_g5_vc0(ctx, obj, 0xF8);
            } else if (q77_g5_vc0(ctx, obj, 0x7C) != 0) {
                q77_g5_vc0(ctx, obj, 0xF4);
            } else {
                /* no busy flag set: choose the action state from the presence of an action record */
                ctx->gpr[0] = g_u32(ctx, obj + CTRLOBJ_FLAGS);
                if ((ctx->gpr[0] & CTRLOBJ_BUSY_FLAGS) == 0) {
                    ctx->gpr[0] = g_u32(ctx, obj + CTRLOBJ_ACTION_REC);
                    if (ctx->gpr[0] != 0) { ctx->gpr[0] = 0; g_w16(ctx, self + CTRL_ACTION_STATE, 0); }
                    else { ctx->gpr[0] = 2; g_w16(ctx, self + CTRL_ACTION_STATE, 2); }
                    const s32 state = g_s16(ctx, self + CTRL_ACTION_STATE);
                    ctx->gpr[0] = (u32)state;
                    if (state == 0) {
                        ctx->gpr[3] = g_u32(ctx, obj + CTRLOBJ_ACTION_REC);
                        const u32 rec = ctx->gpr[3];
                        ctx->gpr[0] = g_u32(ctx, rec + CTRLREC_FLAGS);
                        if ((ctx->gpr[0] & 4) != 0) {
                            q77_g5_vc0(ctx, obj, 0xF0);
                        } else {
                            q77_g5_ls(ctx, 1, rec + CTRLREC_VALUE);
                            q77_g5_ls(ctx, 0, CTRL_F32_0_1);
                            if (!(ctx->fpr[1] > ctx->fpr[0])) q77_g5_vc0(ctx, obj, 0xE8);
                            else q77_g5_vc0(ctx, obj, 0xEC);
                        }
                    } else if (state > 0 && state < 3) {
                        q77_g5_vc0(ctx, obj, 0x70);
                        if (q77_g5_vc0(ctx, obj, 0x74) != 0) q77_g5_vc0(ctx, obj, 0xE8);
                        else if (q77_g5_vc0(ctx, obj, 0x88) != 0) q77_g5_vc0(ctx, obj, 0xEC);
                        else if (q77_g5_vc0(ctx, obj, 0x78) != 0) q77_g5_vc0(ctx, obj, 0xF0);
                        else q77_g5_vc0(ctx, obj, 0xEC);
                    }
                }
            }
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Character-info packet: stack slots (frame 0x470) and fields of the current game data. */
enum {
    CINFO_STK_TRADE = 0x8,            /* 0x18 bytes: +0 = word flag, then packed trade counters */
    CINFO_STK_ROOM = 0x20,            /* 0x7C bytes: room found by guild card */
    CINFO_STK_PROFILE = 0x9C,         /* 0xAC bytes: profile text */
    CINFO_STK_CARD_RECORD = 0x148,    /* 0x11C bytes: card record block ... */
    CINFO_STK_CARD_BODY = 0x14C,      /* ... its copied body */
    CINFO_STK_CARD_SHORTS = 0x24C,    /* 7 shorts copied from the game data */
    CINFO_STK_CARD_W1 = 0x25C,
    CINFO_STK_CARD_W2 = 0x260,
    CINFO_STK_AUTOREPLY = 0x264,      /* 0x204 bytes: auto-reply block */
    CINFO_STK_AUTOREPLY_ON = 0x265,   /* byte 1 when the auto reply is enabled */
    CINFO_STK_AUTOREPLY_TEXT = 0x268, /* the reply text (0x200 bytes) */
    CINFO_GD_CARD_SHORTS = 0x1148,    /* game data: 7 shorts of the card record */
    CINFO_GD_CARD_W1 = 0x1158,
    CINFO_GD_CARD_W2 = 0x115C,
    CINFO_GD_CARD_BODY = 0x1164,      /* game data: card record body */
    CINFO_GD_TRADE_COUNTERS = 0x128C, /* game data: trade counters packed into the packet */
    CINFO_GD_EXTRA_BLOCK = 0x1390     /* game data: 0x21FC-byte block sent as the last argument */
};

/** 80092254 PSO3_SendCharInfoPacket (92 instructions). Save everything, build the character-info packet parts on the stack (trade counters, profile text, room info, auto-reply text, card record) and send them with Snd98 (leave-game character data). */
void port_SendCharInfoPacket(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x470);
    /* Step 1: save, then get the current player's game data. */
    guest_call(ctx, PSO3_Save_WriteAll);
    const u32 gd = guest_call(ctx, PSO3_GetCurrentGameData, 0xFFFFu);   /* lis 1; addi -1 = 0x0000FFFF */
    ctx->gpr[31] = gd;
    /* Step 2: trade block: flag word + packed trade counters. */
    guest_call(ctx, SDK_memset, sp + CINFO_STK_TRADE, 0, 0x18);
    const u32 flagsrc = guest_call(ctx, PSO3_GameData_TestFlags10_ThunkL, g_u32(ctx, G_GAME_HUD_SEAT));
    g_w32(ctx, sp + CINFO_STK_TRADE, flagsrc != 0 ? 1u : 0u);              /* addic/subfe: (r3 != 0) */
    guest_call(ctx, PSO3_PackTradeCounters, gd + CINFO_GD_TRADE_COUNTERS, sp + CINFO_STK_TRADE);
    /* Step 3: profile text. */
    guest_call(ctx, SDK_memset, sp + CINFO_STK_PROFILE, 0, 0xAC);
    const u32 prof = guest_call(ctx, PSO3_GetProfilePtr);
    guest_call(ctx, SDK_strncpy, sp + CINFO_STK_PROFILE, prof, 0xAC);
    /* Step 4: room (guild card lookup). */
    guest_call(ctx, SDK_memset, sp + CINFO_STK_ROOM, 0, 0x7C);
    guest_call(ctx, PSO3_Lobby_FindValidRoomByGuildCard, sp + CINFO_STK_ROOM);
    /* Step 5: auto-reply block (flag + text when enabled). */
    guest_call(ctx, SDK_memset, sp + CINFO_STK_AUTOREPLY, 0, 0x204);
    if (guest_call(ctx, PSO3_AutoReply_IsEnabled) != 0) {
        g_w8(ctx, sp + CINFO_STK_AUTOREPLY_ON, 1);
        const u32 text = guest_call(ctx, PSO3_AutoReply_GetText);
        guest_call(ctx, SDK_strncpy, sp + CINFO_STK_AUTOREPLY_TEXT, text, 0x200);
    }
    /* Step 6: card record block copied from the game data. */
    guest_call(ctx, SDK_memset, sp + CINFO_STK_CARD_RECORD, 0, 0x11C);
    guest_call(ctx, PSO3_CopyCardRecord, sp + CINFO_STK_CARD_BODY, gd + CINFO_GD_CARD_BODY);
    for (u32 i = 0; i < 7; i++) g_w16(ctx, sp + CINFO_STK_CARD_SHORTS + 2 * i, g_u16(ctx, gd + CINFO_GD_CARD_SHORTS + 2 * i));
    g_w32(ctx, sp + CINFO_STK_CARD_W1, g_u32(ctx, gd + CINFO_GD_CARD_W1));
    g_w32(ctx, sp + CINFO_STK_CARD_W2, g_u32(ctx, gd + CINFO_GD_CARD_W2));
    /* Step 7: send everything. */
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C);
    guest_call(ctx, PSO3_Net_Snd98_LeaveGameCharData, g_u32(ctx, G_NET_OBJECT), ident, sp + CINFO_STK_CARD_RECORD, sp + CINFO_STK_TRADE, sp + CINFO_STK_ROOM, sp + CINFO_STK_AUTOREPLY, sp + CINFO_STK_PROFILE, gd + CINFO_GD_EXTRA_BLOCK);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x470);
}

/* TCalendarCountdownTimer: fields, globals and stack slots. */
enum {
    CALTIMER_NOW = 0x1C,        /* seconds since 2000 (calendar time converted this frame) */
    CALTIMER_BASE = 0x20,       /* seconds value at the last key press / start */
    CALTIMER_LIMIT = 0x24,      /* countdown length in seconds (game data) */
    CALTIMER_STATE = 0x28,      /* byte: 0 = waiting for the last 30 seconds, 1 = message window shown */
    CALTIMER_WARN_SECONDS = 0x1E,
    CALTIMER_STK_WIN_SIZE = 0x8,  /* 8 bytes copied from CALTIMER_WINDOW_SIZE */
    CALTIMER_STK_TIME = 0x10      /* calendar time struct */
};
#define CALTIMER_WINDOW G_CALTIMER_WINDOW      /* the message window while shown (0 = none) */
#define CALTIMER_DONE SMALL_DATA(-0x5984)        /* set to 1 when the countdown ended */
#define CALTIMER_WINDOW_SIZE G_CALTIMER_WINDOW_SIZE         /* f32 pair 342.0, 144.0: size of the message window */
#define CALTIMER_TEXT_BUF G_CALTIMER_TEXT_BUF            /* buffer the countdown message is formatted into */
#define CALTIMER_WINDOW_PRIORITY (GUEST_R2 - 0x6E68) /* f32 -300.0: window priority */

/** 800924D4 PSO3_TCalendarCountdownTimer_Update (129 instructions). Reads the calendar time, shows/hides a countdown message window and removes itself when the countdown ends. Any key press or an out-of-range player restarts the countdown (BASE = NOW) and hides the window. */
void port_TCalendarCountdownTimer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 size_src = CALTIMER_WINDOW_SIZE;                 /* lis -0x7fc1; addi -0x5034 */
    const u32 text_buf = CALTIMER_TEXT_BUF;                  /* lis -0x7fb6; addi -0xaa8 */
    ctx->gpr[31] = self;
    /* Step 1: copy the window size and read the calendar time (seconds since 2000). */
    g_w32(ctx, sp + CALTIMER_STK_WIN_SIZE, g_u32(ctx, size_src));
    g_w32(ctx, sp + CALTIMER_STK_WIN_SIZE + 4, g_u32(ctx, size_src + 4));
    guest_call(ctx, PSO3_GetCalendarTime, sp + CALTIMER_STK_TIME);
    guest_call(ctx, PSO3_Time_ToSecondsSince2000, sp + CALTIMER_STK_TIME, self + CALTIMER_NOW);
    if (guest_call(ctx, PSO3_Global_Test4fb4) == 0) g_w32(ctx, CALTIMER_WINDOW, 0);
    /* Step 2: a key press (or a player out of range) restarts the countdown and hides the window. */
    if (guest_call(ctx, PSO3_Kbd_AnyKeyDown, G_KBD_STATE /* lis -0x7fb6; addi -0x55f0 */) != 0 || guest_call(ctx, PSO3_Player_CheckOutOfRange) != 0) {
        const u32 now = g_u32(ctx, self + CALTIMER_NOW);
        ctx->gpr[3] = now;
        g_w32(ctx, self + CALTIMER_BASE, now);
        g_w8(ctx, self + CALTIMER_STATE, 0);
        const u32 win = g_u32(ctx, CALTIMER_WINDOW);
        ctx->gpr[3] = win;
        if (win != 0) {
            q77_g5_vc(ctx, win, 8, 1);
            g_w32(ctx, CALTIMER_WINDOW, 0);
        }
    }
    {
        /* Step 3: the countdown length comes from the current player's game data. */
        const u32 arg = g_u32(ctx, G_GAME_HUD_SEAT);
        ctx->gpr[3] = arg;
        const u32 game = guest_call(ctx, PSO3_GetCurrentGameData_Thunk4, arg);
        g_w32(ctx, self + CALTIMER_LIMIT, game);
    }
    const u32 state = g_u8(ctx, self + CALTIMER_STATE);
    const u32 base = g_u32(ctx, self + CALTIMER_BASE);
    ctx->gpr[3] = g_u32(ctx, self + CALTIMER_NOW);
    const u32 elapsed = ctx->gpr[3] - base;
    ctx->gpr[29] = elapsed;
    /* Step 4: state 0 - when the end is within 30 seconds, open the message window; state 1 - update the text, close and delete this timer at the end. */
    if (state == 0) {
        const u32 limit = g_u32(ctx, self + CALTIMER_LIMIT);
        ctx->gpr[3] = limit;
        if (limit != 0 && elapsed + CALTIMER_WARN_SECONDS > limit) {
            g_w8(ctx, self + CALTIMER_STATE, 1);
            if (g_u32(ctx, CALTIMER_WINDOW) == 0) {
                if (guest_call(ctx, PSO3_Global_Test4fb4) != 0) {
                    const u32 text = guest_call(ctx, PSO3_Text_GetGroup6_Thunk, 0x1F);
                    const u32 limit2 = g_u32(ctx, self + CALTIMER_LIMIT);
                    guest_call(ctx, SDK_sprintf, text_buf, text, limit2 - elapsed);
                    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xD8);
                    const u32 win = guest_call(ctx, PSO3_TWindowMessage_New_b, pos, sp + CALTIMER_STK_WIN_SIZE, 1);
                    g_w32(ctx, CALTIMER_WINDOW, win);
                    guest_call(ctx, PSO3_TWindow_AddLine, win, text_buf, 0x80);
                    set_fpr(ctx, 1, g_f32(ctx, CALTIMER_WINDOW_PRIORITY));
                    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, g_u32(ctx, CALTIMER_WINDOW));
                    guest_call(ctx, PSO3_UIObject_ParentToMainCtrl, g_u32(ctx, CALTIMER_WINDOW));
                    guest_call(ctx, PSO3_TWindow_ResetLines, g_u32(ctx, CALTIMER_WINDOW));
                }
            }
        }
    } else if (state == 1) {
        const u32 limit = g_u32(ctx, self + CALTIMER_LIMIT);
        ctx->gpr[30] = limit;
        if (elapsed > limit) {
            const u32 win = g_u32(ctx, CALTIMER_WINDOW);
            ctx->gpr[3] = win;
            if (win != 0) q77_g5_vc(ctx, win, 8, 1);
            g_w32(ctx, CALTIMER_WINDOW, 0);
            g_w32(ctx, CALTIMER_DONE, 1);
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        } else {
            const u32 text = guest_call(ctx, PSO3_Text_GetGroup6_Thunk, 0x1F);
            guest_call(ctx, SDK_sprintf, text_buf, text, limit - elapsed);
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80097064 PSO3_UI_TeardownAllMenuObjects (100 instructions). Closes/deletes the menu windows and objects held in r13 globals and clears them. Windows are closed with Window_Close, the one UI object with UIObject_DeleteWrap, the rest are marked for deletion; each global is then zeroed. */
void port_UI_TeardownAllMenuObjects(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Step 1: close the ten windows (r13 offsets of the globals holding them). */
    static const s32 windows[10] = { -0x592C, -0x5930, -0x5960, -0x595C, -0x5958, -0x5950, -0x594C, -0x5948, -0x5944, -0x5940 };
    u32 r3 = ctx->gpr[3];
    for (int i = 0; i < 10; i++) {
        r3 = g_u32(ctx, SMALL_DATA(windows[i]));
        if (r3) { r3 = guest_call(ctx, PSO3_Window_Close, r3); g_w32(ctx, SMALL_DATA(windows[i]), 0); }
    }
    /* Step 2: delete the one UI object held in -0x593C. */
    r3 = g_u32(ctx, SMALL_DATA(-0x593C));
    if (r3) { r3 = guest_call(ctx, PSO3_UIObject_DeleteWrap, r3); g_w32(ctx, SMALL_DATA(-0x593C), 0); }
    /* Step 3: mark the four remaining objects for deletion. */
    static const s32 objects[4] = { -0x5938, -0x5934, -0x5924, -0x5928 };
    for (int i = 0; i < 4; i++) {
        r3 = g_u32(ctx, SMALL_DATA(objects[i]));
        if (r3) { r3 = guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, r3); g_w32(ctx, SMALL_DATA(objects[i]), 0); }
    }
    /* Step 4: re-apply the window preset for the player slot and clear the last global. */
    r3 = guest_call(ctx, PSO3_Window_ApplyPresetForPlayerSlot, r3);
    g_w32(ctx, G_LOBBY_MENU_STATE_8057C588, 0);
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}

/* Facing / orbit tests: shared float and angle constants. */
#define ANGLE_FULL_TURN 0x10000u               /* angle units: 0x10000 = 360 degrees */
#define ANGLE_HALF_TURN 0x8000u
#define FACE_MIN_COS (GUEST_R2 - 0x6E30)       /* f32 -1.0: a threshold at or below this accepts everything */
#define FACE_MAX_COS (GUEST_R2 - 0x6E44)       /* f32 1.0: a threshold at or above this accepts everything */
#define FACE_F32_0_0 (GUEST_R2 - 0x6E50)       /* f32 0.0 */
/* Facing test: stack slots (frame 0x70): two direction vectors that are normalized and dotted. */
enum {
    FACE_STK_B_X = 0x8,     /* vector B: full direction from the first point to the second */
    FACE_STK_B_Y = 0xC,
    FACE_STK_B_Z = 0x10,
    FACE_STK_A_X = 0x14,    /* vector A: the same direction flattened (y = 0), or in the orbit case the direction of the angle */
    FACE_STK_A_Y = 0x18,
    FACE_STK_A_Z = 0x1C
};

/** 8009B0D8 PSO3_Obj_ComputeFacingAngle (101 instructions). Cone test. f1 = cosine threshold, f2 = radius, r3 = from position (3 floats), r4 = target position, r5 = angle. A threshold outside (-1, 1) accepts everything (returns 1). With radius 0 the test is on the plain direction from r3 to r4; otherwise the start point is first moved by radius along the angle plus a half turn. The two direction vectors (full and flattened to the ground plane) are normalized and dotted; returns 0 when the dot product is below the threshold, else 1. */
void port_Obj_ComputeFacingAngle(CPUState* ctx) {
    const u32 pos_from = ctx->gpr[3], pos_to = ctx->gpr[4], angle = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    double oldf[4], oldp[4];
    for (int i = 0; i < 4; i++) { oldf[i] = ctx->fpr[28 + i]; oldp[i] = ctx->ps1[28 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x70);
    u32 res;
    ctx->gpr[29] = pos_from; ctx->gpr[30] = pos_to; ctx->gpr[31] = angle;
    /* Step 1: f31 = cosine threshold, f28 = radius; a threshold outside (-1, 1) passes everything. */
    ctx->fpr[31] = ctx->fpr[1];
    set_fpr(ctx, 0, g_f32(ctx, FACE_MIN_COS));
    ctx->fpr[28] = ctx->fpr[2];
    if (!(ctx->fpr[0] < ctx->fpr[31])) { res = 1; goto done; }
    set_fpr(ctx, 0, g_f32(ctx, FACE_MAX_COS));
    if (!(ctx->fpr[31] < ctx->fpr[0])) { res = 1; goto done; }
    set_fpr(ctx, 2, g_f32(ctx, FACE_F32_0_0));
    /* Step 2a: radius 0: directions from pos_from to pos_to; A is flattened (y = 0), B is the full vector. */
    if (ctx->fpr[2] == ctx->fpr[28]) {
        set_fpr(ctx, 1, g_f32(ctx, pos_to));
        ctx->gpr[3] = sp + FACE_STK_A_X;
        set_fpr(ctx, 0, g_f32(ctx, pos_from));
        set_fpr(ctx, 3, (float)(ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, sp + FACE_STK_A_Y, ctx->fpr[2]);
        write_f32(ctx, sp + FACE_STK_A_X, ctx->fpr[3]);
        set_fpr(ctx, 1, g_f32(ctx, pos_to + 8));
        set_fpr(ctx, 0, g_f32(ctx, pos_from + 8));
        set_fpr(ctx, 2, (float)(ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, sp + FACE_STK_B_X, ctx->fpr[3]);
        write_f32(ctx, sp + FACE_STK_A_Z, ctx->fpr[2]);
        set_fpr(ctx, 1, g_f32(ctx, pos_to + 4));
        set_fpr(ctx, 0, g_f32(ctx, pos_from + 4));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, sp + FACE_STK_B_Z, ctx->fpr[2]);
        write_f32(ctx, sp + FACE_STK_B_Y, ctx->fpr[0]);
        guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + FACE_STK_A_X);
        guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + FACE_STK_B_X);
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + FACE_STK_A_X, sp + FACE_STK_B_X);
        if (!(ctx->fpr[1] < ctx->fpr[31])) { res = 1; goto done; }
        res = 0; goto done;
    } else {
        /* Step 2b: radius != 0: the start point is offset by radius * (sin, cos) of angle + half turn, then the same two vectors. */
        ctx->gpr[3] = angle + ANGLE_FULL_TURN - ANGLE_HALF_TURN;
        guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[3]);
        set_fpr(ctx, 0, g_f32(ctx, pos_from));
        ctx->gpr[3] = angle + ANGLE_FULL_TURN - ANGLE_HALF_TURN;
        set_fpr(ctx, 29, g_f32(ctx, pos_from + 4));
        fmadds_to_fpr(ctx, 30, 28, 1, 0);
        guest_call(ctx, PSO3_Nj_Cos_8038479C, ctx->gpr[3]);
        set_fpr(ctx, 0, g_f32(ctx, pos_to));
        ctx->gpr[3] = sp + FACE_STK_A_X;
        set_fpr(ctx, 3, g_f32(ctx, pos_from + 8));
        set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[30]));
        set_fpr(ctx, 0, g_f32(ctx, FACE_F32_0_0));
        fmadds_to_fpr(ctx, 1, 28, 1, 3);
        write_f32(ctx, sp + FACE_STK_A_Y, ctx->fpr[0]);
        write_f32(ctx, sp + FACE_STK_A_X, ctx->fpr[2]);
        set_fpr(ctx, 0, g_f32(ctx, pos_to + 8));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[1]));
        write_f32(ctx, sp + FACE_STK_B_X, ctx->fpr[2]);
        write_f32(ctx, sp + FACE_STK_A_Z, ctx->fpr[1]);
        set_fpr(ctx, 0, g_f32(ctx, pos_to + 4));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[29]));
        write_f32(ctx, sp + FACE_STK_B_Z, ctx->fpr[1]);
        write_f32(ctx, sp + FACE_STK_B_Y, ctx->fpr[0]);
        guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + FACE_STK_A_X);
        guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + FACE_STK_B_X);
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + FACE_STK_A_X, sp + FACE_STK_B_X);
        if (!(ctx->fpr[1] < ctx->fpr[31])) { res = 1; goto done; }
        res = 0; goto done;
    }
done:
    ctx->gpr[3] = res;
    for (int i = 0; i < 4; i++) { ctx->fpr[28 + i] = oldf[i]; ctx->ps1[28 + i] = oldp[i]; }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/* Orbit test: stack slots (frame 0x60). */
enum {
    ORBIT_STK_DIR_X = 0x8,    /* direction from the orbit point to the target (y = 0) */
    ORBIT_STK_DIR_Y = 0xC,
    ORBIT_STK_DIR_Z = 0x10,
    ORBIT_STK_FACE_X = 0x14,  /* unit direction of the angle: (sin, 0, cos) */
    ORBIT_STK_FACE_Y = 0x18,
    ORBIT_STK_FACE_Z = 0x1C
};

/** 8009B26C PSO3_Obj_ComputeOrbitOffset (112 instructions). Cone test around an orbit point. r3 = centre, r4 = target, r5 = a reference point, r6 = angle, f1 = cosine threshold, f2 = radius. A threshold outside (-1, 1) returns 1. The orbit point is the centre moved by radius along the angle (plus a half turn when the radius is not 0); returns 0 when the direction from it to the target fails the dot-product test against the angle direction, or when the target-to-reference direction points backwards, else 1. */
void port_Obj_ComputeOrbitOffset(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double of29 = ctx->fpr[29], op29 = ctx->ps1[29], of30 = ctx->fpr[30], op30 = ctx->ps1[30], of31 = ctx->fpr[31], op31 = ctx->ps1[31];
    const u32 center = ctx->gpr[3], target = ctx->gpr[4], ref_point = ctx->gpr[5], angle = ctx->gpr[6];
    const double min_dot = ctx->fpr[1], radius = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x60);
    u32 r3 = 1;
    ctx->gpr[28] = center; ctx->gpr[29] = target; ctx->gpr[30] = ref_point; ctx->gpr[31] = angle;
    ctx->fpr[31] = min_dot; ctx->fpr[29] = radius;
    /* Step 1: a threshold outside (-1, 1) passes everything (r3 stays 1). */
    if (!((double)g_f32(ctx, FACE_MIN_COS) < min_dot)) goto done;
    if (!(min_dot < (double)g_f32(ctx, FACE_MAX_COS))) goto done;
    /* Step 2: unit direction of the angle: (sin, 0, cos). */
    guest_call(ctx, PSO3_Nj_Sin_80384780, angle);
    write_f32(ctx, sp + ORBIT_STK_FACE_X, ctx->fpr[1]);
    write_f32(ctx, sp + ORBIT_STK_FACE_Y, g_f32(ctx, FACE_F32_0_0));
    guest_call(ctx, PSO3_Nj_Cos_8038479C, angle);
    write_f32(ctx, sp + ORBIT_STK_FACE_Z, ctx->fpr[1]);
    set_fpr(ctx, 2, g_f32(ctx, FACE_F32_0_0));
    /* Step 3a: radius 0: direction from the centre to the target, tested against the angle direction. */
    if (ctx->fpr[2] == radius) {
        double f1 = g_f32(ctx, target), f0 = g_f32(ctx, center);
        f0 = (float)(f1 - f0);
        write_f32(ctx, sp + ORBIT_STK_DIR_Y, ctx->fpr[2]); write_f32(ctx, sp + ORBIT_STK_DIR_X, f0);
        f1 = g_f32(ctx, target + 8); f0 = g_f32(ctx, center + 8);
        f0 = (float)(f1 - f0);
        write_f32(ctx, sp + ORBIT_STK_DIR_Z, f0);
        guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + ORBIT_STK_DIR_X);
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + ORBIT_STK_FACE_X, sp + ORBIT_STK_DIR_X);
        if (!(ctx->fpr[1] < min_dot)) goto done;
        r3 = 0; goto done;
    }
    /* Step 3b: otherwise the orbit point = centre + radius * (sin, cos) of angle + half turn; same test from there. */
    {
        const u32 ang2 = angle + ANGLE_HALF_TURN;   /* addis 1; addi -0x8000 */
        guest_call(ctx, PSO3_Nj_Sin_80384780, ang2);
        double f0 = g_f32(ctx, center);
        double f30;
        { double v; if (ppc_fma(ctx, radius, ctx->fpr[1], f0, true, false, false, &v)) f30 = v; else f30 = of30; }
        ctx->fpr[30] = f30;
        guest_call(ctx, PSO3_Nj_Cos_8038479C, ang2);
        f0 = g_f32(ctx, target);
        double f3 = g_f32(ctx, center + 8);
        double f2 = (float)(f0 - f30);
        f0 = g_f32(ctx, FACE_F32_0_0);
        { double v; if (ppc_fma(ctx, radius, ctx->fpr[1], f3, true, false, false, &v)) set_fpr(ctx, 1, v); }
        write_f32(ctx, sp + ORBIT_STK_DIR_Y, f0); write_f32(ctx, sp + ORBIT_STK_DIR_X, f2);
        f0 = g_f32(ctx, target + 8);
        f0 = (float)(f0 - ctx->fpr[1]);
        write_f32(ctx, sp + ORBIT_STK_DIR_Z, f0);
        guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + ORBIT_STK_DIR_X);
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + ORBIT_STK_FACE_X, sp + ORBIT_STK_DIR_X);
        if (ctx->fpr[1] < min_dot) { r3 = 0; goto done; }
        {
            /* Step 4: the direction from the reference point to the target must not point away from the angle direction (dot >= 0). */
            double f2b = g_f32(ctx, target), f1b = g_f32(ctx, ref_point);
            const u32 ref_dir = G_COLL_SCRATCH;   /* lis -0x7fb6; addi 0x680 */
            f0 = g_f32(ctx, FACE_F32_0_0);
            f1b = (float)(f2b - f1b);
            write_f32(ctx, ref_dir + 4, f0); write_f32(ctx, ref_dir, f1b);
            f1b = g_f32(ctx, target + 8); f0 = g_f32(ctx, ref_point + 8);
            f0 = (float)(f1b - f0);
            write_f32(ctx, ref_dir + 8, f0);
            guest_call(ctx, PSO3_Vec3_NormalizeOrZero, ref_dir);
            guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + ORBIT_STK_FACE_X, ref_dir);
            if (ctx->fpr[1] < (double)g_f32(ctx, FACE_F32_0_0)) r3 = 0;
        }
    }
done:
    q77_g4_restfpr(ctx, 29, of29, op29); q77_g4_restfpr(ctx, 30, of30, op30); q77_g4_restfpr(ctx, 31, of31, op31);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x60);
}

/* TLockOnCursor: fields (also used by the destructor below). */
enum {
    LOC_VTABLE = 0x18,
    LOC_BITS = 0x1C,              /* 32-bit set cleared at creation */
    LOC_SUB_24 = 0x24,
    LOC_SUB_3C = 0x3C,
    LOC_SUB_48 = 0x48,
    LOC_CANDIDATES = 0x5C,        /* 4 candidate slots of LOC_CANDIDATE_SIZE bytes */
    LOC_TARGET_INFO = 0x4EC,
    LOC_TARGET_REF = 0x508,
    LOC_TRADE_SLOT = 0x510,
    LOC_LIST = 0x520,
    LOC_CANDIDATE_SIZE = 0x124,
    LOC_CANDIDATE_COUNT = 4,
    LOC_RESULT_OBJ_SIZE = 0x24    /* size of the start / end / list-clear result objects */
};

/** 8009CFAC PSO3_TLOC_BuildCursorObjects (81 instructions). Clears the cursor's bit set, zero-inits four 0x124-byte slots, inits the target sub-records and creates the start/end/list-clear result objects when none is set (each: allocate 0x24 bytes, construct with a global argument and the target player, register it with SetResultCode). */
void port_TLOC_BuildCursorObjects(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* Step 1: clear the bit set and zero-initialise the four candidate slots. */
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + LOC_BITS);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_Struct_InitZeroed, self + (ctx->gpr[31] + LOC_CANDIDATES));
        ctx->gpr[30] += 1;
        ctx->gpr[31] += LOC_CANDIDATE_SIZE;
    } while ((s32)ctx->gpr[30] < LOC_CANDIDATE_COUNT);
    /* Step 2: initialise the target info, target reference and trade slot sub-records. */
    guest_call(ctx, PSO3_TLockOnCursor_TargetInfo_Init, self + LOC_TARGET_INFO);
    guest_call(ctx, PSO3_TLockOnCursor_TargetRef_Init, self + LOC_TARGET_REF);
    guest_call(ctx, PSO3_TLOC_Start_ResetTradeSlot, self + LOC_TRADE_SLOT);
    /* Step 3a: no start object yet: create it. */
    if (guest_call(ctx, PSO3_TLockOnCursor_Target_GetU32At3C, self) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, LOC_RESULT_OBJ_SIZE);
        ctx->gpr[31] = obj;
        if (obj != 0) {
            const u32 player = guest_call(ctx, PSO3_TLockOnCursor_GetTargetPlayer, self);
            obj = guest_call(ctx, PSO3_TLOC_Start_Ctor, obj, g_u32(ctx, G_OBJ_LAYER_TLOC_START), player);
            ctx->gpr[31] = obj;
        }
        guest_call(ctx, PSO3_TLOC_Start_SetResultCode, self, obj);
    }
    /* Step 3b: no end object yet: create it. */
    if (guest_call(ctx, PSO3_TLockOnCursor_Target_GetU32At40, self) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, LOC_RESULT_OBJ_SIZE);
        ctx->gpr[31] = obj;
        if (obj != 0) {
            const u32 player = guest_call(ctx, PSO3_TLockOnCursor_GetTargetPlayer, self);
            obj = guest_call(ctx, PSO3_TLOC_End_Ctor, obj, g_u32(ctx, G_OBJ_LAYER_CURSOR_END), player);
            ctx->gpr[31] = obj;
        }
        guest_call(ctx, PSO3_TLOC_End_SetResultCode, self, obj);
    }
    /* Step 3c: no list-clear object yet: create it. */
    if (guest_call(ctx, PSO3_TLockOnCursor_Target_GetU32At44, self) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, LOC_RESULT_OBJ_SIZE);
        ctx->gpr[31] = obj;
        if (obj != 0) {
            const u32 player = guest_call(ctx, PSO3_TLockOnCursor_GetTargetPlayer, self);
            obj = guest_call(ctx, PSO3_TLOC_ListClear_Ctor, obj, g_u32(ctx, G_OBJ_LAYER_UI_MAIN), player);
            ctx->gpr[31] = obj;
        }
        guest_call(ctx, PSO3_TLOC_ListClear_SetResultCode, self, obj);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* helper: fctiwz f0, src ; stfd f0, 0(at) ; returns the low word (lwz r, 4(at)) */

/** 8009D2C8 PSO3_TLockOnCursor_Dtor (73 instructions). Destroys a lock-on cursor: deletes its three target objects, destroys the member sub-objects and the base, frees it when flagged (arg4 > 0 as a short); returns self. The target objects are destroyed through their vtable slot 8 (scalar deleting destructor, argument 1). */
void port_TLockOnCursor_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        static const u32 getters[3] = { PSO3_TLockOnCursor_Target_GetU32At3C, PSO3_TLockOnCursor_Target_GetU32At40, PSO3_TLockOnCursor_Target_GetU32At44 };
        /* Step 1: set the class vtable, then delete the start / end / list-clear target objects. */
        g_w32(ctx, self + LOC_VTABLE, VTABLE_TLockOnCursor);
        for (unsigned i = 0; i < 3; i++) {
            const u32 target = guest_call(ctx, getters[i], self);
            if (target != 0) {
                const u32 method = g_u32(ctx, g_u32(ctx, target + TOBJ_VTABLE) + TVT_DESTROY);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, target, 1);
            }
        }
        /* Step 2: destroy the members in reverse order, then the base object. */
        guest_call(ctx, PSO3_TLockOnCursor_List446c90_Dtor, self + LOC_LIST, (u32)-1);
        guest_call(ctx, PSO3_TLockOnCursor_TargetInfo_Dtor, self + LOC_TARGET_INFO, (u32)-1);
        guest_call(ctx, SDK___destroy_arr, self + LOC_CANDIDATES, PSO3_TLockOnCursor_CandidateEntry_Dtor /* lis -0x7ff6; addi -0x2b50 */, LOC_CANDIDATE_SIZE, LOC_CANDIDATE_COUNT);
        guest_call(ctx, PSO3_TMainCursor_Sub446c9c_Dtor, self + LOC_SUB_48, (u32)-1);
        guest_call(ctx, PSO3_TLockOnCursor_Sub_Dtor_b, self + LOC_SUB_3C, (u32)-1);
        guest_call(ctx, PSO3_TLockOnCursor_Sub_DtorWrap, self + LOC_SUB_24, (u32)-1);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* Step 3: free the memory when the delete flag is set. */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TODragonfly: fields, states and constants. */
enum {
    DRAGONFLY_RADIUS = 0x6C,       /* f32 wander radius */
    DRAGONFLY_STATE = 0xAC,
    DRAGONFLY_IDLE_TIMER = 0xCC,   /* frames spent idle */
    DRAGONFLY_STATE_WANDER = 1,
    DRAGONFLY_STATE_APPROACH = 3
};
#define DRAGONFLY_PLAYER_RANGE (GUEST_R2 - 0x6C58)  /* f32 900.0: distance at which a player counts as near */
#define DRAGONFLY_F32_30_0 (GUEST_R2 - 0x6C70)      /* f32 30.0: idle timeout (frames) and extra range */
#define DRAGONFLY_RAND_SCALE (GUEST_R2 - 0x6C6C)    /* f32 1/32768: scales the rand() value */
#define DRAGONFLY_F32_2_0 (GUEST_R2 - 0x6C5C)       /* f32 2.0 */
#define DRAGONFLY_F32_1_0 (GUEST_R2 - 0x6C80)       /* f32 1.0 */

/** 800B3FA0 PSO3_TODragonfly_State0_Idle (64 instructions). Idle state: when a player is near pick a destination (radius + 30) and go to state 3 (approach), else count idle frames and after 30 pick a random destination within the radius (random factor in [-1, 1)) and go to state 1 (wander). Returns the new state in r3 or, on the timeout wait, 0x803F0000 (a leftover register value). */
void port_TODragonfly_State0_Idle(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* Step 1: is any player within range? */
    set_fpr(ctx, 1, g_f32(ctx, DRAGONFLY_PLAYER_RANGE));
    u32 r3 = guest_call(ctx, PSO3_TODragonfly_AnyPlayerWithin, self);
    if ((s32)r3 == 1) {
        /* Step 2a: a player is near: pick a destination within radius + 30 and approach (state 3). */
        double f1 = g_f32(ctx, DRAGONFLY_F32_30_0), f0 = g_f32(ctx, self + DRAGONFLY_RADIUS);
        set_fpr(ctx, 1, (float)(f1 + f0));
        r3 = guest_call(ctx, PSO3_TODragonfly_PickNewDestination, self);
        if ((s32)r3 == 1) { r3 = 3; g_w32(ctx, self + DRAGONFLY_STATE, DRAGONFLY_STATE_APPROACH); g_w32(ctx, self + DRAGONFLY_IDLE_TIMER, 0); }
    } else {
        /* Step 2b: nobody near: count idle frames; once past the 30 frame timeout pick a random destination and wander (state 1). */
        u32 r4 = g_u32(ctx, self + DRAGONFLY_IDLE_TIMER);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0xC, r4 ^ 0x80000000u);
        double f1 = read_f64(ctx, G_BIAS);   /* lis -0x7fc1; lfd -0x4180 */
        set_fpr(ctx, 1, f1);
        double f0 = read_f64(ctx, sp + 8);
        double f2 = g_f32(ctx, DRAGONFLY_F32_30_0);
        f0 = (float)(f0 - f1);
        g_w32(ctx, self + DRAGONFLY_IDLE_TIMER, r4 + 1);
        if (!(f2 < f0)) { r3 = 0x803F0000u; goto done; }   /* fcmpo f2,f0 ; bge; r3 = lis -0x7fc1 */
        /* random distance factor: radius * (2 * rand/32768 - 1) */
        r3 = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 0xC, r3 ^ 0x80000000u);
        f1 = read_f64(ctx, G_BIAS);
        g_w32(ctx, sp + 8, 0x43300000u);
        double f3 = g_f32(ctx, DRAGONFLY_RAND_SCALE);
        f0 = read_f64(ctx, sp + 8);
        f2 = g_f32(ctx, DRAGONFLY_F32_2_0);
        double f4 = (float)(f0 - f1);
        f1 = g_f32(ctx, DRAGONFLY_F32_1_0);
        f0 = g_f32(ctx, self + DRAGONFLY_RADIUS);
        f3 = (float)(f3 * f4);
        { double v; if (ppc_fma(ctx, f2, f3, f1, true, true, false, &v)) f1 = v; }   /* fmsubs */
        f1 = (float)(f0 * f1);
        set_fpr(ctx, 1, f1);
        r3 = guest_call(ctx, PSO3_TODragonfly_PickNewDestination, self);
        if ((s32)r3 == 1) { r3 = 1; g_w32(ctx, self + DRAGONFLY_STATE, DRAGONFLY_STATE_WANDER); g_w32(ctx, self + DRAGONFLY_IDLE_TIMER, 0); }
    }
done:
    ctx->gpr[3] = r3;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjEnvSoundEx: fields and constants. */
enum {
    ENVSND_POS = 0x38,          /* position of the sound source */
    ENVSND_MAX_VOLUME = 0x90,   /* s32 upper bound of the fade */
    ENVSND_VOLUME = 0x94,       /* f32 current volume */
    ENVSND_STEP = 0x98,         /* f32 fade step per frame */
    ENVSND_SOUND_KEY = 0x9C,
    ENVSND_MODE = 0xA0,         /* 1 = positional sound, 2 = sound with a volume level */
    ENVSND_RADIUS = 0xA4,       /* f32 audible radius */
    ENVSND_CAM_POS = 0x178,     /* camera object: position */
    ENVSND_STK_CONV_HI = 0x8,   /* scratch for int <-> double conversions */
    ENVSND_STK_CONV_LO = 0xC
};
#define ENVSND_I2D_MAGIC G_ENVSND_I2D_MAGIC               /* f64 2^52 + 2^31: int-to-double bias */
#define ENVSND_SILENT_VOLUME (GUEST_R2 - 0x6B60)   /* f32 -127.0: the volume floor (silent) */

/** 800BC190 PSO3_TObjEnvSoundEx_Update (100 instructions). Fades the sound volume (+0x94) by +-step (+0x98) depending on whether the camera is inside radius (+0xA4): inside, the volume rises (clamped to the max at +0x90); outside it falls (clamped to -127, silent). The keyed sound (+0x9C) is played in mode 1 (positional) or 2 (with volume) while the volume allows. */
void port_TObjEnvSoundEx_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* Step 1: squared XZ distance from the camera to the sound source against radius squared. */
    ctx->gpr[5] = g_u32(ctx, G_GAME_CAMERA_OBJ);
    guest_call(ctx, PSO3_Vec3_DistXZSq_b, ctx->gpr[5] + ENVSND_CAM_POS, self + ENVSND_POS);
    set_fpr(ctx, 0, g_f32(ctx, self + ENVSND_RADIUS));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
    /* Step 2a: camera inside the radius: raise the volume by the step (clamped to the max) and play the sound. */
    if (ctx->fpr[1] < ctx->fpr[0]) {
        ctx->gpr[0] = 0x43300000u;
        set_fpr(ctx, 1, g_f32(ctx, self + ENVSND_VOLUME));
        set_fpr(ctx, 0, g_f32(ctx, self + ENVSND_STEP));
        g_w32(ctx, sp + ENVSND_STK_CONV_HI, ctx->gpr[0]);
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        ctx->fpr[1] = read_f64(ctx, ENVSND_I2D_MAGIC /* lis -0x7fc1; lfd -0x31b0 */);
        write_f32(ctx, self + ENVSND_VOLUME, ctx->fpr[0]);
        ctx->gpr[3] = g_u32(ctx, self + ENVSND_MAX_VOLUME);
        set_fpr(ctx, 2, g_f32(ctx, self + ENVSND_VOLUME));
        ctx->gpr[3] ^= 0x80000000u;
        g_w32(ctx, sp + ENVSND_STK_CONV_LO, ctx->gpr[3]);
        ctx->fpr[0] = read_f64(ctx, sp + ENVSND_STK_CONV_HI);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        if (ctx->fpr[2] > ctx->fpr[0]) {
            g_w32(ctx, sp + ENVSND_STK_CONV_LO, ctx->gpr[3]);
            g_w32(ctx, sp + ENVSND_STK_CONV_HI, ctx->gpr[0]);
            ctx->fpr[0] = read_f64(ctx, sp + ENVSND_STK_CONV_HI);
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
            write_f32(ctx, self + ENVSND_VOLUME, ctx->fpr[0]);
        }
        ctx->gpr[0] = g_u32(ctx, self + ENVSND_MODE);
        if ((s32)ctx->gpr[0] == 1) {
            guest_call(ctx, PSO3_SE_PlayKeyed_80130424, g_u32(ctx, self + ENVSND_SOUND_KEY), self, self + ENVSND_POS, 0, 0);
        } else if ((s32)ctx->gpr[0] >= 1 && (s32)ctx->gpr[0] < 3) {
            set_fpr(ctx, 0, g_f32(ctx, self + ENVSND_VOLUME));
            const u32 level = q77_g1_fctiwz_stfd(ctx, 0, sp + ENVSND_STK_CONV_HI);
            guest_call(ctx, PSO3_SE_PlayKeyed_80130424, g_u32(ctx, self + ENVSND_SOUND_KEY), self, 0, level, 2);
        }
    } else {
        /* Step 2b: camera outside: lower the volume by the step (floor -127); play the sound while it is above the floor. */
        set_fpr(ctx, 2, g_f32(ctx, self + ENVSND_VOLUME));
        set_fpr(ctx, 1, g_f32(ctx, self + ENVSND_STEP));
        set_fpr(ctx, 0, g_f32(ctx, ENVSND_SILENT_VOLUME));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
        write_f32(ctx, self + ENVSND_VOLUME, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, self + ENVSND_VOLUME));
        if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, self + ENVSND_VOLUME, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, self + ENVSND_VOLUME));
        set_fpr(ctx, 0, g_f32(ctx, ENVSND_SILENT_VOLUME));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            ctx->gpr[0] = g_u32(ctx, self + ENVSND_MODE);
            if ((s32)ctx->gpr[0] == 1) {
                guest_call(ctx, PSO3_SE_PlayKeyed_80130424, g_u32(ctx, self + ENVSND_SOUND_KEY), self, self + ENVSND_POS, 0, 0);
            } else if ((s32)ctx->gpr[0] >= 1 && (s32)ctx->gpr[0] < 3) {
                const u32 level = q77_g1_fctiwz_stfd(ctx, 1, sp + ENVSND_STK_CONV_HI);
                guest_call(ctx, PSO3_SE_PlayKeyed_80130424, g_u32(ctx, self + ENVSND_SOUND_KEY), self, 0, level, 2);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TOptionsPage: fields and constants. */
enum {
    OPTPAGE_STATE = 0x1C,        /* byte: 0..9 */
    OPTPAGE_TIMER = 0x1E,        /* s16 frames waited in state 8 */
    OPTPAGE_PAGE_RESULT = 0x20,  /* result code of the config page (4 = still open) */
    OPTPAGE_PAGE = 0x24,         /* the config page object */
    OPTPAGE_MSG_WINDOW = 0x28,   /* memory-card message window */
    OPTPAGE_CARD_CHECK = 0x2C,   /* TCheckMemoryCard object */
    OPTPAGE_STK_WIN_SIZE = 0x8,  /* f32 pair (479.0, 207.0) */
    OPTPAGE_STK_WIN_POS = 0x10,  /* f32 pair (80.0, 176.0) */
    OPTPAGE_STK_LIGHT_B = 0x18,  /* 3 floats copied from 0x803ED3B4: (0, 0, -100) */
    OPTPAGE_STK_LIGHT_A = 0x24,  /* 3 floats copied from 0x803ED3A8: (0, 0, 0) */
    OPTPAGE_STK_CONV_HI = 0x30,  /* int-to-double scratch */
    OPTPAGE_STK_CONV_LO = 0x34
};
#define OPTPAGE_LIGHT_A_SRC G_OPTPAGE_LIGHT_A_SRC
#define OPTPAGE_LIGHT_B_SRC G_OPTPAGE_LIGHT_B_SRC
#define OPTPAGE_WIN_POS_SRC G_OPTPAGE_WIN_POS_SRC    /* f32 pair 80.0, 176.0 */
#define OPTPAGE_WIN_SIZE_SRC G_OPTPAGE_WIN_SIZE_SRC   /* f32 pair 479.0, 207.0 */
#define OPTPAGE_I2D_MAGIC G_OPTPAGE_I2D_MAGIC      /* f64 2^52 + 2^31 */
#define OPTPAGE_WAIT_FRAMES (GUEST_R2 - 0x69E0) /* f32 7.5: frames to wait before opening the config page */

/** 800C84FC PSO3_TOptionsPage_Update (164 instructions). Per-frame state machine (states 0..9) of the options page: 0/1 wait for the config page, 2/3 delete it and wait for the card to be idle, 4/5 run the memory-card check, 6/7 show and close the card message window, 8 wait 7.5 frames, 9 open the config page and switch the scene sub-mode. */
void port_TOptionsPage_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    u32 r3;
    {
        const u32 a = OPTPAGE_LIGHT_A_SRC, b = OPTPAGE_LIGHT_B_SRC;   /* lis -0x7fc1; addi -0x2c58 / -0x2c4c */
        const u32 w9 = g_u32(ctx, a), w8 = g_u32(ctx, a + 4), w7 = g_u32(ctx, a + 8);
        const u32 w5 = g_u32(ctx, b), w4 = g_u32(ctx, b + 4), w0 = g_u32(ctx, b + 8);
        g_w32(ctx, sp + OPTPAGE_STK_LIGHT_A, w9); g_w32(ctx, sp + OPTPAGE_STK_LIGHT_A + 4, w8); g_w32(ctx, sp + OPTPAGE_STK_LIGHT_A + 8, w7);
        g_w32(ctx, sp + OPTPAGE_STK_LIGHT_B, w5); g_w32(ctx, sp + OPTPAGE_STK_LIGHT_B + 4, w4); g_w32(ctx, sp + OPTPAGE_STK_LIGHT_B + 8, w0);
    }
    /* Step 1: every frame: request camera mode 9 and set the light (direction and colour copied above). */
    r3 = guest_call(ctx, PSO3_TCameraCtrl_RequestMode, 9);
    r3 = guest_call(ctx, PSO3_Light_SetDirAndColor, sp + OPTPAGE_STK_LIGHT_A, sp + OPTPAGE_STK_LIGHT_B);
    const u32 st = (u32)(s32)(s8)g_u8(ctx, self + OPTPAGE_STATE);
    if (st > 9) goto done;
    switch (st) {
    /* States 0 and 1: wait until the config page object is closed or reports a result, then go to state 2. */
    case 0: g_w8(ctx, self + OPTPAGE_STATE, 1); /* fall through */
    case 1:
        r3 = g_u32(ctx, self + OPTPAGE_PAGE);
        if (!r3) goto done;
        r3 = guest_call(ctx, PSO3_TOptionsPage_GetFlag1D, r3);
        if (r3) { g_w8(ctx, self + OPTPAGE_STATE, 2); goto done; }
        r3 = guest_call(ctx, PSO3_TOptionsPage_Get_24, g_u32(ctx, self + OPTPAGE_PAGE));
        g_w32(ctx, self + OPTPAGE_PAGE_RESULT, r3);
        if ((s32)g_u32(ctx, self + OPTPAGE_PAGE_RESULT) == 4) goto done;
        g_w8(ctx, self + OPTPAGE_STATE, 2);
        goto done;
    /* State 2: delete the config page object. State 3: wait until the memory card is idle. */
    case 2:
        r3 = g_u32(ctx, self + OPTPAGE_PAGE);
        if (r3) { r3 = guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, r3); g_w32(ctx, self + OPTPAGE_PAGE, 0); }
        g_w8(ctx, self + OPTPAGE_STATE, 3);
        /* fall through */
    case 3:
        r3 = guest_call(ctx, PSO3_MemCard_GetOpState);
        if (r3) goto done;
        g_w8(ctx, self + OPTPAGE_STATE, 4);
        goto done;
    /* State 4: create the memory-card check object. State 5: wait for it to finish, then read the system file and update it. */
    case 4:
        if (g_u32(ctx, self + OPTPAGE_CARD_CHECK) == 0) {
            r3 = guest_call(ctx, PSO3_TCheckMemoryCard_CreateWithAlloc, self, 0, 0);
            g_w32(ctx, self + OPTPAGE_CARD_CHECK, r3);
        }
        g_w8(ctx, self + OPTPAGE_STATE, 5);
        /* fall through */
    case 5:
        r3 = g_u32(ctx, self + OPTPAGE_CARD_CHECK);
        if (!r3) goto done;
        r3 = guest_call(ctx, PSO3_Object_Check3cIs1, r3);
        if ((s32)r3 != 1) goto done;
        r3 = g_u32(ctx, self + OPTPAGE_CARD_CHECK);
        r3 = guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, r3);
        g_w32(ctx, self + OPTPAGE_CARD_CHECK, 0);
        r3 = guest_call(ctx, PSO3_MemCard_ReadSystemFileData);
        if (r3) r3 = guest_call(ctx, PSO3_MemCard_OpenSystemFileForUpdate);
        r3 = 0;
        g_w16(ctx, self + OPTPAGE_TIMER, 0);
        g_w8(ctx, self + OPTPAGE_STATE, 6);
        goto done;
    /* State 6: when the card is busy, open a message window (quest list text 0xC) over the page; state 7 closes it. */
    case 6: {
        r3 = guest_call(ctx, PSO3_MemCard_GetOpState);
        if (!r3) { g_w8(ctx, self + OPTPAGE_STATE, 8); goto done; }
        const u32 p5 = OPTPAGE_WIN_POS_SRC, p6 = OPTPAGE_WIN_SIZE_SRC;   /* lis -0x7fc1; addi -0x2c40 / -0x2c38 */
        const u32 r8 = g_u32(ctx, p5), r7 = g_u32(ctx, p5 + 4), r5 = g_u32(ctx, p6), r0 = g_u32(ctx, p6 + 4);
        g_w32(ctx, sp + OPTPAGE_STK_WIN_POS, r8); g_w32(ctx, sp + OPTPAGE_STK_WIN_POS + 4, r7);
        g_w32(ctx, sp + OPTPAGE_STK_WIN_SIZE, r5); g_w32(ctx, sp + OPTPAGE_STK_WIN_SIZE + 4, r0);
        r3 = guest_call(ctx, PSO3_TWindowMessage_NewScaledSize, sp + OPTPAGE_STK_WIN_POS, sp + OPTPAGE_STK_WIN_SIZE, r5, p6, r7, r8);
        g_w32(ctx, self + OPTPAGE_MSG_WINDOW, r3);
        r3 = guest_call(ctx, PSO3_QuestList_GetEntry, 0xC);
        const u32 line = r3;
        r3 = guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + OPTPAGE_MSG_WINDOW), line, 1);
        g_w8(ctx, self + OPTPAGE_STATE, 7);
        goto done;
    }
    case 7:
        r3 = guest_call(ctx, PSO3_MemCard_GetOpState);
        if (r3) goto done;
        r3 = guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + OPTPAGE_MSG_WINDOW));
        r3 = 0;
        g_w32(ctx, self + OPTPAGE_MSG_WINDOW, 0);
        g_w8(ctx, self + OPTPAGE_STATE, 8);
        goto done;
    /* State 8: wait 7.5 frames, then open the config page for the current mode and request scene sub-mode 0x0B (state 9). */
    case 8: {
        const s32 cur = g_s16(ctx, self + OPTPAGE_TIMER);
        g_w32(ctx, sp + OPTPAGE_STK_CONV_HI, 0x43300000u);
        r3 = 0x803F0000u;                         /* lis -0x7fc1 */
        double f2 = read_f64(ctx, OPTPAGE_I2D_MAGIC);       /* lis -0x7fc1; lfd -0x2c30 */
        g_w16(ctx, self + OPTPAGE_TIMER, (u16)(cur + 1));
        double f0 = g_f32(ctx, OPTPAGE_WAIT_FRAMES);
        const s32 now = g_s16(ctx, self + OPTPAGE_TIMER);
        g_w32(ctx, sp + OPTPAGE_STK_CONV_LO, (u32)now ^ 0x80000000u);
        double f1 = (float)(read_f64(ctx, sp + OPTPAGE_STK_CONV_HI) - f2);
        set_fpr(ctx, 1, f1);
        if (!(f1 > f0)) goto done;
        r3 = guest_call(ctx, PSO3_TOptionsPage_OpenConfigPageForMode, self);
        g_w8(ctx, self + OPTPAGE_STATE, 9);
        r3 = guest_call(ctx, PSO3_Scene_SetSubMode0B, r3);
        goto done;
    }
    default: break;
    }
done:
    ctx->gpr[3] = r3;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* Sub6x3E packet: stack slots (frame 0x30). */
enum {
    SUB3E_STK_PKT = 0x8,        /* unpacked packet (talk-packet layout) */
    SUB3E_STK_SLOT = 0xA,       /* u16 target player slot */
    SUB3E_STK_FLAG = 0xC,       /* s16: 1 = set flag 0x100000, 0 = clear it */
    SUB3E_STK_FIELD_60 = 0xE,   /* s16 stored in the player at +0x60 */
    SUB3E_STK_SCENE_OBJ = 0x10, /* s16 scene object index (>= 0: also look up its area) */
    SUB3E_STK_AREA = 0x12,      /* s16 area id for the scene (>= 0) */
    SUB3E_STK_POS = 0x14,       /* 3 floats: the new position */
    PLAYER_FACING = 0x60        /* TObjPlayer: facing angle (16-bit angle units) */
};

/* Sub6x3E fields (named in readability round 3). */
enum {
    PCHAIR_ENABLED = 0x328,   /* TObjPlayer s16 chair-action state/counter at +0x328 */
};

/** 800E9078 PSO3_Sub6x3E_StopAndSetPosition (89 instructions). Handles the 6x3E packet: validates it, then moves the target player to the position/area/flags it carries and triggers the stop action (DoAction 1). Skipped when the player is not active in the current map or is in certain actions (mask 0x8100, or 0x200 / 0x4000 with a low counter at +0x328). */
void port_Sub6x3E_StopAndSetPosition(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 player;
    s32 v;
    ctx->gpr[31] = pkt;
    /* Step 1: copy the packet, byte-swap it and validate it. */
    guest_call(ctx, PSO3_TObjNpcBase_InitTalkPacket, sp + SUB3E_STK_PKT);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk27, sp + SUB3E_STK_PKT, pkt);
    guest_call(ctx, PSO3_TObjNpcBase_ByteSwapTalkPacket, sp + SUB3E_STK_PKT);
    if ((s32)guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTarget_Thunk8, sp + SUB3E_STK_PKT) == 0) goto done;
    /* Step 2: find the target player and move it to the packet position, scene object and area. */
    player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + SUB3E_STK_SLOT));
    ctx->gpr[31] = player;
    if (player == 0) goto done;
    guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, player, sp + SUB3E_STK_POS);
    v = g_s16(ctx, sp + SUB3E_STK_SCENE_OBJ);
    if (v >= 0) {
        guest_call(ctx, PSO3_TObjPlayer_SetSceneObj3E0, player, (u32)v);
        guest_call(ctx, PSO3_TObjPlayer_SetSub3DC, player, guest_call(ctx, PSO3_Area_Lookup, (u32)g_s16(ctx, sp + SUB3E_STK_SCENE_OBJ)));
    }
    g_w32(ctx, player + PLAYER_FACING, (u32)g_s16(ctx, sp + SUB3E_STK_FIELD_60));
    /* Step 3: only for a player that is active in this map and not in an action that forbids it. */
    if ((s32)guest_call(ctx, PSO3_TObjPlayer_IsActiveInCurrentMap, player) == 0) goto done;
    if ((s32)guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, player, 0x8100u /* lis 1; addi -0x7f00 */) != 0) goto done;
    if ((s32)guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, player, 0x200) != 0) {
        if (g_s16(ctx, player + PCHAIR_ENABLED) <= 2) goto done;
    }
    if ((s32)guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, player, 0x4000) != 0) {
        if (g_s16(ctx, player + PCHAIR_ENABLED) == 0) goto done;
    }
    /* Step 4: set the area id, apply the flag (set / clear 0x100000) and stop the player (DoAction 1). */
    v = g_s16(ctx, sp + SUB3E_STK_AREA);
    if (v >= 0) guest_call(ctx, PSO3_TObj_SetAreaIdForScene, player, (u32)v);
    v = g_s16(ctx, sp + SUB3E_STK_FLAG);
    if (v == 1) guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, player, 0x100000u);
    else if (v == 0) guest_call(ctx, PSO3_TObjMotion_ClearFlags30, player, 0x100000u);
    guest_call(ctx, PSO3_TObjPlayer_DoAction, player, 1, 0);
done:
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TPlyPK editor object: fields reset by SetDefaults. */
enum {
    PLYPK_BYTE_0F = 0xF,
    PLYPK_BYTE_12 = 0x12,
    PLYPK_TABLE_20 = 0x20     /* four bytes, default 0x14 */
};

/** 800ED868 PSO3_TPlyPK_SetDefaults (108 instructions). Sets every PK editor setting to its default value and fills the byte tables: for 15 settings the default getter is called and its value passed to the matching clamped setter; then settings 0x10 (0), 0xFF, 0x3E6 (0) and 0x1C (10) are set and the plain bytes cleared / filled. Returns 0x14 in r3. */
void port_TPlyPK_SetDefaults(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    /* Step 1: { default getter, clamped setter } pairs. */
    static const u32 pair[15][2] = {
        { PSO3_Global_Return0J, PSO3_TPlyPKEditor_SetClampedBool }, { PSO3_Stub_Return0_P, PSO3_TPlyPKEditor_SetClampedByteAt1 }, { PSO3_Stub_Return0_O, PSO3_TPlyPKEditor_SetClampedByteAt2 },
        { PSO3_Stub_Return0_N, PSO3_TPlyPKEditor_SetClampedByteAt3 }, { PSO3_Stub_Return0_M, PSO3_TPlyPKEditor_SetClampedByteAt4 }, { PSO3_Stub_Return0_L, PSO3_TPlyPKEditor_SetClampedByteAt5 },
        { PSO3_Stub_Return0_K, PSO3_TPlyPKEditor_SetClampedByteAt6 }, { PSO3_Stub_Return0_J, PSO3_TPlyPKEditor_SetClampedByteAt7 }, { PSO3_Stub_Return0_I, PSO3_TPlyPKEditor_SetClampedByteAt8 },
        { PSO3_Stub_Return0_H, PSO3_TPlyPKEditor_SetClampedByteAt9 }, { PSO3_Stub_Return0_G, PSO3_TPlyPKEditor_SetClampedByteAtA }, { PSO3_Stub_Return0_F, PSO3_TPlyPKEditor_SetClampedByteAtB },
        { PSO3_Stub_Return0_E, PSO3_TPlyPKEditor_SetClampedByteAtC }, { PSO3_Stub_Return0_D, PSO3_TPlyPKEditor_SetClampedByteAtD }, { PSO3_Stub_Return0_C, PSO3_Object_SetByteE },
    };
    /* Step 2: apply each default through its setter. */
    for (unsigned i = 0; i < 15; i++) {
        const u32 value = guest_call(ctx, pair[i][0], self);
        guest_call(ctx, pair[i][1], self, value);
    }
    /* Step 3: the remaining settings and byte tables. */
    guest_call(ctx, PSO3_Object_SetClampedByte10, self, 0);
    guest_call(ctx, PSO3_U8_IsNotFF_ThunkD, self, 0xFF);
    guest_call(ctx, PSO3_TObjPlayer_Return3E6_Thunk2, self, 0);
    guest_call(ctx, PSO3_Object_SetClamped1c, self, 0xA);
    g_w8(ctx, self + PLYPK_BYTE_12, 0);
    for (u32 i = 0; i < 4; i++) g_w8(ctx, self + PLYPK_TABLE_20 + i, 0x14);
    ctx->gpr[3] = 0x14;
    g_w8(ctx, self + PLYPK_BYTE_0F, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* body of 800EE66C; returns r3. self/arg4/arg5 = r28/r29/r30 of the original */

/* PK editor action entries: kinds and player fields. */
enum {
    PKE_KIND_NEVER = 0,
    PKE_KIND_ALWAYS = 1,
    PKE_KIND_ITEM = 2,       /* arg 2: needs a usable item slot */
    PKE_KIND_TECH = 3,       /* arg = technique id: needs TP and tech level */
    PKE_KIND_ACTION = 4,     /* arg = action id 0..0xC */
    PKE_KIND_FLAGGED = 5,
    PKE_KIND_DISABLED = 6,
    PKE_KIND_MAX = 7
};
#define PKE_BLOCKING_FLAGS 0x20006   /* flags at player+0x30 that disable the entry */

/* TechParams fields (named in readability round 3). */
enum {
    TECHPARAMS_COST = 0x10,   /* s16 TP cost in the Tech_ComputeLevelParams result */
};

/** 800EE3CC PSO3_TPlyPKEditor_ActionEntry_IsUsableNow (168 instructions). Jump-table (kind & 0xFF, 0..7) test whether the PK editor action entry can be used now: kind 0 never, 1 always, 2 item, 3 technique (enough TP for its level, special rules for ids 0xE and 0x11), 4 action, 5 flag test, 6 never, 7+ always. Returns 0 or 1. */
void port_TPlyPKEditor_ActionEntry_IsUsableNow(CPUState* ctx) {
    const u32 self = ctx->gpr[3], kind = ctx->gpr[4] & 0xFF, arg = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 res = 0;
    (void)sp;
    ctx->gpr[29] = self; ctx->gpr[30] = arg;
    if (kind > PKE_KIND_MAX) { res = 0; goto done; }
    switch (kind) {
    case PKE_KIND_NEVER: res = 0; goto done;
    case PKE_KIND_ALWAYS: res = 1; goto done;
    case PKE_KIND_ITEM:
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, PKE_BLOCKING_FLAGS) != 0) { res = 0; goto done; }
        if (guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList, ctx->gpr[3]) == 0) { res = 0; goto done; }
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk17, self) == 0) { res = 0; goto done; }
        if ((arg & 0xFF) != 2) { res = 1; goto done; }
        {
            const u32 slot = guest_call(ctx, PSO3_Item_GetSlotKind6, self);
            if (slot == 0) { res = 0; goto done; }
            if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0_Thunk, slot) != 0) { res = 1; goto done; }
            res = 0; goto done;
        }
    case PKE_KIND_TECH: {
        if (guest_call(ctx, PSO3_TObjPlayer_TechLevels_TestBit2, self + PKE_PLY_TECHS) != 0) { res = 0; goto done; }
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, PKE_BLOCKING_FLAGS) != 0) { res = 0; goto done; }
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk17, self) == 0) { res = 0; goto done; }
        const u32 u16v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
        ctx->gpr[31] = u16v;
        const u32 lvl = guest_call(ctx, PSO3_PlySlotList10_GetTechLevel, self + PKE_PLY_TECHS, arg & 0xFF);
        ctx->gpr[30] = arg & 0xFF;
        const u32 params = guest_call(ctx, PSO3_Tech_ComputeLevelParams, arg & 0xFF, lvl & 0xFF, u16v);
        const s32 need = (s16)g_u16(ctx, params + TECHPARAMS_COST);
        const s32 have = (s16)g_u16(ctx, self + PKE_PLY_TP);
        ctx->gpr[3] = (u32)need;
        if (have - need < 0) { res = 0; goto done; }
        if ((arg & 0xFF) == 0x11) {
            if (guest_call(ctx, PSO3_Mode_GetVariantKind, ctx->gpr[3]) == 1) { res = 0; goto done; }
            res = 1; goto done;
        }
        if ((arg & 0xFF) == 0xE) {
            if (guest_call(ctx, PSO3_TObj_TestFlags334ViaThunk, self) == 0) { res = 0; goto done; }
            if (guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules, ctx->gpr[3]) != 0) { res = 0; goto done; }
            if (guest_call(ctx, PSO3_Mode_GetVariantKind, ctx->gpr[3]) == 1) { res = 0; goto done; }
            res = 1; goto done;
        }
        res = 1; goto done;
    }
    case PKE_KIND_ACTION: {
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk17, self) == 0) { res = 0; goto done; }
        const u32 k = arg & 0xFF;
        if (k == 0xA) { res = 1; goto done; }
        if ((s32)k > 0xA) {
            if ((s32)k >= 0xC) { res = 1; goto done; }
            /* k == 0xB */
            if (guest_call(ctx, PSO3_TObj_TestFlags334ViaThunk, self) == 0) { res = 0; goto done; }
            if (guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules, ctx->gpr[3]) == 0) { res = 1; goto done; }
            res = 0; goto done;
        }
        if ((s32)k >= 9) {
            /* k == 9 */
            if (guest_call(ctx, PSO3_Mode_GetVariantKind, ctx->gpr[3]) != 1) { res = 1; goto done; }
            res = 0; goto done;
        }
        res = 1; goto done;
    }
    case PKE_KIND_FLAGGED:
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk8, self + PKE_PLY_FLAGS_4AC) == 0) { res = 0; goto done; }
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, PKE_BLOCKING_FLAGS) != 0) { res = 0; goto done; }
        if (guest_call(ctx, PSO3_Bits32_Test_Thunk17, self) == 0) { res = 0; goto done; }
        res = 1; goto done;
    case PKE_KIND_DISABLED: res = 0; goto done;
    default: res = 1; goto done;
    }
done:
    ctx->gpr[3] = res;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EE66C PSO3_TPlyPKEditor_ActionEntry_IsValid (268 instructions). Checks whether an editor action entry (type r4, id r5) is valid for the player; falls back to IsUsableNow. The work is done by q77_g5_isvalid; this wrapper only saves and restores r28..r31 and passes the stack frame (sp). */
void port_TPlyPKEditor_ActionEntry_IsValid(CPUState* ctx) {
    const u32 self = ctx->gpr[3], entry_kind = ctx->gpr[4], entry_id = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[28] = self; ctx->gpr[29] = entry_kind; ctx->gpr[30] = entry_id;
    const u32 result = q77_g5_isvalid(ctx, self, entry_kind, entry_id, sp);
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* Snd98 packet: stack slots (frame 0x2AA0) and fields of the connection object. */
enum {
    SND98_STK_PKT = 0x8,            /* packet start: +0 command, +1 flag, +2 u16 size */
    SND98_STK_SIZE = 0xA,
    SND98_STK_BODY = 0xC,           /* copy of the roster entry */
    SND98_STK_CARD_BLOCK = 0x428,
    SND98_STK_TRADE = 0x544,
    SND98_STK_PROFILE = 0x55C,
    SND98_STK_AUTOREPLY_FLAG = 0x680,
    SND98_STK_AUTOREPLY_TEXT = 0x684,
    SND98_STK_EXTRA = 0x884,        /* 0x21FC bytes */
    SND98_CONN_READY = 0x3910,      /* connection: nonzero when sending is allowed */
    SND98_CONN_ROSTER = 0x3988,     /* connection: own roster entry */
    SND98_CMD = 0x98,
    SND98_PKT_SIZE = 0x2A78
};

/* CharRec fields (named in readability round 3). */
enum {
    CHARREC_VISUAL = 0x370,   /* the CharVisual block of the character record */
};

/** 800EFFE4 PSO3_Net_Snd98_LeaveGameCharData (90 instructions). Build the SND98_PKT_SIZE-byte 0x98 packet from the arguments (own roster entry, card block, trade counters, profile text, room list, auto reply, extra block) and send it through the connection's vtable method 0x28. Does nothing when the connection is not ready. */
void port_Net_Snd98_LeaveGameCharData_q77(CPUState* ctx) {
    const u32 self = ctx->gpr[3], char_info = ctx->gpr[4], card_block = ctx->gpr[5], trade_counters = ctx->gpr[6], room_list = ctx->gpr[7];
    const u32 auto_reply = ctx->gpr[8], profile = ctx->gpr[9], extra_block = ctx->gpr[10];
    u32 old[8];
    for (unsigned i = 0; i < 8; i++) old[i] = ctx->gpr[24 + i];
    const u32 sp = port_frame_enter(ctx, 0x2AA0);
    ctx->gpr[31] = self; ctx->gpr[30] = char_info; ctx->gpr[24] = card_block; ctx->gpr[25] = trade_counters;
    ctx->gpr[26] = room_list; ctx->gpr[27] = auto_reply; ctx->gpr[28] = profile; ctx->gpr[29] = extra_block;
    if (g_u32(ctx, self + SND98_CONN_READY) != 0) {
        /* Step 1: fix the character appearance and update the own roster entry. */
        guest_call(ctx, PSO3_CharAppearance_ValidateAndFix, char_info + CHARREC_VISUAL);
        guest_call(ctx, PSO3_PlayerRoster_CopyEntry_Tail, self + SND98_CONN_ROSTER, char_info);
        guest_call(ctx, PSO3_SlotData_Init_Thunk2, sp + SND98_STK_PKT);
        /* Step 2: clear the packet and write its header (command 0x98, flag 4, size). */
        guest_call(ctx, SDK_memset, sp + SND98_STK_PKT, 0, SND98_PKT_SIZE);
        ctx->gpr[30] = sp + SND98_STK_BODY;
        g_w8(ctx, sp + SND98_STK_PKT, SND98_CMD);
        g_w8(ctx, sp + 9, 4);
        g_w16(ctx, sp + SND98_STK_SIZE, SND98_PKT_SIZE);
        guest_call(ctx, PSO3_PlayerRoster_CopyEntry_Tail, sp + SND98_STK_BODY, self + SND98_CONN_ROSTER);
        /* Step 3: copy the card block, trade counters and profile text. */
        guest_call(ctx, PSO3_Net_CopyBlock11c, sp + SND98_STK_CARD_BLOCK, card_block);
        guest_call(ctx, PSO3_Struct1c_CopyWords2, sp + SND98_STK_TRADE, trade_counters);
        guest_call(ctx, SDK_strncpy, sp + SND98_STK_PROFILE, profile, 0xAC);
        enhance_ar_info_text(ctx,sp+0x55C,0xAC);
        /* Step 4: room list (count byte at +1, 4-byte entries from +4), auto reply and extra block. */
        for (u32 i = 0; i < (u32)g_u8(ctx, room_list + 1); i++) {      /* cmpw r6, lbz 1(r26): count re-read each pass */
            g_w32(ctx, sp + SND98_STK_PKT + 0x600 + 4 * i, g_u32(ctx, room_list + 4 + 4 * i));
        }
        g_w32(ctx, sp + SND98_STK_AUTOREPLY_FLAG, g_u8(ctx, auto_reply + 1));
        guest_call(ctx, SDK_strncpy, sp + SND98_STK_AUTOREPLY_TEXT, auto_reply + 4, 0x1FF);
        g_w16(ctx, sp + SND98_STK_SIZE, SND98_PKT_SIZE);
        guest_call(ctx, PSO3_TItem_Nop_d, sp + SND98_STK_BODY);
        guest_call(ctx, SDK_memmove, sp + SND98_STK_EXTRA, extra_block, 0x21FC);
        guest_call(ctx, PSO3_ByteSwap32And16Alt2, sp + SND98_STK_PKT);
        /* Step 5: byte-swap and send through vtable method 0x28, then free the packet buffer. */
        const u32 vt = g_u32(ctx, self + TOBJ_VTABLE);
        const u32 method = g_u32(ctx, vt + NETVT_SEND);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, sp + SND98_STK_PKT, SND98_PKT_SIZE);
        guest_call(ctx, PSO3_SysFreeAndFree6, sp + SND98_STK_PKT, 0xFFFFFFFFu);
    }
    for (unsigned i = 0; i < 8; i++) ctx->gpr[24 + i] = old[i];
    port_frame_leave(ctx, 0x2AA0);
}

/* Memory-card write: globals and stack slots (frame 0x30). */
#define MEMCARD_LAST_ERROR SMALL_DATA(-0x553C)     /* s32: result of the last card operation (0 ok, negative error) */
#define MEMCARD_WRITE_CALLBACK G_MEMCARD_WRITE_CALLBACK /* completion callback handed to CARDWriteAsync */
#define MEMCARD_BUSY_MASK SMALL_DATA(-0x5550)      /* bit mask of channels with a write in flight (0x10 << channel) */
enum { MEMWR_STK_SECTOR_SIZE = 0x8 };              /* u32: sector size, then the byte length to create */

/* MemCard fields (named in readability round 3). */
enum {
    CARDSTAT_BANNER_FORMAT = 0x2E,   /* u8 banner format / attribute bits of the CARDStat */
    CARDSTAT_ICON_SPEED = 0x36,   /* u16 icon animation speed bits of the CARDStat */
    CARDSTAT_ICON_FORMAT = 0x34,   /* u16 icon format bits of the CARDStat */
    CARDSTAT_ICON_ADDR = 0x30,   /* u32 icon data offset in the file (set to 0x40) */
    CARDSTAT_COMMENT_ADDR = 0x38,   /* u32 comment offset in the file (cleared) */
};

/** 800F9DF8 PSO3_MemCard_WriteFileImpl (148 instructions). Opens/creates a memory card file and starts an async write of its data, updating the card status block; returns 0 or a negative error (also stored in the error global). Channel >= 2 returns 0 untouched. The file length is sector size * sector count. */
void port_MemCard_WriteFileImpl(CPUState* ctx) {
    const u32 channel = ctx->gpr[3], file_name = ctx->gpr[4], data = ctx->gpr[5], sector_count = ctx->gpr[6], extra_flag = ctx->gpr[8];
    u32 saved[5];
    for (unsigned i = 0; i < 5; i++) saved[i] = ctx->gpr[27 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 st = G_CARD_STAT_BUF; /* lis -0x7fb6; addi 0x6110 */
    const u32 card = G_CARD_FILE_INFO; /* lis -0x7fb6; addi 0x60fc */
    s32 result;
    ctx->gpr[27] = file_name; ctx->gpr[31] = data; ctx->gpr[28] = sector_count; ctx->gpr[30] = channel; ctx->gpr[29] = extra_flag;
    /* Step 1: only channels 0 and 1 exist. */
    if ((s32)channel >= 2) { ctx->gpr[3] = 0; goto done; }
    /* Step 2: byte length = sector size * sector count; open the file or create it. */
    guest_call(ctx, SDK_CARDGetSectorSize, channel, sp + MEMWR_STK_SECTOR_SIZE);
    {
        const u32 bytes = g_u32(ctx, sp + MEMWR_STK_SECTOR_SIZE) * sector_count;
        g_w32(ctx, sp + MEMWR_STK_SECTOR_SIZE, bytes);
        result = (s32)guest_call(ctx, PSO3_MemCard_OpenOrCreate, channel, file_name, data, bytes);
    }
    /* Step 3: map the open result to the error global: -1 stays -1, -3 becomes -0xFF, anything else but 0 / -7 becomes -0xFD. */
    if (result == -1) { g_w32(ctx, MEMCARD_LAST_ERROR, (u32)-1); ctx->gpr[3] = (u32)-1; goto done; }
    if (result == -3) { g_w32(ctx, MEMCARD_LAST_ERROR, (u32)-0xFF); ctx->gpr[3] = (u32)-0xFF; goto done; }
    if (result != 0 && result != -7) { g_w32(ctx, MEMCARD_LAST_ERROR, (u32)-0xFD); ctx->gpr[3] = (u32)-0xFD; goto done; }
    if ((extra_flag & 0xFF) != 0) guest_call(ctx, 0x80331654u, channel, g_u32(ctx, card + 4), 0x1C);
    /* Step 4: read the file status and rewrite its attribute / banner / icon fields in the status block, then start the async write. */
    guest_call(ctx, SDK_CARDGetStatus, channel, g_u32(ctx, card + 4), st);
    {
        const u32 b2e = g_u8(ctx, st + CARDSTAT_BANNER_FORMAT), h36 = g_u16(ctx, st + CARDSTAT_ICON_SPEED), h34 = g_u16(ctx, st + CARDSTAT_ICON_FORMAT);
        u32 r4 = b2e & 0xFFFFFFFCu;
        const u32 r6 = r4 | 2;
        u32 r0 = h36 & 0xFFFFFFFCu;
        r4 = r0 | 3;
        g_w8(ctx, st + CARDSTAT_BANNER_FORMAT, r6);
        r0 = h34 & 0xFFFFFFFCu;
        const u32 r5 = r6 & 0xFF;
        const u32 r8 = r0 | 2;
        g_w32(ctx, st + CARDSTAT_ICON_ADDR, 0x40);
        const u32 r9 = r5 & ~4u;
        r0 = r4 & 0xFFFF;
        g_w16(ctx, st + CARDSTAT_ICON_SPEED, r4);
        r0 &= ~0xCu;
        const u32 queue = g_u32(ctx, MEMCARD_WRITE_CALLBACK);
        g_w32(ctx, st + CARDSTAT_COMMENT_ADDR, 0);
        g_w8(ctx, st + CARDSTAT_BANNER_FORMAT, r9);
        g_w16(ctx, st + CARDSTAT_ICON_FORMAT, r8);
        g_w16(ctx, st + CARDSTAT_ICON_SPEED, r0);
        result = (s32)guest_call(ctx, SDK_CARDWriteAsync, card, data, queue, 0, 0);
    }
    /* Step 5: on success mark the channel busy (0x10 << channel); otherwise store the error. */
    if (result == 0) {
        const u32 old = g_u32(ctx, MEMCARD_BUSY_MASK);
        const u32 sh = channel & 0x3F;
        const u32 bit = sh >= 32 ? 0 : (0x10u << sh);
        g_w32(ctx, MEMCARD_LAST_ERROR, 0);
        ctx->gpr[3] = 0;
        g_w32(ctx, MEMCARD_BUSY_MASK, old | bit);
    } else if (result == -1) {
        g_w32(ctx, MEMCARD_LAST_ERROR, (u32)-1); ctx->gpr[3] = (u32)-1;
    } else {
        g_w32(ctx, MEMCARD_LAST_ERROR, (u32)-0xFD); ctx->gpr[3] = (u32)-0xFD;
    }
done:
    for (unsigned i = 0; i < 5; i++) ctx->gpr[27 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

/* Save block encryption: sizes. */
#define SAVE_BLOCK_SIZE 0x194B0u         /* bytes of the encrypted save block (key and CRC included) */
#define SAVE_BLOCK_KEY_END 0x194ACu      /* the block's own key word sits at this offset, after the payload */

/** 801190B8 PSO3_EncryptBlock (92 instructions). Writes a fresh key and CRC into the save block, encrypts it in place with the V2 cipher, then re-encrypts a copy with the LFG cipher and copies it back. Steps: new random key (stored at the end of the payload), CRC with the CRC field zeroed, V2 crypt seeded with the key, then an LFG pass through two temporary copies. */
void port_EncryptBlock(CPUState* ctx) {
    const u32 block = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 crypt = G_CRYPT_STATE; /* lis -0x7fb6; addi 0x7c34 */
    const u32 keys = G_CRYPT_SEEDS;  /* lis -0x7fb6; addi 0x7d28 */
    u32 second_copy, first_copy, value;
    ctx->gpr[31] = block;
    /* Step 1: fresh key from the V2 generator, stored with the block; the CRC field (+0xC) is zeroed, the CRC computed over the block and stored. */
    value = guest_call(ctx, PSO3_V2Crypt_Next_8002A73C, crypt);
    guest_call(ctx, PSO3_Object_Set194AC, block, value);
    guest_call(ctx, PSO3_Object_Set0C, block, 0);
    value = guest_call(ctx, PSO3_CRC32, block, SAVE_BLOCK_SIZE /* lis 2; addi -0x6b50 */);
    guest_call(ctx, PSO3_Object_Set0C, block, value);
    /* Step 2: V2-encrypt the block in place with that key, then switch the cipher to the second seed and run the LFG pass. */
    value = guest_call(ctx, PSO3_Object_Get194AC, block);
    guest_call(ctx, PSO3_V2Crypt_Init, crypt, value);
    guest_call(ctx, PSO3_V2Crypt_Crypt, crypt, block, SAVE_BLOCK_KEY_END /* lis 2; addi -0x6b54 */);
    guest_call(ctx, PSO3_V2Crypt_Init, crypt, g_u32(ctx, keys));
    guest_call(ctx, PSO3_LFG_DecryptInPlace, crypt, block, SAVE_BLOCK_SIZE);
    /* Step 3: two temporary copies (allocated and initialised): copy the block into the first, LFG-encrypt it into the second, copy that back and free both. */
    first_copy = guest_call(ctx, PSO3_SysAlloc_8002C654, SAVE_BLOCK_SIZE);
    ctx->gpr[30] = first_copy;
    if (first_copy != 0) { first_copy = guest_call(ctx, PSO3_InitAllSlots, first_copy); ctx->gpr[30] = first_copy; }
    second_copy = guest_call(ctx, PSO3_SysAlloc_8002C654, SAVE_BLOCK_SIZE);
    ctx->gpr[29] = second_copy;
    if (second_copy != 0) { second_copy = guest_call(ctx, PSO3_InitAllSlots, second_copy); ctx->gpr[29] = second_copy; }
    guest_call(ctx, PSO3_SaveImage_Copy, first_copy, block);
    guest_call(ctx, PSO3_V2Crypt_Init, crypt, g_u32(ctx, keys + 4));
    guest_call(ctx, PSO3_LFG_Init, crypt);
    guest_call(ctx, PSO3_LFG_EncryptBuffer, crypt, first_copy, second_copy, SAVE_BLOCK_SIZE);
    guest_call(ctx, PSO3_SaveImage_Copy, block, second_copy);
    guest_call(ctx, PSO3_SaveSlotArray7_Dtor, second_copy, 1);
    guest_call(ctx, PSO3_SaveSlotArray7_Dtor, first_copy, 1);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Priority list: global lists, entry layout (0x18 bytes each) and 0x44-byte source records. */
#define PRIO_HEAP G_PRIO_HEAP     /* heap the entry arrays are allocated from */
#define PRIO_POOL G_PRIO_POOL     /* ARAM memory pool the data is uploaded to */
#define PRIO_ENTRIES G_PRIO_ENTRIES          /* entry table, one PRIO_ENTRY_SIZE entry per slot */
#define PRIO_HANDLES G_DATABUF_BASE          /* pool allocation handle per slot (8 bytes each) */
enum {
    PRIO_ENTRY_SIZE = 0x18,
    PRIO_ENTRY_LIST = 0x10,   /* entry: pointer to the packed 8-byte list */
    PRIO_RECORD_SIZE = 0x44,
    PRIO_REC_VALUE = 0x8,     /* source record: u16 value (record id at +0, -1 = unused) */
    PRIO_REC_A = 0xA,         /* s16 */
    PRIO_REC_B = 0xC,         /* s16 */
    PRIO_OUT_B = 4,           /* packed element: u16 value, s16 B at +4, s16 A at +6 */
    PRIO_OUT_A = 6,
    PRIO_OUT_SIZE = 8
};

/** 80123D60 PSO3_PrioList_InsertAllocatedAlt (106 instructions). Builds the priority-list entry for slot r3 from the 0x44-byte records at r4 (size r5) and uploads the data. Counts the used records (id != -1), packs them as 8-byte elements, replaces the slot's pool allocation with a new one of the given size and writes the data into it (through a temporary copy when the source is not 32-byte aligned). Returns 1, or 0 when the heap or pool is missing. */
void port_PrioList_InsertAllocatedAlt(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 slot = ctx->gpr[3], src = ctx->gpr[4], size = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 r3;
    ctx->gpr[29] = slot; ctx->gpr[30] = src;
    if (g_u32(ctx, PRIO_HEAP) == 0 || g_u32(ctx, PRIO_POOL) == 0) { r3 = 0; goto done; }
    {
        ctx->gpr[31] = size;
        /* Step 1: count the records in use (id != -1) into the entry. */
        const u32 count = size / PRIO_RECORD_SIZE;
        ctx->gpr[28] = count;
        const u32 entry = PRIO_ENTRIES + slot * PRIO_ENTRY_SIZE;   /* lis -0x7fb6; addi 0x7ee8 */
        ctx->gpr[27] = entry;
        g_w32(ctx, entry, 0);
        if ((s32)count > 0) {
            u32 rec = src;
            for (u32 i = 0; i < count; i++) {
                if (g_s16(ctx, rec) != -1) g_w32(ctx, entry, g_u32(ctx, entry) + 1);
                rec += PRIO_RECORD_SIZE;
            }
        }
        /* Step 2: allocate the packed element list (8 bytes per used record) and fill it. */
        r3 = guest_call(ctx, PSO3_Heap_AllocFrom_8009E8B4, g_u32(ctx, PRIO_HEAP), g_u32(ctx, entry) << 3);
        g_w32(ctx, entry + PRIO_ENTRY_LIST, r3);
        r3 = guest_call(ctx, SDK_memset, g_u32(ctx, entry + PRIO_ENTRY_LIST), 0, g_u32(ctx, entry) << 3);
        {
            u32 rec = src, out = g_u32(ctx, entry + PRIO_ENTRY_LIST);
            if ((s32)count > 0) {
                for (u32 i = 0; i < count; i++) {
                    if (g_s16(ctx, rec) != -1) {
                        g_w16(ctx, out, g_u16(ctx, rec + PRIO_REC_VALUE));
                        g_w16(ctx, out + PRIO_OUT_B, (u16)g_s16(ctx, rec + PRIO_REC_B));
                        g_w16(ctx, out + PRIO_OUT_A, (u16)g_s16(ctx, rec + PRIO_REC_A));
                        out += PRIO_OUT_SIZE;
                    }
                    rec += PRIO_RECORD_SIZE;
                }
            }
            r3 = G_TEXT_MARKUP_BUFFER_HI;   /* lis -0x7fb6 */
        }
        /* Step 3: free the slot's previous pool allocation (if any) and allocate a new one of the data size. */
        const u32 off = slot << 3;
        const u32 base = PRIO_HANDLES;   /* lis -0x7fb6; addi 0x7e58 */
        ctx->gpr[28] = off; ctx->gpr[29] = base;
        u32 r4 = g_u32(ctx, base + off);
        if (r4) r3 = guest_call(ctx, PSO3_PrioList_InsertSorted, g_u32(ctx, PRIO_POOL), r4);
        r3 = guest_call(ctx, PSO3_MemPool_AllocBySize, g_u32(ctx, PRIO_POOL), size);
        g_w32(ctx, base + off, r3);
        /* Step 4: upload the data; a source that is not 32-byte aligned goes through an aligned temporary copy. */
        if ((src & 0x1F) == 0) {
            const u32 r5 = g_u32(ctx, base + off);
            if (r5) r3 = guest_call(ctx, PSO3_Aram_WriteSync_Thunk, g_u32(ctx, PRIO_POOL), src, r5, size, 0);
        } else {
            r3 = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size);
            ctx->gpr[27] = r3;
            const u32 tmp = r3;
            r3 = guest_call(ctx, SDK_memmove, tmp, src, size);
            const u32 r5 = g_u32(ctx, base + off);
            if (r5) r3 = guest_call(ctx, PSO3_Aram_WriteSync_Thunk, g_u32(ctx, PRIO_POOL), tmp, r5, size, 0);
            r3 = guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, tmp);
        }
        r3 = 1;
    }
done:
    ctx->gpr[3] = r3;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TShopGenerator_Update helper: the checks shared by the per-player branches. Returns nonzero when the player is excluded.
   Not used: the original is written out inline below to keep r3 exact. */

/* TShopGenerator: fields, shop table and stack slots (frame 0x40). */
enum {
    SHOP_KIND = 0x84,             /* index into the shop table */
    SHOP_COUNTDOWN = 0x94,        /* frames left before the shop reacts again */
    SHOP_ENTRY_SIZE = 0x14,
    SHOP_ENTRY_ON_USE = 0xC,      /* shop entry: member function called when the player presses the button */
    SHOP_ENTRY_IS_BLOCKED = 0x10, /* shop entry: member function (player id) -> 1 when the shop cannot be used now */
    SHOP_STK_OLD_STATE = 0x8,     /* byte: the net state the seat had */
    SHOP_STK_LEAVE_PKT = 0xC,     /* net packet "left the shop" (state value at +8) */
    SHOP_STK_LEAVE_STATE = 0x14,
    SHOP_STK_ENTER_PKT = 0x18,    /* net packet "entered the shop" */
    SHOP_STK_ENTER_STATE = 0x20
};
#define SHOP_TABLE G_U16_VALIDATORS                 /* shop entries (SHOP_ENTRY_SIZE each) */
#define SHOP_COOLDOWN SMALL_DATA(-0x5178)      /* s32 frames until the next use is accepted */
#define SHOP_SEAT_STATES G_SHOP_SEAT_STATES   /* byte per seat: the last net shop state */
#define SHOP_USE_RANGE (GUEST_R2 - 0x6584)     /* f32 20.0: distance at which the shop can be used */

/** 8012D7D4 PSO3_TShopGenerator_Update (209 instructions). Counts down, sends the shop-state net packets for the local player and fires the shop entry's callback when the pad button is pressed in range. For shop kinds 8 and 0xC the local player's in-range state is sent to the server on changes (state 3 entered / 0 left). In the multi-player mode all four player slots are checked, otherwise only the local seat. */
void port_TShopGenerator_Update(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[30] = self;
    u32 r3 = ctx->gpr[3];
    const u32 r4i = g_u32(ctx, self + SHOP_KIND);
    r3 = g_u32(ctx, self + SHOP_COUNTDOWN);
    const u32 shop = SHOP_TABLE + r4i * SHOP_ENTRY_SIZE;   /* lis -0x7fbb; addi 0x63b8 */
    ctx->gpr[31] = shop;
    /* Step 1: count the delay down; do nothing while it runs, while shops are blocked, or while the memory card is busy. */
    if ((s32)r3 > 0) { g_w32(ctx, self + SHOP_COUNTDOWN, r3 - 1); goto done; }
    if (g_u32(ctx, G_QVM_G_FREEZE) != 0) goto done;
    r3 = guest_call(ctx, PSO3_GetGlobalByte5E38);
    r3 = (u32)(s32)(s8)r3;
    r3 = guest_call(ctx, PSO3_MemCard_FinishAndClose, r3);
    if (r3) goto done;
    r3 = guest_call(ctx, PSO3_MemCard_GetOpState);
    if (r3) goto done;
    /* Step 2: tick the global cooldown. */
    r3 = g_u32(ctx, SHOP_COOLDOWN);
    if ((s32)r3 > 0) g_w32(ctx, SHOP_COOLDOWN, r3 - 1);
    {
        /* Step 3: shop kinds 8 and 0xC report the local player entering / leaving range to the server (state 3 / 0). */
        const u32 kind = g_u32(ctx, self + SHOP_KIND);
        if (kind == 8 || kind == 0xC) {
            r3 = guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer);
            const u32 player = r3;
            if (player) {
                set_fpr(ctx, 1, g_f32(ctx, SHOP_USE_RANGE));
                r3 = guest_call(ctx, PSO3_TShopGenerator_CheckRangeAndFacing, self, player);
                const u32 inRange = r3;
                u32 b = g_u8(ctx, SHOP_SEAT_STATES + g_u32(ctx, G_GAME_HUD_SEAT));
                g_w8(ctx, sp + SHOP_STK_OLD_STATE, b);
                if (inRange && (s32)(s8)b != 3) {
                    r3 = guest_call(ctx, PSO3_GetGlobalByte6CC8ViaThunk, sp + SHOP_STK_ENTER_PKT);
                    g_w8(ctx, sp + SHOP_STK_ENTER_STATE, 3);
                    r3 = guest_call(ctx, PSO3_Net_PrepareAndSend, sp + SHOP_STK_ENTER_PKT);
                } else if (inRange == 0 && g_u8(ctx, sp + SHOP_STK_OLD_STATE) == 3) {
                    r3 = guest_call(ctx, PSO3_GetGlobalByte6CC8ViaThunk, sp + SHOP_STK_LEAVE_PKT);
                    g_w8(ctx, sp + SHOP_STK_LEAVE_STATE, 0);
                    r3 = guest_call(ctx, PSO3_Net_PrepareAndSend, sp + SHOP_STK_LEAVE_PKT);
                }
            }
        }
    }
    /* Step 4a: multi-player mode: test every player slot 0..3: in range, shop not blocked, player free, pad button pressed -> call the shop's use function. */
    r3 = guest_call(ctx, PSO3_Mode_StubbedModeFlag);
    if ((s32)r3 == 1) {
        for (u32 slot = 0; (s32)slot < 4; slot++) {
            ctx->gpr[29] = slot;
            r3 = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
            const u32 pl = r3;
            ctx->gpr[28] = pl;
            if (!pl) continue;
            set_fpr(ctx, 1, g_f32(ctx, SHOP_USE_RANGE));
            r3 = guest_call(ctx, PSO3_TShopGenerator_CheckRangeAndFacing, self, pl);
            if (!r3) continue;
            r3 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, pl);
            r3 = guest_call(ctx, PSO3_TShopGenerator_IsCurrentShopFlagged, r3);
            if ((s32)r3 == 1) continue;
            r3 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, pl);
            r3 = guest_call(ctx, PSO3_Stub_Return0_Thunk5, r3);
            if ((s32)r3 == 1) continue;
            r3 = guest_call(ctx, PSO3_TObj_TestFlags334_Thunk4, pl);
            if ((s32)r3 == 1) continue;
            r3 = guest_call(ctx, PSO3_TObj_HasFlag334_100, pl);
            if ((s32)r3 == 1) continue;
            r3 = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, g_u32(ctx, G_GAME_HUD_SEAT));
            if (!r3) continue;
            r3 = guest_call(ctx, PSO3_Lobby_IsCounterFreeForPlayer, r3);
            if (r3) continue;
            const u32 method = g_u32(ctx, shop + SHOP_ENTRY_IS_BLOCKED);
            ctx->gpr[27] = method;
            r3 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, pl);
            r3 = guest_call(ctx, PSO3_SplitScreen_GateValue_8012EA50, r3);
            ctx->gpr[12] = method; ctx->ctr = method;
            r3 = guest_call(ctx, method, r3 & 0xFFFFu);
            if ((s32)r3 == 1) continue;
            if ((s32)g_u32(ctx, SHOP_COOLDOWN) > 0) continue;
            r3 = guest_call(ctx, PSO3_Get3CC, pl);
            r3 = G_BATTLE_CARD_TABLE + r3 * 0x50 + 0x20;   /* lis -0x7fb6; addi 0x2918; addi 0x20 */
            r3 = guest_call(ctx, PSO3_Pad_IsPressed, r3, 4);
            if (!r3) continue;
            const u32 m2 = g_u32(ctx, shop + SHOP_ENTRY_ON_USE);
            ctx->gpr[12] = m2; ctx->ctr = m2;
            r3 = guest_call(ctx, m2, pl);
        }
        goto done;
    }
    /* Step 4b: single-player: the same tests for the local seat only. */
    r3 = g_u32(ctx, G_GAME_HUD_SEAT);
    r3 = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, r3);
    {
        const u32 pl = r3;
        ctx->gpr[27] = pl;
        if (!pl) goto done;
        r3 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, pl);
        r3 = guest_call(ctx, PSO3_TShopGenerator_IsCurrentShopFlagged, r3);
        if ((s32)r3 == 1) goto done;
        r3 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, pl);
        r3 = guest_call(ctx, PSO3_Stub_Return0_Thunk5, r3);
        if ((s32)r3 == 1) goto done;
        r3 = guest_call(ctx, PSO3_TObj_TestFlags334_Thunk4, pl);
        if ((s32)r3 == 1) goto done;
        r3 = guest_call(ctx, PSO3_TObj_HasFlag334_100, pl);
        if ((s32)r3 == 1) goto done;
        r3 = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, g_u32(ctx, G_GAME_HUD_SEAT));
        if (!r3) goto done;
        r3 = guest_call(ctx, PSO3_Lobby_IsCounterFreeForPlayer, r3);
        if (r3) goto done;
        const u32 method = g_u32(ctx, shop + SHOP_ENTRY_IS_BLOCKED);
        ctx->gpr[28] = method;
        r3 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, pl);
        r3 = guest_call(ctx, PSO3_SplitScreen_GateValue_8012EA50, r3);
        ctx->gpr[12] = method; ctx->ctr = method;
        r3 = guest_call(ctx, method, r3 & 0xFFFFu);
        if ((s32)r3 == 1) goto done;
        set_fpr(ctx, 1, g_f32(ctx, SHOP_USE_RANGE));
        r3 = guest_call(ctx, PSO3_TShopGenerator_CheckRangeAndFacing, self, pl);
        if (!r3) goto done;
        if ((s32)g_u32(ctx, SHOP_COOLDOWN) > 0) goto done;
        r3 = guest_call(ctx, PSO3_Get3CC, pl);
        r3 = G_BATTLE_CARD_TABLE + r3 * 0x50 + 0x20;
        r3 = guest_call(ctx, PSO3_Pad_IsPressed, r3, 4);
        if (!r3) goto done;
        const u32 m2 = g_u32(ctx, shop + SHOP_ENTRY_ON_USE);
        ctx->gpr[12] = m2; ctx->ctr = m2;
        r3 = guest_call(ctx, m2, pl);
    }
done:
    ctx->gpr[3] = r3;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* TWindowCtrl: fields. */
enum {
    WINCTRL_VTABLE = 0x18,
    WINCTRL_BREAKIN = 0x2C,       /* TWindowBreakIn (not in battle stages) */
    WINCTRL_WINDOW_30 = 0x30,     /* window */
    WINCTRL_TIME_SERVER = 0x34,   /* TWindowTimeServer (lobby) */
    WINCTRL_WINDOW_38 = 0x38,     /* window */
    WINCTRL_CHAT = 0x3C,          /* TWindowChat (not in story battles) */
    WINCTRL_UI_40 = 0x40,         /* UI object */
    WINCTRL_UI_44 = 0x44,         /* UI object */
    WINCTRL_WINDOW_48 = 0x48,     /* window */
    WINCTRL_PLAYERS = 0x4C,       /* TWindowCtrlPlayer[12], one per player (battle) or just the local seat */
    WINCTRL_PARTY = 0x7C,         /* TWindowPartyStatus[3] */
    WINCTRL_FIELD_88 = 0x88,      /* 4 words, cleared */
    WINCTRL_CHAT_ARG = 0x98,      /* passed to the chat window constructor */
    WINCTRL_PLAYER_COUNT = 12,
    WINCTRL_PARTY_COUNT = 3,
    WINCTRL_FIELD_88_COUNT = 4,
    WINCTRL_BREAKIN_SIZE = 0x64,  /* object sizes */
    WINCTRL_CHAT_SIZE = 0x40,
    WINCTRL_PLAYER_SIZE = 0x30,
    WINCTRL_TIME_SERVER_SIZE = 0x68
};
#define WINCTRL_INSTANCE G_WINCTRL_INSTANCE   /* the one live TWindowCtrl (the previous one is deleted) */

/* TWindowCtrl fields (named in readability round 3). */
enum {
    WINCTRL_FLAGS = 0x1C,   /* u16 flag bits (bit 1 read by Object_Get1cHalfBit1) */
    WINCTRL_OPEN_TIMER = 0x1E,   /* s16 frame counter of the HUD open sequence */
    WINCTRL_OPEN_STEP = 0x20,   /* s16 index of the next window in the open sequence */
};

/** 80156D44 PSO3_TWindowCtrl_Ctor (153 instructions). Construct the window controller object and its chat/player/party/time sub-windows: sets the vtable, replaces the singleton, clears the fields and creates the break-in window (not in battle stages), the chat window (not in story battles), the per-player windows, the party status windows (scene sub 0) and, in the lobby, the time-server and room windows. */
void port_TWindowCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* Step 1: base object, vtable, and become the one live controller (the old one is deleted). */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + WINCTRL_VTABLE, VTABLE_TWindowCtrl);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWCTRL_CLASS_NAME_PTR));
    const u32 prev = g_u32(ctx, WINCTRL_INSTANCE);
    if (prev != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, prev);
    g_w32(ctx, WINCTRL_INSTANCE, self);
    /* Step 2: clear the fields and the window pointer arrays. */
    g_w16(ctx, self + WINCTRL_FLAGS, 0);
    g_w16(ctx, self + WINCTRL_OPEN_TIMER, 0);
    g_w16(ctx, self + WINCTRL_OPEN_STEP, 0);
    g_w16(ctx, self + 0x22, 0);
    g_w32(ctx, self + 0x24, 0);
    g_w16(ctx, self + 0x28, 0xFFFF);
    g_w32(ctx, self + WINCTRL_BREAKIN, 0);
    g_w32(ctx, self + WINCTRL_WINDOW_30, 0);
    g_w32(ctx, self + WINCTRL_TIME_SERVER, 0);
    g_w32(ctx, self + WINCTRL_WINDOW_38, 0);
    g_w32(ctx, self + WINCTRL_CHAT, 0);
    g_w32(ctx, self + WINCTRL_UI_40, 0);
    g_w32(ctx, self + WINCTRL_UI_44, 0);
    g_w32(ctx, self + WINCTRL_WINDOW_48, 0);
    for (u32 i = 0; i < WINCTRL_PLAYER_COUNT; i++) g_w32(ctx, self + WINCTRL_PLAYERS + 4 * i, 0);
    for (u32 i = 0; i < WINCTRL_PARTY_COUNT; i++) g_w32(ctx, self + WINCTRL_PARTY + 4 * i, 0);
    for (u32 i = 0; i < WINCTRL_FIELD_88_COUNT; i++) g_w32(ctx, self + WINCTRL_FIELD_88 + 4 * i, 0);
    /* Step 3: break-in window outside battle stages. */
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINCTRL_BREAKIN_SIZE);
        if (obj != 0) obj = guest_call(ctx, PSO3_TWindowBreakIn_Ctor, obj);
        g_w32(ctx, self + WINCTRL_BREAKIN, obj);
    }
    /* Step 4: chat window unless in story mode. */
    if ((s32)g_u32(ctx, G_STORY_MODE_WORD_EZ) != 1) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINCTRL_CHAT_SIZE);
        if (obj != 0) obj = guest_call(ctx, PSO3_TWindowChat_Ctor, obj, g_u32(ctx, G_WINDOWCTRL_OWNER), self + WINCTRL_CHAT_ARG);
        g_w32(ctx, self + WINCTRL_CHAT, obj);
        guest_call(ctx, PSO3_TWindowCtrl_SetFlag40, g_u32(ctx, self + WINCTRL_CHAT));
    }
    /* Step 5: player windows: all 12 in a story battle stage, otherwise only the local seat's. */
    if ((s32)g_u32(ctx, G_STORY_MODE_WORD_EZ) == 1 && guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
        for (u32 i = 0; i < WINCTRL_PLAYER_COUNT; i++) {
            ctx->gpr[29] = i; ctx->gpr[30] = 4 * i;
            u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINCTRL_PLAYER_SIZE);
            if (obj != 0) obj = guest_call(ctx, PSO3_TWindowCtrlPlayer_Ctor, obj, self, i);
            g_w32(ctx, self + WINCTRL_PLAYERS + 4 * i, obj);
        }
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINCTRL_PLAYER_SIZE);
        if (obj != 0) obj = guest_call(ctx, PSO3_TWindowCtrlPlayer_Ctor, obj, self, g_u32(ctx, G_GAME_HUD_SEAT));
        g_w32(ctx, self + (g_u32(ctx, G_GAME_HUD_SEAT) << 2) + WINCTRL_PLAYERS, obj);
    }
    /* Step 6: party status windows (scene sub 0). */
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0) {
        for (u32 i = 0; i < WINCTRL_PARTY_COUNT; i++) {
            ctx->gpr[29] = i; ctx->gpr[30] = 4 * i;
            const u32 win = guest_call(ctx, PSO3_TWindowPartyStatus_Create, i);
            g_w32(ctx, self + WINCTRL_PARTY + 4 * i, win);
            guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, g_u32(ctx, self + WINCTRL_PARTY + 4 * i));
        }
    }
    /* Step 7: in the lobby (scene 0xF) outside battle stages: time-server window, plus the room window unless sub-scene 0xF. */
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF && guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINCTRL_TIME_SERVER_SIZE);
        if (obj != 0) obj = guest_call(ctx, PSO3_TWindowTimeServer_Ctor, obj);
        g_w32(ctx, self + WINCTRL_TIME_SERVER, obj);
        if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0xF) guest_call(ctx, PSO3_TWindowRoom_Create);
    }
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TWindowCtrlMain destructor: chat log lists. */
enum {
    WINMAIN_LAST_LIST = 0x8C,   /* offset of the last of the six chat-log lists */
    WINMAIN_LIST_SIZE = 0x1C
};

/** 80157968 PSO3_TWindowCtrlMain_Dtor (88 instructions). Destroys the main window controller: deletes the windows held in five r13 globals (through their vtable slot 8), releases the six 0x1C-byte chat-log lists, runs the base dtor and frees when arg4 > 0. */
void port_TWindowCtrlMain_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[31] = self; ctx->gpr[26] = arg4;
    if (self != 0) {
        g_w32(ctx, self + WINCTRL_VTABLE, VTABLE_TWindowCtrlMain);
        /* Step 1: close the windows held in the globals (the one in -0x4FB4 is closed last), clearing each global. */
        u32 w = g_u32(ctx, G_TWINDOWCTRLCLIPOUT_INST_8057CF78);
        const u32 saved = g_u32(ctx, G_WINCTRL_SUB_ROOT);
        ctx->gpr[28] = saved;
        g_w32(ctx, G_WINCTRL_SUB_ROOT, 0);
        if (w != 0) { q77_g5_vc(ctx, w, 8, 1); g_w32(ctx, G_TWINDOWCTRLCLIPOUT_INST_8057CF78, 0); }
        w = g_u32(ctx, G_TWINDOWCTRLSUB_INST_8057CF74);
        if (w != 0) { q77_g5_vc(ctx, w, 8, 1); g_w32(ctx, G_TWINDOWCTRLSUB_INST_8057CF74, 0); }
        w = g_u32(ctx, G_TWINDOWCTRLSCREEN_INST_8057CF70);
        if (w != 0) { q77_g5_vc(ctx, w, 8, 1); g_w32(ctx, G_TWINDOWCTRLSCREEN_INST_8057CF70, 0); }
        /* Step 2: release the six chat-log lists (offsets 0x8C down to 0, 0x1C apart). */
        const u32 table = G_CHAT_LOG_LISTS;            /* lis -0x7fb5; addi -0x3650 */
        ctx->gpr[29] = table;
        s32 counter = 5;
        u32 off = WINMAIN_LAST_LIST;
        do {
            guest_call(ctx, PSO3_Object_ReleaseAt0, table + off);
            counter--;
            off -= WINMAIN_LIST_SIZE;
        } while (counter >= 0);
        ctx->gpr[27] = (u32)counter;
        ctx->gpr[30] = off;
        w = g_u32(ctx, G_WINCTRL_SUB_ROOT_CHILD);
        if (w != 0) { q77_g5_vc(ctx, w, 8, 1); g_w32(ctx, G_WINCTRL_SUB_ROOT_CHILD, 0); }
        if (saved != 0) q77_g5_vc(ctx, saved, 8, 1);
        /* Step 3: base destructor, then free when arg4 > 0 (as a short). */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Window entries: result object layout, descriptor layout and entry types. */
enum {
    WINENT_LIST = 0x4,           /* result: pointer to the array of entry pointers (+0 = their count) */
    WINENT_ARRAY = 0x8,          /* result: pointer to the one array of entries (array form) */
    WINDESC_ARRAY_COUNT = 0x4,   /* descriptor: +0 number of single entries, +4 number of array elements */
    WINDESC_FIRST = 0x8,         /* descriptor: first entry record (word 0 = type) */
    WINENT_TYPE_MAX = 0xD
};

/** 8015F064 PSO3_WinEntries_BuildFromDesc (438 instructions). Build a list of window-entry objects (or one array of them) from a typed descriptor list. The result object gets +0 the entry count, +4 a new array of entry pointers, +8 the array allocation (array form). Descriptor: +0 number of single entries (each record: type word, then a type-specific tail), or, when that is 0, +4 the element count of ONE array of identical entries built with __construct_new_array. Types 0..13: gauge bar, delayed gauge, typewriter text, number widget, value animator, sprite widget (two forms), icon row, pair text, segment bar, stat compare, window icon widget, anonymous widget, text draw buffer. */
void port_WinEntries_BuildFromDesc(CPUState* ctx) {
    /* entry table 1 (jump table 0x8045B228): size, constructor, descriptor advance; types 0..13 */
    static const u32 single[14][3] = {
        {0x2C, PSO3_Vt8045b188_Ctor, 0x24}, {0x6C, PSO3_Vt8045b1a0_Ctor, 0x2C}, {0x30, PSO3_Video_GetAspectScale_Thunk, 0x1C}, {0x28, PSO3_Vt8045b2a0_Ctor, 0x1C},
        {0x34, PSO3_Vt8045b2b8_Ctor, 0x1C}, {0x3C, PSO3_Vec2_GetCopy, 0x30}, {0x3C, PSO3_Vec2_GetCopy, 0x38}, {0x3C, PSO3_Vt8045b288_Ctor, 4},
        {0x2C, PSO3_Vt8045b330_Ctor, 4}, {0x18, PSO3_Vec2_Copy_Thunk5, 0xC}, {0x28, PSO3_Vec2_Copy_Thunk4, 0xC}, {0x34, PSO3_Vt80469f78_Ctor, 4},
        {0x24, PSO3_Vt80486148_Ctor, 4}, {0x60, PSO3_Vt804863f8_Ctor, 4}};
    /* array table (jump table 0x8045B1F0; types 5 and 6 share a block): size, element ctor (r4), element dtor (r5) */
    static const u32 array[14][3] = {
        {0x2C, PSO3_Vt8045b188_Ctor /* lis -0x7fea; addi -0x19f0 */, PSO3_TGaugeBar_Dtor /* lis -0x7fea; addi -0x1a48 */},
        {0x6C, PSO3_Vt8045b1a0_Ctor /* lis -0x7fea; addi -0x12f8 */, PSO3_TGaugeDelayed_Dtor /* lis -0x7fea; addi -0x1350 */},
        {0x30, PSO3_Video_GetAspectScale_Thunk /* lis -0x7fea; addi 0x1fb8 */, PSO3_TTypewriterText_Dtor /* lis -0x7fea; addi 0x1f34 */},
        {0x28, PSO3_Vt8045b2a0_Ctor /* lis -0x7fea; addi 0xfa4 */, PSO3_TNumberWidget_Dtor /* lis -0x7fea; addi 0xf4c */},
        {0x34, PSO3_Vt8045b2b8_Ctor /* lis -0x7fea; addi 0x1248 */, PSO3_TValueAnimator_Dtor /* lis -0x7fea; addi 0x11f0 */},
        {0x3C, PSO3_Vec2_GetCopy /* lis -0x7fea; addi 0x2348 */, PSO3_TSpriteWidget_Dtor /* lis -0x7fea; addi 0x22f0 */},
        {0x3C, PSO3_Vec2_GetCopy /* lis -0x7fea; addi 0x2348 */, PSO3_TSpriteWidget_Dtor /* lis -0x7fea; addi 0x22f0 */},
        {0x3C, PSO3_Vt8045b288_Ctor /* lis -0x7fea; addi 0xb50 */, PSO3_TIconRow_Dtor /* lis -0x7fea; addi 0xaa4 */},
        {0x2C, PSO3_Vt8045b330_Ctor /* lis -0x7fea; addi 0x27e4 */, PSO3_TPairText_Dtor /* lis -0x7fea; addi 0x2778 */},
        {0x18, PSO3_Vec2_Copy_Thunk5 /* lis -0x7fea; addi 0x1944 */, PSO3_TSegmentBar_Dtor /* lis -0x7fea; addi 0x18ec */},
        {0x28, PSO3_Vec2_Copy_Thunk4 /* lis -0x7fea; addi 0x15d0 */, PSO3_TStatCompare_Dtor /* lis -0x7fea; addi 0x156c */},
        {0x34, PSO3_Vt80469f78_Ctor /* lis -0x7fe4; addi -0x346c */, PSO3_TWinIconWidget_Dtor /* lis -0x7fe4; addi -0x34e0 */},
        {0x24, PSO3_Vt80486148_Ctor /* lis -0x7fd5; addi -0x4444 */, PSO3_TAnonVt08480148_Dtor /* lis -0x7fd5; addi -0x449c */},
        {0x60, PSO3_Vt804863f8_Ctor /* lis -0x7fd1; addi 0x5b0c */, PSO3_TTextDrawBuffer_Dtor /* lis -0x7fd1; addi 0x5aac */}};
    const u32 self = ctx->gpr[3], desc = ctx->gpr[4], list_owner = ctx->gpr[5];
    u32 old[5];
    for (unsigned i = 0; i < 5; i++) old[i] = ctx->gpr[27 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = desc; ctx->gpr[29] = self; ctx->gpr[30] = list_owner;
    /* Step 1: clear the result object. */
    g_w32(ctx, self, 0);
    g_w32(ctx, self + WINENT_LIST, 0);
    g_w32(ctx, self + WINENT_ARRAY, 0);
    if (desc != 0) {
        u32 single_count = g_u32(ctx, desc);                 /* r28 */
        u32 array_count = g_u32(ctx, desc + WINDESC_ARRAY_COUNT);             /* r31 */
        ctx->gpr[28] = single_count; ctx->gpr[31] = array_count;
        u32 has_entries = 1;
        if (single_count != 0) g_w32(ctx, self, single_count);
        else if (array_count != 0) g_w32(ctx, self, array_count);
        else has_entries = 0;
        /* Step 2: allocate the pointer list (4 bytes per entry) and remember the owner. */
        if (has_entries) {
            const u32 total = g_u32(ctx, self);
            const u32 list = guest_call(ctx, PSO3_OperatorNew_800A5494, total << 2);
            g_w32(ctx, self + WINENT_LIST, list);
            guest_call(ctx, PSO3_Global_Set4f80, list_owner);
            u32 out = g_u32(ctx, self + WINENT_LIST);       /* r30 */
            ctx->gpr[30] = out;
            /* Step 3a: single entries: for each record allocate the type's object size, construct it and advance the cursor by the type's record length. */
            if (single_count != 0) {
                u32 cursor = desc + WINDESC_FIRST;                 /* r31 */
                ctx->gpr[31] = cursor;
                while (single_count != 0) {
                    single_count--;
                    ctx->gpr[28] = single_count;
                    guest_call(ctx, PSO3_Global_Set4f7c, cursor);
                    const u32 type = g_u32(ctx, cursor);
                    if (type <= WINENT_TYPE_MAX) {
                        u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, single[type][0]);
                        if (obj != 0) obj = guest_call(ctx, single[type][1], obj);
                        g_w32(ctx, out, obj);
                        cursor += single[type][2];
                        ctx->gpr[31] = cursor;
                    }
                    out += 4;
                    ctx->gpr[30] = out;
                }
            } else {
                /* Step 3b: array form: construct array_count identical entries in one allocation and point the list at each element. */
                const u32 cursor = desc + WINDESC_FIRST;           /* r28 */
                ctx->gpr[28] = cursor;
                guest_call(ctx, PSO3_Global_Set4f7c, cursor);
                const u32 type = g_u32(ctx, cursor);
                if (type <= WINENT_TYPE_MAX) {
                    const u32 size = array[type][0];
                    const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, array_count * size + 0x10);
                    u32 arr = guest_call(ctx, SDK___construct_new_array, mem, array[type][1], array[type][2], size, array_count);
                    g_w32(ctx, self + WINENT_ARRAY, arr);
                    if (array_count != 0) {
                        for (u32 i = 0; i < array_count; i++) {
                            g_w32(ctx, out, arr);
                            out += 4;
                            arr += size;
                        }
                        ctx->gpr[3] = arr;
                    }
                }
            }
        } else {
            ctx->gpr[3] = self;
        }
    } else {
        ctx->gpr[3] = self;
    }
    for (unsigned i = 0; i < 5; i++) ctx->gpr[27 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

/* TWindowOptionCtrl: fields (also used by its destructor). */
enum {
    OPTCTRL_STATE = 0x1C,               /* byte: state machine state */
    OPTCTRL_FLAGS = 0x1D,               /* byte: bit 1 = finished, bit 2 = jukebox track was started */
    OPTCTRL_OUTPUT_MODE = 0x20,         /* s16: chosen sound output mode */
    OPTCTRL_RESULT = 0x24,              /* result code for the caller (1 / 3 after a reset) */
    OPTCTRL_MENU_MAIN = 0x28,           /* the main option menu */
    OPTCTRL_MENU_SUB = 0x2C,            /* the jukebox menu or the reset menu */
    OPTCTRL_WIN_30 = 0x30,
    OPTCTRL_WIN_CHOICE = 0x34,          /* language / output mode / vibration choice window */
    OPTCTRL_WIN_BALANCE = 0x38,         /* sound balance window */
    OPTCTRL_WIN_SNAPSHOT = 0x3C,        /* snapshot (screenshot) window */
    OPTCTRL_WIN_RESET_CONFIRM = 0x40,   /* reset confirmation window */
    OPTCTRL_WIN_SERIAL = 0x44,          /* serial-access window */
    OPTCTRL_PAD_CONFIG = 0x48,          /* pad configuration object */
    OPTCTRL_STATE_MAIN_MENU = 1,
    OPTCTRL_STATE_EXIT = 0x1B
};
#define OPTCTRL_JUMP_TABLE G_OPTCTRL_JUMP_TABLE

/** 80171FDC PSO3_TWindowOptionCtrl_Update (467 instructions). Per-frame state machine of the options controller (state byte at +0x1C, 0..0x1B via the jump table at 0x8045BD98): opens/closes the option sub-windows and moves to the next state. State 1 shows the main menu; the chosen entry becomes the next state (3 language, 5 jukebox, 7 output mode, 9 sound balance, 0xB screenshot, 0xE pad configuration, 0x10 reset menu). 0x1B ends the controller. */
void port_TWindowOptionCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
#define Q77_LW(o) g_u32(ctx, self + (o))
#define Q77_SW(o, v) g_w32(ctx, self + (o), (v))
#define Q77_SB(o, v) g_w8(ctx, self + (o), (v))
    /* lwz r3,off ; cmplwi ; beq skip ; bl fn ; li r0,0 ; stw r0,off */
#define Q77_CLOSEF(o, fn) do { ctx->gpr[3] = Q77_LW(o); if (ctx->gpr[3]) { guest_call(ctx, (fn), ctx->gpr[3]); Q77_SW(o, 0); } } while (0)
    u32 r3;
    ctx->gpr[31] = self;
    {
        const s32 state = (s32)(s8)g_u8(ctx, self + OPTCTRL_STATE);
        ctx->gpr[3] = OPTCTRL_JUMP_TABLE /* lis -0x7fba; addi -0x4268 */;
        if ((u32)state > OPTCTRL_STATE_EXIT) goto end;
        switch (state) {
        case 0: case 1: goto L018;
        case 2: goto L0d8;
        case 3: goto L114;
        case 4: goto L13c;
        case 5: goto L17c;
        case 6: goto L1ac;
        case 7: goto L238;
        case 8: goto L260;
        case 9: goto L288;
        case 10: goto L2b0;
        case 11: goto L330;
        case 12: goto L358;
        case 13: goto L390;
        case 14: goto L3ac;
        case 15: goto L3e8;
        case 16: goto L448;
        case 17: goto L4c8;
        case 18: goto L504;
        case 19: goto L52c;
        case 20: case 21: goto L55c;
        case 22: goto L568;
        case 23: goto L59c;
        case 24: goto L604;
        case 25: goto L67c;
        case 26: goto L6ac;
        default: goto L708;
        }
    }
    /* States 0 / 1: close every sub-window and (re)open the main menu. */
L018:
    Q77_CLOSEF(OPTCTRL_WIN_SERIAL, PSO3_Window_Close);
    Q77_CLOSEF(OPTCTRL_WIN_RESET_CONFIRM, PSO3_UIObject_DeleteWrap);
    Q77_CLOSEF(OPTCTRL_WIN_SNAPSHOT, PSO3_Window_Close);
    Q77_CLOSEF(OPTCTRL_WIN_BALANCE, PSO3_Window_Close);
    Q77_CLOSEF(OPTCTRL_WIN_CHOICE, PSO3_Window_Close);
    Q77_CLOSEF(OPTCTRL_MENU_SUB, PSO3_Window_Close);
    if (Q77_LW(OPTCTRL_MENU_MAIN) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateMainMenu, self);
        Q77_SW(OPTCTRL_MENU_MAIN, r3);
    }
    guest_call(ctx, PSO3_TWindowMenu_UndoStartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, Q77_LW(OPTCTRL_MENU_MAIN));
    Q77_SB(OPTCTRL_STATE, 2);
    /* State 2: main menu active: cancel exits (state 0x1B), a chosen entry becomes the next state. */
L0d8:
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, Q77_LW(OPTCTRL_MENU_MAIN)) != 0) { Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_EXIT); goto end; }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, Q77_LW(OPTCTRL_MENU_MAIN)) == 0) goto end;
    r3 = guest_call(ctx, PSO3_Window_GetCurrentEntry, Q77_LW(OPTCTRL_MENU_MAIN));
    Q77_SB(OPTCTRL_STATE, r3);
    goto end;
    /* State 3: language window. State 4: wait for it, apply the chosen language. */
L114:
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    if (Q77_LW(OPTCTRL_WIN_CHOICE) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateLanguageWindow, self);
        Q77_SW(OPTCTRL_WIN_CHOICE, r3);
    }
    Q77_SB(OPTCTRL_STATE, 4);
L13c:
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4_b, Q77_LW(OPTCTRL_WIN_CHOICE)) != 0) Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
    r3 = guest_call(ctx, PSO3_TWindow_GetEntryAndWEntry1C_Thunk, Q77_LW(OPTCTRL_WIN_CHOICE));
    r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_ApplyLanguage, self, r3);
    if (r3 == 0) goto end;
    Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
    goto end;
    /* State 5: jukebox menu (BGM crossfade). State 6: play the chosen track, or leave and restore the BGM. */
L17c:
    guest_call(ctx, PSO3_Bgm_BeginCrossfade, 0x1E);
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    if (Q77_LW(OPTCTRL_MENU_SUB) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateJukeboxMenu, self);
        Q77_SW(OPTCTRL_MENU_SUB, r3);
    }
    Q77_SB(OPTCTRL_STATE, 6);
L1ac:
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, Q77_LW(OPTCTRL_MENU_SUB)) != 0) {
        if ((g_u8(ctx, self + OPTCTRL_FLAGS) & 2u) != 0) {
            guest_call(ctx, PSO3_Bgm_BeginCrossfade, 0x1E);
            Q77_SB(OPTCTRL_FLAGS, g_u8(ctx, self + OPTCTRL_FLAGS) & 0xFFFFFFFDu);
            guest_call(ctx, PSO3_TWindowMainMenu_Menu_ClearFlag4, Q77_LW(OPTCTRL_MENU_SUB));
        } else {
            guest_call(ctx, PSO3_Adx_StopAll, ctx->gpr[3]);
            guest_call(ctx, PSO3_Sound_ClearDuck, ctx->gpr[3]);
            guest_call(ctx, PSO3_BGM_PlayFile_8013125C, G_STR_ADVR_ADX /* lis -0x7fc1; addi 0x3474 */);
            Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
            goto end;
        }
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, Q77_LW(OPTCTRL_MENU_SUB)) == 0) goto end;
    r3 = guest_call(ctx, PSO3_Window_GetCurrentEntry, Q77_LW(OPTCTRL_MENU_SUB));
    guest_call(ctx, PSO3_TWindowOptionCtrl_PlayJukeboxTrack, self, r3);
    guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, Q77_LW(OPTCTRL_MENU_SUB));
    goto end;
    /* State 7: output-mode window. State 8: follow the choice, back to the menu when closed. */
L238:
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    if (Q77_LW(OPTCTRL_WIN_CHOICE) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateOutputModeWindow, self);
        Q77_SW(OPTCTRL_WIN_CHOICE, r3);
    }
    Q77_SB(OPTCTRL_STATE, 8);
L260:
    r3 = guest_call(ctx, PSO3_TWindow_GetEntryAndWEntry1C_Thunk, Q77_LW(OPTCTRL_WIN_CHOICE));
    g_w16(ctx, self + OPTCTRL_OUTPUT_MODE, r3);
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4_b, Q77_LW(OPTCTRL_WIN_CHOICE)) == 0) goto end;
    Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
    goto end;
    /* State 9: sound-balance window. State 10: when confirmed or cancelled apply the balance. */
L288:
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    if (Q77_LW(OPTCTRL_WIN_BALANCE) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateBalanceWindow, self);
        Q77_SW(OPTCTRL_WIN_BALANCE, r3);
    }
    Q77_SB(OPTCTRL_STATE, 0xA);
L2b0:
    if (guest_call(ctx, PSO3_TWindowOptionCtrl_Balance_IsCancelled, Q77_LW(OPTCTRL_WIN_BALANCE)) == 0) goto L2f0;
    goto L2c0;
L2f0:
    if (guest_call(ctx, PSO3_TWindowOptionCtrl_Balance_IsConfirmed, Q77_LW(OPTCTRL_WIN_BALANCE)) == 0) goto end;
L2c0:
    r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_Balance_GetB, Q77_LW(OPTCTRL_WIN_BALANCE));
    ctx->gpr[30] = (u32)(s32)(s16)r3;
    r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_Balance_GetA, Q77_LW(OPTCTRL_WIN_BALANCE));
    guest_call(ctx, PSO3_TWindowOptionCtrl_SetSoundBalance, self, (u32)(s32)(s16)r3, ctx->gpr[30]);
    Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
    goto end;
    /* State 11: probe the memory card for a screenshot. State 12: wait for the download-data check. */
L330:
    r3 = guest_call(ctx, PSO3_MemCard_ProbeForScreenshot, ctx->gpr[3]);
    if ((s32)r3 != 1) { Q77_SB(OPTCTRL_STATE, 0xE); goto end; }
    guest_call(ctx, PSO3_ScreenShot_ReadAndCheck, ctx->gpr[3]);
    Q77_SB(OPTCTRL_STATE, 0xC);
    goto end;
L358:
    r3 = guest_call(ctx, PSO3_DownloadData_VerifyAndClose, ctx->gpr[3]);
    if (r3 == 0) goto end;
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    if (Q77_LW(OPTCTRL_WIN_SNAPSHOT) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateSnapshotWindow, self);
        Q77_SW(OPTCTRL_WIN_SNAPSHOT, r3);
    }
    Q77_SB(OPTCTRL_STATE, 0xD);
    goto end;
    /* State 13: wait until the snapshot window is done. */
L390:
    r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_Snapshot_IsDone, Q77_LW(OPTCTRL_WIN_SNAPSHOT));
    if (r3 == 0) goto end;
    Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
    goto end;
    /* State 14: create the pad-configuration object. State 15: run it; result 1 / 2 back to the menu, 3 requests another scene. */
L3ac:
    if (Q77_LW(OPTCTRL_PAD_CONFIG) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
        if (obj != 0) obj = guest_call(ctx, PSO3_Object_CtorThunk10, obj, self);
        Q77_SW(OPTCTRL_PAD_CONFIG, obj);
    }
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    Q77_SB(OPTCTRL_STATE, 0xF);
L3e8:
    r3 = guest_call(ctx, PSO3_Object_Get24D, Q77_LW(OPTCTRL_PAD_CONFIG));
    ctx->gpr[30] = r3;
    if ((s32)r3 == 1 || (s32)r3 == 2) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, Q77_LW(OPTCTRL_PAD_CONFIG));
        Q77_SW(OPTCTRL_PAD_CONFIG, 0);
        if ((s32)ctx->gpr[30] == 1) { Q77_SB(OPTCTRL_STATE, 0xB); goto end; }
        Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
        goto end;
    }
    if ((s32)ctx->gpr[30] != 3) goto end;
    guest_call(ctx, PSO3_Scene_Request_8000EA98, 0);
    goto end;
    /* State 16: reset menu. State 17: pick an entry. */
L448:
    Q77_CLOSEF(OPTCTRL_WIN_RESET_CONFIRM, PSO3_UIObject_DeleteWrap);
    Q77_CLOSEF(OPTCTRL_WIN_CHOICE, PSO3_Window_Close);
    Q77_CLOSEF(OPTCTRL_WIN_30, PSO3_Window_Close);
    if (Q77_LW(OPTCTRL_MENU_SUB) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateResetMenu, self);
        Q77_SW(OPTCTRL_MENU_SUB, r3);
    }
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    guest_call(ctx, PSO3_TWindowMenu_UndoStartClose, Q77_LW(OPTCTRL_MENU_SUB));
    guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, Q77_LW(OPTCTRL_MENU_SUB));
    Q77_SB(OPTCTRL_STATE, 0x11);
L4c8:
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, Q77_LW(OPTCTRL_MENU_SUB)) != 0) { Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU); goto end; }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, Q77_LW(OPTCTRL_MENU_SUB)) == 0) goto end;
    r3 = guest_call(ctx, PSO3_Window_GetCurrentEntry, Q77_LW(OPTCTRL_MENU_SUB));
    Q77_SB(OPTCTRL_STATE, r3);
    goto end;
    /* State 18: vibration window. State 19: apply the choice. */
L504:
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_SUB));
    if (Q77_LW(OPTCTRL_WIN_CHOICE) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateVibrationWindow, self);
        Q77_SW(OPTCTRL_WIN_CHOICE, r3);
    }
    Q77_SB(OPTCTRL_STATE, 0x13);
L52c:
    r3 = guest_call(ctx, PSO3_TWindow_GetEntryAndWEntry1C_Thunk, Q77_LW(OPTCTRL_WIN_CHOICE));
    guest_call(ctx, PSO3_TWindowOptionCtrl_SetVibration, self, r3);
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4_b, Q77_LW(OPTCTRL_WIN_CHOICE)) == 0) goto end;
    Q77_SB(OPTCTRL_STATE, 0x10);
    goto end;
    /* States 20 / 21: go on to state 0x17. State 22: wait for the window, then 0x17. */
L55c:
    Q77_SB(OPTCTRL_STATE, 0x17);
    goto end;
L568:
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, Q77_LW(OPTCTRL_WIN_30)) != 0) Q77_SB(OPTCTRL_STATE, 0x10);
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, Q77_LW(OPTCTRL_WIN_30)) == 0) goto end;
    Q77_SB(OPTCTRL_STATE, 0x17);
    goto end;
    /* State 23: open the reset confirmation (text 0x24 or 0x22). State 24: confirmed -> store result 1 / 3 and exit. */
L59c:
    if (Q77_LW(OPTCTRL_WIN_RESET_CONFIRM) == 0) {
        r3 = guest_call(ctx, PSO3_Window_GetCurrentEntry, Q77_LW(OPTCTRL_MENU_SUB));
        if ((s32)r3 == 0x15) {
            r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateResetConfirm, self, 0x24, 0xDF);
            Q77_SW(OPTCTRL_WIN_RESET_CONFIRM, r3);
        } else if ((s32)r3 == 0x14) {
            r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_CreateResetConfirm, self, 0x22, 0xDF);
            Q77_SW(OPTCTRL_WIN_RESET_CONFIRM, r3);
        }
    }
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_SUB));
    Q77_SB(OPTCTRL_STATE, 0x18);
L604:
    if (guest_call(ctx, PSO3_WindowRef_GetFlag4, Q77_LW(OPTCTRL_WIN_RESET_CONFIRM)) != 0) { Q77_SB(OPTCTRL_STATE, 0x10); goto end; }
    if (guest_call(ctx, PSO3_WindowRef_GetFlag2, Q77_LW(OPTCTRL_WIN_RESET_CONFIRM)) == 0) goto end;
    r3 = guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, Q77_LW(OPTCTRL_WIN_RESET_CONFIRM));
    if ((s32)r3 != 0) { Q77_SB(OPTCTRL_STATE, 0x10); goto end; }
    r3 = guest_call(ctx, PSO3_Window_GetCurrentEntry, Q77_LW(OPTCTRL_MENU_SUB));
    if ((s32)r3 == 0x14) Q77_SW(OPTCTRL_RESULT, 1);
    else Q77_SW(OPTCTRL_RESULT, 3);
    Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_EXIT);
    goto end;
    /* State 25: show the serial-access window. State 26: close on a pad button and return to the menu. */
L67c:
    if (Q77_LW(OPTCTRL_WIN_SERIAL) == 0) {
        r3 = guest_call(ctx, PSO3_TWindowOptionCtrl_GetLayoutPos, 0xDE);
        r3 = guest_call(ctx, PSO3_TAdEnterSerialAccessGC_ShowSavedCredentials, r3, 1);
        Q77_SW(OPTCTRL_WIN_SERIAL, r3);
    }
    guest_call(ctx, PSO3_TWindowMenu_StartClose, Q77_LW(OPTCTRL_MENU_MAIN));
    Q77_SB(OPTCTRL_STATE, 0x1A);
L6ac:
    r3 = guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE /* lis -0x7fb6; addi 0x2918; addi 0x20 */, 6);
    if (r3 == 0) {
        r3 = guest_call(ctx, PSO3_Pad_IsPressedWithStick, G_PAD_RECORD_COPY /* lis -0x7fb6; addi 0x2918; addi 0x160 */, 6);
        if (r3 == 0) goto end;
    }
    guest_call(ctx, PSO3_SE_Play_80130608, 0x51426u /* lis 5; addi 0x1426 */, 0, 0, 0);
    Q77_SB(OPTCTRL_STATE, OPTCTRL_STATE_MAIN_MENU);
    goto end;
    /* State 27 (exit): set the finished flag. */
L708:
    Q77_SB(OPTCTRL_FLAGS, g_u8(ctx, self + OPTCTRL_FLAGS) | 1u);
end:
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
#undef Q77_LW
#undef Q77_SW
#undef Q77_SB
#undef Q77_CLOSEF
}

/** 8017275C PSO3_TWindowOptionCtrl_Dtor (72 instructions). Destroys the option window controller: applies the output mode, closes its eight windows (the serial window with Window_Close, the reset confirmation as a UI object, the rest with Window_Close in reverse order), runs the base dtor and frees when arg4 > 0. */
void port_TWindowOptionCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TWindowOptionCtrl);
        /* Step 1: apply the sound output mode if it was changed. */
        guest_call(ctx, PSO3_TWindowOptionCtrl_ApplyOutputModeIfChanged, self);
        u32 w = g_u32(ctx, self + OPTCTRL_WIN_SERIAL);
        if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + OPTCTRL_WIN_SERIAL, 0); }
        w = g_u32(ctx, self + OPTCTRL_WIN_RESET_CONFIRM);
        if (w != 0) { guest_call(ctx, PSO3_UIObject_DeleteWrap, w); g_w32(ctx, self + OPTCTRL_WIN_RESET_CONFIRM, 0); }
        /* Step 2: close the remaining windows. */
        static const u32 slots[6] = { OPTCTRL_WIN_SNAPSHOT, OPTCTRL_WIN_BALANCE, OPTCTRL_WIN_CHOICE, OPTCTRL_WIN_30, OPTCTRL_MENU_SUB, OPTCTRL_MENU_MAIN };
        for (unsigned i = 0; i < 6; i++) {
            w = g_u32(ctx, self + slots[i]);
            if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + slots[i], 0); }
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Object with up to three textures (SysFreeWrap): fields. */
enum {
    SYSOBJ_TEX_A_LOADED = 0x54,   /* nonzero when texture A is loaded */
    SYSOBJ_TEX_A = 0x1B8,
    SYSOBJ_TEX_B_LOADED = 0x1C0,
    SYSOBJ_TEX_B = 0x324,
    SYSOBJ_TEX_C_LOADED = 0x32C,
    SYSOBJ_TEX_C = 0x490,
    SYSOBJ_TEX_SHARED = 0x4A8     /* bits 1 / 2 / 4: texture A / B / C belongs to someone else (do not release) */
};

/** 80183EC0 PSO3_SysFreeWrap (63 instructions). Delete the owned child object (through its vtable slot 8, argument 1) unless the shared-texture word at +0x4A8 is nonzero, release up to three textures that this object owns (bits of +0x4A8 clear), then free the object itself when arg4 > 0 (as a short). */
void port_SysFreeWrap(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self != 0) {
        /* Step 1: delete the child object. */
        if (g_u32(ctx, self) != 0) {
            if (guest_call(ctx, PSO3_Object_Check4a8Zero, self) == 0) {
                const u32 child = g_u32(ctx, self);
                if (child != 0) {
                    const u32 vt = g_u32(ctx, child + TOBJ_VTABLE);
                    const u32 method = g_u32(ctx, vt + TVT_DESTROY);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, child, 1);
                }
                g_w32(ctx, self, 0);
            }
        }
        /* Step 2: release texture A, B and C when loaded and owned. */
        if (g_u32(ctx, self + SYSOBJ_TEX_A_LOADED) != 0) {
            if ((g_u32(ctx, self + SYSOBJ_TEX_SHARED) & 1) == 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk2, self + SYSOBJ_TEX_A);
            g_w32(ctx, self + SYSOBJ_TEX_A_LOADED, 0);
        }
        if (g_u32(ctx, self + SYSOBJ_TEX_B_LOADED) != 0) {
            if ((g_u32(ctx, self + SYSOBJ_TEX_SHARED) & 2) == 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk2, self + SYSOBJ_TEX_B);
            g_w32(ctx, self + SYSOBJ_TEX_B_LOADED, 0);
        }
        if (g_u32(ctx, self + SYSOBJ_TEX_C_LOADED) != 0) {
            if ((g_u32(ctx, self + SYSOBJ_TEX_SHARED) & 4) == 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk2, self + SYSOBJ_TEX_C);
            g_w32(ctx, self + SYSOBJ_TEX_C_LOADED, 0);
        }
        /* Step 3: free the object. */
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Name search: object fields, name table layout and constants. */
enum {
    NAMESRCH_RECORDS = 0x30,    /* pointer to a pointer to the records (NAMESRCH_RECORD_SIZE each, name pointer at +0) */
    NAMESRCH_INDEX = 0x5C,      /* record index whose name is searched */
    NAMESRCH_KIND = 0x70,       /* which table (16 bytes each) */
    NAMESRCH_RECORD_SIZE = 0xC,
    NAMETBL_COUNT = 0x4,        /* table: number of names */
    NAMETBL_ENTRIES = 0xC       /* table: pointer to the sorted name pointers */
};
#define NAMETBL G_NAMETBL                    /* name tables, 16 bytes per kind */
#define NAMESRCH_I2D_MAGIC G_NAMESRCH_I2D_MAGIC         /* f64 2^52 + 2^31 */
#define NAMESRCH_F32_2_0 (GUEST_R2 - 0x57B8)   /* f32 2.0: log2 base for the iteration limit */
enum { NAMESRCH_STK_CONV_HI = 0x8, NAMESRCH_STK_CONV_LO = 0xC, NAMESRCH_STK_FCTIW_HI = 0x10, NAMESRCH_STK_FCTIW_LO = 0x14 };

/** 80184490 PSO3_UIObject_DeleteByName (84 instructions). Binary-searches the name table (stride 4 pointers, count at table+4) with strcmp for the object's name (names are compared from the 4th character on); returns the found index, or marks the object for deletion and returns 0. The step starts at half the count and halves (rounding up) each round; the loop is limited to floor(log2(count)) + 1 rounds. */
void port_UIObject_DeleteByName(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 tbl = NAMETBL /* lis -0x7fba; addi 0x23e8 */;
    /* Step 1: the name to find (record name pointer), the name count and the iteration limit floor(log2(count)) + 1. */
    u32 r4 = g_u32(ctx, self + NAMESRCH_INDEX) * NAMESRCH_RECORD_SIZE;
    u32 r5 = g_u32(ctx, self + NAMESRCH_RECORDS);
    u32 r0 = g_u32(ctx, self + NAMESRCH_KIND);
    r5 = g_u32(ctx, r5);
    r0 <<= 4;
    set_fpr(ctx, 1, g_f32(ctx, NAMESRCH_F32_2_0));
    ctx->gpr[3] = tbl + r0;
    const u32 name = g_u32(ctx, r5 + r4);          /* r31 */
    const s32 count = (s32)g_u32(ctx, ctx->gpr[3] + NAMETBL_COUNT);   /* r30 */
    guest_call(ctx, PSO3_Float_Round2, ctx->gpr[3]);
    ctx->gpr[3] = (u32)count ^ 0x80000000u;
    ctx->gpr[0] = 0x43300000u;
    g_w32(ctx, sp + NAMESRCH_STK_CONV_LO, ctx->gpr[3]);
    ctx->fpr[31] = ctx->fpr[1];
    ctx->fpr[1] = read_f64(ctx, NAMESRCH_I2D_MAGIC /* lis -0x7fc1; lfd 0x3a48 */);
    g_w32(ctx, sp + NAMESRCH_STK_CONV_HI, ctx->gpr[0]);
    ctx->fpr[0] = read_f64(ctx, sp + NAMESRCH_STK_CONV_HI);
    set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[1]));
    guest_call(ctx, PSO3_Float_Round2, ctx->gpr[3]);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[31]));
    guest_call(ctx, PSO3_Float_Floor, ctx->gpr[3]);
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[1], true, &converted)) {
        union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
    }
    r0 = g_u32(ctx, self + NAMESRCH_KIND);
    s32 mid = ((s32)(u32)(count + 1)) >> 1;                /* r27 */
    r0 <<= 4;
    {
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + NAMESRCH_STK_FCTIW_HI, (u32)(bits.u >> 32)); g_w32(ctx, sp + NAMESRCH_STK_FCTIW_LO, (u32)bits.u);
    }
    const u32 entries_obj = tbl + r0;
    s32 step = ((s32)(u32)(mid + 1)) >> 1;                 /* r26 */
    r4 = g_u32(ctx, sp + NAMESRCH_STK_FCTIW_LO);
    const u32 entries = g_u32(ctx, entries_obj + NAMETBL_ENTRIES);     /* r25 */
    s32 iter = 0;                                          /* r24 */
    const s32 limit = (s32)(r4 + 1);                       /* r28 */
    /* Step 2: binary search: compare, move the middle by the step (clamped to 0..count-1), halve the step. */
    while (iter < limit) {
        const s32 cmp = (s32)guest_call(ctx, SDK_strcmp, name + 3, g_u32(ctx, entries + ((u32)mid << 2)) + 3);
        if (cmp == 0) { ctx->gpr[3] = (u32)mid; goto done; }
        if (cmp < 0) {
            mid = mid - step;
            if (mid < 0) mid = 0;
        } else {
            mid = mid + step;
            if (!(mid < count)) mid = count - 1;
        }
        step = ((s32)(u32)(step + 1)) >> 1;
        if (step < 1) step = 1;
        iter++;
    }
    /* Step 3: not found: this object is deleted, result 0. */
    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[3] = 0;
done:
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    port_frame_leave(ctx, 0x50);
}

/* Character name check: stack slots (frame 0x40) and limits. */
enum {
    NAMEV_STK_FILTERED = 0x8,    /* name with the rejected characters removed */
    NAMEV_STK_COPY = 0x18,       /* working copy of the name (NAMEV_MAX_LEN characters + terminator at +0xC) */
    NAMEV_STK_COPY_END = 0x24,
    NAMEV_MAX_LEN = 0xC
};

/** 801862E0 PSO3_CharName_Validate (67 instructions). Checks a character name: not all spaces and passing the word filter, also after stripping characters the mask table (bits 0xD0) rejects; clears the name (first byte 0) and returns 0 on failure, else 1. */
void port_CharName_Validate(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 p, out, found = 0;
    ctx->gpr[29] = name;
    /* Step 1: copy the name (at most 12 characters) and reject names that are only spaces. */
    guest_call(ctx, SDK_strncpy, sp + NAMEV_STK_COPY, name, NAMEV_MAX_LEN);
    g_w8(ctx, sp + NAMEV_STK_COPY_END, 0);
    for (p = sp + NAMEV_STK_COPY; g_s8(ctx, p) != 0; p++) {
        if (g_s8(ctx, p) != ' ') { found = 1; break; }
    }
    if (found == 0) {
        g_w8(ctx, name, 0);
        ctx->gpr[3] = 0;
        goto done;
    }
    /* Step 2: run the word filter on the name as typed. */
    if ((s32)guest_call(ctx, PSO3_WordFilter_IsNameClean, sp + NAMEV_STK_COPY) != 0) {
        g_w8(ctx, name, 0);
        ctx->gpr[3] = 0;
        goto done;
    }
    /* Step 3: keep only the characters the mask table allows and run the word filter again on that. */
    p = sp + NAMEV_STK_COPY;
    out = sp + NAMEV_STK_FILTERED;
    ctx->gpr[31] = p; ctx->gpr[30] = out;
    while (g_s8(ctx, p) != 0) {
        if ((s32)guest_call(ctx, PSO3_Table_MaskBitsD0, (u32)g_s8(ctx, p)) != 0) {
            g_w8(ctx, out, g_u8(ctx, p));
            out++;
        }
        p++;
    }
    g_w8(ctx, out, 0);
    if ((s32)guest_call(ctx, PSO3_WordFilter_IsNameClean, sp + NAMEV_STK_FILTERED) != 0) {
        g_w8(ctx, name, 0);
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = 1;
    }
done:
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* Character-creation camera spring: fields and constants. */
enum {
    CHRCAM_MODE = 0x78,          /* current camera mode 0 / 1 / 2 */
    CHRCAM_TIMER = 0x7C,         /* frames the wanted mode has differed from the current one */
    CHRCAM_SWITCH_FRAMES = 0x1E  /* switch to the wanted mode after this many frames */
};
#define CHRCAM_PLAYER_OBJ G_CHCR_OBJECT_STATE_8057D038       /* the previewed character object (0 = none) */
#define CHRCAM_M0_P1 (GUEST_R2 - 0x576C)            /* f32 0.5: mode 0 first parameter factor */
#define CHRCAM_M0_P2 (GUEST_R2 - 0x5734)            /* f32 0.91: mode 0 second parameter factor */
#define CHRCAM_M1_P1 (GUEST_R2 - 0x5740)            /* f32 25.0: mode 1 first parameter */
#define CHRCAM_M1_P2 (GUEST_R2 - 0x5730)            /* f32 11.0: mode 1 second parameter */
#define CHRCAM_M2_P1 (GUEST_R2 - 0x572C)            /* f32 1.25: mode 2 first parameter factor */
#define CHRCAM_M2_P2 (GUEST_R2 - 0x5728)            /* f32 0.55: mode 2 second parameter factor */

/** 80189F90 PSO3_ChrCreate_UpdateCameraSpringTick (77 instructions). Pick a camera mode (0/1/2) from the global (table indexed by the global value 0..8, default 2), step the mode-change timer (the mode only changes after 30 frames of a different wish) and kick the camera spring with mode-specific parameters, scaled by the character's scale factor in modes 0 and 2. */
void port_ChrCreate_UpdateCameraSpringTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Step 1: the wanted camera mode from the global (0..8 mapped through the table below, anything else = 2). */
    const u32 g = guest_call(ctx, PSO3_Global_Get4e80);
    u32 mode;                                   /* r4: jump table 0x80465200 */
    if (g > 8) mode = 2;
    else {
        static const u32 tbl[9] = {0, 0, 0, 2, 0, 2, 1, 2, 1};
        mode = tbl[g];
    }
    /* Step 2: same mode: reset the timer; different: count frames and switch after CHRCAM_SWITCH_FRAMES. */
    if ((s32)g_u32(ctx, self + CHRCAM_MODE) == (s32)mode) {
        g_w32(ctx, self + CHRCAM_TIMER, 0);
    } else {
        const u32 t = g_u32(ctx, self + CHRCAM_TIMER) + 1;
        g_w32(ctx, self + CHRCAM_TIMER, t);
        if ((s32)t > CHRCAM_SWITCH_FRAMES) {
            g_w32(ctx, self + CHRCAM_MODE, mode);
            g_w32(ctx, self + CHRCAM_TIMER, 0);
        }
    }
    /* Step 3: with a previewed character, kick the camera spring with the parameters of the current mode. */
    const u32 obj = g_u32(ctx, CHRCAM_PLAYER_OBJ);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_Player_GetScaleFactor, obj);
        const s32 cur = (s32)g_u32(ctx, self + CHRCAM_MODE);
        ctx->fpr[2] = ctx->fpr[1];
        if (cur == 0) {
            const double scale = ctx->fpr[2];
            set_fpr(ctx, 1, (float)((double)g_f32(ctx, CHRCAM_M0_P1) * scale));
            set_fpr(ctx, 0, g_f32(ctx, CHRCAM_M0_P2));
            set_fpr(ctx, 2, (float)(ctx->fpr[0] * scale));
            guest_call(ctx, PSO3_ChrCreate_UpdateCameraSpring, self, 0, 0);
        } else if (cur == 1) {
            set_fpr(ctx, 1, g_f32(ctx, CHRCAM_M1_P1));
            set_fpr(ctx, 2, g_f32(ctx, CHRCAM_M1_P2));
            guest_call(ctx, PSO3_ChrCreate_UpdateCameraSpring, self, 0, 0);
        } else if (cur == 2) {
            const double scale = ctx->fpr[2];
            set_fpr(ctx, 1, (float)((double)g_f32(ctx, CHRCAM_M2_P1) * scale));
            set_fpr(ctx, 0, g_f32(ctx, CHRCAM_M2_P2));
            set_fpr(ctx, 2, (float)(ctx->fpr[0] * scale));
            guest_call(ctx, PSO3_ChrCreate_UpdateCameraSpring, self, 0, 0);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Character select screen: fields, globals and sounds. */
enum {
    CHRSEL_STATE = 0x1C,         /* screen state (0xA = leaving) */
    CHRSEL_OBJECT = 0x20,        /* the character-select display object */
    CHRSEL_COUNT = 0xC,          /* selectable characters 0..11 */
    CHRSEL_PAD_NEXT = 0x20,      /* pad bit: select the next character */
    CHRSEL_PAD_PREV = 0x10,      /* pad bit: select the previous character */
    CHRSEL_PAD_CANCEL = 0x4
};
#define CHRSEL_PTMF_TABLE G_CHRSEL_PTMF_TABLE            /* state handler table (9 words) copied to +0x24 once */
#define CHRSEL_TABLE_COPIED SMALL_DATA(-0x4E84)  /* byte: handler table has been copied */
#define CHRSEL_STATE_INDEX G_CHRSEL_STATE_INDEX   /* s32: current handler (2 = leaving) */
#define CHRSEL_SELECTION G_CHRSEL_SELECTION     /* s32 selected character 0..11 */
#define CHRSEL_GROUP G_CHRSEL_GROUP         /* s32 selection / 4 */
#define CHRSEL_SE_MOVE 0x5145Cu                  /* cursor move sound */
#define CHRSEL_SE_CANCEL 0x51424u                /* cancel sound */

/** 8018A624 PSO3_TChCrCharSelect_Update (116 instructions). Per-frame update of the character-select screen: runs the current state handler (pointer-to-member call through __ptmf_scall), steps the selection with the pad (wrapping 0..11, group = selection / 4) and handles cancel (state 0xA, handler 2). */
void port_TChCrCharSelect_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 tbl = CHRSEL_PTMF_TABLE; /* lis -0x7fba; addi 0x5228 */
    u32 obj;
    s32 selection;
    ctx->gpr[31] = self;
    ctx->gpr[30] = tbl;
    /* Step 1: read the stick; the first time copy the state handler table (9 words) to its writable copy. */
    guest_call(ctx, PSO3_TObjCMMainMenu_ReadStickInput_Thunk, self);
    if (g_s8(ctx, CHRSEL_TABLE_COPIED) == 0) {
        u32 w[9];
        for (unsigned i = 0; i < 9; i++) w[i] = g_u32(ctx, tbl + 4 * i);
        for (unsigned i = 0; i < 9; i++) g_w32(ctx, tbl + 0x24 + 4 * i, w[i]);
        g_w8(ctx, CHRSEL_TABLE_COPIED, 1);
    }
    /* Step 2: call the handler of the current state (12-byte pointer-to-member entries). */
    ctx->gpr[12] = tbl + 0x24 + g_u32(ctx, CHRSEL_STATE_INDEX) * 12;
    guest_call(ctx, SDK___ptmf_scall, self);
    if (g_s32(ctx, CHRSEL_STATE_INDEX) == 2) goto done;
    obj = g_u32(ctx, self + CHRSEL_OBJECT);
    ctx->gpr[3] = obj;
    if (obj == 0) goto done;
    /* Step 3: when the display is ready, step the selection with the pad (with a sound) and wrap it into 0..11. */
    if ((s32)guest_call(ctx, PSO3_TChCrCharSelect_IsStateDecided, obj) == 0) goto done;
    if ((s32)guest_call(ctx, PSO3_Global_TestFlags804d4c4c, CHRSEL_PAD_NEXT) != 0) {
        const u32 sel = g_u32(ctx, CHRSEL_SELECTION);
        g_w32(ctx, CHRSEL_SELECTION, sel + 1);
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_MOVE /* lis 5; addi 0x145c */, 0, 0, 0);
    } else if ((s32)guest_call(ctx, PSO3_Global_TestFlags804d4c4c, CHRSEL_PAD_PREV) != 0) {
        const u32 sel = g_u32(ctx, CHRSEL_SELECTION);
        g_w32(ctx, CHRSEL_SELECTION, sel - 1);
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_MOVE, 0, 0, 0);
    }
    selection = g_s32(ctx, CHRSEL_SELECTION);
    /* Step 4: wrap, store the group (selection / 4) and tell the display object the selection. */
    if (selection < 0) g_w32(ctx, CHRSEL_SELECTION, (u32)(selection + CHRSEL_COUNT));
    selection = g_s32(ctx, CHRSEL_SELECTION);
    if (selection >= CHRSEL_COUNT) g_w32(ctx, CHRSEL_SELECTION, (u32)(selection - CHRSEL_COUNT));
    selection = g_s32(ctx, CHRSEL_SELECTION);
    g_w32(ctx, CHRSEL_GROUP, (u32)(selection / 4));
    obj = g_u32(ctx, self + CHRSEL_OBJECT);
    ctx->gpr[3] = obj;
    if (obj != 0) guest_call(ctx, PSO3_Object_SetClampedState, obj, (u32)selection);    /* PSO3_Object_SetClampedState(obj, selection): r4 = -0x74A0(r13) */
    /* Step 5: cancel: tell the display object, play the cancel sound and leave (state 0xA, handler 2). */
    if ((s32)guest_call(ctx, PSO3_Global_TestFlags804d4c48, CHRSEL_PAD_CANCEL) == 0) goto done;
    obj = g_u32(ctx, self + CHRSEL_OBJECT);
    if (obj != 0) guest_call(ctx, PSO3_TChCrCharSelect_SetStateCancel, obj);
    guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL /* lis 5; addi 0x1424 */, 0, 0, 0);
    ctx->gpr[3] = 0xA;
    g_w32(ctx, self + CHRSEL_STATE, 0xA);
    g_w32(ctx, CHRSEL_STATE_INDEX, 2);
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Character-creation constants (also used by TObjCMAutoMkData_Update). */
#define CMP_F32_1_0 (GUEST_R2 - 0x56D4)        /* f32 1.0 */
#define CMP_F32_0_0 (GUEST_R2 - 0x56B4)        /* f32 0.0 */
#define CMP_F32_M0_0333 (GUEST_R2 - 0x5664)    /* f32 -0.03333 */
#define CMP_F32_M0_0833 (GUEST_R2 - 0x569C)    /* f32 -0.08333: fade-out step */
#define CMP_F32_0_1667 (GUEST_R2 - 0x5698)     /* f32 0.16667: fade-in step */
#define CMP_F32_0_0167 (GUEST_R2 - 0x5660)     /* f32 0.016667: stick to proportion rate */
#define CMP_F32_0_0133 (GUEST_R2 - 0x565C)     /* f32 0.013333: pad direction step */
#define CMP_F32_M0_0133 (GUEST_R2 - 0x5658)    /* f32 -0.013333 */
#define CMP_F32_0_99 (GUEST_R2 - 0x5654)       /* f32 0.99: upper limit of a proportion */
#define CMP_F32_30_0 (GUEST_R2 - 0x5644)       /* f32 30.0: blend length in frames */
#define CMP_F32_RAND_SCALE (GUEST_R2 - 0x5650) /* f32 1/32768: scales rand() */
/* TObjCMProportion: fields and stack slots (frame 0x50). */
enum {
    PROP_RECORD = 0x1C,        /* the edited character record */
    PROP_STARTED = 0x20,       /* 0 until the first frame ran */
    PROP_ACTIVE = 0x24,        /* 1 = editing, 0 = closing */
    PROP_ALPHA = 0x28,         /* f32 fade 0..1 */
    PROPREC_PROP_A = 0x48,     /* record: first proportion value (wraps around) */
    PROPREC_PROP_B = 0x4C,     /* record: second proportion value (clamped) */
    PROP_STK_LENGTH = 0x8,     /* stick length (out of StickToPolar) */
    PROP_STK_ANGLE = 0xC       /* stick angle */
};

/** 8018B580 PSO3_TObjCMProportion_Update (166 instructions). Character-creation proportion editor tick: camera zoom, fade, stick-driven body proportions with clamping, and the confirm sound. The fade alpha (+0x28) rises while editing (+0x24 = 1) and falls after confirm until the object deletes itself. */
void port_TObjCMProportion_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double of29 = ctx->fpr[29], op29 = ctx->ps1[29];
    const double of30 = ctx->fpr[30], op30 = ctx->ps1[30];
    const double of31 = ctx->fpr[31], op31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[31] = self;
    const u32 zoom = guest_call(ctx, PSO3_TObjCMProportion_GetGlobalFloat74B0, self);
    /* Step 1: adjust the zoom from the global by the fade alpha and set the camera zoom. */
    if ((s32)g_u32(ctx, self + PROP_ACTIVE) != 0) {
        q77_g5_ls(ctx, 2, CMP_F32_1_0);
        q77_g5_ls(ctx, 0, self + PROP_ALPHA);
        if (ctx->fpr[2] == ctx->fpr[0]) {
            q77_g5_ls(ctx, 2, CMP_F32_M0_0333);
            q77_g5_ls(ctx, 0, CMP_F32_0_0);
            q77_g5_fadds(ctx, 1, 1, 2);
            if (ctx->fpr[1] < ctx->fpr[0]) ctx->fpr[1] = ctx->fpr[0];
        }
    } else {
        q77_g5_ls(ctx, 2, CMP_F32_1_0);
        q77_g5_ls(ctx, 0, self + PROP_ALPHA);
        q77_g5_fsubs(ctx, 0, 2, 0);
        if (!(ctx->fpr[1] > ctx->fpr[0])) ctx->fpr[1] = ctx->fpr[0];
    }
    guest_call(ctx, PSO3_CharCreate_SetCameraZoom, zoom);
    /* Step 2: first frame: just mark as started. */
    if ((s32)g_u32(ctx, self + PROP_STARTED) == 0) {
        g_w32(ctx, self + PROP_STARTED, 1);
    } else if ((s32)g_u32(ctx, self + PROP_ACTIVE) == 0) {
        /* Step 3a: closing: fade the alpha out and delete this object at 0. */
        q77_g5_ls(ctx, 2, self + PROP_ALPHA);
        q77_g5_ls(ctx, 1, CMP_F32_M0_0833);
        q77_g5_ls(ctx, 0, CMP_F32_0_0);
        q77_g5_fadds(ctx, 1, 2, 1);
        write_f32(ctx, self + PROP_ALPHA, ctx->fpr[1]);
        if (ctx->fpr[1] <= ctx->fpr[0]) {
            write_f32(ctx, self + PROP_ALPHA, ctx->fpr[0]);
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        }
    } else {
        /* Step 3b: editing: fade the alpha in (max 1.0), then convert the stick into proportion deltas. */
        q77_g5_ls(ctx, 2, self + PROP_ALPHA);
        q77_g5_ls(ctx, 1, CMP_F32_0_1667);
        q77_g5_ls(ctx, 0, CMP_F32_1_0);
        q77_g5_fadds(ctx, 1, 2, 1);
        write_f32(ctx, self + PROP_ALPHA, ctx->fpr[1]);
        if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, self + PROP_ALPHA, ctx->fpr[0]);
        guest_call(ctx, PSO3_CharCreate_StickToPolar, sp + PROP_STK_ANGLE, sp + PROP_STK_LENGTH);
        guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, sp + PROP_STK_ANGLE));           /* Nj_Sin */
        q77_g5_ls(ctx, 2, sp + PROP_STK_LENGTH);
        q77_g5_ls(ctx, 0, CMP_F32_0_0167);
        q77_g5_fmuls(ctx, 1, 2, 1);
        q77_g5_fmuls(ctx, 30, 0, 1);
        guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, sp + PROP_STK_ANGLE));           /* Nj_Cos */
        ctx->fpr[2] = -ctx->fpr[1];
        q77_g5_ls(ctx, 1, sp + PROP_STK_LENGTH);
        q77_g5_ls(ctx, 0, CMP_F32_0_0167);
        q77_g5_fmuls(ctx, 1, 1, 2);
        q77_g5_fmuls(ctx, 29, 0, 1);
        ctx->fpr[1] = ctx->fpr[29];
        guest_call(ctx, PSO3_fabsf_80013FE8);                                 /* fabsf */
        ctx->fpr[31] = ctx->fpr[1];
        ctx->fpr[1] = ctx->fpr[30];
        guest_call(ctx, PSO3_fabsf_80013FE8);
        q77_g5_fadds(ctx, 1, 1, 31);
        q77_g5_ls(ctx, 0, CMP_F32_0_0);
        /* Step 4: no stick input: use the pad direction bits (+-0.0133) instead. */
        if (ctx->fpr[0] == ctx->fpr[1]) {
            if (guest_call(ctx, PSO3_Global_TestFlags804d4c44, 0x80) != 0) {
                q77_g5_ls(ctx, 30, CMP_F32_0_0133);
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c44, 0x40) != 0) {
                q77_g5_ls(ctx, 30, CMP_F32_M0_0133);
            }
            if (guest_call(ctx, PSO3_Global_TestFlags804d4c44, 0x20) != 0) {
                q77_g5_ls(ctx, 29, CMP_F32_0_0133);
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c44, 0x10) != 0) {
                q77_g5_ls(ctx, 29, CMP_F32_M0_0133);
            }
        }
        /* Step 5: add the deltas to the record: value A wraps around within 0..0.99, value B is clamped to 0..0.99. */
        u32 record = g_u32(ctx, self + PROP_RECORD);
        ctx->gpr[3] = record;
        q77_g5_ls(ctx, 1, CMP_F32_0_99);
        q77_g5_ls(ctx, 0, record + PROPREC_PROP_A);
        q77_g5_fadds(ctx, 0, 0, 30);
        write_f32(ctx, record + PROPREC_PROP_A, ctx->fpr[0]);
        record = g_u32(ctx, self + PROP_RECORD);
        ctx->gpr[3] = record;
        q77_g5_ls(ctx, 0, record + PROPREC_PROP_B);
        q77_g5_fadds(ctx, 0, 0, 29);
        write_f32(ctx, record + PROPREC_PROP_B, ctx->fpr[0]);
        record = g_u32(ctx, self + PROP_RECORD);
        ctx->gpr[3] = record;
        q77_g5_ls(ctx, 2, record + PROPREC_PROP_A);
        if (ctx->fpr[2] > ctx->fpr[1]) {
            q77_g5_fsubs(ctx, 0, 2, 1);
            write_f32(ctx, record + PROPREC_PROP_A, ctx->fpr[0]);
        } else {
            q77_g5_ls(ctx, 0, CMP_F32_0_0);
            if (ctx->fpr[2] < ctx->fpr[0]) {
                q77_g5_fadds(ctx, 0, 2, 1);
                write_f32(ctx, record + PROPREC_PROP_A, ctx->fpr[0]);
            }
        }
        record = g_u32(ctx, self + PROP_RECORD);
        ctx->gpr[3] = record;
        q77_g5_ls(ctx, 0, CMP_F32_0_99);
        q77_g5_ls(ctx, 1, record + PROPREC_PROP_B);
        if (ctx->fpr[1] > ctx->fpr[0]) {
            write_f32(ctx, record + PROPREC_PROP_B, ctx->fpr[0]);
        } else {
            q77_g5_ls(ctx, 0, CMP_F32_0_0);
            if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, record + PROPREC_PROP_B, ctx->fpr[0]);
        }
        /* Step 6: confirm / cancel (pad bits 6): play the sound, clear the global and start closing. */
        if (guest_call(ctx, PSO3_Global_TestFlags804d4c48, 6) != 0) {
            guest_call(ctx, PSO3_SE_Play_80130608, 0x00051430u /* lis 5; addi 0x1430 */, 0, 0, 0);
            guest_call(ctx, PSO3_TObjCMName_ClearGlobal4E7C);
            g_w32(ctx, self + PROP_ACTIVE, 0);
        }
    }
    q77_g5_restore_f(ctx, 31, of31, op31);
    q77_g5_restore_f(ctx, 30, of30, op30);
    q77_g5_restore_f(ctx, 29, of29, op29);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/* TObjCMAutoMkData: fields (control object and the character record it edits). */
enum {
    AUTOMK_RECORD = 0x1C,        /* the edited character record */
    AUTOMK_STATE = 0x20,
    AUTOMK_FRAME = 0x24,         /* frames of the blend animation */
    AUTOMK_TARGET_R = 0x28,      /* s16 target colour components (0..255) */
    AUTOMK_TARGET_G = 0x2A,
    AUTOMK_TARGET_B = 0x2C,
    AUTOMK_TARGET_PROP_A = 0x30, /* f32 target proportions */
    AUTOMK_TARGET_PROP_B = 0x34,
    AUTOMK_ALPHA = 0x38,         /* f32 fade 0..1 */
    AUTOREC_PARTS = 0x38,        /* record: 5 shorts, one per appearance part */
    AUTOREC_COLOUR_R = 0x42,     /* record: s16 colour components */
    AUTOREC_COLOUR_G = 0x44,
    AUTOREC_COLOUR_B = 0x46,
    AUTOREC_PROP_A = 0x48,       /* record: f32 proportions */
    AUTOREC_PROP_B = 0x4C,
    AUTOMK_STATE_INIT = 0,
    AUTOMK_STATE_READY = 1,      /* waiting for confirm (randomize) / cancel */
    AUTOMK_STATE_CLOSING = 2,
    AUTOMK_STATE_BLEND = 3       /* blending the record to the random targets */
};
#define AUTOMK_I2D_MAGIC G_AUTOMK_I2D_MAGIC   /* f64 2^52 + 2^31 */

/** 8018B95C PSO3_TObjCMAutoMkData_Update (392 instructions). Character-creation auto-make data state machine (states 0..3) with zoom, randomized appearance and blend animation. State 0 starts, 1 waits (pad bit 2 closes with a sound, bit 4 picks a random look: parts, three colour components and two proportions), 2 fades out and deletes the object, 3 blends the record toward the random targets over 30 frames and then returns to 1. */
void port_TObjCMAutoMkData_Update(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[31] = self;
    /* Step 1: camera zoom from the global, adjusted by the fade alpha (as in the proportion editor). */
    u32 r3 = guest_call(ctx, PSO3_TObjCMProportion_GetGlobalFloat74B0, self);
    double f1 = ctx->fpr[1];
    s32 state = g_s32(ctx, self + AUTOMK_STATE);
    if (state == AUTOMK_STATE_CLOSING) {
        double f2 = g_f32(ctx, CMP_F32_1_0), f0 = g_f32(ctx, self + AUTOMK_ALPHA);
        f0 = (float)(f2 - f0);
        if (!(f1 > f0)) f1 = f0;
    } else {
        double f2 = g_f32(ctx, CMP_F32_1_0), f0 = g_f32(ctx, self + AUTOMK_ALPHA);
        if (f2 == f0) {
            f2 = g_f32(ctx, CMP_F32_M0_0333);
            f0 = g_f32(ctx, CMP_F32_0_0);
            f1 = (float)(f1 + f2);
            if (f1 < f0) f1 = f0;
        }
    }
    set_fpr(ctx, 1, f1);
    r3 = guest_call(ctx, PSO3_CharCreate_SetCameraZoom, r3);
    state = g_s32(ctx, self + AUTOMK_STATE);
    /* Step 2: closing: fade out and delete this object at alpha 0. */
    if (state == AUTOMK_STATE_CLOSING) {
        double f2 = g_f32(ctx, self + AUTOMK_ALPHA), c1 = g_f32(ctx, CMP_F32_M0_0833), f0 = g_f32(ctx, CMP_F32_0_0);
        f1 = (float)(f2 + c1);
        set_fpr(ctx, 1, f1);
        write_f32(ctx, self + AUTOMK_ALPHA, f1);
        if (!(f1 <= f0)) goto done;
        write_f32(ctx, self + AUTOMK_ALPHA, f0);
        r3 = guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        goto done;
    }
    /* Step 3: otherwise fade in (max 1.0). */
    {
        double f2 = g_f32(ctx, self + AUTOMK_ALPHA), c1 = g_f32(ctx, CMP_F32_0_1667), f0 = g_f32(ctx, CMP_F32_1_0);
        f1 = (float)(f2 + c1);
        set_fpr(ctx, 1, f1);
        write_f32(ctx, self + AUTOMK_ALPHA, f1);
        if (f1 > f0) write_f32(ctx, self + AUTOMK_ALPHA, f0);
    }
    state = g_s32(ctx, self + AUTOMK_STATE);
    /* Step 4: ready: apply the preview table; blend: reset the 8x3 table. */
    if (state == AUTOMK_STATE_READY) {
        const u32 src = 0x80407DE8u;   /* lis -0x7fc0; addi 0x7de8 */
        const u32 w5 = g_u32(ctx, src), w0 = g_u32(ctx, src + 4);
        g_w32(ctx, sp + 8, w5); g_w32(ctx, sp + 0xC, w0);
        r3 = guest_call(ctx, PSO3_TableD4c50_InitAndApply, 2, sp + 8, w5, src);
    } else if (state == AUTOMK_STATE_BLEND) {
        r3 = guest_call(ctx, PSO3_TableD4c50_Init8x3, r3);
    }
    state = g_s32(ctx, self + AUTOMK_STATE);
    /* Step 5: state machine. Init: go to ready. */
    if (state == AUTOMK_STATE_INIT) {
        g_w32(ctx, self + AUTOMK_STATE, AUTOMK_STATE_READY);
        goto done;
    }
    /* Ready: pad bit 2 starts closing; pad bit 4 randomizes the look. */
    if (state == AUTOMK_STATE_READY) {
        r3 = guest_call(ctx, PSO3_Global_TestFlags804d4c48, 2);
        if (r3) {
            r3 = guest_call(ctx, PSO3_SE_Play_80130608, 0x51430u, 0, 0, 0);   /* lis 5; addi 0x1430 */
            r3 = guest_call(ctx, PSO3_TObjCMName_ClearGlobal4E7C);
            g_w32(ctx, self + AUTOMK_STATE, AUTOMK_STATE_CLOSING);
            goto done;
        }
        r3 = guest_call(ctx, PSO3_Global_TestFlags804d4c48, 4);
        if (!r3) goto done;
        r3 = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, g_u32(ctx, self + AUTOMK_RECORD));
        const u32 costOff = r3 * 0x2C;
        r3 = g_u32(ctx, self + AUTOMK_RECORD);
        u32 p29 = r3 + AUTOREC_PARTS;
        u32 p30 = G_CHR_TABLE + costOff;   /* lis -0x7fba; addi 0x2950 */
        s32 r28 = 0;
        ctx->gpr[29] = p29; ctx->gpr[30] = p30; ctx->gpr[28] = 0;
        /* Randomize the five parts: a part with at least 2 variants gets a random different one. */
        do {
            if (g_s16(ctx, p30) >= 2) {
                r3 = guest_call(ctx, SDK_rand);
                const u32 r6 = (u32)(s32)g_s16(ctx, p30);
                g_w32(ctx, sp + 0x10, 0x43300000u);
                g_w32(ctx, sp + 0x14, r3 ^ 0x80000000u);
                const double f4 = read_f64(ctx, AUTOMK_I2D_MAGIC);
                double f0 = read_f64(ctx, sp + 0x10);
                g_w32(ctx, sp + 0x1C, r6 ^ 0x80000000u);
                const double f3 = (float)(f0 - f4);
                double f2 = g_f32(ctx, CMP_F32_RAND_SCALE);
                g_w32(ctx, sp + 0x18, 0x43300000u);
                const double ff1 = g_f32(ctx, CMP_F32_0_99);
                f0 = read_f64(ctx, sp + 0x18);
                f2 = (float)(f2 * f3);
                r3 = (u32)(s32)g_s16(ctx, p29);
                f0 = (float)(f0 - f4);
                f0 = (float)(ff1 * f0);
                f0 = (float)(f0 * f2);
                const u64 bits = q77_g4_fctiwz(ctx, f0);
                g_w32(ctx, sp + 0x20, (u32)(bits >> 32)); g_w32(ctx, sp + 0x24, (u32)bits);
                s32 r4 = (s32)(s16)(u32)bits;
                const s32 lim = (s32)r6;
                while (r4 == (s32)r3) {
                    r4 += 1;
                    if (!(r4 < lim)) r4 = 0;
                }
                g_w16(ctx, p29, (u16)r4);
            }
            r28++; p29 += 2; p30 += 2;
            ctx->gpr[28] = (u32)r28; ctx->gpr[29] = p29; ctx->gpr[30] = p30;
        } while (r28 <= 4);
        /* Randomize the three colour targets and the two proportion targets, then enter the blend state. */
        q77_g4_rnd8(ctx, sp, self + AUTOMK_TARGET_R, 0x24, 0x20, 0x1C, 0x18, 0x10);
        q77_g4_rnd8(ctx, sp, self + AUTOMK_TARGET_G, 0x2C, 0x28, 0x34, 0x30, 0x38);
        q77_g4_rnd8(ctx, sp, self + AUTOMK_TARGET_B, 0x44, 0x40, 0x4C, 0x48, 0x50);
        q77_g4_drift(ctx, sp, self + AUTOMK_TARGET_PROP_A);
        q77_g4_drift(ctx, sp, self + AUTOMK_TARGET_PROP_B);
        r3 = guest_call(ctx, PSO3_SE_Play_80130608, 0x51424u, 0, 0, 0);   /* lis 5; addi 0x1424 */
        r3 = 0;
        g_w32(ctx, self + AUTOMK_FRAME, 0);
        g_w32(ctx, self + AUTOMK_STATE, AUTOMK_STATE_BLEND);
        goto done;
    }
    /* Blend: for 30 frames move the record's colour components and proportions linearly toward the targets, then go back to ready (once the global at -0x4EA8 is 2, with a sound). */
    if (state == AUTOMK_STATE_BLEND) {
        const u32 hi = 0x43300000u;
        const u32 old24 = g_u32(ctx, self + AUTOMK_FRAME);
        g_w32(ctx, sp + 0x58, hi);
        const double f2 = read_f64(ctx, AUTOMK_I2D_MAGIC);
        g_w32(ctx, self + AUTOMK_FRAME, old24 + 1);
        const double c0 = g_f32(ctx, CMP_F32_30_0);
        const u32 cnt = g_u32(ctx, self + AUTOMK_FRAME);
        u32 obj = g_u32(ctx, self + AUTOMK_RECORD);
        u32 t = cnt ^ 0x80000000u;
        s32 target = g_s16(ctx, self + AUTOMK_TARGET_R);
        g_w32(ctx, sp + 0x5C, t);
        s32 cur = g_s16(ctx, obj + AUTOREC_COLOUR_R);
        double f1v = read_f64(ctx, sp + 0x58);
        u32 diff = (u32)(target - cur);
        u32 curx = (u32)cur ^ 0x80000000u;
        f1v = (float)(f1v - f2);
        diff ^= 0x80000000u;
        g_w32(ctx, sp + 0x54, diff);
        const double f3 = (float)(f1v / c0);
        g_w32(ctx, sp + 0x50, hi);
        f1v = read_f64(ctx, sp + 0x50);
        g_w32(ctx, sp + 0x4C, curx);
        g_w32(ctx, sp + 0x48, hi);
        double f0 = read_f64(ctx, sp + 0x48);
        f1v = (float)(f1v - f2);
        g_w32(ctx, sp + 0x38, hi);
        f0 = (float)(f0 - f2);
        g_w32(ctx, sp + 0x30, hi);
        f0 = q77_g4_fma(ctx, f3, f1v, f0, f0);
        g_w32(ctx, sp + 0x20, hi);
        g_w32(ctx, sp + 0x18, hi);
        u64 bits = q77_g4_fctiwz(ctx, f0);
        g_w32(ctx, sp + 0x40, (u32)(bits >> 32)); g_w32(ctx, sp + 0x44, (u32)bits);
        g_w16(ctx, obj + AUTOREC_COLOUR_R, (u16)(u32)bits);
        /* second component (0x44) */
        obj = g_u32(ctx, self + AUTOMK_RECORD);
        target = g_s16(ctx, self + AUTOMK_TARGET_G);
        cur = g_s16(ctx, obj + AUTOREC_COLOUR_G);
        diff = (u32)(target - cur) ^ 0x80000000u;
        g_w32(ctx, sp + 0x34, (u32)cur ^ 0x80000000u);
        g_w32(ctx, sp + 0x3C, diff);
        f0 = read_f64(ctx, sp + 0x30);
        f1v = read_f64(ctx, sp + 0x38);
        f0 = (float)(f0 - f2);
        f1v = (float)(f1v - f2);
        f0 = q77_g4_fma(ctx, f3, f1v, f0, f0);
        bits = q77_g4_fctiwz(ctx, f0);
        g_w32(ctx, sp + 0x28, (u32)(bits >> 32)); g_w32(ctx, sp + 0x2C, (u32)bits);
        g_w16(ctx, obj + AUTOREC_COLOUR_G, (u16)(u32)bits);
        /* third component (0x46) */
        obj = g_u32(ctx, self + AUTOMK_RECORD);
        target = g_s16(ctx, self + AUTOMK_TARGET_B);
        cur = g_s16(ctx, obj + AUTOREC_COLOUR_B);
        diff = (u32)(target - cur) ^ 0x80000000u;
        g_w32(ctx, sp + 0x1C, (u32)cur ^ 0x80000000u);
        g_w32(ctx, sp + 0x24, diff);
        f0 = read_f64(ctx, sp + 0x18);
        f1v = read_f64(ctx, sp + 0x20);
        f0 = (float)(f0 - f2);
        f1v = (float)(f1v - f2);
        f0 = q77_g4_fma(ctx, f3, f1v, f0, f0);
        bits = q77_g4_fctiwz(ctx, f0);
        g_w32(ctx, sp + 0x10, (u32)(bits >> 32)); g_w32(ctx, sp + 0x14, (u32)bits);
        g_w16(ctx, obj + AUTOREC_COLOUR_B, (u16)(u32)bits);
        /* float fields 0x48 / 0x4C */
        r3 = g_u32(ctx, self + AUTOMK_RECORD);
        f0 = g_f32(ctx, self + AUTOMK_TARGET_PROP_A);
        double fa = g_f32(ctx, r3 + AUTOREC_PROP_A);
        set_fpr(ctx, 1, fa);
        f0 = (float)(f0 - fa);
        f0 = q77_g4_fma(ctx, f3, f0, fa, f0);
        write_f32(ctx, r3 + AUTOREC_PROP_A, f0);
        r3 = g_u32(ctx, self + AUTOMK_RECORD);
        f0 = g_f32(ctx, self + AUTOMK_TARGET_PROP_B);
        fa = g_f32(ctx, r3 + AUTOREC_PROP_B);
        set_fpr(ctx, 1, fa);
        f0 = (float)(f0 - fa);
        f0 = q77_g4_fma(ctx, f3, f0, fa, f0);
        write_f32(ctx, r3 + AUTOREC_PROP_B, f0);
        r3 = g_u32(ctx, self + AUTOMK_FRAME);
        if ((s32)r3 < 0x1E) goto done;
        if ((s32)g_u32(ctx, G_CMCHAR_LOAD_STATE) == 2) {
            r3 = guest_call(ctx, PSO3_SE_Play_80130608, 0x51402u, 0, 0, 0);   /* lis 5; addi 0x1402 */
            g_w32(ctx, self + AUTOMK_STATE, AUTOMK_STATE_READY);
        }
        goto done;
    }
done:
    ctx->gpr[3] = r3;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/* Character-creation main menu (TObjCMMainMenu): object fields, input-state fields, float constants, tables. */
enum {
    CMM_RECORD = 0x1C,         /* edit record (character visual/name) */
    CMM_PAGE = 0x20,           /* initial page index 0..5 */
    CMM_ENTRIES = 0x24,        /* pointer to the page's entry-index list */
    CMM_ENTRY_COUNT = 0x28,
    CMM_SELECTED = 0x2C,       /* selected entry */
    CMMENU_REVEAL = 0x38,      /* f32 items-reveal value 0.0 .. 1.0 (cleared on entry) */
    CMM_FRAME = 0x34,          /* frame counter */
    CMM_IDLE_TIMER = 0x4C,     /* frames without stick input (model blend phases at 0x384/0x546) */
    CMM_CHILD_OBJ = 0x50,
    CMM_PREVIEW_ALPHA = 0x54,  /* f32 */
    CMMIN_HELD = 0xC,          /* input state: buttons held (pad or stick direction bits) */
    CMMIN_PRESSED = 0x10       /* input state: bits newly set this frame */
};
#define CMM_MODE_GLOBAL G_CMM_MODE_GLOBAL
#define CMM_CURRENT_ENTRY_GLOBAL SMALL_DATA(-0x4E80)
#define CMM_TABLE_COPIED_FLAG SMALL_DATA(-0x4E78)
#define CMM_TBL_HANDLERS G_CMM_TBL_HANDLERS /* ptmf handler table */
#define CMM_TBL_PAGES G_CMM_TBL_PAGES    /* per-page { count, entry list } */
#define CMM_TBL_PTMF G_ASSIGN_MENU_TABLE
#define CMM_TBL_DIRBITS G_CMM_TBL_DIRBITS  /* 4 direction bit masks */
#define CMM_INPUT_STATE G_CMM_INPUT_STATE
#define CMM_I2D_MAGIC G_CMM_I2D_MAGIC    /* f64 2^52+2^31: int-to-double conversion bias */
#define CMM_F32_0_0 (GUEST_R2 - 0x56B4) /* f32 0.0 */
#define CMM_F32_1_0 (GUEST_R2 - 0x56D4) /* f32 1.0: full alpha */
#define CMM_F32_M0_2 (GUEST_R2 - 0x553C) /* f32 -0.2 */
#define CMM_F32_0_5833 (GUEST_R2 - 0x5534) /* f32 0.58333 */
#define CMM_F32_0_0833 (GUEST_R2 - 0x554C) /* f32 0.08333 */
#define CMM_F32_0_4167 (GUEST_R2 - 0x5530) /* f32 0.41667 */
#define CMM_F32_M0_8 (GUEST_R2 - 0x5538) /* f32 -0.8 */
#define CMM_F32_30_0 (GUEST_R2 - 0x5644) /* f32 30.0 */
#define CMM_F32_115_2 (GUEST_R2 - 0x5520) /* f32 115.2: stick max length */
#define CMM_F32_1_0_B (GUEST_R2 - 0x5524) /* f32 1.0 */
#define CMM_F32_0_1 (GUEST_R2 - 0x551C) /* f32 0.1: stick dead zone */
#define CMM_F32_0_0_B (GUEST_R2 - 0x5518) /* f32 0.0 */

/* CharAppearance fields (named in readability round 3). */
enum {
    APPEAR_SECTION = 0x30,   /* s8 section id, -1 = none chosen yet */
};

/** 8018EAFC PSO3_TObjCMMainMenu_StateMainMenu (95 instructions). Character-creation main menu tick: sets the mode global, handles cancel (B) and up/down selection, and dispatches the selected entry's pointer-to-member handler on A. */
void port_TObjCMMainMenu_StateMainMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TObjCMMainMenu_IsEditingExisting, self) != 0) guest_call(ctx, PSO3_ChCr_SetGlobal745C, 1);
    else guest_call(ctx, PSO3_ChCr_SetGlobal745C, 2);
    if (guest_call(ctx, PSO3_Global_Check4ed0Is1) != 0) {
        const u32 sub = g_u32(ctx, self + CMM_RECORD);
        const s32 sel = (s8)g_u8(ctx, sub + APPEAR_SECTION);
        ctx->gpr[3] = sub;
        if (sel == -1 && guest_call(ctx, PSO3_Global_TestFlags804d4c48, 2) != 0) {
            guest_call(ctx, PSO3_SE_Play_80130608, 0x00051430u /* lis 5; addi 0x1430 */, 0, 0, 0);
            guest_call(ctx, PSO3_CharVisual_Copy_Thunk, g_u32(ctx, self + CMM_RECORD));
            ctx->gpr[3] = 7;
            g_w32(ctx, self + 0x30, 7);
            g_w32(ctx, CMM_MODE_GLOBAL, 6);
        } else {
            if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x20) != 0) {
                u32 index = g_u32(ctx, self + CMM_SELECTED) + 1;
                g_w32(ctx, self + CMM_SELECTED, index);
                if ((s32)index >= (s32)g_u32(ctx, self + CMM_ENTRY_COUNT)) g_w32(ctx, self + CMM_SELECTED, 0);
                guest_call(ctx, PSO3_SE_Play_80130608, 0x00051433u /* lis 5; addi 0x1433 */, 0, 0, 0);
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x10) != 0) {
                const s32 index = (s32)g_u32(ctx, self + CMM_SELECTED) - 1;
                g_w32(ctx, self + CMM_SELECTED, (u32)index);
                if (index < 0) g_w32(ctx, self + CMM_SELECTED, g_u32(ctx, self + CMM_ENTRY_COUNT) - 1);
                guest_call(ctx, PSO3_SE_Play_80130608, 0x00051433u /* lis 5; addi 0x1433 */, 0, 0, 0);
            }
            if (guest_call(ctx, PSO3_Global_TestFlags804d4c48, 4) != 0) {
                u32 r4 = g_u32(ctx, self + CMM_SELECTED) << 2;
                const u32 r5 = g_u32(ctx, self + CMM_ENTRIES);
                r4 = g_u32(ctx, r5 + r4);
                r4 <<= 4;
                r4 = CMM_TBL_PTMF /* lis -0x7fba; addi 0x5338 */ + r4;
                ctx->gpr[3] = self; ctx->gpr[4] = r4; ctx->gpr[5] = r5;
                ctx->gpr[12] = r4 + 4;
                guest_call(ctx, SDK___ptmf_scall);        /* __ptmf_scall(self, r12 = ptmf record) */
            }
        }
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* CMM_TBL_HANDLERS offsets fields (named in readability round 3). */
enum {
    CMM_HANDLER_SEED = 0x1A8,   /* 21 words: 7 mode PTMF records (seed copy) */
    CMM_HANDLER_TABLE = 0x1FC,   /* 7 mode PTMF records of 12 bytes, indexed by CMM_MODE_GLOBAL */
};

/** 8018EC88 PSO3_TObjCMMainMenu_Update (183 instructions). Per-frame update of the character-creation main menu: advances reveal/fade, runs the state handler, fades the preview alpha by state and stick input, and steps the idle model-blend timer. */
void port_TObjCMMainMenu_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[14];
    for (unsigned i = 0; i < 14; i++) saved[i] = ctx->gpr[18 + i];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 tbl = CMM_TBL_HANDLERS; /* lis -0x7fba; addi 0x52c0 */
    s32 mode, cnt;
    ctx->gpr[30] = self;
    ctx->gpr[31] = tbl;
    guest_call(ctx, PSO3_TObjCMMainMenu_ReadStickInput_Thunk, self);
    guest_call(ctx, SDK_rand);
    g_w32(ctx, self + CMM_FRAME, g_u32(ctx, self + CMM_FRAME) + 1);
    guest_call(ctx, PSO3_TObjCMMainMenu_UpdateItemsReveal, self);
    guest_call(ctx, PSO3_TObjCMMainMenu_FadeMainAlpha, self);
    guest_call(ctx, PSO3_TObjCMMainMenu_FadeSubmenuAlpha, self);
    if (g_s8(ctx, CMM_TABLE_COPIED_FLAG) == 0) {
        u32 w[21];
        for (unsigned i = 0; i < 21; i++) w[i] = g_u32(ctx, tbl + CMM_HANDLER_SEED + 4 * i);
        for (unsigned i = 0; i < 21; i++) g_w32(ctx, tbl + CMM_HANDLER_TABLE + 4 * i, w[i]);
        g_w8(ctx, CMM_TABLE_COPIED_FLAG, 1);
    }
    ctx->gpr[12] = tbl + CMM_HANDLER_TABLE + g_u32(ctx, CMM_MODE_GLOBAL) * 12;
    guest_call(ctx, SDK___ptmf_scall, self);
    g_w32(ctx, CMM_CURRENT_ENTRY_GLOBAL, g_u32(ctx, g_u32(ctx, self + CMM_ENTRIES) + (g_u32(ctx, self + CMM_SELECTED) << 2)));
    guest_call(ctx, PSO3_TObjCMMainMenu_UpdateModelRotateByStick, self);
    guest_call(ctx, PSO3_TObjCMMainMenu_Nop_18e7cc, self);
    mode = g_s32(ctx, CMM_MODE_GLOBAL);
    if (mode == 4 || mode == 6) {
        set_fpr(ctx, 2, g_f32(ctx, self + CMM_PREVIEW_ALPHA));
        set_fpr(ctx, 1, g_f32(ctx, CMM_F32_0_0));
        if (!(ctx->fpr[2] > ctx->fpr[1])) goto tail;
        set_fpr(ctx, 0, g_f32(ctx, CMM_F32_M0_2));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, self + CMM_PREVIEW_ALPHA, ctx->fpr[0]);
        if (!(ctx->fpr[0] < ctx->fpr[1])) goto tail;
        write_f32(ctx, self + CMM_PREVIEW_ALPHA, ctx->fpr[1]);
        goto tail;
    }
    if (guest_call(ctx, PSO3_Global_Check4ed0Is1) == 0 || guest_call(ctx, PSO3_Global_Get4ecc) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, CMM_F32_0_0));
        write_f32(ctx, self + CMM_PREVIEW_ALPHA, ctx->fpr[0]);
        goto tail;
    }
    set_fpr(ctx, 1, g_f32(ctx, self + CMM_PREVIEW_ALPHA));
    set_fpr(ctx, 3, g_f32(ctx, CMM_F32_1_0));
    if (!(ctx->fpr[1] < ctx->fpr[3])) goto tail;
    set_fpr(ctx, 0, g_f32(ctx, CMM_F32_0_5833));
    set_fpr(ctx, 4, g_f32(ctx, CMM_F32_0_0833));
    if (ctx->fpr[1] > ctx->fpr[0]) {
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
        set_fpr(ctx, 0, g_f32(ctx, CMM_F32_0_4167));
        set_fpr(ctx, 2, g_f32(ctx, CMM_F32_M0_8));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] / ctx->fpr[0]));
        fmadds_to_fpr(ctx, 0, 2, 0, 3);
        set_fpr(ctx, 4, (float)(ctx->fpr[4] * ctx->fpr[0]));
    }
    set_fpr(ctx, 1, g_f32(ctx, self + CMM_PREVIEW_ALPHA));
    set_fpr(ctx, 0, g_f32(ctx, CMM_F32_1_0));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[4]));
    write_f32(ctx, self + CMM_PREVIEW_ALPHA, ctx->fpr[1]);
    if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, self + CMM_PREVIEW_ALPHA, ctx->fpr[0]);
tail:
    set_fpr(ctx, 1, g_f32(ctx, CMM_F32_1_0));
    set_fpr(ctx, 0, g_f32(ctx, self + CMM_PREVIEW_ALPHA));
    set_fpr(ctx, 2, g_f32(ctx, CMM_F32_30_0));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[0]));
    guest_call(ctx, PSO3_TObjCMMainMenu_SetPreviewAlpha, ctx->gpr[3]);
    guest_call(ctx, PSO3_CharCreate_StickToPolar, 0, sp + 8);
    set_fpr(ctx, 1, g_f32(ctx, sp + 8));
    set_fpr(ctx, 0, g_f32(ctx, CMM_F32_0_0));
    if (ctx->fpr[1] > ctx->fpr[0] || (s32)guest_call(ctx, PSO3_Global_TestFlags804d4c44, 0xF0) != 0) {
        if (g_s32(ctx, self + CMM_IDLE_TIMER) > 0) guest_call(ctx, PSO3_TCMCharacter_BlendModelForLoadPhase, 0);
        g_w32(ctx, self + CMM_IDLE_TIMER, 0);
    } else {
        g_w32(ctx, self + CMM_IDLE_TIMER, g_u32(ctx, self + CMM_IDLE_TIMER) + 1);
        cnt = g_s32(ctx, self + CMM_IDLE_TIMER);
        if (cnt == 0x384) guest_call(ctx, PSO3_TCMCharacter_BlendModelForLoadPhase, 1);
        else if (cnt == 0x546) guest_call(ctx, PSO3_TCMCharacter_BlendModelForLoadPhase, 2);
        else if (cnt > 0x546) g_w32(ctx, self + CMM_IDLE_TIMER, 0x546);
    }
    guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, g_u32(ctx, self + CMM_CHILD_OBJ));
    guest_call(ctx, PSO3_TObjCMMainMenu_Nop_18d93c, self);
    for (unsigned i = 0; i < 14; i++) ctx->gpr[18 + i] = saved[i];
    port_frame_leave(ctx, 0x50);
}

/* CharAppearance fields (named in readability round 3). */
enum {
    APPEAR_FIXBITS = 0x32,   /* u8 validator fix flags (bit0 section, bit1 class, bit2 class flags) */
    APPEAR_CLASS = 0x31,   /* u8 character class 0..11 */
    APPEAR_NAME_END = 0xC,   /* u8 name terminator after the 12 copied chars */
    APPEAR_COSTUME_VARIANT = 0x1C,   /* s8 costume / character variant, cleared by ctor */
    APPEAR_CLASS_WORD = 0x34,   /* u32 class flags (bit 0x10 tested) */
};

/* TObjCMMainMenu fields (named in readability round 3). */
enum {
    CMMENU_REVEAL_MAX = 0x3C,   /* f32 main fade 0..1 (FadeMainAlpha), min'd with reveal */
    CMM_SUBMENU_ALPHA = 0x40,   /* f32 submenu fade 0..1 */
    MAINMENU_NAME_ALPHA = 0x44,   /* f32 character name fade alpha 0..1 */
};

/** 8018F064 PSO3_TObjCMMainMenu_Ctor (130 instructions). Constructs the character-creation main menu object: vtable/data pointers, copies the default visual and name into the edit record, picks the initial page from flags, sets float fields, creates the hint object. Returns self. */
void port_TObjCMMainMenu_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjCMMainMenu);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJCMMAINMENU));
    g_w32(ctx, self + CMM_RECORD, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038));
    ctx->gpr[3] = g_u32(ctx, self + CMM_RECORD);
    if (((s32)(s8)g_u8(ctx, ctx->gpr[3] + APPEAR_FIXBITS) & 0xA) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_Global_GetAddr53034, ctx->gpr[3]);
        const u32 rec = g_u32(ctx, self + CMM_RECORD);
        ctx->gpr[3] = (u32)(s32)(s8)g_u8(ctx, ctx->gpr[3] + APPEAR_CLASS);
        const s32 recb = (s32)(s8)g_u8(ctx, rec + APPEAR_CLASS);
        if (recb == (s32)ctx->gpr[3]) {
            ctx->gpr[3] = guest_call(ctx, PSO3_Global_GetAddr53034, ctx->gpr[3]);
            guest_call(ctx, PSO3_CharVisual_Copy, g_u32(ctx, self + CMM_RECORD), ctx->gpr[3]);
        }
    }
    {
        const u32 buf = guest_call(ctx, PSO3_TObjCMMainMenu_GetEditBuffer, ctx->gpr[3]);
        guest_call(ctx, SDK_strncpy, g_u32(ctx, self + CMM_RECORD), buf, 0xC);
    }
    ctx->gpr[3] = g_u32(ctx, self + CMM_RECORD);
    g_w8(ctx, ctx->gpr[3] + APPEAR_NAME_END, 0);
    ctx->gpr[3] = g_u32(ctx, self + CMM_RECORD);
    g_w8(ctx, ctx->gpr[3] + APPEAR_COSTUME_VARIANT, 0);
    {
        const u32 rec = g_u32(ctx, self + CMM_RECORD);
        ctx->gpr[3] = g_u8(ctx, rec + APPEAR_FIXBITS);
        g_w8(ctx, rec + APPEAR_FIXBITS, ctx->gpr[3] & 0xFFFFFFF5u);
    }
    ctx->gpr[3] = g_u32(ctx, self + CMM_RECORD);
    {
        const u32 rec = ctx->gpr[3];
        if ((s32)(s8)g_u8(ctx, rec + APPEAR_SECTION) == -1) {
            if (((s32)(s8)g_u8(ctx, rec + APPEAR_FIXBITS) & 0xA) != 0) g_w32(ctx, self + CMM_PAGE, 2);
            else if ((g_u32(ctx, rec + APPEAR_CLASS_WORD) & 0x10u) == 0) g_w32(ctx, self + CMM_PAGE, 0);
            else g_w32(ctx, self + CMM_PAGE, 1);
        } else {
            if (((s32)(s8)g_u8(ctx, rec + APPEAR_FIXBITS) & 0xA) != 0) g_w32(ctx, self + CMM_PAGE, 5);
            else if ((g_u32(ctx, rec + APPEAR_CLASS_WORD) & 0x10u) == 0) g_w32(ctx, self + CMM_PAGE, 3);
            else g_w32(ctx, self + CMM_PAGE, 4);
        }
    }
    {
        const u32 page = g_u32(ctx, self + CMM_PAGE);
        const u32 pages = CMM_TBL_PAGES /* lis -0x7fba; addi 0x5438 */;
        g_w32(ctx, self + CMM_ENTRY_COUNT, g_u32(ctx, pages + (page << 3)));
        ctx->gpr[3] = g_u32(ctx, pages + (g_u32(ctx, self + CMM_PAGE) << 3) + 4);
        g_w32(ctx, self + CMM_ENTRIES, ctx->gpr[3]);
        ctx->gpr[4] = pages;
    }
    g_w32(ctx, CMM_MODE_GLOBAL, 0);
    g_w32(ctx, self + CMM_SELECTED, 0);
    {
        const u32 idx = g_u32(ctx, self + CMM_SELECTED);
        ctx->gpr[3] = g_u32(ctx, self + CMM_ENTRIES);
        g_w32(ctx, CMM_CURRENT_ENTRY_GLOBAL, g_u32(ctx, ctx->gpr[3] + (idx << 2)));
    }
    guest_call(ctx, PSO3_Struct18_InitFromTable, ctx->gpr[3]);
    set_fpr(ctx, 0, g_f32(ctx, CMM_F32_0_0));
    set_fpr(ctx, 1, g_f32(ctx, CMM_F32_30_0));
    write_f32(ctx, self + CMMENU_REVEAL, ctx->fpr[0]);
    write_f32(ctx, self + CMMENU_REVEAL_MAX, ctx->fpr[0]);
    write_f32(ctx, self + CMM_SUBMENU_ALPHA, ctx->fpr[0]);
    write_f32(ctx, self + MAINMENU_NAME_ALPHA, ctx->fpr[0]);
    write_f32(ctx, self + 0x48, ctx->fpr[0]);
    g_w32(ctx, self + CMM_IDLE_TIMER, 0);
    write_f32(ctx, self + CMM_PREVIEW_ALPHA, ctx->fpr[0]);
    guest_call(ctx, PSO3_TObjCMMainMenu_SetPreviewAlpha, ctx->gpr[3]);
    {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
        if (obj != 0) {
            ctx->gpr[4] = 0;
            obj = guest_call(ctx, PSO3_TObject_Ctor_80134A60, obj, 0);
        }
        g_w32(ctx, self + CMM_CHILD_OBJ, obj);
    }
    guest_call(ctx, PSO3_TObjCMMainMenu_SetHintPos, G_CMMAINMENU_HINT_POS /* lis -0x7fc0; addi 0x7c20 */, ctx->gpr[4]);
    guest_call(ctx, PSO3_TObjCMMainMenu_Nop_18d940, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018F4B4 PSO3_CharCreate_StickToPolar (68 instructions). Converts the pad stick (x at +0x1C, y at +0x1E) to a polar angle (r3 out, int) and a length clamped to a maximum (r4 out, float). */
void port_CharCreate_StickToPolar(CPUState* ctx) {
    const u32 out_angle = ctx->gpr[3], out_len = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const double of30 = ctx->fpr[30], op30 = ctx->ps1[30];
    const double of31 = ctx->fpr[31], op31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[29] = out_angle; ctx->gpr[30] = out_len;
    u32 pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
    g_w32(ctx, sp + 8, 0x43300000u);
    g_w32(ctx, sp + 0xC, (u32)(s32)g_s16(ctx, pad + 0x1C) ^ 0x80000000u);
    ctx->gpr[3] = G_INITIAL_STACK;                      /* lis -0x7fc0 */
    ctx->fpr[1] = read_f64(ctx, CMM_I2D_MAGIC);            /* lfd 0x7e48 */
    ctx->fpr[0] = read_f64(ctx, sp + 8);
    set_fpr(ctx, 31, (float)(ctx->fpr[0] - ctx->fpr[1]));
    pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad, G_INITIAL_STACK);
    g_w32(ctx, sp + 0x10, 0x43300000u);
    ctx->gpr[3] = G_INITIAL_STACK;
    g_w32(ctx, sp + 0x14, (u32)(s32)g_s16(ctx, pad + 0x1E) ^ 0x80000000u);
    ctx->fpr[2] = read_f64(ctx, CMM_I2D_MAGIC);
    ctx->fpr[1] = ctx->fpr[31];
    ctx->fpr[0] = read_f64(ctx, sp + 0x10);
    set_fpr(ctx, 30, (float)(ctx->fpr[0] - ctx->fpr[2]));
    ctx->fpr[2] = -ctx->fpr[30];
    guest_call(ctx, PSO3_atan2f_8001594C, G_INITIAL_STACK);       /* atan2f(f1 = y, f2 = x) */
    set_fpr(ctx, 0, (float)(ctx->fpr[30] * ctx->fpr[30]));
    ctx->fpr[2] = read_f64(ctx, G_RAD_TO_ANGLE16_STICK_F64);
    ctx->fpr[2] = ctx->fpr[2] * ctx->fpr[1];
    fmadds_to_fpr(ctx, 1, 31, 31, 0);
    {
        u64 bits = 0;
        if (!ppc_fctiw(ctx, ctx->fpr[2], true, &bits)) port_branch("StickToPolar: float conversion refused");
        union { u64 u; double d; } cv = { bits };
        ctx->fpr[0] = cv.d;
        g_w32(ctx, sp + 0x18, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x1C, (u32)bits);
    }
    ctx->gpr[31] = g_u32(ctx, sp + 0x1C);
    guest_call(ctx, PSO3_sqrtf_80015100, G_INITIAL_STACK);       /* sqrtf */
    q77_g5_ls(ctx, 2, CMM_F32_115_2);
    q77_g5_ls(ctx, 0, CMM_F32_1_0_B);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[2]));
    if (ctx->fpr[1] > ctx->fpr[0]) ctx->fpr[1] = ctx->fpr[0];
    q77_g5_ls(ctx, 0, CMM_F32_0_1);
    if (ctx->fpr[1] < ctx->fpr[0]) {
        ctx->gpr[31] = 0;
        q77_g5_ls(ctx, 1, CMM_F32_0_0_B);
    }
    if (out_angle != 0) g_w32(ctx, out_angle, ctx->gpr[31]);
    if (out_len != 0) write_f32(ctx, out_len, ctx->fpr[1]);
    q77_g5_restore_f(ctx, 31, of31, op31);
    q77_g5_restore_f(ctx, 30, of30, op30);
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/* PadRaw fields (named in readability round 3). */
enum {
    PADRAW_STICK_X = 0x1C,   /* s16 main stick X of the raw pad */
    PADRAW_STICK_Y = 0x1E,   /* s16 main stick Y of the raw pad */
};

/** 8018F6B0 PSO3_TObjCMMainMenu_ReadStickInput (101 instructions). Builds the menu's pressed-button word at 0x804D4C44 (pad buttons, else stick direction bits), and stores the newly-set bits at +0x10. */
void port_TObjCMMainMenu_ReadStickInput(CPUState* ctx) {
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    const u32 st = CMM_INPUT_STATE;                       /* lis -0x7fb3; addi 0x4c38 */
    const u32 padTable = G_PAD_RECORD_COPY;                 /* lis -0x7fb6; addi 0x2918; addi 0x160 */
    const u32 dirTable = CMM_TBL_DIRBITS;                 /* lis -0x7fba; addi 0x5730 */
    ctx->gpr[31] = st;
    const u32 before = g_u32(ctx, st + CMMIN_HELD);
    ctx->gpr[30] = before;
    u32 pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
    const u32 buttons = g_u32(ctx, pad + 8);
    ctx->gpr[3] = buttons;
    g_w32(ctx, st + CMMIN_HELD, buttons);
    if ((buttons & 0xF0u) == 0) {
        pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
        if (g_s16(ctx, pad + PADRAW_STICK_X) < -0x40) {
            g_w32(ctx, st + CMMIN_HELD, g_u32(ctx, st + CMMIN_HELD) | 0x40);
        } else {
            pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
            if (g_s16(ctx, pad + PADRAW_STICK_X) > 0x40) {
                g_w32(ctx, st + CMMIN_HELD, g_u32(ctx, st + CMMIN_HELD) | 0x80);
            } else {
                pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
                if (g_s16(ctx, pad + PADRAW_STICK_Y) < -0x40) {
                    g_w32(ctx, st + CMMIN_HELD, g_u32(ctx, st + CMMIN_HELD) | 0x10);
                } else {
                    pad = guest_call(ctx, PSO3_TObjCMMainMenu_GetPad);
                    if (g_s16(ctx, pad + PADRAW_STICK_Y) > 0x40) {
                        g_w32(ctx, st + CMMIN_HELD, g_u32(ctx, st + CMMIN_HELD) | 0x20);
                    } else {
                        ctx->gpr[27] = padTable; ctx->gpr[28] = dirTable;
                        for (u32 i = 0; i < 4; i++) {
                            ctx->gpr[26] = i; ctx->gpr[29] = i * 4;
                            const u32 bit = g_u32(ctx, dirTable + i * 4);
                            if (guest_call(ctx, PSO3_Pad_IsHeldWithStick, padTable, bit) != 0) {
                                g_w32(ctx, st + CMMIN_HELD, g_u32(ctx, st + CMMIN_HELD) | g_u32(ctx, dirTable + i * 4));
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    if ((g_u32(ctx, st + CMMIN_HELD) & 4u) == 0) {
        if (guest_call(ctx, PSO3_Pad_IsHeldWithStick, padTable, 4) != 0) g_w32(ctx, st + CMMIN_HELD, g_u32(ctx, st + CMMIN_HELD) | 4);
    }
    if ((g_u32(ctx, st + CMMIN_HELD) & 2u) == 0) {
        if (guest_call(ctx, PSO3_Pad_IsHeldWithStick, padTable, 2) != 0) g_w32(ctx, st + CMMIN_HELD, g_u32(ctx, st + CMMIN_HELD) | 2);
    }
    ctx->gpr[0] = g_u32(ctx, st + CMMIN_HELD) & ~before;
    ctx->gpr[3] = st;
    g_w32(ctx, st + CMMIN_PRESSED, ctx->gpr[0]);
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* Character-creation icon strip: entry layout (12 bytes each) and tables. */
enum {
    ICON_COUNT = 7,
    ICON_STRIDE = 12,       /* entry: +0 flag, +4 f32 scale / alpha 0..1, +8 f32 x slide offset */
    ICON_SCALE = 4,
    ICON_X = 8,
    ICONTBL_STRIDE = 0x14   /* id table: +0 count, then up to 4 icon ids */
};
#define ICON_ENTRIES G_PROPORTION_TABLE                  /* the 7 entries */
#define ICON_ID_TABLE G_ICON_ID_TABLE                 /* 7 id tables of ICONTBL_STRIDE bytes */
#define ICON_I2D_MAGIC G_ICON_I2D_MAGIC                /* f64 2^52 + 2^31 */
#define ICON_ACCUM G_ICON_ACCUM            /* f32: eased total width of the strip */
#define ICON_APPEAR_STEP (GUEST_R2 - 0x5504)      /* f32 0.16667 */
#define ICON_F32_1_0 (GUEST_R2 - 0x5508)          /* f32 1.0 */
#define ICON_FADE_STEP (GUEST_R2 - 0x5500)        /* f32 -0.06667 */
#define ICON_F32_0_0 (GUEST_R2 - 0x5510)          /* f32 0.0 */
#define ICON_EASE_RATE (GUEST_R2 - 0x54FC)        /* f32 0.05: how fast an x offset follows the summed width */
#define ICON_GAP (GUEST_R2 - 0x54F8)              /* f32 8.0: gap added after each entry */
#define ICON_ACCUM_RATE (GUEST_R2 - 0x54F4)       /* f32 0.15: how fast the strip width follows the sum */

/** 8018FC4C PSO3_TObjCMIcon_Update (104 instructions). Ease the seven icon scale/alpha slots toward their targets and the global icon accumulator toward the summed width. Entries with flag 0 grow to 1.0 (+1/6 per frame), others shrink to 0; entries with flag 1 slide their x offset down to 0 by 1 per frame, the others ease toward the summed width of the preceding icons (rate 0.05); the strip total eases at 0.15. */
void port_TObjCMIcon_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[7];
    for (unsigned i = 0; i < 7; i++) old[i] = ctx->gpr[25 + i];
    const double oldf30 = ctx->fpr[30], oldps30 = ctx->ps1[30], oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, sp + 0x40, 31);
    port_save_fpr(ctx, sp + 0x30, 30);
    for (unsigned i = 0; i < 7; i++) g_w32(ctx, sp + 0x14 + 4 * i, old[i]);
    ctx->gpr[31] = self;
    const u32 icons = ICON_ENTRIES;              /* lis -0x7fb3; addi 0x4c50: 7 entries of 12 bytes */
    set_fpr(ctx, 4, g_f32(ctx, ICON_APPEAR_STEP));
    set_fpr(ctx, 3, g_f32(ctx, ICON_F32_1_0));
    set_fpr(ctx, 2, g_f32(ctx, ICON_FADE_STEP));
    set_fpr(ctx, 0, g_f32(ctx, ICON_F32_0_0));
    /* Step 1: scale / alpha: entries with flag 0 grow toward 1.0, the others shrink toward 0. */
    for (u32 i = 0; i < ICON_COUNT; i++) {
        const u32 icon = icons + ICON_STRIDE * i;
        if (g_u32(ctx, icon) == 0) {
            const float v = (float)((double)g_f32(ctx, icon + ICON_SCALE) + ctx->fpr[4]);
            set_fpr(ctx, 1, v);
            write_f32(ctx, icon + ICON_SCALE, v);
            if (v > (float)ctx->fpr[3]) write_f32(ctx, icon + ICON_SCALE, ctx->fpr[3]);
        } else {
            const float v = (float)((double)g_f32(ctx, icon + ICON_SCALE) + ctx->fpr[2]);
            set_fpr(ctx, 1, v);
            write_f32(ctx, icon + ICON_SCALE, v);
            if (v < (float)ctx->fpr[0]) write_f32(ctx, icon + ICON_SCALE, ctx->fpr[0]);
        }
    }
    /* Step 2: x offsets: flag 1 slides to 0; the others ease toward the running sum of the widths of their icons (+4 padding each) plus a gap of 8. */
    const u32 table = ICON_ID_TABLE;              /* lis -0x7fba; addi 0x5750: 7 entries of 0x14 bytes (count, ids...) */
    set_fpr(ctx, 30, g_f32(ctx, ICON_F32_0_0));
    ctx->gpr[3] = 0x804D0000u;                  /* lis -0x7fb3 */
    for (u32 i = 0; i < ICON_COUNT; i++) {
        const u32 icon = icons + ICON_STRIDE * i, id_list = table + ICONTBL_STRIDE * i;
        ctx->gpr[26] = i; ctx->gpr[27] = id_list; ctx->gpr[28] = icon;
        if (g_u32(ctx, icon) == 1) {
            set_fpr(ctx, 2, g_f32(ctx, icon + ICON_X));
            set_fpr(ctx, 1, g_f32(ctx, ICON_F32_1_0));
            set_fpr(ctx, 0, g_f32(ctx, ICON_F32_0_0));
            const float v = (float)(ctx->fpr[2] - ctx->fpr[1]);
            set_fpr(ctx, 1, v);
            write_f32(ctx, icon + ICON_X, v);
            if (v < (float)ctx->fpr[0]) write_f32(ctx, icon + ICON_X, ctx->fpr[0]);
        } else {
            set_fpr(ctx, 1, g_f32(ctx, icon + ICON_X));
            ctx->gpr[3] = G_INITIAL_STACK;          /* lis -0x7fc0 */
            set_fpr(ctx, 2, g_f32(ctx, ICON_EASE_RATE));
            set_fpr(ctx, 0, (float)(ctx->fpr[30] - ctx->fpr[1]));
            ctx->fpr[31] = read_f64(ctx, ICON_I2D_MAGIC /* lis -0x7fc0; addi 0x7e68 */);
            fmadds_to_fpr(ctx, 0, 2, 0, 1);
            write_f32(ctx, icon + ICON_X, ctx->fpr[0]);
            for (u32 k = 0; (s32)k < (s32)g_u32(ctx, id_list); k++) {
                ctx->gpr[25] = k; ctx->gpr[30] = 4 * k;
                const u32 id = guest_call(ctx, PSO3_TObjCMIcon_ReturnArg, self, g_u32(ctx, id_list + 4 * k + 4));
                const u32 width = guest_call(ctx, PSO3_TableStride20_FindShort, id);
                g_w32(ctx, sp + 8, 0x43300000u);
                g_w32(ctx, sp + 0xC, (width + 4) ^ 0x80000000u);
                set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 8) - ctx->fpr[31]));
                set_fpr(ctx, 30, (float)(ctx->fpr[30] + ctx->fpr[0]));
            }
            set_fpr(ctx, 0, g_f32(ctx, ICON_GAP));
            set_fpr(ctx, 30, (float)(ctx->fpr[30] + ctx->fpr[0]));
        }
    }
    /* Step 3: ease the global strip width toward the sum. */
    set_fpr(ctx, 1, g_f32(ctx, ICON_ACCUM));
    set_fpr(ctx, 2, g_f32(ctx, ICON_ACCUM_RATE));
    set_fpr(ctx, 0, (float)(ctx->fpr[30] - ctx->fpr[1]));
    fmadds_to_fpr(ctx, 0, 2, 0, 1);
    write_f32(ctx, ICON_ACCUM, ctx->fpr[0]);
    for (unsigned i = 0; i < 7; i++) ctx->gpr[25 + i] = old[i];
    ctx->fpr[30] = oldf30; ctx->ps1[30] = oldps30;
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldps31;
    port_frame_leave(ctx, 0x50);
}

/* New character record: stat fields (frame 0x30; seven stat shorts at sp + 8). */
enum {
    CCSTAT_STK_STATS = 0x8,
    CCSTAT_STATS = 0x34C,       /* record: 7 stat shorts */
    CCSTAT_FIELD_35A = 0x35A,   /* record: s16, starts at 0x28 */
    CCSTAT_FIELD_360 = 0x360,   /* record: f32, starts at 10.0 */
    CCSTAT_LEVEL = 0x364,
    CCSTAT_EXP = 0x368,         /* experience needed for the next level */
    CCSTAT_FIELD_36C = 0x36C    /* record: word, starts at 0x12C */
};
#define CCSTAT_F32_10_0 (GUEST_R2 - 0x5208)   /* f32 10.0 */

/** 8019CE2C PSO3_ChrCreate_InitStats (70 instructions). Fills the character object's stat shorts, level, exp and clears the per-slot bytes for a new character: class base stats (then adjusted for the level when it is not 0) are copied into the seven stat shorts, then the level, experience to the next level and defaults are written. */
void port_ChrCreate_InitStats(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 class_id = ctx->gpr[3], obj = ctx->gpr[4], lvlArg = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = class_id; ctx->gpr[30] = obj; ctx->gpr[31] = lvlArg;
    /* Step 1: level, then the class base stats adjusted for that level. */
    u32 r3 = guest_call(ctx, PSO3_GetLevel, lvlArg);
    const u32 level = r3;
    ctx->gpr[31] = level;
    r3 = guest_call(ctx, PSO3_GetClassBaseStats, class_id);
    r3 = guest_call(ctx, PSO3_Struct0e_CopyShorts, sp + CCSTAT_STK_STATS, r3);
    if (level) r3 = guest_call(ctx, PSO3_PlyLevelTbl_ComputeStats, class_id, level, sp + CCSTAT_STK_STATS);
    /* Step 2: store the stats, level and experience into the record. */
    for (u32 i = 0; i < 7; i++) g_w16(ctx, obj + CCSTAT_STATS + i * 2, (u16)g_s16(ctx, sp + CCSTAT_STK_STATS + i * 2));
    g_w16(ctx, obj + CCSTAT_FIELD_35A, 0x28);
    write_f32(ctx, obj + CCSTAT_FIELD_360, g_f32(ctx, CCSTAT_F32_10_0));
    g_w32(ctx, obj + CCSTAT_LEVEL, level);
    r3 = guest_call(ctx, PSO3_GetExpToNextLevel, class_id, level);
    g_w32(ctx, obj + CCSTAT_EXP, r3);
    g_w32(ctx, obj + CCSTAT_FIELD_36C, 0x12C);
    /* Step 3: clear the per-slot bytes. */
    g_w8(ctx, obj + 1, 0);
    g_w8(ctx, obj + 2, 0);
    r3 = guest_call(ctx, PSO3_Object_SetByteE7, obj, 0);
    r3 = guest_call(ctx, PSO3_Object_SetByte103, obj, 0);
    r3 = guest_call(ctx, PSO3_Object_SetByte11f, obj, 0);
    r3 = guest_call(ctx, PSO3_Object_SetByte13b, obj, 0);
    r3 = guest_call(ctx, PSO3_Object_SetByte157, obj, 0);
    ctx->gpr[3] = r3;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TAeObject: fields. */
enum {
    AEOBJ_ROOT = 0x1C,        /* the AE root object (0: creation failed) */
    AEOBJ_LAYERS = 0x20,      /* 4 layer objects */
    AEOBJ_COUNTER = 0x40,
    AEOBJ_SLOT_BYTES = 0x4C,  /* 10 slots of AEOBJ_SLOT_STRIDE bytes, first byte cleared */
    AEOBJ_SLOT_WORDS = 0x2CC, /* 10 words, cleared */
    AEOBJ_FIELD_2F4 = 0x2F4,
    AEOBJ_F32_2FC = 0x2FC,
    AEOBJ_F32_300 = 0x300,
    AEOBJ_LAYER_COUNT = 4,
    AEOBJ_SLOT_COUNT = 10,
    AEOBJ_SLOT_STRIDE = 0x40
};
#define AEOBJ_VTABLE G_AEOBJ_VTABLE
#define AEOBJ_F32_0_0 (GUEST_R2 - 0x4EE8)   /* f32 0.0 */

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_EMBEDDED = 0x1C,   /* embedded card-object flags block of the layer */
};

/** 801BAAF4 PSO3_AeObject_CreateLayer (88 instructions). Constructs the AE layer object, clears its slot arrays and creates its four layer sub-objects (layer ids 0x1AD, 0x1B3, 0x1AF, 0x1B1, each flagged with 0x20 in the card-object flags). Returns self. */
void port_AeObject_CreateLayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Step 1: base object, vtable, counter and the AE root object. */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + TOBJ_VTABLE, AEOBJ_VTABLE);   /* lis -0x7fb9; addi -0x6428 */
    guest_call(ctx, PSO3_Counter_InitSelf, self + AEOBJ_COUNTER);
    u32 r3 = guest_call(ctx, PSO3_Object_GetSub4c);
    g_w32(ctx, self + AEOBJ_ROOT, r3);
    const double f0 = g_f32(ctx, AEOBJ_F32_0_0);
    /* Step 2: clear the fields (the two f32 fields start at 0.0). */
    g_w32(ctx, self + AEOBJ_FIELD_2F4, 0);
    g_w32(ctx, self + 0x30, 0);
    g_w32(ctx, self + 0x34, 0);
    g_w32(ctx, self + 0x38, 0);
    g_w32(ctx, self + 0x3C, 0);
    write_f32(ctx, self + AEOBJ_F32_2FC, f0);
    write_f32(ctx, self + AEOBJ_F32_300, f0);
    if (g_u32(ctx, self + AEOBJ_ROOT) == 0) { r3 = self; goto done; }
    /* Step 3: without a root object return self; else clear the layer pointers, slot bytes and slot words. */
    for (u32 i = 0; i < AEOBJ_LAYER_COUNT; i++) g_w32(ctx, self + AEOBJ_LAYERS + i * 4, 0);
    for (u32 i = 0; i < AEOBJ_SLOT_COUNT; i++) g_w8(ctx, self + AEOBJ_SLOT_BYTES + i * AEOBJ_SLOT_STRIDE, 0);
    for (u32 i = 0; i < AEOBJ_SLOT_COUNT; i++) g_w32(ctx, self + AEOBJ_SLOT_WORDS + i * 4, 0);
    {
        /* Step 4: create the four layers (id, flags) and flag each one. */
        static const u32 ids[4] = { 0x1AD, 0x1B3, 0x1AF, 0x1B1 };
        static const u32 flags[4] = { 0x10, 0x10, 0x10, 1 };
        for (u32 i = 0; i < AEOBJ_LAYER_COUNT; i++) {
            r3 = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AEOBJ_ROOT), ids[i], flags[i]);
            g_w32(ctx, self + AEOBJ_LAYERS + i * 4, r3);
            r3 = guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + AEOBJ_LAYERS + i * 4) + AELAYER_EMBEDDED);
        }
    }
    r3 = self;
done:
    ctx->gpr[3] = r3;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Game-mode select: fields, pointer-to-member tables and stack slots (frame 0xC0). */
enum {
    GMS_OBJECT = 0x24,        /* the selection display object */
    GMS_TIMER = 0x34,         /* frames / steps since the screen opened */
    GMS_TIMER_LIMIT = 0x38,
    GMS_SLOT_OBJECTS = 0x40,  /* 3 child objects */
    GMS_SLOT_COUNT = 3,
    GMS_STK_PTMF = 0x8,       /* the chosen pointer-to-member (3 words: 8, 0xC, 0x10) */
    GMS_STK_TABLE = 0x14      /* local table of pointer-to-members, 12 bytes each, built from the sources below */
};
#define GMS_PTMF_BASE G_TITLE_INIT_TABLE   /* table the entries from +0x80 / +0x8C are copied from */
#define GMS_PTMF_SRC G_GMS_PTMF_SRC    /* 12 pairs of words: the first part of the local table */

/** 801BB080 PSO3_TGameModeSelect_ConfirmSelection (122 instructions). If the selection screen is ready, start the exit transition, record the chosen mode in the global (selection 0 -> mode 3, 2 -> 2, 3 -> 1, otherwise 0) and call the selected handler through a pointer-to-member table built on the stack. */
void port_TGameModeSelect_ConfirmSelection(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gpr[16];
    for (unsigned i = 0; i < 16; i++) saved_gpr[i] = ctx->gpr[16 + i];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    ctx->gpr[30] = self;
    const u32 base = GMS_PTMF_BASE;               /* lis -0x7fb9; addi -0x63f8 */
    ctx->gpr[31] = base;
    /* Step 1: only when the display object is in its ready state (2): set the return scene and start the exit transition. */
    ctx->gpr[3] = guest_call(ctx, PSO3_Object_Check24Is2, g_u32(ctx, self + GMS_OBJECT));
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_Scene_SetReturnScene, 1);
        if (guest_call(ctx, PSO3_TGameModeSelect_StartExitTransition, self) != 0) {
            guest_call(ctx, PSO3_Stub_Nop_AW, self);
            /* Step 2: build the local pointer-to-member table: 12 pairs copied from the source, the first two entries replaced from the base table and the item-render table, then 18 more words. */
            const u32 src = GMS_PTMF_SRC;        /* lis -0x7fbf; addi 0x3518 */
            for (u32 k = 0; k < 12; k++) {
                const u32 w0 = g_u32(ctx, src + 8 * k), w1 = g_u32(ctx, src + 8 * k + 4);
                g_w32(ctx, sp + GMS_STK_TABLE + 8 * k, w0);
                g_w32(ctx, sp + 0x18 + 8 * k, w1);
            }
            const u32 t3 = G_GAME_ITEM_RENDER_PTMF_LAST;         /* lis -0x7fbd; addi -0x1628 */
            g_w32(ctx, sp + GMS_STK_TABLE, g_u32(ctx, base + 0x80));
            g_w32(ctx, sp + 0x18, g_u32(ctx, base + 0x84));
            g_w32(ctx, sp + 0x1C, g_u32(ctx, base + 0x88));
            g_w32(ctx, sp + 0x20, g_u32(ctx, t3));
            g_w32(ctx, sp + 0x24, g_u32(ctx, t3 + 4));
            g_w32(ctx, sp + 0x28, g_u32(ctx, t3 + 8));
            for (u32 k = 0; k < 18; k++) g_w32(ctx, sp + 0x2C + 4 * k, g_u32(ctx, base + 0x8C + 4 * k));
            ctx->gpr[3] = self;
            /* Step 3: map the selection to the story-mode word. */
            const s32 sel = (s32)guest_call(ctx, PSO3_TGameModeSelect_GetSelection, self);
            u32 mode;
            if (sel == 0) mode = 3;
            else if (sel == 2) mode = 2;
            else if (sel == 3) mode = 1;
            else mode = 0;
            g_w32(ctx, G_STORY_MODE_WORD_EZ, mode);
            /* Step 4: call the handler of the selected entry (pointer-to-member in r12 for __ptmf_scall). */
            const u32 sel2 = guest_call(ctx, PSO3_TGameModeSelect_GetSelection, self);
            const u32 ent = sp + GMS_STK_TABLE + sel2 * 0xC;
            const u32 w0 = g_u32(ctx, ent), w1 = g_u32(ctx, ent + 4), w2 = g_u32(ctx, ent + 8);
            g_w32(ctx, sp + GMS_STK_PTMF, w0);
            g_w32(ctx, sp + 0xC, w1);
            g_w32(ctx, sp + 0x10, w2);
            ctx->gpr[12] = sp + GMS_STK_PTMF;              /* CHECK: __ptmf_scall takes the member-pointer address in r12 (guest_call must not clobber r12) */
            guest_call(ctx, SDK___ptmf_scall, self, w1, w0, ent);
        }
    }
    for (unsigned i = 0; i < 16; i++) ctx->gpr[16 + i] = saved_gpr[i];
    port_frame_leave(ctx, 0xC0);
}

/* Game-mode select update: timer globals. */
#define GMS_TIME_INIT_A G_GMS_TIME_INIT_A      /* byte: the first time stamp has been cleared */
#define GMS_TIME_INIT_B SMALL_DATA(-0x4B43)      /* byte: the second time stamp has been cleared */
#define GMS_TIMER_ENABLED SMALL_DATA(-0x6D70)    /* s32 >= 0: print the debug timer */
#define GMS_TIME_PREV G_GMS_TIME_PREV                /* s64: OSGetTime at the previous step */
#define GMS_TIME_DELTA G_GMS_TIME_DELTA               /* s64: elapsed seconds since the previous step */
#define GMS_BUS_CLOCK_ADDR 0x800000F8u           /* OS bus clock (the time base runs at a quarter) */
#define GMS_FMT_DEC (GUEST_R2 - 0x4EC0)          /* "%d" */

/** 801BB288 PSO3_TGameModeSelect_Update (169 instructions). Per-frame update of the game-mode select screen: without a memory card delete the three child objects and set sub-mode 0x0B; otherwise step the selection (timer vs limit), start the exit transition once the limit is passed and print the debug timer values (seconds mod 240 / the elapsed value). */
void port_TGameModeSelect_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gpr[5];
    for (unsigned i = 0; i < 5; i++) saved_gpr[i] = ctx->gpr[27 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    /* Step 1: camera and light of the menu scene. */
    guest_call(ctx, PSO3_Object_Check24Is1, g_u32(ctx, self + GMS_OBJECT));
    guest_call(ctx, PSO3_MenuScene_SetCameraAndLight);
    /* Step 2: no memory card: delete the three child objects and switch to sub-mode 0x0B. */
    if (guest_call(ctx, PSO3_MemCard_Probe, 0) == 0) {
        ctx->gpr[28] = 0;
        for (u32 i = 0; i < GMS_SLOT_COUNT; i++) {
            const u32 off = 4 * i + GMS_SLOT_OBJECTS;
            ctx->gpr[27] = i; ctx->gpr[31] = 4 * i; ctx->gpr[29] = off;
            const u32 obj = g_u32(ctx, self + off);
            if (obj != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                g_w32(ctx, self + off, 0);
            }
        }
        guest_call(ctx, PSO3_Scene_SetSubMode0B);
    } else {
        /* Step 3: the screen is open: confirm the selection while below the limit; at the limit release the display object; past it start the exit. */
        if ((s32)g_u32(ctx, self + GMS_TIMER) < (s32)g_u32(ctx, self + GMS_TIMER_LIMIT)) {
            if (guest_call(ctx, PSO3_Player_CheckOutOfRange) != 0) g_w32(ctx, self + GMS_TIMER, 0);
            guest_call(ctx, PSO3_TGameModeSelect_ConfirmSelection, self);
        }
        if (g_u32(ctx, self + GMS_TIMER_LIMIT) == g_u32(ctx, self + GMS_TIMER)) {
            guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, g_u32(ctx, self + GMS_OBJECT));
            guest_call(ctx, PSO3_Object_ReleaseSubAndFlag, g_u32(ctx, self + GMS_OBJECT));
            guest_call(ctx, PSO3_Bgm_BeginCrossfade, 0x1E);
        }
        if ((s32)g_u32(ctx, self + GMS_TIMER_LIMIT) < (s32)g_u32(ctx, self + GMS_TIMER)) {
            if (guest_call(ctx, PSO3_TGameModeSelect_StartExitTransition, self) != 0) {
                guest_call(ctx, PSO3_Scene_SetReturnScene, 1);
                guest_call(ctx, PSO3_Global_Set4e2f, 0);
                guest_call(ctx, PSO3_Scene_Request_8000EA98, 3);
            }
        }
        /* Step 4: debug timer: clear the time stamps once. */
        if ((s8)g_u8(ctx, GMS_TIME_INIT_A) == 0) {
            g_w32(ctx, GMS_TIME_PREV /* lis -0x7fb3; addi 0x5930 */ + 4, 0);
            g_w32(ctx, GMS_TIME_PREV, 0);
            g_w8(ctx, GMS_TIME_INIT_A, 1);
        }
        if ((s8)g_u8(ctx, GMS_TIME_INIT_B) == 0) {
            g_w32(ctx, GMS_TIME_DELTA /* lis -0x7fb3; addi 0x5938 */ + 4, 0);
            g_w32(ctx, GMS_TIME_DELTA, 0);
            g_w8(ctx, GMS_TIME_INIT_B, 1);
        }
        /* Step 5: while the timer is enabled and the step is 0 / 1: take OSGetTime, convert to seconds and print it; otherwise just advance the step. */
        const s32 timer = (s32)g_u32(ctx, GMS_TIMER_ENABLED);
        const s32 pos = (s32)g_u32(ctx, self + GMS_TIMER);
        if (timer >= 0 && pos <= 1) {
            if (pos == 0) {
                g_w32(ctx, self + GMS_TIMER, 1);
                guest_call(ctx, SDK_OSGetTime);
                const u32 hi = ctx->gpr[3], lo = ctx->gpr[4];
                g_w32(ctx, GMS_TIME_PREV + 4, lo);
                g_w32(ctx, GMS_TIME_PREV, hi);
            }
            const u32 clock = g_u32(ctx, GMS_BUS_CLOCK_ADDR) >> 2;        /* lis -0x8000; lwz 0xf8 */
            const u32 start_hi = g_u32(ctx, GMS_TIME_PREV), start_lo = g_u32(ctx, GMS_TIME_PREV + 4);
            guest_call(ctx, SDK___div2i, start_hi, start_lo, 0, clock);
            const u32 q_lo = ctx->gpr[4], q_hi = ctx->gpr[3];
            ctx->gpr[31] = q_lo; ctx->gpr[27] = q_hi;
            g_w32(ctx, GMS_TIME_DELTA + 4, q_lo);
            g_w32(ctx, GMS_TIME_DELTA, q_hi);
            guest_call(ctx, SDK_OSGetTime);
            const u32 now_hi = ctx->gpr[3], now_lo = ctx->gpr[4];
            g_w32(ctx, GMS_TIME_PREV + 4, now_lo);
            g_w32(ctx, GMS_TIME_PREV, now_hi);
            const u32 clock2 = g_u32(ctx, GMS_BUS_CLOCK_ADDR) >> 2;
            guest_call(ctx, SDK___div2i, now_hi, now_lo, 0, clock2);
            const u32 d_lo = ctx->gpr[4];
            ctx->gpr[28] = d_lo;
            guest_call(ctx, SDK___mod2i, ctx->gpr[3], ctx->gpr[4], 0, 0xE6);
            const u32 m_lo = ctx->gpr[4];
            ctx->gpr[29] = m_lo;
            const s32 secs = (s32)d_lo;
            const u32 rem = (u32)(secs - (secs / 0xF0) * 0xF0);
            guest_call(ctx, PSO3_Nj_Printf, 0x2000Cu, GMS_FMT_DEC, rem);
            guest_call(ctx, PSO3_Nj_Printf, 0x2000Du, GMS_FMT_DEC, g_u32(ctx, GMS_TIME_DELTA + 4));
            guest_call(ctx, SDK___mod2i, q_hi, q_lo, 0, 0xE6);
            if ((s32)m_lo < (s32)ctx->gpr[4]) g_w32(ctx, self + GMS_TIMER, g_u32(ctx, self + GMS_TIMER_LIMIT));
        } else {
            const u32 chk = guest_call(ctx, PSO3_Object_Check40Positive, g_u32(ctx, self + 0x1C));
            ctx->gpr[3] = g_u32(ctx, self + GMS_TIMER_LIMIT);
            const u32 cur = g_u32(ctx, self + GMS_TIMER);
            if (chk != 0 || !((s32)ctx->gpr[3] > (s32)cur)) {
                ctx->gpr[3] = g_u32(ctx, self + GMS_TIMER);
                g_w32(ctx, self + GMS_TIMER, ctx->gpr[3] + 1);
            }
        }
    }
    for (unsigned i = 0; i < 5; i++) ctx->gpr[27 + i] = saved_gpr[i];
    port_frame_leave(ctx, 0x20);
}

/* Polygon clip: buffer layout (a polygon buffer is 8 points of 12 bytes and a count word at +0x60). */
enum {
    POLY_COUNT_OFF = 0x60,
    POLY_POINT_SIZE = 12,
    POLY_PLANES = 4,
    POLY_STK_BUF_B = 0x8,        /* second polygon buffer */
    POLY_STK_BUF_A = 0x6C,       /* first polygon buffer (holds the input quad) */
    POLY_STK_A_COUNT = 0xCC      /* its point count */
};

/** 80250F5C PSO3_Obj_CopyPosition (106 instructions). Clips a 4-point polygon against four planes via two callbacks per plane (ping-pong buffers); copies the resulting points to the output array and returns their count (0 if none). For each plane the tables give an edge callback (obj, arg2, previous point, current point, output slot: produces the intersection when the edge crosses the plane) and an inside callback (obj, arg2, point: keeps the point when it is inside). */
void port_Obj_CopyPosition(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], arg2 = ctx->gpr[4], src = ctx->gpr[5], dst = ctx->gpr[6];
    u32 saved[15];
    for (unsigned i = 0; i < 15; i++) saved[i] = ctx->gpr[17 + i];
    const u32 sp = port_frame_enter(ctx, 0x110);
    const u32 clip_edge_table = 0x8047B90Cu; /* lis -0x7fb8; addi -0x46f4 */
    const u32 inside_table = 0x8047B8F8u; /* lis -0x7fb8; addi -0x4708 */
    u32 r17 = 0, r18, r22 = 0, r23, r27, r28, r29;
    /* Step 1: copy the four input points into buffer A and set its count to 4. */
    g_w32(ctx, sp + POLY_STK_A_COUNT, 0);
    g_w32(ctx, sp + 0x68, 0);
    do {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + POLY_STK_BUF_A + r17, src + r17);
        r22++;
        r17 += POLY_POINT_SIZE;
    } while ((s32)r22 < 4);
    g_w32(ctx, sp + POLY_STK_A_COUNT, 4);
    /* Step 2: for each of the four planes clip the current buffer into the other one: walk the edges (previous -> current point); the edge callback may add an intersection point, the inside callback keeps the current point. Then swap the buffers. */
    r29 = sp + POLY_STK_BUF_B;
    r28 = sp + POLY_STK_BUF_A;
    r23 = 0;
    r18 = 0;
    do {
        u32 clip_edge_fn, inside_fn, prev;
        r27 = r29;
        g_w32(ctx, r29 + POLY_COUNT_OFF, 0);
        r29 = r28;
        r28 = r27;
        r22 = 0;
        clip_edge_fn = g_u32(ctx, clip_edge_table + r18);
        inside_fn = g_u32(ctx, inside_table + r18);
        prev = r29 + (g_u32(ctx, r29 + POLY_COUNT_OFF) - 1) * POLY_POINT_SIZE;
        r17 = 0;
        while ((s32)r22 < (s32)g_u32(ctx, r29 + POLY_COUNT_OFF)) {
            const u32 cur = r29 + r17;
            const u32 slot = r27 + g_u32(ctx, r27 + POLY_COUNT_OFF) * POLY_POINT_SIZE;
            ctx->gpr[12] = clip_edge_fn; ctx->ctr = clip_edge_fn;
            if (guest_call(ctx, clip_edge_fn, obj, arg2, prev, cur, slot) != 0) g_w32(ctx, r27 + POLY_COUNT_OFF, g_u32(ctx, r27 + POLY_COUNT_OFF) + 1);
            ctx->gpr[12] = inside_fn; ctx->ctr = inside_fn;
            if (guest_call(ctx, inside_fn, obj, arg2, cur) != 0) {
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, r27 + g_u32(ctx, r27 + POLY_COUNT_OFF) * POLY_POINT_SIZE, cur);
                g_w32(ctx, r27 + POLY_COUNT_OFF, g_u32(ctx, r27 + POLY_COUNT_OFF) + 1);
            }
            prev = cur;
            r22++;
            r17 += POLY_POINT_SIZE;
        }
        r23++;
        r18 += 4;
    } while ((s32)r23 < POLY_PLANES);
    /* Step 3: nothing left: return 0; otherwise copy the clipped points to the output array (count in r3). */
    if (g_u32(ctx, r28 + POLY_COUNT_OFF) == 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 i = 0, off = 0;
        for (;;) {
            ctx->gpr[3] = g_u32(ctx, r28 + POLY_COUNT_OFF);
            if (!((s32)i < (s32)ctx->gpr[3])) break;
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, dst + off, r28 + off);
            i++;
            off += POLY_POINT_SIZE;
        }
    }
    for (unsigned i = 0; i < 15; i++) ctx->gpr[17 + i] = saved[i];
    port_frame_leave(ctx, 0x110);
}

/* TObjJukeBox: fields and states. */
enum {
    JUKEBOX_STATE = 0xAC,
    JUKEBOX_RANDOM_REQ = 0xB4,   /* id of the pending random-number request */
    JUKEBOX_SELECTED = 0xB8,     /* the chosen menu entry */
    JUKEBOX_FIELD_BC = 0xBC,
    JUKEBOX_MENU = 0xC0,         /* song menu window */
    JUKEBOX_HELP = 0xC4,         /* help window */
    JUKEBOX_MESETA = 0xC8,       /* meseta window */
    JUKEBOX_STATE_IDLE = 1,      /* waiting for a player to activate it */
    JUKEBOX_STATE_OPEN = 2,
    JUKEBOX_STATE_MENU = 3,
    JUKEBOX_STATE_CLOSE = 4,
    JUKEBOX_STATE_ROLL = 5       /* waiting for the random roll */
};

/** 8030E1B4 PSO3_TObjJukeBox_Update (118 instructions). State machine (state at +0xAC): 0 start, 1 wait for activation, lock the player, 2 open the song menu / help / meseta windows, 3 run the menu (cancel closes, a choice starts a random roll of 0..100), 4 close the windows and release the player, 5 wait for the roll; then every frame poll the ADX status (seasonal BGM) and shift the UI vertices. */
void port_TObjJukeBox_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* Dispatch on the state (hand-written decision tree of the original jump table). */
    const s32 state = (s32)g_u32(ctx, self + JUKEBOX_STATE);
    if (state == 3) goto S3;
    if (state > 3) {
        if (state == 5) goto S5;
        if (state >= 5) goto tail;
        goto S4;
    }
    if (state == 1) goto S1;
    if (state > 1) goto S2;
    if (state >= 0) goto S0;
    goto tail;
    /* State 0: start, go idle. */
S0:
    g_w32(ctx, self + JUKEBOX_STATE, JUKEBOX_STATE_IDLE);
    goto tail;
    /* State 1: wait until a player activates the jukebox, lock that player. */
S1:
    if (guest_call(ctx, PSO3_TObjJukeBox_CheckActivate, ctx->gpr[3]) == 0) goto tail;
    guest_call(ctx, PSO3_TObjJukeBox_LockPlayer, self);
    g_w32(ctx, self + JUKEBOX_STATE, JUKEBOX_STATE_OPEN);
    goto tail;
    /* State 2: create the song menu, help window and meseta window, then show the menu. */
S2:
    if (g_u32(ctx, self + JUKEBOX_MENU) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TObjJukeBox_CreateSongMenu, ctx->gpr[3]);
        g_w32(ctx, self + JUKEBOX_MENU, ctx->gpr[3]);
    }
    if (g_u32(ctx, self + JUKEBOX_HELP) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TObjJukeBox_CreateHelpWindow, self);
        g_w32(ctx, self + JUKEBOX_HELP, ctx->gpr[3]);
    }
    if (g_u32(ctx, self + JUKEBOX_MESETA) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TWindowMeseta_Create, g_u32(ctx, G_GAME_HUD_SEAT));
        g_w32(ctx, self + JUKEBOX_MESETA, ctx->gpr[3]);
    }
    g_w32(ctx, self + JUKEBOX_STATE, JUKEBOX_STATE_MENU);
    /* State 3: menu closed (flag 4) -> close; entry chosen (flag 2) -> remember it and request a random number 0..100. */
S3:
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + JUKEBOX_MENU)) != 0) {
        g_w32(ctx, self + JUKEBOX_STATE, JUKEBOX_STATE_CLOSE);
        goto end;
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, self + JUKEBOX_MENU)) == 0) goto tail;
    ctx->gpr[3] = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + JUKEBOX_MENU));
    g_w32(ctx, self + JUKEBOX_SELECTED, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, PSO3_NetRandSeq_Request, 0, 0x64);
    g_w32(ctx, self + JUKEBOX_RANDOM_REQ, ctx->gpr[3]);
    ctx->gpr[3] = 0;
    g_w32(ctx, self + JUKEBOX_FIELD_BC, 0);
    g_w32(ctx, self + JUKEBOX_STATE, JUKEBOX_STATE_ROLL);
    goto end;
    /* State 4: close the three windows, release the player, back to idle. */
S4:
    ctx->gpr[3] = g_u32(ctx, self + JUKEBOX_MESETA);
    if (ctx->gpr[3] != 0) { guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]); g_w32(ctx, self + JUKEBOX_MESETA, 0); }
    ctx->gpr[3] = g_u32(ctx, self + JUKEBOX_HELP);
    if (ctx->gpr[3] != 0) { guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]); g_w32(ctx, self + JUKEBOX_HELP, 0); }
    ctx->gpr[3] = g_u32(ctx, self + JUKEBOX_MENU);
    if (ctx->gpr[3] != 0) { guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]); g_w32(ctx, self + JUKEBOX_MENU, 0); }
    guest_call(ctx, PSO3_TObjJukeBox_ReleasePlayer, self);
    g_w32(ctx, self + JUKEBOX_STATE, JUKEBOX_STATE_IDLE);
    goto tail;
    /* State 5: wait for the random roll, then close. */
S5:
    if (guest_call(ctx, PSO3_TObjJukeBox_WaitForRandomRoll, ctx->gpr[3]) != 0) g_w32(ctx, self + JUKEBOX_STATE, JUKEBOX_STATE_CLOSE);
    /* Every frame: poll the ADX stream state (1 = play the seasonal lobby BGM) and shift the UI vertices of the chained display object. */
tail:
    ctx->gpr[3] = guest_call(ctx, PSO3_Adx_GetStat_Thunk, ctx->gpr[3]);
    if ((s32)ctx->gpr[3] == 1) guest_call(ctx, PSO3_Lobby_PlaySeasonalBgm, ctx->gpr[3]);
    {
        u32 r3 = g_u32(ctx, self + 0x34);
        r3 = g_u32(ctx, r3 + 0x2C);
        r3 = g_u32(ctx, r3 + 0x30);
        r3 = g_u32(ctx, r3 + 4);
        guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, r3, 0, 1, 6, 1);
    }
end:
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
