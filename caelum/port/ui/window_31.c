/* Batch31: window entry/flag thunks, menu constructors, gauges, auction layers and render-list helpers. */
#include "port.h"

/* Field offsets used below (this = r3). */
enum{
    WINDOW_BASE_SUB=0x1C,        /* embedded sub-object passed to GetFlag/GetCurrentEntry/pad helpers */
    WINDOW_SELECTED_INDEX=0x78,  /* s16 selected entry index (menu windows) */
    WINDOW_ENTRY_INDEX=0x90,     /* s16 entry index */
    AUCTION_LAYER_BYTE=0x32,     /* u8 layer id written before EnsureLayers */
    RENDERLIST_SLOTS=0x20,       /* 24 u32 slots */
    RENDERLIST_COUNT=0x80        /* u32 slot count */
};

/** 8009BB4C PSO3_TLOC_ListClear_MarkDone_Thunk (8 instructions). Arguments pass through. */
void port_TLOC_ListClear_MarkDone_Thunk(CPUState* ctx){guest_call(ctx,PSO3_TLOC_ListClear_MarkDone);}

/** 80151084 PSO3_Rand_SelectValue_Thunk (8 instructions). */
void port_Rand_SelectValue_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Rand_SelectValue);}

/** 80152CD4 PSO3_TWindow_GetEntry_Thunk5 (9 instructions). */
void port_TWindow_GetEntry_Thunk5(CPUState* ctx){ctx->gpr[4]+=5;guest_call(ctx,PSO3_TWindowBase_GetEntry);}

/** 80152A38 PSO3_TWindow_GetEntry_Thunk8 (9 instructions). */
void port_TWindow_GetEntry_Thunk8(CPUState* ctx){ctx->gpr[4]+=0xD;guest_call(ctx,PSO3_TWindowBase_GetEntry);}

/** 80152C8C PSO3_TWindow_GetEntry_Thunk7 (9 instructions). */
void port_TWindow_GetEntry_Thunk7(CPUState* ctx){ctx->gpr[4]+=1;guest_call(ctx,PSO3_TWindowBase_GetEntry);}

/** 80152CB0 PSO3_TWindow_GetEntry_Thunk6 (9 instructions). */
void port_TWindow_GetEntry_Thunk6(CPUState* ctx){ctx->gpr[4]+=9;guest_call(ctx,PSO3_TWindowBase_GetEntry);}

/** 801519E8 PSO3_TWindowBase_GetFlag4_Thunk (9 instructions). Flags of the base at +0x1C. */
void port_TWindowBase_GetFlag4_Thunk(CPUState* ctx){guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,ctx->gpr[3]+WINDOW_BASE_SUB));}

/** 801519C4 PSO3_TWindowBase_GetFlag2_Thunk2 (9 instructions). */
void port_TWindowBase_GetFlag2_Thunk2(CPUState* ctx){guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,ctx->gpr[3]+WINDOW_BASE_SUB));}

/** 8016C874 PSO3_TWindowMenu_CreateWithScroll_Thunk (9 instructions). */
void port_TWindowMenu_CreateWithScroll_Thunk(CPUState* ctx){ctx->gpr[6]=4;guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll);}

/** 8030C2A8 PSO3_TWindowBase_GetFlag4ViaThunk (9 instructions). */
void port_TWindowBase_GetFlag4ViaThunk(CPUState* ctx){guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,ctx->gpr[3]+WINDOW_BASE_SUB));}

/** 80289A40 PSO3_TCDeckEdit_SubMenu_SelectChara_GetSelectedChara (9 instructions). */
void port_TCDeckEdit_SubMenu_SelectChara_GetSelectedChara(CPUState* ctx){ctx->gpr[4]=4;guest_call(ctx,PSO3_TCDeckEdit_SelectChara_GetVisible);}

/** 8012EFD8 PSO3_TShopSequence_OpenShortcutUi (9 instructions). The second call takes the first's r3. */
void port_TShopSequence_OpenShortcutUi(CPUState* ctx){guest_call(ctx,PSO3_ShortCut_Call15481cIfActive);guest_call(ctx,PSO3_Object_ClearStateBitsC);}

/** 8012F018 PSO3_TShopSequence_CloseShortcutUi (9 instructions). */
void port_TShopSequence_CloseShortcutUi(CPUState* ctx){guest_call(ctx,PSO3_Object_SetStateBit6);guest_call(ctx,PSO3_ShortCut_Call1547d4IfActive);}

/** 80169C5C PSO3_TWindowMainMenu_IsCursorResetFlag (9 instructions). */
void port_TWindowMainMenu_IsCursorResetFlag(CPUState* ctx){ctx->gpr[4]=4;guest_call(ctx,PSO3_GameData_TestFlags10);}

/** 8016C7E0 PSO3_TWindowMenu_Create4 (9 instructions). */
void port_TWindowMenu_Create4(CPUState* ctx){ctx->gpr[5]=4;guest_call(ctx,PSO3_TWindowMenu_Create);}

/** 801519A0 PSO3_Window_GetCurrentEntry_Thunk3 (9 instructions). */
void port_Window_GetCurrentEntry_Thunk3(CPUState* ctx){guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,ctx->gpr[3]+WINDOW_BASE_SUB));}

/** 80174B58 PSO3_TWindowStatus_DrawGaugeDefault (10 instructions). Gauge style 803F3548. */
void port_TWindowStatus_DrawGaugeDefault(CPUState* ctx){ctx->gpr[5]=G_TWINDOWSTATUS_GAUGE_DEFAULT_PARAMS;guest_call(ctx,PSO3_TWindowStatus_DrawGauge);}

/** 801AC8B4 PSO3_TWindowPartyStatus_DrawGauge (10 instructions). Gauge style 80412684. */
void port_TWindowPartyStatus_DrawGauge(CPUState* ctx){ctx->gpr[5]=G_PARTY_STATUS_GAUGE_PARAMS;guest_call(ctx,PSO3_TWindowStatus_DrawGauge);}

/** 80153420 PSO3_TWindow_GetEntryAndWEntry1C_Thunk (10 instructions). Signed index at +0x90. */
void port_TWindow_GetEntryAndWEntry1C_Thunk(CPUState* ctx){ctx->gpr[4]=(u32)g_s16(ctx,ctx->gpr[3]+WINDOW_ENTRY_INDEX);guest_call(ctx,PSO3_TWindowBase_GetEntry);guest_call(ctx,PSO3_WEntry_Get1C);}

/** 8016D1F8 PSO3_TWindow_SelectedEntryArg (10 instructions). Signed index at +0x78. */
void port_TWindow_SelectedEntryArg(CPUState* ctx){ctx->gpr[4]=(u32)g_s16(ctx,ctx->gpr[3]+WINDOW_SELECTED_INDEX);guest_call(ctx,PSO3_TWindowBase_GetEntry);guest_call(ctx,PSO3_WEntry_Get1C);}

/** 801C98AC PSO3_TWindowDD_IsConfirmPressed (10 instructions). Pad state at +0x1C, button4. */
void port_TWindowDD_IsConfirmPressed(CPUState* ctx){ctx->gpr[4]=4;ctx->gpr[3]+=WINDOW_BASE_SUB;guest_call(ctx,PSO3_Pad_IsPressedWithStickOrPad);}

/** 802852AC PSO3_AuctionUi_EnsureLayers_ThunkB (10 instructions). Layer mode7. */
void port_AuctionUi_EnsureLayers_ThunkB(CPUState* ctx){ctx->gpr[0]=7;g_w8(ctx,ctx->gpr[3]+AUCTION_LAYER_BYTE,7);guest_call(ctx,PSO3_AuctionUi_EnsureLayers_Thunk);}

/** 80285284 PSO3_AuctionUi_EnsureLayers_ThunkA (10 instructions). Layer mode5. */
void port_AuctionUi_EnsureLayers_ThunkA(CPUState* ctx){ctx->gpr[0]=5;g_w8(ctx,ctx->gpr[3]+AUCTION_LAYER_BYTE,5);guest_call(ctx,PSO3_AuctionUi_EnsureLayers_Thunk);}

/** 80152D9C PSO3_TWindowPart_SetScaledRect_Thunk2 (10 instructions). */
void port_TWindowPart_SetScaledRect_Thunk2(CPUState* ctx){guest_call(ctx,PSO3_TWindowPart_SetScaledRect_Thunk,g_u32(ctx,g_u32(ctx,ctx->gpr[3]+4)));}

/** 8016EA1C PSO3_TWindow_GetEntry_Thunk4 (10 instructions). */
void port_TWindow_GetEntry_Thunk4(CPUState* ctx){ctx->gpr[4]=(u32)g_s16(ctx,ctx->gpr[3]+WINDOW_SELECTED_INDEX);guest_call(ctx,PSO3_TWindowBase_GetEntry);guest_call(ctx,PSO3_Object_Get1cC);}

/** 80175264 PSO3_TWindowSubComCardList_CreateAtLayout (10 instructions). Layout widget0x8D. */
void port_TWindowSubComCardList_CreateAtLayout(CPUState* ctx){guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x8D);guest_call(ctx,PSO3_TWindowSubComCardList_Create);}

/** 8005BC6C PSO3_TItem_ShiftUiVerticesAndSync (11 instructions). */
void port_TItem_ShiftUiVerticesAndSync(CPUState* ctx){ctx->gpr[7]=1;guest_call(ctx,PSO3_Ui2D_ShiftVertices_80149798,g_u32(ctx,ctx->gpr[3]+4));guest_call(ctx,SDK_PPCSync);}

/* TWindowMainMenu fields (named in readability round 3). */
enum {
    MAINMENU_PAGE_LIST = 0x24,   /* ptr: page list */
    MMENU_PLAYER = 0x60,   /* u32: player index (ctor arg) */
};

/** 80169E30 PSO3_TWindowMainMenu_Nop_169840_Thunk (11 instructions). */
void port_TWindowMainMenu_Nop_169840_Thunk(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TWindowMainMenu_Nop_169840,g_u32(ctx,self+MAINMENU_PAGE_LIST),g_u32(ctx,self+MMENU_PLAYER));}

/** 801B6E7C PSO3_TDeferredRenderList_Clear (11 instructions). 24 slots at +0x20 and the count at +0x80. */
void port_TDeferredRenderList_Clear(CPUState* ctx){
    u32 self=ctx->gpr[3];for(u32 i=0;i<0x18;++i)g_w32(ctx,self+RENDERLIST_SLOTS+i*4,0);g_w32(ctx,self+RENDERLIST_COUNT,0);
    ctx->gpr[0]=0;ctx->gpr[4]=0x60;ctx->gpr[5]=0;ctx->ctr=0;
}

/* TWindowMainMenu1P fields (named in readability round 3). */
enum {
    MMENU_FLAGS = 0x58,   /* u32: bit 1 = active, bit 2 = busy */
};

/** 801833C8 PSO3_TWindowMainMenu1P_ForwardSlot8IfFlag1 (11 instructions). */
void port_TWindowMainMenu1P_ForwardSlot8IfFlag1(CPUState* ctx){if(g_u32(ctx,ctx->gpr[3]+MMENU_FLAGS)&1)guest_call(ctx,PSO3_TWindowMainMenu_CleanupForPlayer);}
