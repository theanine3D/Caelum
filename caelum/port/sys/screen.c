/* p2a.c - draft ports: boot / title / agreement (license) screen cluster.
 *
 * GameInit and the init helpers it calls (audio, disc error), the agreement screen (TAdAgreementBaseGC) and a
 * few small float setup leaves.  See port.h for the rules of a port.
 */

#include "port.h"

#include "layout.h"

/* ---- helpers (file-local) ---- */

/* stfs: store a single float at a guest address */
static void p2a_wf32(CPUState* ctx, u32 a, f32 v) {
    union { f32 f; u32 u; } x;
    x.f = v;
    g_w32(ctx, a, x.u);
}

/* the double formed by two guest words (the 0x43300000 int-to-float trick: high word 0x43300000, low word the integer) */
static f64 p2a_f64_from_words(u32 hi, u32 lo) {
    union { f64 d; u64 u; } x;
    x.u = ((u64)hi << 32) | lo;
    return x.d;
}

/* lfd: read a double at a guest address */
static f64 p2a_rd_f64(CPUState* ctx, u32 a) {
    return p2a_f64_from_words(g_u32(ctx, a), g_u32(ctx, a + 4));
}

/* fmadds a * m + b with one rounding, as the recompiled code does */
static f32 p2a_fmadds(CPUState* ctx, f32 a, f32 m, f32 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, (f64)a, (f64)m, (f64)b, true, false, false, &r)) r = (f64)(f32)((f64)a * (f64)m + (f64)b);
    return (f32)r;
}

static void p2a_set_fpr(CPUState* ctx, int n, f32 v) {
    ctx->fpr[n] = (f64)v;
    ctx->ps1[n] = (f64)v;
}

/* ---------------------------------------------------------------------------------------------------------- */

/* PSO3_Global5e60_Get (original: 0x80017BAC, 2 ins): returns the global word at SMALL_DATA(-0x5E60). */
void port_Global5e60_Get(CPUState* ctx) {
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(-0x5E60));
}

/* stack slots of the int-to-float bias words (high word 0x43300000, low word the integer); used by SetGlobalRatio and the agreement functions */
enum { STK_BIAS_HI = 0x8, STK_BIAS_LO = 0xC };

/* PSO3_Object_SetGlobalRatio(n) (original: 0x8024FA48, 14 ins): stores the integer n in SMALL_DATA(-0x6CA8) and the
 * float ratio  const(r2-0x3FEC) / (float)n  in SMALL_DATA(-0x6CAC).  (n as signed, via the 0x43300000 int-to-float
 * trick; the two bias words are left in the stack frame at +8/+0xC as the original does.)  No result. */
void port_Object_SetGlobalRatio(CPUState* ctx) {
    enum { FRAME = 0x10 };
    const u32 n = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    g_w32(ctx, sp + STK_BIAS_LO, n);
    g_w32(ctx, sp + STK_BIAS_HI, 0x43300000u);
    const f32 numerator = g_f32(ctx, G_F32_ONE_3354);
    const f64 bias = p2a_rd_f64(ctx, 0x80420000u - 0x5478u);
    const f32 divisor = (f32)(p2a_f64_from_words(0x43300000u, n) - bias);
    g_w32(ctx, G_GAME_AE_FRAME_DIVISOR, n);
    p2a_wf32(ctx, G_GAME_AE_FRAME_STEP, (f32)(numerator / divisor));
    port_frame_leave(ctx, FRAME);
}

/* Unnamed leaf (original: 0x8027E04C, 17 ins) - PSO3_Screen_FitOffsetsPair: two screen-fit floats,
 *   [0x8047EA90] = (K(r2-0x3C68) - [0x8041D3B0]) * S(r2-0x3C70)
 *   [0x8047EA98] = (K            - [0x8041D3B8]) * S */
void port_Screen_FitOffsetsPair(CPUState* ctx) {
    const f32 k = g_f32(ctx, G_F32_640_0_36D8);
    const f32 s = g_f32(ctx, G_F32_HALF_36D0);
    const f32 a = g_f32(ctx, G_F32_YESNO_POPUP_WIDTH_NARROW);
    const f32 b = g_f32(ctx, G_F32_YESNO_POPUP_WIDTH_WIDE);
    p2a_wf32(ctx, G_SCREEN_FIT_OFFSET_A, (f32)((f32)(k - a) * s));
    p2a_wf32(ctx, G_SCREEN_FIT_OFFSET_B, (f32)((f32)(k - b) * s));
}

/* Unnamed leaf (original: 0x8029E6A4, 23 ins) - PSO3_Screen_FitOffsetsTriple: three screen-fit floats from the
 * pairs at 0x8041EBB8 (x0,y0) and 0x8041EBC0 (x1); constants P=r2-0x3A58, Q=r2-0x3A50, S=r2-0x3A54:
 *   [0x8047FA08] = (P - x0) * S     [0x8047FA0C] = (Q - y0) * S     [0x8047FA10] = (P - x1) * S */
void port_Screen_FitOffsetsTriple(CPUState* ctx) {
    const f32 p = g_f32(ctx, G_F32_640_0_38E8);
    const f32 q = g_f32(ctx, G_F32_480_0_38F0);
    const f32 s = g_f32(ctx, G_F32_HALF_38EC);
    const f32 x0 = g_f32(ctx, G_BPREP_NOTICE_OFFSET_X);
    const f32 y0 = g_f32(ctx, G_BPREP_NOTICE_OFFSET_Y);
    const f32 x1 = g_f32(ctx, G_BPREP_NOTICE_RECT_B);
    p2a_wf32(ctx, G_CCBATTLE_MAPINTRO_WINDOW_RECT, (f32)((f32)(p - x0) * s));
    p2a_wf32(ctx, G_SCREEN_FIT_OFFSET_TRIPLE_Y, (f32)((f32)(q - y0) * s));
    p2a_wf32(ctx, G_BPREP_NOTICE_RECT_A, (f32)((f32)(p - x1) * s));
}

/* Unnamed leaf (original: 0x802F8FD0, 18 ins) - PSO3_Screen_CopyRectCorners: copies the float pairs at
 * 0x8042C540 and 0x8042C548 into the record at 0x804864F8 / 0x80486500, adding the constant (r2-0x2FD0) to the
 * second float of each pair:
 *   [0x804864F8] = [0x8042C540]   [0x804864FC] = K + [0x8042C544]   [0x80486504] = K + [0x8042C54C] */
void port_Screen_CopyRectCorners(CPUState* ctx) {
    const f32 k = g_f32(ctx, G_F32_41_0_4370);
    const f32 y0 = g_f32(ctx, G_SORT_MENU_RECT_Y0_SRC);
    const f32 y1 = g_f32(ctx, G_SORT_MENU_RECT_Y1_SRC);
    const f32 x0 = g_f32(ctx, G_SCROLL_MENU_RECT0);
    p2a_wf32(ctx, G_SORT_MENU_RECT0, x0);
    p2a_wf32(ctx, G_SCREEN_COPY_RECT_Y0, (f32)(k + y0));
    p2a_wf32(ctx, G_SCREEN_COPY_RECT_Y1, (f32)(k + y1));
}

/* Unnamed leaf (original: 0x802AB0C0, 33 ins) - PSO3_Screen_FitOffsetsRects: six screen-fit floats at
 * 0x80480060.. from the floats at 0x8041F420, 0x8041F438..0x8041F444; constants A=r2-0x3964, S=r2-0x3960,
 * B=r2-0x3958, C=r2-0x395C:
 *   [..60] = (A - [..F420]) * S      [..68] = (A - [..F438]) * S      [..6C] = (B - [..F43C]) * S + C
 *   [..70] = (A - [..F440]) * S      [..74] = (B - [..F444]) * S + C   ([..64] is not written) */
void port_Screen_FitOffsetsRects(CPUState* ctx) {
    const f32 a = g_f32(ctx, G_F32_640_0_39DC);
    const f32 s = g_f32(ctx, G_F32_HALF_39E0);
    const f32 b = g_f32(ctx, G_F32_480_0_39E8);
    const f32 c = g_f32(ctx, G_F32_50_0_39E4);
    const f32 v0 = g_f32(ctx, G_F32_250_0_ADDR);
    const f32 v1 = g_f32(ctx, G_WINDOW_TEXT_A);
    const f32 v2 = g_f32(ctx, G_SCREEN_FIT_RECT_A_PARAMS);
    const f32 v3 = g_f32(ctx, G_WINDOW_TEXT_B);
    const f32 v4 = g_f32(ctx, G_SCREEN_FIT_RECT_B_PARAMS);
    const f32 o0 = (f32)((f32)(a - v0) * s);
    const f32 o1 = (f32)((f32)(a - v1) * s);
    const f32 o3 = (f32)((f32)(a - v3) * s);
    const f32 o2 = p2a_fmadds(ctx, (f32)(b - v2), s, c);
    const f32 o4 = p2a_fmadds(ctx, (f32)(b - v4), s, c);
    p2a_wf32(ctx, G_YESNO_POPUP_DATA, o0);
    p2a_wf32(ctx, G_WINDOW_OBJ_SINGLE_A, o1);
    p2a_wf32(ctx, G_SCREEN_FIT_OFFSET_RECT_C, o2);
    p2a_wf32(ctx, G_WINDOW_OBJ_SINGLE_B, o3);
    p2a_wf32(ctx, G_SCREEN_FIT_OFFSET_RECT_D, o4);
}

/* ---------------------------------------------------------------------------------------------------------- */

/* PSO3_DiscError_Init (original: 0x8002D3D0, 84 ins): resets the disc-error state words (SMALL_DATA -0x5D08 = 0,
 * -0x5D04 half = -1, -0x5D00 = 0, -0x5CFC = 0), moves the byte at 0x8000AA30 into the half at SMALL_DATA(-0x5D02) and
 * clears the byte, runs ntUtl_Init and 0x803E0EEC(0), then picks the pair of ntUtl option words for the current
 * region/language (SMALL_DATA -0x5A04: 0..4, anything else uses the entry-1 pair) from a 10-word table at 0x803E76BC
 * (copied to the stack) and registers them with 0x803E0AA4(1, first) and 0x803E0AA4(2, second).  No result.
 * Host side effect: none of its own (ntUtl option setup in the callees). */
void port_DiscError_Init(CPUState* ctx) {
    enum { FRAME = 0x30, TABLE_WORDS = 10 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    g_w32(ctx, G_DISCERR_STATE_A, 0);
    g_w16(ctx, G_DISCERR_STATE_B, 0xFFFFu);
    g_w32(ctx, G_DISCERR_STATE_C, 0);
    g_w32(ctx, G_DISCERR_STATE_D, 0);
    const u32 saved = g_u8(ctx, 0x8000AA30u);
    g_w16(ctx, G_DISCERR_SAVED_BYTE, saved);
    g_w8(ctx, 0x8000AA30u, 0);
    guest_call(ctx, SDK_ntUtl_Init);
    guest_call(ctx, 0x803E0EECu, 0);
    for (u32 i = 0; i < TABLE_WORDS; i++)               /* the option table lives on the stack at sp+8.. */
        g_w32(ctx, sp + 8 + 4 * i, g_u32(ctx, G_PTR_STR_PLEASE_INSERT_THE_PSO_EPISODE_3_G + 4 * i));
    u32 pair;                                           /* index of the first word of the chosen pair */
    switch ((s32)g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)) {
        case 0:  pair = 0; break;
        case 2:  pair = 4; break;
        case 3:  pair = 6; break;
        case 4:  pair = 8; break;
        default: pair = 2; break;                       /* 1 and every other value */
    }
    guest_call(ctx, 0x803E0AA4u, 1, g_u32(ctx, sp + 8 + 4 * pair));
    guest_call(ctx, 0x803E0AA4u, 2, g_u32(ctx, sp + 8 + 4 * (pair + 1)));
    port_frame_leave(ctx, FRAME);
}

/* ---------------------------------------------------------------------------------------------------------- */

/* PSO3_Audio_Init (original: 0x801315B0, 139 ins): boot audio setup.
 * Allocates two 0x311E4-byte ADX stream buffers (0x804A8FE0/0x804A8FE4) and two more (SMALL_DATA -0x50E0: 0xC924,
 * SMALL_DATA -0x50DC: 0xA000), inits the ADX manager, ARAM (ARInit/ARQInit), AI, the VI retrace callbacks and the
 * sound library (sndSetHooks/sndInit), then creates the ADX talkers: two stereo (type 2) handles into the array
 * at 0x80458CB8 (each set to 2 / server frequency 0x19, "Nop" debug print when creation failed) and one mono
 * (type 1) at 0x80458CC0.  Finally initialises the audio state words at SMALL_DATA -0x50C0.. and the flag bytes at
 * 0x804A9080 / 0x804A90A0.  No result.
 * Host side effects: allocates, starts the audio hardware (AR/AI/ADX/snd) and installs VI retrace callbacks. */
void port_Audio_Init(CPUState* ctx) {
    enum { FRAME = 0x30, STEREO_BUF = 0x311E4, MONO_BUF = 0xC924, ARAM_WORK = 0xA000 };
    static const u32 STREAM_BUFS = G_STREAM_BUFS;    /* two stereo buffer pointers */
    static const u32 TALKERS = G_ADX_TABLE;        /* ADXT handles: [0],[1] stereo, [2] mono */
    const u32 sp = port_frame_enter(ctx, FRAME);

    g_w32(ctx, STREAM_BUFS, guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, STEREO_BUF));
    g_w32(ctx, STREAM_BUFS + 4, guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, STEREO_BUF));
    g_w32(ctx, G_ADX_MONO_BUF, guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, MONO_BUF));
    const u32 work = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, ARAM_WORK);
    g_w32(ctx, G_ADX_WORK_BUF, work);
    guest_call(ctx, 0x80379F18u, work, ARAM_WORK, 5);
    guest_call(ctx, SDK_ADXM_Init, 0);
    guest_call(ctx, 0x803731E0u);
    guest_call(ctx, 0x80379844u, 0);

    /* the sndSetHooks record (2 words) is copied from 0x803F10A8 to the stack */
    g_w32(ctx, sp + 8, g_u32(ctx, G_PTR_SYS_HEAP_ALLOC_THUNK));
    g_w32(ctx, sp + 0xC, g_u32(ctx, G_PTR_SYS_HEAP_FREE_THUNK_A));
    guest_call(ctx, SDK_ARInit, G_AUDIO_ARAM_STACK_INDEX, 6);
    guest_call(ctx, SDK_ARQInit);
    guest_call(ctx, SDK_AIInit, 0);
    guest_call(ctx, SDK_VISetPostRetraceCallback, PSO3_Audio_ProcessA_Thunk);
    guest_call(ctx, SDK_VISetPreRetraceCallback, PSO3_Stub_Nop_BN);
    guest_call(ctx, 0x803770FCu, PSO3_Stub_Nop_BM, 0);
    guest_call(ctx, 0x80327F0Cu, 0x800000u);
    guest_call(ctx, SDK_sndSetHooks, sp + 8);
    guest_call(ctx, SDK_sndInit, 0x30, 0x30, 0x30, 4, 1, 0x800000u);
    guest_call(ctx, 0x803770FCu, PSO3_Stub_Nop_BM, 0);

    for (u32 i = 0; i < 2; i++) {                        /* the two stereo talkers */
        const u32 handle = guest_call(ctx, SDK_ADXT_Create, 2, g_u32(ctx, STREAM_BUFS + 4 * i), STEREO_BUF);
        g_w32(ctx, TALKERS + 4 * i, handle);
        const u32 h = g_u32(ctx, TALKERS + 4 * i);
        if (h == 0) {
            guest_call(ctx, PSO3_Nop, G_STR_CAN_T_CREATE_ADXT_BGM_PCT_D, i);    /* PSO3_Nop(fmt, i) - debug print stub */
        } else {
            guest_call(ctx, 0x80377324u, h, 2);
            guest_call(ctx, SDK_ADXT_SetSvrFreq, g_u32(ctx, TALKERS + 4 * i), 0x19);
        }
    }
    const u32 mono = guest_call(ctx, SDK_ADXT_Create, 1, g_u32(ctx, G_ADX_MONO_BUF), MONO_BUF);   /* the mono talker */
    g_w32(ctx, TALKERS + 8, mono);
    if (g_u32(ctx, TALKERS + 8) == 0)
        guest_call(ctx, PSO3_Nop, G_STR_CAN_T_CREATE_ADXT_SE_PCT_D, 0);        /* PSO3_Nop(fmt, 0) */

    g_w32(ctx, G_ADX_STEREO_BUFS_SIZE, 0x623C8u);
    g_w32(ctx, G_ADX_MONO_BUF_SIZE, MONO_BUF);
    g_w32(ctx, G_BGM_XFADE_PENDING, 0);
    g_w32(ctx, G_BGM_TRACK_ACTIVE, 0);
    g_w32(ctx, SMALL_DATA(-0x50CC), 0);
    g_w32(ctx, G_BGM_FADE_FRAMES, 0);
    g_w8(ctx, G_BGM_NAME_TABLE + 0x20, 0);
    g_w8(ctx, G_BGM_NAME_TABLE, 0);
    g_w32(ctx, G_JINGLE_PLAYING_8057CE98, 0);
    port_frame_leave(ctx, FRAME);
}

/* ---------------------------------------------------------------------------------------------------------- */

/* the agreement base window object (TAdAgreementBaseGC) */
enum {
    AG_VTABLE = 0x18,       /* vtable pointer */
    AG_STATE = 0x1C,        /* current state 0..5 */
    AG_PREV_STATE = 0x20,   /* state at the start of this update */
    AG_NEXT_STATE = 0x24,   /* state to enter when the wait in state 2 ends */
    AG_TIMER = 0x28,        /* frames spent in state 2 */
    AG_WINDOW = 0x2C,       /* the open dialog window (or 0) */
    AG_LEVELSEL = 0x30      /* the level-select helper object (or 0) */
};

/* constants of the agreement screen (r2 pool): f32 4.5 = frames to wait in state 2 before moving on */
#define AG_WAIT_FRAMES CONST_POOL(-0x4F78)
/* DrawTitleLines: f32 320.0 = screen centre x, f32 20.0 = line spacing, f32 394.0 = y of the first line, f32 0.8 = text scale */
#define AG_TITLE_CENTER_X CONST_POOL(-0x4F88)
#define AG_TITLE_LINE_SPACING CONST_POOL(-0x4F80)
#define AG_TITLE_Y CONST_POOL(-0x4F84)
#define AG_TITLE_SCALE CONST_POOL(-0x4F7C)
/* DrawTitleLines stack slots: per-line (x, y) floats, and the bias word pairs of (w >> 1) and the line index */
enum { STK_LINE_POS = 0x8, STK_HALF_LO = 0x1C, STK_HALF_HI = 0x18, STK_IDX_LO = 0x24, STK_IDX_HI = 0x20 };

/* vtable slots called by the state machine */
enum { AGV_OPEN = 0x28, AGV_STATE2 = 0x18, AGV_STATE3 = 0x1C, AGV_STATE4 = 0x20, AGV_STATE5 = 0x24 };

/* call virtual method `slot` of `obj` (the vtable is at +0x18), passing obj as the only argument */
static u32 p2a_vcall(CPUState* ctx, u32 obj, u32 slot) {
    const u32 vt = g_u32(ctx, obj + AG_VTABLE);
    return guest_call(ctx, g_u32(ctx, vt + slot), obj);
}

/* PSO3_TAdAgreementBaseGC_UpdateDialog(this) (original: 0x801B5730, 140 ins): per-frame state machine of the
 * agreement screen.  Remembers the state in +0x20, then
 *   0: opens the dialog (virtual +0x28 -> +0x2C) if there is a level-select object (+0x30); state := 1
 *   1: with a level-select object: Get_AC==1 ? (Get_A4: 1 -> state 2, next 4; 0 -> state 2, next 3)
 *                                           : (confirm pressed on pad 2 -> state 2, next 5);
 *      without one: pad 0xE pressed -> state 2, next 3
 *   2: closes the window (+0x2C), runs virtual +0x18, counts +0x28; once it exceeds the limit (r2-0x4F78) the
 *      state becomes +0x24
 *   3,4,5: virtual +0x1C, +0x20, +0x24
 * and clears the timer when the state changed.  No result.
 * Host side effects: window open/close and pad reads in the callees. */
void port_TAdAgreementBaseGC_UpdateDialog(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* remember the state at the start of this update (to detect a change at the end) */
    g_w32(ctx, self + AG_PREV_STATE, g_u32(ctx, self + AG_STATE));
    switch ((s32)g_u32(ctx, self + AG_STATE)) {
    case 0:
        /* state 0: open the dialog window if there is a level-select helper, then wait for input */
        if (g_u32(ctx, self + AG_LEVELSEL) != 0)
            g_w32(ctx, self + AG_WINDOW, p2a_vcall(ctx, self, AGV_OPEN));
        g_w32(ctx, self + AG_STATE, 1);
        break;
    case 1: {
        /* state 1: wait for a choice (level-select result or a confirm button), then go to the closing state 2 */
        const u32 sel = g_u32(ctx, self + AG_LEVELSEL);
        if (sel != 0) {
            if ((s32)guest_call(ctx, PSO3_TLevelSelect_Get_AC, sel) == 1) {                       /* TLevelSelect_Get_AC */
                const s32 a4 = (s32)guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + AG_LEVELSEL));   /* Get_A4 */
                if (a4 == 1) {
                    g_w32(ctx, self + AG_STATE, 2);
                    g_w32(ctx, self + AG_NEXT_STATE, 4);
                } else if (a4 == 0) {
                    g_w32(ctx, self + AG_STATE, 2);
                    g_w32(ctx, self + AG_NEXT_STATE, 3);
                }
            } else {
                if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN, 2) != 0 ||            /* Pad_IsPressed */
                    guest_call(ctx, PSO3_Pad_IsPressedWithStick, G_PAD_RECORD_COPY, 2) != 0) {            /* Pad_IsPressedWithStick */
                    g_w32(ctx, self + AG_STATE, 2);
                    g_w32(ctx, self + AG_NEXT_STATE, 5);
                }
            }
        } else if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN, 0xE) != 0) {
            g_w32(ctx, self + AG_STATE, 2);
            g_w32(ctx, self + AG_NEXT_STATE, 3);
        }
        break;
    }
    case 2: {
        /* state 2: close the window, run virtual slot 0x18, count frames; after the wait enter AG_NEXT_STATE */
        const u32 win = g_u32(ctx, self + AG_WINDOW);
        if (win != 0) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + AG_WINDOW, 0);
        }
        p2a_vcall(ctx, self, AGV_STATE2);
        const u32 timer = g_u32(ctx, self + AG_TIMER) + 1;
        g_w32(ctx, sp + STK_BIAS_HI, 0x43300000u);                                 /* int-to-float bias words */
        g_w32(ctx, sp + STK_BIAS_LO, timer ^ 0x80000000u);
        const f64 bias = p2a_rd_f64(ctx, 0x80410000u + 0x3220u);
        const f32 limit = g_f32(ctx, AG_WAIT_FRAMES);
        const f32 frames = (f32)(p2a_f64_from_words(0x43300000u, timer ^ 0x80000000u) - bias);
        g_w32(ctx, self + AG_TIMER, timer);
        if (frames > limit)
            g_w32(ctx, self + AG_STATE, g_u32(ctx, self + AG_NEXT_STATE));
        break;
    }
    case 3: p2a_vcall(ctx, self, AGV_STATE3); break;
    case 4: p2a_vcall(ctx, self, AGV_STATE4); break;
    case 5: p2a_vcall(ctx, self, AGV_STATE5); break;
    default: break;
    }
    /* a state change restarts the frame timer */
    if (g_u32(ctx, self + AG_PREV_STATE) != g_u32(ctx, self + AG_STATE))
        g_w32(ctx, self + AG_TIMER, 0);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TAdAgreementBaseGC_DrawTitleLines (original: 0x801B54C8, 66 ins): draws the two title lines of the
 * agreement screen.  Runs PSO3_TWindow_DispatchByFlag80000, then for line i = 0,1 takes text string (0x13, i+2),
 * measures its width w, and draws the string at x = Xc - (float)(w >> 1), y = Y0*(float)i + Y1 with the
 * default colour (-1) and the depth/size float r2-0x4F7C (Xc = r2-0x4F88, Y0 = r2-0x4F80, Y1 = r2-0x4F84).
 * Fetches the string twice (once to measure, once to draw).  No result.
 * Host side effects: DRAWS (font string draws, window dispatch). */
void port_TAdAgreementBaseGC_DrawTitleLines(CPUState* ctx) {
    enum { FRAME = 0x80 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, PSO3_TWindow_DispatchByFlag80000);
    const f32 xc = g_f32(ctx, AG_TITLE_CENTER_X);
    const f32 y0 = g_f32(ctx, AG_TITLE_LINE_SPACING);
    const f64 bias = p2a_rd_f64(ctx, 0x80410000u + 0x3218u);
    const f32 y1 = g_f32(ctx, AG_TITLE_Y);
    for (u32 i = 0; i < 2; i++) {
        const u32 slot = sp + STK_LINE_POS + 8 * i;                           /* (x, y) floats of this line */
        const u32 str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x13, i + 2);
        const u32 half = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, str) >> 1;
        g_w32(ctx, sp + STK_HALF_LO, half);
        g_w32(ctx, sp + STK_HALF_HI, 0x43300000u);
        g_w32(ctx, sp + STK_IDX_LO, i);
        g_w32(ctx, sp + STK_IDX_HI, 0x43300000u);
        const f32 halfw = (f32)(p2a_f64_from_words(0x43300000u, half) - bias);
        const f32 idx = (f32)(p2a_f64_from_words(0x43300000u, i) - bias);
        p2a_wf32(ctx, slot, (f32)(xc - halfw));
        p2a_wf32(ctx, slot + 4, p2a_fmadds(ctx, y0, idx, y1));
        const u32 str2 = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x13, i + 2);
        p2a_set_fpr(ctx, 1, g_f32(ctx, slot));
        p2a_set_fpr(ctx, 2, g_f32(ctx, slot + 4));
        p2a_set_fpr(ctx, 3, g_f32(ctx, AG_TITLE_SCALE));
        guest_call(ctx, PSO3_Font_DrawString_Thunk, str2, 0xFFFFFFFFu);           /* PSO3_Font_DrawString_Thunk(str, -1) */
    }
    port_frame_leave(ctx, FRAME);
}

/* ---------------------------------------------------------------------------------------------------------- */

/* PSO3_TAdVIConfigGC_RestoreIfHeld (original: 0x801ABB1C, 21 ins): if 0x8031D0DC() != 1 and pad 2 is NOT held
 * (Pad_IsHeld(0x804A2AE8, 2) == 0), restores the video mode (PSO3_TAdVIConfigGC_RestoreVideoMode) and returns 0;
 * otherwise returns 1.  Host side effect: may change the video mode (VI) in the callee. */
void port_TAdVIConfigGC_RestoreIfHeld(CPUState* ctx) {
    enum { FRAME = 0x10 };
    port_frame_enter(ctx, FRAME);
    u32 result = 1;
    if (guest_call(ctx, 0x8031D0DCu) != 1 &&
        guest_call(ctx, PSO3_Pad_IsHeld, G_PAD_MAIN, 2) == 0) {
        guest_call(ctx, PSO3_TAdVIConfigGC_RestoreVideoMode);
        result = 0;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TAdTrialAgreementGC_DrawTitle (original: 0x801B9ACC, 14 ins): creates the title window callback:
 * PSO3_TWindowCallBack_Create(0x804134A4, 0x804134AC, 0x801B54C8) - the last argument is DrawTitleLines.
 * Result is the callee's r3.  Host side effect: creates a window callback (drawing is deferred to the callbacks). */
void port_TAdTrialAgreementGC_DrawTitle(CPUState* ctx) {
    enum { FRAME = 0x10 };
    port_frame_enter(ctx, FRAME);
    ctx->gpr[3] = guest_call(ctx, PSO3_TWindowCallBack_Create, G_AGREEMENT_TITLE_WINDOW_POS, G_AGREEMENT_TITLE_WINDOW_SIZE, PSO3_TAdAgreementBaseGC_DrawTitleLines);
    port_frame_leave(ctx, FRAME);
}

/* ---------------------------------------------------------------------------------------------------------- */

/* PSO3_GameInit (original: 0x8000EB98, 162 ins): the boot-time game initialisation, called once from main.
 * In order: 0x80326B08(5), OSInit, DVDInit, VIInit, PADInit, 0x8038BA3C; reads the arena bounds (OSGetArenaLo/Hi);
 * builds a 0x28-byte heap-setup record on the stack (0x80434400, 2, aligned arena start, ...) for 0x8038BB38 /
 * OSInitAlloc / 0x8038CF60 / 0x8038B50C, then sets the arena hi (0x80318CA8).  Allocates the main system
 * buffers (SMALL_DATA -0x5EE0 0x4560, -0x5EDC 0x73A0, -0x5ED0 0x80000, -0x5888 0x6000, -0x5890 0x14A0, -0x5ED8 0x600,
 * -0x5ED4 0x1000), initialises Ninja (Control3D, UnitMatrix, InitPeripherals, print colour/size), then every
 * subsystem init: pad, keyboard, root tasks, GX render state, audio, stream buffer, font, card/load screens, save
 * system, sound volumes, time bases, PSO3 data loads, disc error, net settings, banner, area, Gba, level table,
 * and finally PSO3_Object_SetGlobalRatio(0x19).  No result.
 * Host side effects: everything - OS/DVD/VI/PAD/GX/audio init, file loads, memory-card mount (no rewind). */
/* host.c: while > 0, nested guest calls run without the 200,000,000-dispatch hang guard (2026-11-22). The original
 * GameInit runs unnested and so without any limit; nested here, a boot wait (Ime_LoadDictionary) outlasted the guard
 * with frame pacing on and Caelum exited on every normal launch. The body below runs with the guard off. */
extern int host_guest_unbounded;
static void gameinit_body_p2a(CPUState* ctx);
void port_GameInit(CPUState* ctx) {
    host_guest_unbounded++;
    gameinit_body_p2a(ctx);
    host_guest_unbounded--;
}
static void gameinit_body_p2a(CPUState* ctx) {
    enum { FRAME = 0x30 };
    /* heap-setup record slots (words at sp+8..) */
    enum { HR_TABLE = 0x8, HR_COUNT = 0xC, HR_BASE0 = 0x10, HR_BASE1 = 0x14, HR_BASE2 = 0x18, HR_SIZE = 0x1C, HR_HEAP_END = 0x20, HR_HEAP_SIZE = 0x24 };
    const u32 sp = port_frame_enter(ctx, FRAME);

    guest_call(ctx, 0x80326B08u, 5);
    guest_call(ctx, SDK_OSInit);
    guest_call(ctx, SDK_DVDInit);
    guest_call(ctx, SDK_VIInit);
    guest_call(ctx, SDK_PADInit);
    guest_call(ctx, 0x8038BA3Cu);
    const u32 arena_lo = guest_call(ctx, SDK_OSGetArenaLo);
    const u32 arena_hi = guest_call(ctx, SDK_OSGetArenaHi);

    /* the heap-setup record on the stack (8 words at sp+8) */
    const u32 table = 0x80434400u;
    g_w32(ctx, sp + HR_TABLE, table);
    g_w32(ctx, sp + HR_COUNT, 2);
    const u32 table_size = guest_call(ctx, 0x8038BB38u, table);
    const u32 base = (arena_lo + 0x1F) & 0xFFFFFFE0u;
    const u32 second = base + table_size;
    const u32 third = second + table_size;
    g_w32(ctx, sp + HR_SIZE, 0x40000u);
    g_w32(ctx, sp + HR_BASE0, base);
    g_w32(ctx, sp + HR_BASE1, second);
    g_w32(ctx, sp + HR_BASE2, third);
    const u32 heap_end = guest_call(ctx, SDK_OSInitAlloc, third + 0x40000u, arena_hi, 2);
    g_w32(ctx, sp + HR_HEAP_END, heap_end);
    g_w32(ctx, sp + HR_HEAP_SIZE, 0x5F0000u - 0x4000u);
    const u32 heap = heap_end + 0x5F0000u - 0x4000u;
    guest_call(ctx, 0x8038CF60u, heap, arena_hi - heap);
    guest_call(ctx, 0x8038B50Cu, sp + 8);
    guest_call(ctx, 0x80318CA8u, arena_hi);

    /* main system buffers (PSO3_SysHeap_Alloc = 0x8038CF94) */
    const u32 buf_a = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, 0x4560);
    g_w32(ctx, G_SYSINIT_HEAP_BUF_4560, buf_a);
    const u32 buf_b = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, 0x73A0);
    g_w32(ctx, G_SYSINIT_HEAP_BUF_73A0, buf_b);
    guest_call(ctx, 0x80388DDCu, g_u32(ctx, G_SYSINIT_HEAP_BUF_4560), 0x2E4, buf_b, 0x2E4);
    guest_call(ctx, 0x8038D4A0u, 0, 0);
    guest_call(ctx, PSO3_Nj_Control3D_8038D514, 0x100000u);
    g_w32(ctx, G_SYSINIT_HEAP_BUF_80000, guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, 0x80000));
    g_w32(ctx, G_GAME_INIT_HEAP_BUF_6000, guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, 0x6000));
    g_w32(ctx, G_GAME_MOTION_MTX_BUF, guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, 0x14A0));
    guest_call(ctx, 0x80393D4Cu, g_u32(ctx, G_SYSINIT_HEAP_BUF_80000), 0x2000);
    guest_call(ctx, 0x8038BB84u, PSO3_Frame_UpdateInputAndAudio);
    const u32 buf_c = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, 0x600);
    g_w32(ctx, G_SYSINIT_HEAP_BUF_600, buf_c);
    guest_call(ctx, 0x8038D43Cu, buf_c, 0x20);
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
    guest_call(ctx, PSO3_Nj_InitPeripherals, 0, 0, 0);
    guest_call(ctx, PSO3_Gx_SetCopyFilterMode_Thunk);
    guest_call(ctx, PSO3_Table_Reset16x18Default);
    guest_call(ctx, PSO3_Pad_Init);
    guest_call(ctx, 0x80394890u, g_u32(ctx, G_GAME_INIT_HEAP_BUF_6000));
    const u32 buf_d = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, 0x1000);
    g_w32(ctx, G_SYSINIT_HEAP_BUF_1000, buf_d);
    guest_call(ctx, 0x803864A8u, buf_d, 0x80, 0x800);
    guest_call(ctx, PSO3_Nj_SetPrintColor, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_Nj_SetPrintSize, 0xC);

    guest_call(ctx, PSO3_Render_SetLightAndCull);
    guest_call(ctx, PSO3_Record16Pair_InitAndRegisterNinja);
    guest_call(ctx, PSO3_SysHeap_AllocViaThunk);
    guest_call(ctx, PSO3_Scene_ResetToBoot);
    guest_call(ctx, PSO3_State_StoreMappedResult);
    guest_call(ctx, PSO3_Kbd_Init, G_KBD_STATE);              /* PSO3_Kbd_Init(&KbdState) */
    guest_call(ctx, PSO3_SysHeap_AllocZeroed);
    guest_call(ctx, PSO3_Task_CreateRootTasks, G_GAME_SPECIALCAM_OBJ);
    guest_call(ctx, PSO3_GX_RenderStateInit);
    guest_call(ctx, PSO3_Stub_Nop_FK);
    guest_call(ctx, PSO3_Audio_Init);
    guest_call(ctx, PSO3_StreamBuf_Init);
    guest_call(ctx, PSO3_Sprite2D_InitFont);
    guest_call(ctx, PSO3_CardLoadScreen_LoadPackage);
    guest_call(ctx, PSO3_Global_Set6730One);
    guest_call(ctx, PSO3_Stub_Nop_BC);
    guest_call(ctx, PSO3_MemCard_MountSlotWithCardInit_Thunk);
    guest_call(ctx, PSO3_SaveSystem_InitAll);
    guest_call(ctx, PSO3_Sound_ResetVolumes_Thunk);
    guest_call(ctx, PSO3_CardLoadScreen_DrawAndTick);
    guest_call(ctx, PSO3_LoadInfoIconGvm);
    guest_call(ctx, PSO3_Time_InitBase2);
    guest_call(ctx, PSO3_Time_InitBase);
    guest_call(ctx, PSO3_PlyMotionData_SetupAram);
    guest_call(ctx, PSO3_Ime_LoadDictionary);
    guest_call(ctx, PSO3_Loader_WaitAndOpenPartition);
    guest_call(ctx, PSO3_TexList_LoadPvmFromEntry);
    guest_call(ctx, PSO3_StaticInit_80466338);
    guest_call(ctx, PSO3_ParticleDefs_LoadBase);
    guest_call(ctx, SDK_GXSetPixelFmt, 1, 0);
    guest_call(ctx, PSO3_DiscError_Init);
    guest_call(ctx, PSO3_Net_LoadSettingsFromCardWithHeap);
    guest_call(ctx, PSO3_Banner_LoadTextures);
    guest_call(ctx, PSO3_NetConfig_ResetAll);
    guest_call(ctx, PSO3_LoadPvmFileTls_Thunk2);
    guest_call(ctx, PSO3_Stub_Nop_FC);
    guest_call(ctx, PSO3_Area_ResetToDefault);
    guest_call(ctx, PSO3_Gba_Process);
    guest_call(ctx, PSO3_LoadPlyLevelTbl);
    guest_call(ctx, PSO3_Global_Return0E);
    guest_call(ctx, PSO3_Object_ReleaseIfFlag);
    guest_call(ctx, PSO3_Time_InitBase3);
    guest_call(ctx, PSO3_Object_SetGlobalRatio, 0x19);
    port_frame_leave(ctx, FRAME);
}
