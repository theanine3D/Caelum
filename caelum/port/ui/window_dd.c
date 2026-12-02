/* Batch34: window update/close helpers, entry lookups, presets, list scans and widget flag thunks. */
#include "port.h"
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}

/* Field offsets shared by the window classes (TWindowBase and friends). */
enum {
    WIN_VTABLE      = 0x18,  /* -> vtable of the most derived class */
    WIN_FLAGS       = 0x74,  /* u16: bit1 = confirm/locked, bit2 = cancelled, bit3 = no cancel, bit7 = cursor hidden */
    WIN_BUSY        = 0x75,  /* u8: non-zero while the window is animating */
    WIN_FILL_INDEX  = 0x76,  /* s16: next entry to fill while the entries are built one per frame */
    WIN_CURSOR      = 0x78,  /* s16: selected entry */
    WIN_ENTRY_COUNT = 0x7A,  /* s16: number of entries */
    WIN_CURSOR_ALT  = 0x7C   /* s16: selected entry of the second cursor (TWindowMenu_DrawCursor) */
};
/* Bits of the WIN_FLAGS halfword. */
enum {
    WINF_CONFIRM     = 0x02,  /* confirm / locked */
    WINF_CANCELLED   = 0x04,  /* cancel was pressed */
    WINF_NO_CANCEL   = 0x08,  /* cancel is not allowed */
    WINF_NO_CURSOR   = 0x80   /* cursor bar hidden */
};
/* TWindowMessagePage fields. */
enum {
    MSGPAGE_LINES        = 0x20,  /* s16: line count passed to the constructor */
    MSGPAGE_PENDING_FLAGS = 0x94, /* flags of the queued line (bit1 set when queued) */
    MSGPAGE_PENDING_TEXT = 0x98   /* text pointer of the queued line, 0 when none */
};
/* TWindowMessageLog field. */
enum { MSGLOG_HEIGHT = 0x50 /* f32: window height, scroll range ends MARGIN above it */ };
/* TWindowDD (word-select window) fields. */
enum {
    DD_LAYOUT_FLAG   = 0xA0,  /* non-zero selects layout mode 3 instead of 2 */
    DD_TARGET        = 0xA4,  /* non-zero when a target player is chosen */
    DD_SEND_STATE    = 0xA8,  /* 2 once the sentence is sent */
    DD_SENTENCE_SRC  = 0xC0,  /* -> sentence to copy */
    DD_SENTENCE      = 0xC4   /* copied sentence buffer */
};
/* Names shared with the other port files (same field, same class, same spelling). */
enum {
    WINDOW_PARTS        = 0x24,   /* TWindowBase: window parts block (WinParts_*) */
    WIN_SCROLL_X        = 0x6C,   /* f32 scroll offset */
    WIN_SCROLL_Y        = 0x70,   /* f32 scroll offset */
    WINDOW_TEXT_CHILD   = 0x20C,  /* -> the text window (null = none) */
    MMENU_WINDOW        = 0x1C,   /* TWindowMainMenu: ptr, the menu window */
    MMENU_FLAGS         = 0x58,   /* TWindowMainMenu: u32, bit 1 = active, bit 2 = busy */
    MMENU_PLAYER        = 0x60,   /* TWindowMainMenu: u32 player index */
    MAINMENU_CHILD      = 0x30,   /* TWindowMainMenu: child window object */
    EFFECTLIGHT_FRAMES  = 0x26,   /* TWindowEffectLight: s16 frames the effect light has lived */
    INPUTNUM_CURRENT    = 0x70,   /* TWindowInputNumber: current value */
    LOCKON_ENTRIES      = 0x5C,   /* TLockOnCursor: array of candidate entries */
    LOCKON_ENTRY_SIZE   = 0x124,  /* TLockOnCursor: bytes per candidate entry */
    LOCKON_LIST         = 0x520,  /* TLockOnCursor record of a player (+ PLAYER_LOCKON_TARGET) */
    PLAYER_LOCKON_TARGET = 0x424, /* TObjPlayer: -> lock-on cursor record */
    MSGLOG_SCROLL_A     = 0x88,   /* TWindowMessageLog: scroll position (f32) */
    MSGLOG_SCROLL_B     = 0x70,   /* TWindowMessageLog: second scroll position (f32) */
    ESYNC_WINDOW        = 0x1C,   /* TWindowEntrySync: -> window whose current entry is pushed */
    ESYNC_ENTRY         = 0x20    /* TWindowEntrySync: -> game data entry that receives it */
};
/* Stack slots of the original frames. */
enum {
    STK_PRESET_A = 0x8,   /* first word of the copied preset */
    STK_PRESET_B = 0xC,   /* second word */
    STK_PRESET_C = 0x10,  /* third word */
    STK_RANGE_MIN = 0x8,  /* scroll range minimum (f32) */
    STK_RANGE_MAX = 0xC   /* scroll range maximum (f32) */
};
#define TEXT_MAX_BYTES   0x80      /* text copy limit passed to WEntry_SetText / TWindow_AddLine */
#define SE_MENU_CLOSE    0x5142F   /* sound played when the main menu closes */
#define SE_CANCEL        0x51426   /* cancel sound */
#define MAINMENU_ENTRY_COUNTER 0x20 /* main menu entry that shows a counter */
/* Constant-pool floats (read with tools/port_peek.py r2-...). */
#define F32_ADDITION_XY      (GUEST_R2-0x6288)  /* f32 1.0: TWindowAddition x and y scale */
#define F32_ADDITION_ZERO    (GUEST_R2-0x628C)  /* f32 0.0: TWindowAddition fields at +0x6C / +0x70 */
#define F32_ALPHA_255        (GUEST_R2-0x60C8)  /* f32 255.0: fade value to 8-bit alpha */
#define F32_LOG_MARGIN       (GUEST_R2-0x5BB4)  /* f32 20.0: bottom margin of the message log scroll range */
#define F32_LOG_SCROLL_MIN   (GUEST_R2-0x5BB8)  /* f32 0.0: top of the message log scroll range */
#define F32_PRIORITY_STEP    (GUEST_R2-0x5380)  /* f32 1.0: second window sits this far in front */
#define F32_UNSIGNED_MAGIC   (GUEST_R2-0x52F4)  /* f32 4278190080.0 = 255 * 2^24 */
#define F32_FADE_SCALE       (GUEST_R2-0x52F8)  /* f32 0.125 */
#define F32_FADE_OFFSET      (GUEST_R2-0x5300)  /* f32 1.0 */
#define F32_FADE_NEG_ONE     (GUEST_R2-0x52F0)  /* f32 -1.0 */
/* Data tables and presets (read with tools/port_peek.py <addr> [count]). */
#define PRESET_ADD_B         G_PRESET_ADD_B  /* three-word window preset (ThunkB) */
#define PRESET_ADD_A         G_PRESET_ADD_A  /* three-word window preset (ThunkA) */
#define VTABLE_THUNK_A       G_VTABLE_THUNK_A  /* vtable of TWindowThunkA */
#define VTABLE_THUNK_B       G_VTABLE_THUNK_B  /* vtable of TWindowThunkB */
#define TBL_CHARA_IDS        G_TBL_CHARA_IDS  /* SelectChara character-id table (s16, +0x30 per entry base) */
#define TBL_GROUP2_LINES     G_TBL_GROUP2_LINES  /* text-group-2 ids for TWindow_AddGroup2Line */
#define TBL_HELP_LINES       G_TBL_HELP_LINES  /* help-line text ids for the information board */
#define POOL_ALPHA_MAGIC     G_POOL_ALPHA_MAGIC  /* f64 2^52 + 2^31 bias: int to double conversion constant */

/* TWindowMessageYesNo fields (named in readability round 3). */
enum {
    YESNO_CONFIRM_TARGET = 0x20,   /* menu given to TWindowMenu_OnConfirm; 0 after ctor */
};

/** 801949D0 PSO3_TWindowMessageYesNo_Update (15 instructions). Calls OnConfirm on the owning menu (+0x20) once the confirm flag is set. */
void port_TWindowMessageYesNo_Update(CPUState* ctx){u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_WindowRef_GetFlag2))guest_call(ctx,PSO3_TWindowMenu_OnConfirm,g_u32(ctx,self+YESNO_CONFIRM_TARGET));}

/** 8017104C PSO3_TWindowText_AllEntriesFinished_Thunk (15 instructions). Busy windows are unfinished. */
void port_TWindowText_AllEntriesFinished_Thunk(CPUState* ctx){
    u32 busy=g_u32(ctx,ctx->gpr[3]+0x98);ctx->gpr[0]=busy;if(busy){ctx->gpr[3]=0;return;}
    u32 r=guest_call(ctx,PSO3_TWindowText_AllEntriesFinished);ctx->gpr[0]=r-1;ctx->gpr[3]=r!=0;
}

/** 8014E768 PSO3_TWindowAddition_Ctor (15 instructions). Sets x/y to 1.0 and clears the two fields at +0x6C/+0x70. */
void port_TWindowAddition_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],v=g_u32(ctx,G_TWINDOWADDITION_CLASS_NAME_PTR);f64 xy=g_f32(ctx,F32_ADDITION_XY);
    set_fpr(ctx,1,xy);set_fpr(ctx,0,g_f32(ctx,F32_ADDITION_ZERO));ctx->fpr[2]=xy;ctx->gpr[0]=v;g_w32(ctx,self,v);
    g_w32(ctx,self+WIN_SCROLL_X,g_u32(ctx,F32_ADDITION_ZERO));g_w32(ctx,self+WIN_SCROLL_Y,g_u32(ctx,F32_ADDITION_ZERO));guest_call(ctx,PSO3_TWindow_SetXY64);
}

/** 80153178 PSO3_TWindowEntrySync_Update (15 instructions). Pushes the current entry of the window at +0x1C into the game data entry of +0x20. */
void port_TWindowEntrySync_Update(CPUState* ctx){u32 self=ctx->gpr[3],e=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+ESYNC_WINDOW));guest_call(ctx,PSO3_GameData_GetEntry58ViaThunk,g_u32(ctx,self+ESYNC_ENTRY),e);}

/** 802E7798 PSO3_TWindowHelpKey_DrawIfVisible (15 instructions). Skips ids below zero and windows whose hide flag (+0x64) is set. */
void port_TWindowHelpKey_DrawIfVisible(CPUState* ctx){
    u32 id=g_u32(ctx,ctx->gpr[4]+0x30);ctx->gpr[0]=id;if((s32)id<0)return;
    u32 hide=g_u32(ctx,ctx->gpr[3]+0x64);ctx->gpr[0]=hide;if(!hide)guest_call(ctx,PSO3_Battle_DrawPlayerNameLabel);
}

/* clear bit2 of the +0x74 flags, then refresh the widget at `child` with 1 */
static void clear2_34(CPUState* ctx,u32 child){
    u32 self=ctx->gpr[3],f=g_u16(ctx,self+WIN_FLAGS)&~(u32)WINF_CONFIRM;g_w16(ctx,self+WIN_FLAGS,f);ctx->gpr[0]=f;
    u32 w=g_u32(ctx,self+child);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,w,1);
}

/** 8016B3CC PSO3_TWindowMakeTeam_ClearFlag74Bit1 (15 instructions). */
void port_TWindowMakeTeam_ClearFlag74Bit1(CPUState* ctx){clear2_34(ctx,0x7C);}

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_DST_X = 0x34,   /* vec3 target rect (x, y, h), reset from WSSTR_POS */
    WINDOW_FRAMES_LEFT = 0x54,   /* s32 frames until the target rect is reached */
};

/* TWindowDD_WS_String fields (named in readability round 3). */
enum {
    WSSTR_POS = 0x68,   /* vec3 home position of the string window */
};

/** 801C273C PSO3_TWindowDD_WS_String_ResetPosAndSet54 (15 instructions). */
void port_TWindowDD_WS_String_ResetPosAndSet54(CPUState* ctx){u32 self=ctx->gpr[3],v=ctx->gpr[4];guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+WINDOW_DST_X,self+WSSTR_POS);g_w32(ctx,self+WINDOW_FRAMES_LEFT,v);}

/** 8010E728 PSO3_TWindowBase_ClearFlag2 (15 instructions). */
void port_TWindowBase_ClearFlag2(CPUState* ctx){clear2_34(ctx,0x84);}

/** 801C8E24 PSO3_Ui_CheckId2c8 (15 instructions). True for ids outside range37, false for 0x2C8. */
void port_Ui_CheckId2c8(CPUState* ctx){
    s32 id=(s16)ctx->gpr[3];ctx->gpr[0]=(u32)id;if(id==0x2C8){ctx->gpr[3]=0;return;}
    u32 r=guest_call(ctx,PSO3_Card_IsIdRange37);u32 z=r?(u32)__builtin_clz(r):32;ctx->gpr[0]=z;ctx->gpr[3]=z>>5;
}

/* TWindowSubShortCut fields (named in readability round 3). */
enum {
    SHORTCUT_SELECTED = 0x24,   /* selected shortcut entry (cleared in ctor) */
};

/** 8017A5C0 PSO3_TWindowSubShortCut_CreateShortcutList (15 instructions). Layout widget0x7A. */
void port_TWindowSubShortCut_CreateShortcutList(CPUState* ctx){u32 self=ctx->gpr[3],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x7A);guest_call(ctx,PSO3_TWindowSubShortCutList_Create,pos,g_u32(ctx,self+SHORTCUT_SELECTED));}

/** 801C36F0 PSO3_TWindow_GetEntryText (15 instructions). */
void port_TWindow_GetEntryText(CPUState* ctx){
    u32 self=ctx->gpr[3],list=g_u32(ctx,self+0x28);ctx->gpr[0]=list;if(!list){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_TWindowBase_GetEntry,self,g_u32(ctx,self+0x70));guest_call(ctx,PSO3_WEntry_GetText);
}

/** 80182978 PSO3_WinIcon_DrawAndText (15 instructions). */
void port_WinIcon_DrawAndText(CPUState* ctx){u32 a=ctx->gpr[3],b=ctx->gpr[4];guest_call(ctx,PSO3_WinIcon_DrawThreeSlice_Thunk);guest_call(ctx,PSO3_Font_DrawPendingText,a,b);}

/** 801545C4 PSO3_TWindowComCard_Update (16 instructions). */
void port_TWindowComCard_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindow_Thunk150ebc);guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);}

/** 801C26FC PSO3_TWindowDD_WS_String_Update (16 instructions). */
void port_TWindowDD_WS_String_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindow_Thunk150ebc);guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);}

/** 8012E698 PSO3_Window_CloseViaThunk7 (16 instructions). */
void port_Window_CloseViaThunk7(CPUState* ctx){
    u32 self=ctx->gpr[3],w=g_u32(ctx,self+WINDOW_TEXT_CHILD);ctx->gpr[3]=w;if(!w)return;
    guest_call(ctx,PSO3_Window_Close,w);ctx->gpr[0]=0;g_w32(ctx,self+WINDOW_TEXT_CHILD,0);
}

/** 801813D8 PSO3_Window_SetMode2FromCounts (16 instructions). */
void port_Window_SetMode2FromCounts(CPUState* ctx){
    u32 self=ctx->gpr[3],n=guest_call(ctx,PSO3_Object_SumCounts2);g_w16(ctx,self+WIN_ENTRY_COUNT,n);guest_call(ctx,PSO3_Window_Compute78From7a,self);ctx->gpr[0]=2;g_w8(ctx,self+WIN_BUSY,2);
}

/** 80198BC8 PSO3_TWindowCallBack_Create_Thunk (16 instructions). */
void port_TWindowCallBack_Create_Thunk(CPUState* ctx){u32 cb=ctx->gpr[3],a=guest_call(ctx,PSO3_Global_GetAddr313488),b=guest_call(ctx,PSO3_Global_GetAddr313488);guest_call(ctx,PSO3_TWindowCallBack_Create,b,a,cb);}

/** 8017CFA0 PSO3_TWindowSubStatusDisp_GetDisplayMode (16 instructions). 1 outside scene15, else 3/2 by battle field. */
void port_TWindowSubStatusDisp_GetDisplayMode(CPUState* ctx){
    if((s32)guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)!=0xF){ctx->gpr[3]=1;return;}
    u32 p=guest_call(ctx,PSO3_BattleField_GetStatePtr);ctx->gpr[0]=p-1;ctx->gpr[3]=p?3:2;
}

/** 800CD358 PSO3_TObj_ClearMotionAndSetVolume (16 instructions). */
void port_TObj_ClearMotionAndSetVolume(CPUState* ctx){u32 self=ctx->gpr[3];ctx->gpr[4]=0x2000000;guest_call(ctx,PSO3_TObjMotion_ClearFlags30);guest_call(ctx,PSO3_TObjFieldBase_SetVolumeFlags,self,0,1);}

/** 8009BAD8 PSO3_TLOC_ListClear_MarkDoneViaThunk2 (17 instructions). All four lists. */
void port_TLOC_ListClear_MarkDoneViaThunk2(CPUState* ctx){u32 self=ctx->gpr[3];for(u32 i=0;i<4;++i)guest_call(ctx,PSO3_TLOC_ListClear_MarkDone_Thunk2,self,i);}

/** 80169844 PSO3_TWindowMainMenu_ResetOpenIfEnabled (17 instructions). */
void port_TWindowMainMenu_ResetOpenIfEnabled(CPUState* ctx){u32 self=ctx->gpr[3];if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)&&self)guest_call(ctx,PSO3_TWindow_ResetOpenState,self);}

/** 80289A64 PSO3_TCDeckEdit_SelectChara_GetVisible (17 instructions). */
void port_TCDeckEdit_SelectChara_GetVisible(CPUState* ctx){
    u32 self=ctx->gpr[3],i=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetVisibleIndex),w=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_WrapListIndex,self,i);
    ctx->gpr[0]=w<<2;ctx->gpr[3]=g_u32(ctx,sc_row_addr(ctx,self,w));
}

/* copy a three-word preset to the original 0x20 frame (STK_PRESET_*) and apply it */
static void preset34(CPUState* ctx,u32 table){
    u32 sp=port_frame_enter(ctx,0x20),a=g_u32(ctx,table),b=g_u32(ctx,table+4),c=g_u32(ctx,table+8);
    g_w32(ctx,sp+STK_PRESET_A,a);g_w32(ctx,sp+STK_PRESET_B,b);g_w32(ctx,sp+STK_PRESET_C,c);
    ctx->gpr[0]=c;ctx->gpr[4]=sp+STK_PRESET_A;ctx->gpr[5]=b;ctx->gpr[6]=a;ctx->gpr[7]=table;guest_call(ctx,PSO3_Window_ApplyPreset);port_frame_leave(ctx,0x20);
}

/** 801556BC PSO3_Window_ApplyPreset_ThunkB (17 instructions). Preset8045AEB8. */
void port_Window_ApplyPreset_ThunkB(CPUState* ctx){preset34(ctx,PRESET_ADD_B);}

/** 8015572C PSO3_Window_ApplyPreset_ThunkA (17 instructions). Preset8045AEAC. */
void port_Window_ApplyPreset_ThunkA(CPUState* ctx){preset34(ctx,PRESET_ADD_A);}

/** 800258B8 PSO3_List_FindFreeSlot (17 instructions). First slot from r4 below 12 whose byte at +0x28 is -1, else the end index. */
void port_List_FindFreeSlot(CPUState* ctx){
    u32 self=ctx->gpr[3],i=ctx->gpr[4];ctx->gpr[0]=0xC-i;ctx->ctr=0xC-i;
    if((s32)i>=0xC){ctx->gpr[3]=i;ctx->gpr[5]=i<<2;return;}
    for(;;){s32 b=g_s8(ctx,self+0x28+i*4);ctx->gpr[0]=(u32)b;if(b==-1){ctx->gpr[3]=i;ctx->gpr[4]=i;ctx->gpr[5]=i<<2;return;}
        ++i;if(--ctx->ctr==0)break;}
    ctx->gpr[3]=i;ctx->gpr[4]=i;ctx->gpr[5]=i<<2;
}

/* destructor shape: vtable at +0x18, base destructor with 0, free when the signed delete flag is positive */
static void dtor34(CPUState* ctx,u32 vtable,u32 base){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WIN_VTABLE,vtable);guest_call(ctx,base,self,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 801C2844 PSO3_TWindowDD_WS_String_SetText (17 instructions). Entry0, at most0x80 bytes. */
void port_TWindowDD_WS_String_SetText(CPUState* ctx){u32 text=ctx->gpr[4],e=guest_call(ctx,PSO3_TWindowBase_GetEntry,ctx->gpr[3],0);if(e)guest_call(ctx,PSO3_WEntry_SetText,e,text,TEXT_MAX_BYTES);}

/** 801C8774 PSO3_WordSelect_BuildAndPostPhrase (17 instructions). Builds into the buffer, posts with type0x4F. */
void port_WordSelect_BuildAndPostPhrase(CPUState* ctx){
    u32 buf=ctx->gpr[4];guest_call(ctx,PSO3_WordSelect_BuildPhraseDispatch,ctx->gpr[3],g_u32(ctx,G_TEXTTBL_BUF_B),buf);guest_call(ctx,PSO3_ChatLog_Post,buf,g_u32(ctx,G_TEXTTBL_BUF_B),0x4F);
}

/* TLockOnCursor fields (named in readability round 3). */
enum {
    LOCKON_ACTION_TARGETS = 0x40,   /* list of 8-byte target inputs of the entry */
    LOCKON_CANDIDATE_ARRAY = 0x9C,   /* candidate entry: its target list (output entries) */
};

/** 8009BA8C PSO3_List_InitFourEntities (19 instructions). Four0x124 records from +0x5C. */
void port_List_InitFourEntities(CPUState* ctx){u32 r=ctx->gpr[3]+LOCKON_ENTRIES;for(u32 i=0;i<4;++i,r+=LOCKON_ENTRY_SIZE){guest_call(ctx,PSO3_Object_Clear0F,r+LOCKON_ACTION_TARGETS);guest_call(ctx,PSO3_Object_Clear0E,r+LOCKON_CANDIDATE_ARRAY);}}

/** 8009CF48 PSO3_TLockOnCursor_Update (19 instructions). Palette page1 unless record bit2 is set. */
void port_TLockOnCursor_Update(CPUState* ctx){u32 pal=ctx->gpr[3]+LOCKON_LIST;guest_call(ctx,guest_call(ctx,PSO3_Record_TestNotBit2,pal)?PSO3_TLockOnCursor_PaletteState_SetPage1:PSO3_TLockOnCursor_PaletteState_SetPage0,pal);}

/* UiLayout fields (named in readability round 3). */
enum {
    UILAYOUT_ZERO = 0x30,   /* u32 draw mode word (initialised 0, set from window flags) */
    UILAYOUT_MINUS_ONE = 0x34,   /* u32 RGBA tint (initialised -1, alpha set from the count) */
};

/** 80158680 PSO3_Float_ToUint_Thunk (22 instructions). Negative modes derive an alpha from the normalized count. */
void port_Float_ToUint_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],mode=ctx->gpr[4];g_w32(ctx,self+UILAYOUT_ZERO,mode);ctx->gpr[0]=mode;if((s32)mode>=0)return;
    guest_call(ctx,PSO3_Object_GetNormalizedCount);f64 k=g_f32(ctx,F32_ALPHA_255);set_fpr(ctx,0,k);set_fpr(ctx,1,(f32)(k*ctx->fpr[1]));
    u32 a=guest_call(ctx,SDK___cvt_fp2unsigned),v=(a<<24)|0x00FFFFFFu;ctx->gpr[0]=v;g_w32(ctx,self+UILAYOUT_MINUS_ONE,v);
}

/** 80171334 PSO3_TWindowMessagePage_Ctor (22 instructions). */
void port_TWindowMessagePage_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],lines=ctx->gpr[6];guest_call(ctx,PSO3_TWindowMessage_Ctor);
    g_w32(ctx,self+WIN_VTABLE,VTABLE_TWindowMessagePage);u32 vt=g_u32(ctx,G_TWINDOWMESSAGEPAGE_CLASS_NAME_PTR);g_w32(ctx,self,vt);g_w32(ctx,self+MSGPAGE_PENDING_FLAGS,0);g_w16(ctx,self+MSGPAGE_LINES,lines);g_w32(ctx,self+MSGPAGE_PENDING_TEXT,0);
    ctx->gpr[0]=0;ctx->gpr[4]=vt;ctx->gpr[3]=self;
}

/** 8027A62C PSO3_TDrawCursor_Dtor (22 instructions). */
void port_TDrawCursor_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_TDrawCursor,PSO3_TObject_Dtor);}

/** 8016A41C PSO3_TWindowMainMenu_CloseMenu (22 instructions). Close sound 0x5142F, then the menu window. */
void port_TWindowMainMenu_CloseMenu(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_SE_Play_80130608,SE_MENU_CLOSE,0,0,0);u32 w=g_u32(ctx,self+MMENU_WINDOW);ctx->gpr[3]=w;if(!w)return;
    guest_call(ctx,PSO3_Window_Close,w);ctx->gpr[0]=0;g_w32(ctx,self+MMENU_WINDOW,0);
}

/** 80199494 PSO3_TWindowMenuMainMenu_Dtor (22 instructions). */
void port_TWindowMenuMainMenu_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_TWindowMenuMainMenu,PSO3_TWindowMenu_Dtor);}

/** 80199540 PSO3_TWindowMenuMainMenu_Create (22 instructions). */
void port_TWindowMenuMainMenu_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4];guest_call(ctx,PSO3_Global_Store3At4B,8);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x98);
    if(p)p=guest_call(ctx,PSO3_TWindowMenuMainMenu_Ctor,p,a,b);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 8015400C PSO3_TWindowChoiceSetting_Dtor (22 instructions). */
void port_TWindowChoiceSetting_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_TWindowChoiceSetting,PSO3_TWindowMenuScreen_Dtor);}

/** 80198A98 PSO3_TWindowCallBack_Dtor (22 instructions). */
void port_TWindowCallBack_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_TWindowCallBack,PSO3_TWindowEntryBase_Dtor);}

/** 80198B70 PSO3_TWindowCallBack_Create (22 instructions). */
void port_TWindowCallBack_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x68);
    if(p)p=guest_call(ctx,PSO3_TWindowCallBack_Ctor,p,a,b,c);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 801C1EA0 PSO3_TWindowThunkA_Dtor (22 instructions). */
void port_TWindowThunkA_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_THUNK_A,PSO3_TWindowEntryBase_Dtor);}

/** 801C23FC PSO3_TWindowThunkB_Dtor (22 instructions). */
void port_TWindowThunkB_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_THUNK_B,PSO3_TWindowEntryBase_Dtor);}

/** 80159BC8 PSO3_TWindow_CompareEntryText (22 instructions). Equal text of entry0; never while busy. */
void port_TWindow_CompareEntryText(CPUState* ctx){
    u32 self=ctx->gpr[3],text=ctx->gpr[4],busy=g_u8(ctx,self+WIN_BUSY);ctx->gpr[0]=busy;if(busy){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_TWindowBase_GetEntry,self,0);u32 t=guest_call(ctx,PSO3_WEntry_GetText);u32 c=guest_call(ctx,SDK_strcmp,t,text);
    u32 z=c?(u32)__builtin_clz(c):32;ctx->gpr[0]=z;ctx->gpr[3]=z>>5;
}

/** 80171528 PSO3_TWindowMessageQuest_Dtor (22 instructions). */
void port_TWindowMessageQuest_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_TWindowMessageQuest,PSO3_TWindowMessage_Dtor);}

/** 80176204 PSO3_Window_BuildScrollMenuWithItems (22 instructions). Text group0x50 at layout widget0x91. */
void port_Window_BuildScrollMenuWithItems(CPUState* ctx){
    u32 text=guest_call(ctx,PSO3_Text_GetGroup2,0x50),pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x91),w=guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll_Thunk,pos,8,text);
    guest_call(ctx,PSO3_TWindowBase_SetFlag10);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,w);ctx->gpr[3]=w;
}

/** 801832E4 PSO3_TWindowUserSort_Dtor (22 instructions). */
void port_TWindowUserSort_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_TWindowUserSort,PSO3_TWindowEntryBase_Dtor);}

/* TCDeckEdit_SubMenu_SelectChara fields (named in readability round 3). */
enum {
    SELCHARA_ALT_TABLE = 0x150,   /* u32 nonzero: use the table at 80424620 */
    SELCHARA_ALT_INDEX = 0x148,   /* u32 index into the table at 80424620 */
};

/** 802879C0 PSO3_TCDeckEdit_SelectChara_GetSelected (22 instructions). Character id from the table at 804245F0. */
void port_TCDeckEdit_SelectChara_GetSelected(CPUState* ctx){
    u32 self=ctx->gpr[3],fixed=g_u32(ctx,self+SELCHARA_ALT_TABLE);
    if(fixed){u32 i=g_u32(ctx,self+SELCHARA_ALT_INDEX);ctx->gpr[0]=i<<1;ctx->gpr[3]=(u32)g_s16(ctx,TBL_CHARA_IDS+(i<<1)+0x30);return;}
    u32 c=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetSelectedChara);ctx->gpr[4]=0x80420000u;ctx->gpr[0]=c<<1;ctx->gpr[3]=sc_list_card(ctx,c);
}

/** 802F8F20 PSO3_TCCWindowSelDeckSort_Dtor (22 instructions). */
void port_TCCWindowSelDeckSort_Dtor(CPUState* ctx){dtor34(ctx,VTABLE_TCCWindowSelDeckSort,PSO3_TCCWindowSelSortBase_Dtor);}

/* draw the cursor bar for the entry at signed index `field` when it is selectable */
static void cursor34(CPUState* ctx,u32 field,u32 flagfn){
    u32 self=ctx->gpr[3],out=ctx->gpr[4],e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+field));
    if(guest_call(ctx,PSO3_TWindowMenu_Entry_IsSelectable)){u32 f=guest_call(ctx,flagfn,self);guest_call(ctx,PSO3_TWindowMenu_DrawCursorBar,out,e,f);}
}

/** 8016C8FC PSO3_TWindowMenu_DrawCursor (23 instructions). */
void port_TWindowMenu_DrawCursor(CPUState* ctx){cursor34(ctx,WIN_CURSOR_ALT,PSO3_TWindowBase_GetFlag2);}

/** 80199268 PSO3_TWindowMenuMainMenu_Render (23 instructions). */
void port_TWindowMenuMainMenu_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled);guest_call(ctx,PSO3_Window_DrawScaledPanelA,self,p);
    guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);guest_call(ctx,PSO3_TWindowMenu_DrawCursor,self,p);
}

/** 8016F07C PSO3_TWindowMenu_DrawCursorIfSelectable (23 instructions). */
void port_TWindowMenu_DrawCursorIfSelectable(CPUState* ctx){cursor34(ctx,WIN_CURSOR,PSO3_TWindowChoiceSetting_GetFlag2);}

/* LobbyMenu fields (named in readability round 3). */
enum {
    LOBBY_MESSAGE_ARG = 0x28,   /* index of the line text last shown in the message window */
    LOBBY_WIN_MESSAGE = 0x6C,   /* -> the message window the line is added to */
};

/** 80175448 PSO3_TWindow_AddGroup2Line (23 instructions). Adds the text of table803F358C[index] once per change. */
void port_TWindow_AddGroup2Line(CPUState* ctx){
    u32 self=ctx->gpr[3],i=ctx->gpr[4],cur=g_u32(ctx,self+LOBBY_MESSAGE_ARG);ctx->gpr[0]=cur;if(cur==i)return;
    g_w32(ctx,self+LOBBY_MESSAGE_ARG,i);u32 t=guest_call(ctx,PSO3_Text_GetGroup2,g_u32(ctx,TBL_GROUP2_LINES+(i<<2)));guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+LOBBY_WIN_MESSAGE),t,TEXT_MAX_BYTES);
}

/** 8012F220 PSO3_TShopWindowBase_IsConfirmPressed (23 instructions). Pad record0x50 stride at 804A2918; bit4 forces confirm. */
void port_TShopWindowBase_IsConfirmPressed(CPUState* ctx){
    u32 c=guest_call(ctx,PSO3_Get3CC,g_u32(ctx,ctx->gpr[3]+0x24)),base=G_BATTLE_CARD_TABLE,f=g_u32(ctx,base+c*0x50+0x28)&4;
    ctx->gpr[4]=base;ctx->gpr[0]=f;if(f){ctx->gpr[3]=1;return;}
    u32 p=guest_call(ctx,PSO3_Pad_IsPressedWithStick,base+0x160,4);ctx->gpr[0]=p-1;ctx->gpr[3]=p!=0;
}

/* TWindowSubInformationBoard fields (named in readability round 3). */
enum {
    INFOBOARD_SELECTED = 0x24,   /* u32 selected board record / help line (-1 none) */
    BOARD_SIDE_WINDOW = 0x34,   /* ptr help text window that receives the lines */
};

/** 801CBA80 PSO3_TWindowSubInformationBoard_ShowMenuHelpLine (23 instructions). Help text table80413A1C. */
void port_TWindowSubInformationBoard_ShowMenuHelpLine(CPUState* ctx){
    u32 self=ctx->gpr[3],i=ctx->gpr[4],cur=g_u32(ctx,self+INFOBOARD_SELECTED);ctx->gpr[0]=cur;if(cur==i)return;
    g_w32(ctx,self+INFOBOARD_SELECTED,i);u32 t=guest_call(ctx,PSO3_Text_GetGroup2,g_u32(ctx,TBL_HELP_LINES+(i<<2)));guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+BOARD_SIDE_WINDOW),t,TEXT_MAX_BYTES);
}

/* TWindowShortCut fields (named in readability round 3). */
enum {
    WINDOW_SCROLL = 0x64,   /* u32 -> owned scroll-bar helper (WinScroll) */
};

/** 80173FF0 PSO3_TWindowShortCut_Render (23 instructions). */
void port_TWindowShortCut_Render(CPUState* ctx){
    u32 self=ctx->gpr[3],p=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,self,p);
    guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,p);guest_call(ctx,PSO3_Thunk_80182978,g_u32(ctx,self+WINDOW_SCROLL),p);
}

/** 801710E0 PSO3_TWindowMessagePage_AddNextLine_Thunk (23 instructions). Flushes pending lines, then queues the new one. */
void port_TWindowMessagePage_AddNextLine_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],text=ctx->gpr[4],flags=ctx->gpr[5];while(g_u32(ctx,self+MSGPAGE_PENDING_TEXT))guest_call(ctx,PSO3_TWindowMessagePage_AddNextLine,self);
    g_w32(ctx,self+MSGPAGE_PENDING_FLAGS,flags|2);g_w32(ctx,self+MSGPAGE_PENDING_TEXT,text);ctx->gpr[0]=flags|2;guest_call(ctx,PSO3_TWindowMessagePage_AddNextLine,self);
}

/* TWindowMessageYesNo fields (named in readability round 3). */
enum {
    YESNO_MENU = 0x1C,   /* menu object passed to the ctor (r5) */
};

/** 80194AE8 PSO3_TWindowMessageYesNo_Ctor (23 instructions). */
void port_TWindowMessageYesNo_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],menu=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WIN_VTABLE,VTABLE_TWindowMessageYesNo);
    u32 vt=g_u32(ctx,G_CLASSNAME_TWINDOWMESSAGEYESNO);g_w32(ctx,self,vt);g_w32(ctx,self+YESNO_MENU,menu);g_w32(ctx,self+YESNO_CONFIRM_TARGET,0);g_w32(ctx,self+0x24,0);g_w32(ctx,self+0x28,0);
    ctx->gpr[0]=0;ctx->gpr[4]=vt;ctx->gpr[3]=self;
}

/** 8016D19C PSO3_TWindow_ResetEntries (23 instructions). Deletes every entry and clears the cursor. */
void port_TWindow_ResetEntries(CPUState* ctx){
    u32 self=ctx->gpr[3];g_w16(ctx,self+WIN_FILL_INDEX,0);g_w16(ctx,self+WIN_CURSOR,0);ctx->gpr[0]=0;
    for(u32 i=0;i<(u32)g_s16(ctx,self+WIN_ENTRY_COUNT);++i){guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i);guest_call(ctx,PSO3_OperatorDelete_Thunk);}
    ctx->gpr[0]=(u32)g_s16(ctx,self+WIN_ENTRY_COUNT);
}

/** 8016D628 PSO3_TWindow_GetEntryAndPlaySE2 (23 instructions). */
void port_TWindow_GetEntryAndPlaySE2(CPUState* ctx){
    u32 self=ctx->gpr[3],arg=ctx->gpr[4];guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WIN_CURSOR));
    guest_call(ctx,guest_call(ctx,PSO3_Object_Check21Is14)?PSO3_TWindow_GetEntryAndPlaySE:PSO3_TWindow_PlaySEAndGetEntry,self,arg);
}

/** 8030715C PSO3_TDrawCursor_Ctor (23 instructions). */
void port_TDrawCursor_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,self+WIN_VTABLE,VTABLE_TDrawCursor);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_PTR_TDRAWCURSOR));g_w32(ctx,self+0x1C,0);
    guest_call(ctx,SDK_memset,self+0x20,0,0x30);ctx->gpr[3]=self;
}

/* TKeyBoardControl fields (named in readability round 3). */
enum {
    KBCTL_MODE_BITS = 0x1C,   /* u16 flag bits (bit 4 = closing) */
    KBCTL_HARD_KB = 0x24,   /* -> TWindowKeyBoardHard */
    KBCTL_SOFT_KB = 0x28,   /* -> TWindowKeyBoardSoft (keyboard window) */
};

/** 8008C5C0 PSO3_Window_BeginClose_Thunk (23 instructions). Once only (flag4); notifies the widget and the window. */
void port_Window_BeginClose_Thunk(CPUState* ctx){
    u32 self=ctx->gpr[3],h=g_u16(ctx,self+KBCTL_MODE_BITS);ctx->gpr[3]=h;ctx->gpr[0]=h&4;if(h&4)return;
    g_w16(ctx,self+KBCTL_MODE_BITS,h|4);ctx->gpr[0]=h|4;
    u32 w=g_u32(ctx,self+KBCTL_HARD_KB);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Object_Set64Bit200,w);
    w=g_u32(ctx,self+KBCTL_SOFT_KB);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_Window_BeginClose,w);
}

/** 8012F794 PSO3_List_ProcessActive8 (23 instructions). Eight0xD0 records at804A82E8. */
void port_List_ProcessActive8(CPUState* ctx){u32 p=G_WINDOW_ENTRIES_BASE;for(u32 i=0;i<8;++i,p+=0xD0)if(guest_call(ctx,PSO3_Object_GetCcBit0,p))guest_call(ctx,PSO3_Object_ClearCcBit0,p);}

/** 80153C50 PSO3_TWindowChoiceSetting_Create (23 instructions). */
void port_TWindowChoiceSetting_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[5];guest_call(ctx,PSO3_Object_SetGlobalPos_Thunk,ctx->gpr[4],b);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x88);
    if(p)p=guest_call(ctx,PSO3_TWindowChoiceSetting_Ctor,p,a,b);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/* four colour floats from r2-k into the two rows at +0x34 and +0x44 */
static void colors34(CPUState* ctx,u32 fn,u32 k){
    u32 o=ctx->gpr[4];guest_call(ctx,fn);
    for(u32 i=0;i<4;++i){u32 v=g_u32(ctx,GUEST_R2-k+i*4);g_w32(ctx,o+0x34+i*4,v);g_w32(ctx,o+0x44+i*4,v);}
    set_fpr(ctx,2,g_f32(ctx,GUEST_R2-k+4));set_fpr(ctx,1,g_f32(ctx,GUEST_R2-k+8));set_fpr(ctx,0,g_f32(ctx,GUEST_R2-k+12));
}

/** 801C9704 PSO3_TWindowDD_SetWindowDimColors (23 instructions). */
void port_TWindowDD_SetWindowDimColors(CPUState* ctx){colors34(ctx,PSO3_Ui_ApplyTwo,0x4D80);}

/** 801C9760 PSO3_TWindowDD_SetWindowActiveColors (23 instructions). */
void port_TWindowDD_SetWindowActiveColors(CPUState* ctx){colors34(ctx,PSO3_TWindowDD_FocusLevelWindow,0x4D94);}

/** 8016ECD0 PSO3_TWindow_GetEntry_Thunk10 (23 instructions). Fills the next entry while any are left. */
void port_TWindow_GetEntry_Thunk10(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];s32 i=g_s16(ctx,self+WIN_FILL_INDEX),n=g_s16(ctx,self+WIN_ENTRY_COUNT);ctx->gpr[0]=(u32)n;
    if(i>=n){ctx->gpr[4]=(u32)i;return;}
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);guest_call(ctx,PSO3_Font_BuildMeasuredString,e,a,b);
    u32 next=(u32)g_s16(ctx,self+WIN_FILL_INDEX)+1;g_w16(ctx,self+WIN_FILL_INDEX,next);ctx->gpr[0]=next;
}

/** 801C96A8 PSO3_Ui_SetTwelveFloats (23 instructions). */
void port_Ui_SetTwelveFloats(CPUState* ctx){colors34(ctx,PSO3_Ui_ApplyTwoC,0x4D6C);}

/** 801C9A44 PSO3_TWindowDD_FinishSend (23 instructions). Marks the send state (+0xA8 = 2), copies the sentence, then closes the word-select windows. */
void port_TWindowDD_FinishSend(CPUState* ctx){
    u32 self=ctx->gpr[3];ctx->gpr[0]=2;g_w32(ctx,self+DD_SEND_STATE,2);guest_call(ctx,PSO3_TWindowDD_Sentence_Copy,g_u32(ctx,self+DD_SENTENCE_SRC),self+DD_SENTENCE);
    if(g_u32(ctx,self+DD_TARGET))guest_call(ctx,PSO3_TWindowDD_BuildWordListForTarget_Thunk,self,self+DD_SENTENCE);guest_call(ctx,PSO3_TWindowDD_CloseAllWindows,self);
}

/* TLOC fields (named in readability round 3). */
enum {
    TLOC_OWNER_SLOT = 0x1C,   /* embedded owner-slot sub-object (passed by address) */
};

/** 800996D4 PSO3_TLOC_ListClear_Update (24 instructions). */
void port_TLOC_ListClear_Update(CPUState* ctx){
    u32 owner=ctx->gpr[3]+TLOC_OWNER_SLOT;if(!guest_call(ctx,PSO3_TLOC_Start_GetOwnerSlotThunk,owner))return;
    u32 t=guest_call(ctx,PSO3_TLOC_ListClear_GetTarget,owner);u32 v=g_u32(ctx,t+PLAYER_LOCKON_TARGET);ctx->gpr[0]=v;if(!v)return;
    t=guest_call(ctx,PSO3_TLOC_ListClear_GetTarget,owner);guest_call(ctx,PSO3_TLOC_ListClear_MarkDone,g_u32(ctx,t+PLAYER_LOCKON_TARGET)+LOCKON_LIST);
}

/** 80178788 PSO3_TWindowSubComCardList_Update (24 instructions). */
void port_TWindowSubComCardList_Update(CPUState* ctx){
    u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowMenu_Update);if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,self))return;
    if(guest_call(ctx,PSO3_WinList_HandlePageInput,g_u32(ctx,self+0x98))){guest_call(ctx,PSO3_TWindowMenu_SetCursorClamped,self,0);guest_call(ctx,PSO3_TWindowSubComCardList_RebuildPage,self);}
}

/** 80198C4C PSO3_TWindowEffectLight_GetAlpha (24 instructions). Fade from the signed frame counter, single precision. The frame counter is converted with the 2^52 bias trick (int to double). */
void port_TWindowEffectLight_GetAlpha(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x10);s32 t=g_s16(ctx,self+EFFECTLIGHT_FRAMES);u32 lo=(u32)t^0x80000000u;
    g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,lo);ctx->gpr[0]=lo;ctx->gpr[4]=(u32)t;ctx->gpr[3]=0x80410000u;
    union{u64 u;f64 d;}m={((u64)g_u32(ctx,POOL_ALPHA_MAGIC)<<32)|g_u32(ctx,0x80411A64u)},x={((u64)0x43300000u<<32)|lo};
    f64 f3=g_f32(ctx,F32_FADE_NEG_ONE),f1=g_f32(ctx,F32_FADE_SCALE),f4=g_f32(ctx,F32_UNSIGNED_MAGIC),f2,f0,r;
    set_fpr(ctx,3,f3);set_fpr(ctx,1,f1);set_fpr(ctx,4,f4);
    f2=(f32)(x.d-m.d);f2=(f32)(f3*f2);set_fpr(ctx,2,f2);f0=g_f32(ctx,F32_FADE_OFFSET);set_fpr(ctx,0,f0);
    if(ppc_fma(ctx,f2,f1,f0,true,false,false,&r)){ctx->fpr[0]=ctx->ps1[0]=r;}
    set_fpr(ctx,1,(f32)(f4*ctx->fpr[0]));guest_call(ctx,SDK___cvt_fp2unsigned);port_frame_leave(ctx,0x10);
}

/** 8016C780 PSO3_TWindowMenu_Create (24 instructions). */
void port_TWindowMenu_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5];guest_call(ctx,PSO3_Global_Store3At4B,b);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x98);
    if(p)p=guest_call(ctx,PSO3_TWindowMenu_Ctor,p,b,c,a);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 8017D320 PSO3_TWindowMainMenu_GetCounterIfEntry (24 instructions). Only for main-menu entry0x20. */
void port_TWindowMainMenu_GetCounterIfEntry(CPUState* ctx){
    u32 self=ctx->gpr[3];if((s32)guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+0x38))!=MAINMENU_ENTRY_COUNTER){ctx->gpr[3]=0;return;}
    u32 c=guest_call(ctx,PSO3_TWindowMainMenu_GetCounter7c,g_u32(ctx,self+0x38)),t=guest_call(ctx,PSO3_Table_TestFlag10,g_u32(ctx,self+0x38),c);ctx->gpr[0]=t-1;ctx->gpr[3]=t!=0;
}

/* TWindowMessageLog fields (named in readability round 3). */
enum {
    LOG_SCROLL_RANGE = 0x94,   /* scroll range object (pair), allocated in the constructor */
};

/** 80170700 PSO3_TWindowMessageLog_ClampScroll (24 instructions). Range {min, height-margin} in the original frame. */
void port_TWindowMessageLog_ClampScroll(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    g_w32(ctx,sp+STK_RANGE_MIN,g_u32(ctx,F32_LOG_SCROLL_MIN));f64 h=g_f32(ctx,self+MSGLOG_HEIGHT),m=g_f32(ctx,F32_LOG_MARGIN);
    union{f32 f;u32 u;}hi={(f32)(h-m)};g_w32(ctx,sp+STK_RANGE_MAX,hi.u);set_fpr(ctx,1,h);set_fpr(ctx,0,hi.f);
    if(guest_call(ctx,PSO3_Float_ClampGap,g_u32(ctx,self+LOG_SCROLL_RANGE),self+WIN_SCROLL_X,sp+STK_RANGE_MIN)){set_fpr(ctx,0,g_f32(ctx,self+MSGLOG_SCROLL_B));g_w32(ctx,self+MSGLOG_SCROLL_A,g_u32(ctx,self+MSGLOG_SCROLL_B));}
    port_frame_leave(ctx,0x20);
}

/* TShopSequence fields (named in readability round 3). */
enum {
    SHOPSEQ_MESSAGE_WINDOW = 0x28,   /* -> message/text window, closed then deleted via vtable */
};

/** 8012EC38 PSO3_Window_CloseViaThunk7Alt (24 instructions). Closes the text window, then deletes the owner via its vtable. */
void port_Window_CloseViaThunk7Alt(CPUState* ctx){
    u32 self=ctx->gpr[3],o=g_u32(ctx,self+SHOPSEQ_MESSAGE_WINDOW);ctx->gpr[3]=o;if(!o)return;
    guest_call(ctx,PSO3_Window_CloseViaThunk7,o);o=g_u32(ctx,self+SHOPSEQ_MESSAGE_WINDOW);
    if(o){u32 fn=g_u32(ctx,g_u32(ctx,o)+8);ctx->gpr[12]=fn;ctx->ctr=fn;guest_call(ctx,fn,o,1);}
    ctx->gpr[0]=0;g_w32(ctx,self+SHOPSEQ_MESSAGE_WINDOW,0);
}

/** 8027F6D8 PSO3_TCDeckEdit_SubMenu_SelectKind_Dtor (24 instructions). Closes the global kind window first. */
void port_TCDeckEdit_SubMenu_SelectKind_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WIN_VTABLE,VTABLE_TCDeckEdit_SubMenu_SelectKind);guest_call(ctx,PSO3_UI_CloseWindow4194);guest_call(ctx,PSO3_TObject_Dtor,self,0);
    if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/* TWindowMenuInfomation fields (named in readability round 3). */
enum {
    WIN_VTABLE_PTR = 0x18,   /* u32 secondary vtable pointer of the window */
};

/** 8016F5B8 PSO3_TWindowMenuInfomation_Create (24 instructions). In-place construction. */
void port_TWindowMenuInfomation_Create(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TWindowAdditionEx_Ctor,self,G_WINDOWMENUINFOMATION_POS,4,a);
    g_w32(ctx,self+WIN_VTABLE_PTR,G_VTABLE_TWINDOWMENUINFOMATION);guest_call(ctx,PSO3_TWindowMenuInfomation_Ctor,self,b);ctx->gpr[3]=self;
}

/** 801C51A4 PSO3_TWindowDD_Dtor (24 instructions). Closes all word-select windows first. */
void port_TWindowDD_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],flag=ctx->gpr[4];if(!self)return;
    g_w32(ctx,self+WIN_VTABLE,VTABLE_TWindowDD);ctx->gpr[4]=0x80470000u;guest_call(ctx,PSO3_TWindowDD_CloseAllWindows);guest_call(ctx,PSO3_TObject_Dtor,self,0);
    if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,self);ctx->gpr[3]=self;
}

/** 8014E1F8 PSO3_List_FindInactive16 (24 instructions). First of 16 0x18-byte records at 804AC800 without bit0. */
void port_List_FindInactive16(CPUState* ctx){
    u32 p=G_RUMBLE_FIELDS;for(u32 i=0;i<16;++i,p+=0x18)if(!guest_call(ctx,PSO3_Object_GetByte0Bit0,p)){ctx->gpr[3]=p;return;}
    ctx->gpr[3]=0;
}

/** 80170CAC PSO3_TWindowMessageLog_Create (24 instructions). */
void port_TWindowMessageLog_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],c=ctx->gpr[5];guest_call(ctx,PSO3_Params8045bcf4_Set,ctx->gpr[4],0x1E);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x9C);
    if(p)p=guest_call(ctx,PSO3_TWindowMessageLog_Ctor,p,a,c);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 801CA2F8 PSO3_Sub6x74_WordSelect (24 instructions). Swaps the packet, then posts it as a phrase. */
void port_Sub6x74_WordSelect(CPUState* ctx){
    u32 pkt=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16And32_Alt12);u32 on=g_u32(ctx,G_TEXTTBL_ENTRIES);ctx->gpr[0]=on;if(!on)return;
    u32 from=g_u16(ctx,pkt+2),me=g_u32(ctx,G_GAME_HUD_SEAT);ctx->gpr[0]=me;ctx->gpr[3]=from;
    if(from!=me)guest_call(ctx,PSO3_Object_StoreFieldIfState,pkt+4);
    guest_call(ctx,PSO3_TWindowDD_BuildPlayerNameList);guest_call(ctx,PSO3_WordSelect_BuildAndPostPhrase,pkt+4,g_u16(ctx,pkt+2));
}

/* TWindowPart parts table fields (named in readability round 3). */
enum {
    WPARTS_FACES = 0x34,   /* part[12] array of face parts (SetFlagAndRectAlt target) */
};

/** 80152A5C PSO3_TWindowPart_SetFlagAndRectAlt_Thunk (25 instructions). Part[index] from a four-byte descriptor. */
void port_TWindowPart_SetFlagAndRectAlt_Thunk(CPUState* ctx){
    u32 d=ctx->gpr[4],off=ctx->gpr[5]<<2,part=g_u32(ctx,g_u32(ctx,ctx->gpr[3]+4)+off+WPARTS_FACES);
    guest_call(ctx,PSO3_Ui_SetTwoFloatsFromShorts,part,g_u8(ctx,d+1),g_u8(ctx,d+2));u32 b=g_u8(ctx,d+3);ctx->gpr[0]=b;
    guest_call(ctx,PSO3_TWindowPart_SetFlagAndRectAlt,part,(u32)g_s8(ctx,d),b&1,(b>>1)&1);
}

/** 80279F34 PSO3_TCDeckEdit_MainMenu_IsDirtyViaThunk (25 instructions). */
void port_TCDeckEdit_MainMenu_IsDirtyViaThunk(CPUState* ctx){
    u32 self=ctx->gpr[3],r=guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty_Thunk)||guest_call(ctx,PSO3_Object_ProcessSub61c,self)||guest_call(ctx,PSO3_TCDeckEdit_GetCardObjViaThunk2,self,0);ctx->gpr[3]=r;
}

/** 801754A4 PSO3_Window_GetCurrentEntry_Thunk4 (25 instructions). Refills the com card when the selection changes. */
void port_Window_GetCurrentEntry_Thunk4(CPUState* ctx){
    u32 card=ctx->gpr[4],last=ctx->gpr[5],arg=ctx->gpr[6];if(!ctx->gpr[3]||!card)return;
    u32 e=guest_call(ctx,PSO3_Window_GetCurrentEntry),prev=g_u32(ctx,last);ctx->gpr[0]=prev;ctx->gpr[4]=e;if(e==prev)return;
    g_w32(ctx,last,e);guest_call(ctx,PSO3_TWindowComCard_FillRoomEntryViaThunkA,card,e,arg);
}

/** 801701D0 PSO3_TWindowMessage_New (25 instructions). */
void port_TWindowMessage_New(CPUState* ctx){
    u32 a=ctx->gpr[3],c=ctx->gpr[5],d=ctx->gpr[6];guest_call(ctx,PSO3_Params8045bcf4_Set,ctx->gpr[4],c);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x94);
    if(p)p=guest_call(ctx,PSO3_TWindowMessage_Ctor,p,a,c,d);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 8027E1B8 PSO3_TCDeckEdit_MainMenu_IsDirtyViaThunk2 (25 instructions). */
void port_TCDeckEdit_MainMenu_IsDirtyViaThunk2(CPUState* ctx){
    u32 self=ctx->gpr[3],r=guest_call(ctx,PSO3_Object_CheckRange61c)&&!guest_call(ctx,PSO3_TCDeckEdit_GetCardObjViaThunk2,self,0)&&!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty_Thunk,self);ctx->gpr[3]=r;
}

/** 801C9940 PSO3_TWindowDD_GetLayoutMode (25 instructions). 1 in sub0/0x12, 0 in sub0xF, else 2 or3. */
void port_TWindowDD_GetLayoutMode(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 sub=(s32)guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);
    if(sub==0||sub==0x12){ctx->gpr[3]=1;return;}if(sub==0xF){ctx->gpr[3]=0;return;}
    u32 v=g_u32(ctx,self+DD_LAYOUT_FLAG);ctx->gpr[0]=v-1;ctx->gpr[3]=(v!=0)+2;
}

/** 801C8418 PSO3_ShortList_GetAt (25 instructions). Signed halfword at index, -1 out of range. */
void port_ShortList_GetAt(CPUState* ctx){
    s32 i=(s32)ctx->gpr[4];u32 rec=guest_call(ctx,PSO3_Table_GetRecord8),r=0xFFFFFFFFu;
    if(rec&&i>=0){s32 n=(s32)g_u32(ctx,rec+4);ctx->gpr[0]=(u32)n;if(i<n){ctx->gpr[0]=(u32)i<<1;r=(u32)g_s16(ctx,g_u32(ctx,rec)+((u32)i<<1));}}
    ctx->gpr[3]=r;
}

/** 8004D7D0 PSO3_TaskList_PopFront_Thunk (25 instructions). Marks and finishes the current task, then pops it. */
void port_TaskList_PopFront_Thunk(CPUState* ctx){
    u32 t=g_u32(ctx,G_SCRB_FS_TASK);ctx->gpr[3]=t;
    if(t){u32 done=g_u32(ctx,t+0x34);ctx->gpr[3]=done;if(done){ctx->gpr[0]=1;g_w32(ctx,done,1);}
        t=g_u32(ctx,G_SCRB_FS_TASK);u32 fn=g_u32(ctx,t+0x40);ctx->gpr[3]=t;ctx->gpr[12]=fn;
        if(fn){ctx->ctr=fn;guest_call(ctx,fn,t+0x44);}}
    guest_call(ctx,PSO3_TaskList_PopFront);ctx->gpr[0]=0;g_w32(ctx,G_SCRB_FS_STATE,0);
}

/** 80154498 PSO3_TWindowComCard_CreateForSlot (25 instructions). */
void port_TWindowComCard_CreateForSlot(CPUState* ctx){
    u32 pos=ctx->gpr[3],slot=guest_call(ctx,PSO3_Lobby_GetPlayerSlot,ctx->gpr[4]);if(!slot){ctx->gpr[3]=0;return;}
    u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x64);if(p)p=guest_call(ctx,PSO3_TWindowComCard_Ctor,p,pos,slot);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/* cancel sound SE_CANCEL and WINF_CANCELLED unless WINF_NO_CANCEL is set or `fn` says the window is locked */
static void cancel34(CPUState* ctx,u32 fn){
    u32 self=ctx->gpr[3],f=g_u16(ctx,self+WIN_FLAGS)&WINF_NO_CANCEL;ctx->gpr[0]=f;if(f)return;if(guest_call(ctx,fn))return;
    guest_call(ctx,PSO3_SE_Play_80130608,SE_CANCEL,0,0,0);u32 h=g_u16(ctx,self+WIN_FLAGS)|WINF_CANCELLED;g_w16(ctx,self+WIN_FLAGS,h);ctx->gpr[0]=h;
}

/** 8016DDA0 PSO3_TVerticalMenuWindow_OnCancel (25 instructions). */
void port_TVerticalMenuWindow_OnCancel(CPUState* ctx){cancel34(ctx,PSO3_Field74_Bit1);}

/** 8016EC6C PSO3_TWindow_CopyEntryStrAllocAlt (25 instructions). Fills the next entry while any are left. */
void port_TWindow_CopyEntryStrAllocAlt(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6];s32 i=g_s16(ctx,self+WIN_FILL_INDEX),n=g_s16(ctx,self+WIN_ENTRY_COUNT);ctx->gpr[0]=(u32)n;
    if(i>=n){ctx->gpr[4]=(u32)i;return;}
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)i);guest_call(ctx,PSO3_Str_CopyAlloc256Alt,e,a,b,c);
    u32 next=(u32)g_s16(ctx,self+WIN_FILL_INDEX)+1;g_w16(ctx,self+WIN_FILL_INDEX,next);ctx->gpr[0]=next;
}

/** 8017113C PSO3_TWindowMessagePage_Create (25 instructions). */
void port_TWindowMessagePage_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],c=ctx->gpr[5],d=ctx->gpr[6];guest_call(ctx,PSO3_Params8045bcf4_Set,ctx->gpr[4],c);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x9C);
    if(p)p=guest_call(ctx,PSO3_TWindowMessagePage_Ctor,p,a,c,d);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 80154434 PSO3_TWindowComCard_Create2 (25 instructions). Record index into a0x90 stride table. */
void port_TWindowComCard_Create2(CPUState* ctx){
    u32 pos=ctx->gpr[3];s32 i=(s32)ctx->gpr[4];if(i<0){ctx->gpr[3]=0;return;}
    u32 rec=ctx->gpr[5]+(u32)i*0x90,p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x64);if(p)p=guest_call(ctx,PSO3_TWindowComCard_Ctor,p,pos,rec);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/* TWindowMessageYesNo fields (named in readability round 3). */
enum {
    YESNO_SECOND_WINDOW = 0x24,   /* second window, kept one priority step in front */
};

/** 801945C4 PSO3_TWindowBase_SetPriorityAndReinsertViaThunk (25 instructions). Second window one step in front. */
void port_TWindowBase_SetPriorityAndReinsertViaThunk(CPUState* ctx){
    u32 self=ctx->gpr[3];f64 pri=ctx->fpr[1];u32 w=g_u32(ctx,self+YESNO_CONFIRM_TARGET);ctx->gpr[3]=w;if(w)guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,w);
    w=g_u32(ctx,self+YESNO_SECOND_WINDOW);ctx->gpr[3]=w;if(!w)return;
    f64 step=g_f32(ctx,F32_PRIORITY_STEP);set_fpr(ctx,0,step);set_fpr(ctx,1,(f32)(pri-step));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,w);
}

/* number text object fields (named in readability round 3). */
enum {
    NUMTXT_VALUE = 0x24,   /* s32 digit value shown by the entry */
};

/** 8015D5CC PSO3_TWindowInputNumber_RefreshDigitEntries (25 instructions). Six decimal digits, least significant first. */
void port_TWindowInputNumber_RefreshDigitEntries(CPUState* ctx){
    u32 self=ctx->gpr[3];s32 v=(s32)g_u32(ctx,self+INPUTNUM_CURRENT);
    for(u32 i=0;i<6;++i){u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,i);s32 d=v-port_div(v,10)*10;ctx->gpr[0]=(u32)d;g_w32(ctx,e+NUMTXT_VALUE,(u32)d);guest_call(ctx,PSO3_Font_MeasureGlyphAdvance);v=port_div(v,10);}
}

/** 80169AB4 PSO3_TWindowMainMenu_CleanupForPlayer (25 instructions). */
void port_TWindowMainMenu_CleanupForPlayer(CPUState* ctx){
    u32 self=ctx->gpr[3],o=g_u32(ctx,self+MAINMENU_CHILD);if(o)guest_call(ctx,PSO3_Object_Clear1cBit0,o);
    u32 f=g_u32(ctx,self+MMENU_FLAGS)&~3u;g_w32(ctx,self+MMENU_FLAGS,f);ctx->gpr[0]=f;
    guest_call(ctx,PSO3_TWindowMainMenu_CloseSubWindows,self);guest_call(ctx,PSO3_TWindowMainMenu_DeleteSubWindow,self);guest_call(ctx,PSO3_TWindowMainMenu_CloseMenu,self);guest_call(ctx,PSO3_TObjPlayer_GetBySlot_Thunk6,g_u32(ctx,self+MMENU_PLAYER));
}

/** 8017ACA4 PSO3_TWindowSubShortCutList_Create (25 instructions). */
void port_TWindowSubShortCutList_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4];guest_call(ctx,PSO3_Params8045bbdc_Set,G_SHORTCUT_LIST_WINDOW_PARAMS,4);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x90);
    if(p)p=guest_call(ctx,PSO3_TWindowSubShortCutList_Ctor,p,a,b);ctx->gpr[0]=p;ctx->gpr[3]=p;
}

/** 802A03C8 PSO3_TWindow_ResetAndClampWithFilter (25 instructions). */
void port_TWindow_ResetAndClampWithFilter(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6],d=ctx->gpr[7];
    guest_call(ctx,PSO3_TWindow_SelectedEntryArg_Thunk);guest_call(ctx,PSO3_TWindow_ResetEntries,self);guest_call(ctx,PSO3_CardSort_TestRecordAgainstFilter,self,a,b,c,d);guest_call(ctx,PSO3_TWindowMenu_ClampCursorToValid,self);
}

/** 8016ED2C PSO3_TWindowChoiceSetting_PlaySEOnFlag (25 instructions). */
void port_TWindowChoiceSetting_PlaySEOnFlag(CPUState* ctx){cancel34(ctx,PSO3_TWindowChoiceSetting_GetFlag2);}

/* TWindowMainMenu fields (named in readability round 3). */
enum {
    SCROLLMENU_PARENT = 0x24,   /* ptr: parent main menu window (scrolling option menu object) */
    SCROLLMENU_PLAYER = 0x20,   /* u32: player index (main menu +0x60 passed on) */
    SCROLLMENU_WINDOW = 0x28,   /* ptr: the scrolling menu window built by BuildScrollingWindow */
    SCROLLMENU_SUBMENU = 0x2C,   /* ptr: option sub menu window (0 when none) */
    SCROLLMENU_STATE = 0x1C,   /* u8: update state machine step (0..5) */
};

/** 8017A368 PSO3_TWindowMainMenu_CreateScrollingWindow (25 instructions). */
void port_TWindowMainMenu_CreateScrollingWindow(CPUState* ctx){
    u32 self=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);
    g_w32(ctx,self+WIN_VTABLE,0x8045C360u);g_w32(ctx,self+SCROLLMENU_PARENT,a);g_w32(ctx,self+SCROLLMENU_PLAYER,b);g_w32(ctx,self+SCROLLMENU_WINDOW,guest_call(ctx,PSO3_TWindowMainMenu_BuildScrollingWindow,self));
    g_w32(ctx,self+SCROLLMENU_SUBMENU,0);g_w8(ctx,self+SCROLLMENU_STATE,0);ctx->gpr[0]=0;ctx->gpr[3]=self;
}

/** 8016E398 PSO3_TWindowMenu_DrawCursorBarIfSelectable (26 instructions). Hidden while flag0x80 is set. */
void port_TWindowMenu_DrawCursorBarIfSelectable(CPUState* ctx){
    u32 self=ctx->gpr[3],out=ctx->gpr[4],h=g_u16(ctx,self+WIN_FLAGS)&WINF_NO_CURSOR;ctx->gpr[0]=h;if(h)return;
    u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,(u32)g_s16(ctx,self+WIN_CURSOR));
    if(guest_call(ctx,PSO3_TWindowMenu_Entry_IsSelectable)){u32 f=guest_call(ctx,PSO3_Field74_Bit1,self);guest_call(ctx,PSO3_TWindowMenu_DrawCursorBar,out,e,f);}
}
