/* Retail lobby duel tables. One PAL guest ABI for every source disc.
 * Inherited DeckMap/Mem_Zero names below actually describe E4/E5 table traffic. */
#include "port.h"
#include <math.h>
enum { SeatMask=0xAC, UiState=0xBC, Flags=0xC0, Kind=0xC4, TableNo=0xC8,
       Spin=0xCC, SpinTarget=0xD0, LocalSeat=0xD4, Roster=0xD8, Prompt=0xDC };
/* Table object (TObjLobbyTable) fields below 0xAC, from TObjFieldBase. */
enum { TBL_VTABLE=0x18, TBL_TEXLIST=0x24, TBL_MODEL=0x34, TBL_POS_X=0x38, TBL_POS_Z=0x40,
       TBL_YAW=0x60, PLAYER_POS_X=0x38 /* TObjPlayer position x */,
       PLAYER_ID_DB0=0xDB0 /* TObjPlayer room/guild id */, NET_DECK_CALLBACK=0xDCE8 /* net protocol object: roster callback */,
       NJ_OBJ_MODEL=4, NJ_OBJ_CHILD=0x2C, NJ_OBJ_SIBLING=0x30, TBL_DATA_KIND=0x84, TBL_DATA_TABLE_NO=0x88 };
/* E4/E5 roster packet: 4-byte header, then 4 entries of 8 bytes (status u16 at +0, guild card u32 at +4). */
enum { PKT_STATUS=4, PKT_GUILD_CARD=8, PKT_ENTRY_SIZE=8 };
/* Offsets from r13 (small-data globals). */
enum { SD_LOCAL_SLOT=-0x5BB8,     /* s32 local player slot (GAME_HUD_SEAT) */
       SD_ACTIVE_TABLE=-0x40D8,   /* the table that currently owns the local player */
       SD_DWELL_TIMER=-0x40E0,    /* frames spent in the seat / waiting for others */
       SD_NET_PROTOCOL=-0x59B0,   /* active network protocol object (0 offline) */
       SD_TABLE_BIN=-0x40DC,      /* bin model holding the table model and texlist */
       SD_PARENT_OBJ=-0x5054 };   /* parent object passed to the table constructor */
/* Float constants (offsets from r2). */
enum { KC_F32_241_0=-0x3698,      /* f32 241.0: popup window width/arg */
       KC_F32_32300_0=-0x3694,    /* f32 32300.0: roster window priority */
       KC_F32_0_0=-0x3690,        /* f32 0.0: seat probe Y */
       KC_F32_400_0=-0x368C,      /* f32 400.0 */
       KC_F32_20_0=-0x3688,       /* f32 20.0 */
       KC_F32_7_5=-0x3684 };      /* f32 7.5: seat probe radius */
/* Stack slot in port_Lobby_ConfirmLeaveSeat: the declining player's slot. */
enum { STK_DECLINE_SLOT=8 };
/* UiState values (self+UiState). */
enum { UI_IDLE=0, UI_ASK=1, UI_ACCEPTED_WAIT=3, UI_ALL_ACCEPTED=4, UI_DECLINED=5, UI_ALONE=6 };
static u32 sd(CPUState*ctx,s32 off){return ctx->gpr[13]+(u32)off;}
static float kc(CPUState*ctx,s32 off){return g_f32(ctx,ctx->gpr[2]+(u32)off);}
static void wf(CPUState*ctx,u32 p,float f){union{float f;u32 u;}v={f};g_w32(ctx,p,v.u);}
static void fp(CPUState*ctx,int n,double f){ctx->fpr[n]=f;ctx->ps1[n]=f;}
static u32 vf(CPUState*ctx,u32 p,u32 off){return g_u32(ctx,g_u32(ctx,p+TBL_VTABLE)+off);}

/* PSO3_Net_Cmd_UpdateDeckMap, 800918D4, 8 instructions: deliver E4 to active table. */
void port_Net_Cmd_UpdateDeckMap(CPUState*ctx){guest_call(ctx,PSO3_TObjLobbyTable_BuildSeatMenuAndConfirm,ctx->gpr[3]);}

/* PSO3_NetRcv_E4_UpdateDeckMap, 800F1914, 30 instructions: copy, endian-fix,
 * and deliver the 36-byte table roster through the registered protocol callback. */
void port_NetRcv_E4_UpdateDeckMap(CPUState*ctx){
    u32 self=ctx->gpr[3],src=ctx->gpr[4],sp=port_frame_enter(ctx,0x40);
    for(u32 i=0;i<36;i+=4)g_w32(ctx,sp+8+i,g_u32(ctx,src+i));
    guest_call(ctx,PSO3_ByteSwap16At2And32Alt4,sp+8);
    u32 callback=g_u32(ctx,self+NET_DECK_CALLBACK);
    if(callback)guest_call(ctx,callback,sp+8);
    port_frame_leave(ctx,0x40);
}

/* PSO3_ByteSwap16At2And32Alt4, 800F198C, 24 instructions: convert E4 roster. */
void port_ByteSwap16At2And32Alt4(CPUState*ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16AtPlus2_Dup,packet);
    for(u32 i=0;i<4;i++){
        guest_call(ctx,PSO3_ByteSwap16InPlace,packet+PKT_STATUS+PKT_ENTRY_SIZE*i);
        guest_call(ctx,PSO3_ByteSwap16InPlace,packet+6+8*i);
        guest_call(ctx,PSO3_ByteSwap32InPlace,packet+PKT_GUILD_CARD+PKT_ENTRY_SIZE*i);
    }
}
static void send_table(CPUState*ctx,u32 command){
    u32 self=ctx->gpr[3],table=ctx->gpr[4],seat=ctx->gpr[5],flag=ctx->gpr[6];
    u32 sp=port_frame_enter(ctx,0x20);
    guest_call(ctx,SDK_memset,sp+8,0,8);
    g_w8(ctx,sp+8,command);g_w8(ctx,sp+9,flag);g_w16(ctx,sp+10,8);
    g_w16(ctx,sp+12,table);g_w16(ctx,sp+14,seat);
    guest_call(ctx,PSO3_ByteSwap16At2And16Alt22,sp+8);
    guest_call(ctx,vf(ctx,self,0x28),self,sp+8,8);
    port_frame_leave(ctx,0x20);
}
/* PSO3_Mem_Zero_ThunkB, 800F1854, 33 instructions: send E5 confirmation. */
void port_Mem_Zero_ThunkB(CPUState*ctx){send_table(ctx,0xE5);}
/* PSO3_Mem_Zero_ThunkA, 800F19EC, 33 instructions: send E4 join/leave. */
void port_Mem_Zero_ThunkA(CPUState*ctx){send_table(ctx,0xE4);}

/* PSO3_TObjLobbyTable_BuildSeatMenuAndConfirm, 802C0224, 19 instructions:
 * update the active table's roster and then its confirmation window. */
void port_TObjLobbyTable_BuildSeatMenuAndConfirm(CPUState*ctx){
    u32 packet=ctx->gpr[3],table=g_u32(ctx,sd(ctx,SD_ACTIVE_TABLE));
    if(table){guest_call(ctx,PSO3_TObjLobbyTable_BuildSeatMenu,table,packet);
        guest_call(ctx,PSO3_Lobby_ConfirmLeaveSeat,g_u32(ctx,sd(ctx,SD_ACTIVE_TABLE)),packet);}
}
/* PSO3_TObjLobbyTable_FindPlayerByTable, 802C0270, 23 instructions:
 * find a live lobby player by the guild-card number stored at player+DB0. */
void port_TObjLobbyTable_FindPlayerByTable(CPUState*ctx){
    u32 gc=ctx->gpr[3],player=0;
    for(u32 i=0;i<12;i++){player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,i);
        if(player && g_u32(ctx,player+PLAYER_ID_DB0)==gc){ctx->gpr[3]=player;return;}}
    ctx->gpr[3]=0;
}
/* PSO3_TObjLobbyTable_FindPlayerByTableAndId, 802C02CC, 30 instructions:
 * true when the local player's current roster entry has accepted. */
void port_TObjLobbyTable_FindPlayerByTableAndId(CPUState*ctx){
    u32 packet=ctx->gpr[4];
    for(u32 i=0;i<4;i++){
        u32 p=guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTable,g_u32(ctx,packet+PKT_GUILD_CARD+PKT_ENTRY_SIZE*i));
        if(p && (guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,p)&0xFFFF)==g_u32(ctx,sd(ctx,SD_LOCAL_SLOT))
                && g_u16(ctx,packet+PKT_STATUS+PKT_ENTRY_SIZE*i)==2){ctx->gpr[3]=1;return;}
    }ctx->gpr[3]=0;
}
/* PSO3_TObjLobbyTable_FindPlayerByTable_Thunk, 802C0344, 25 instructions:
 * true if every roster player still present locally has accepted. */
void port_TObjLobbyTable_FindPlayerByTable_Thunk(CPUState*ctx){
    u32 packet=ctx->gpr[4];
    for(u32 i=0;i<4;i++)if(guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTable,g_u32(ctx,packet+PKT_GUILD_CARD+PKT_ENTRY_SIZE*i))
            && g_u16(ctx,packet+PKT_STATUS+PKT_ENTRY_SIZE*i)!=2){ctx->gpr[3]=0;return;}
    ctx->gpr[3]=1;
}
/* PSO3_TObjLobbyTable_FindPlayerByTableAndIdAlt, 802C03A8, 29 instructions:
 * find a declining player's local slot, writing it to the third argument. */
void port_TObjLobbyTable_FindPlayerByTableAndIdAlt(CPUState*ctx){
    u32 packet=ctx->gpr[4],out=ctx->gpr[5];
    for(u32 i=0;i<4;i++){
        u32 p=guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTable,g_u32(ctx,packet+PKT_GUILD_CARD+PKT_ENTRY_SIZE*i));
        if(p && g_u16(ctx,packet+PKT_STATUS+PKT_ENTRY_SIZE*i)==3){
            g_w32(ctx,out,guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,p)&0xFFFF);ctx->gpr[3]=1;return;}
    }ctx->gpr[3]=0;
}
/* PSO3_TObjLobbyTable_FindPlayerByTableAndIdAlt2, 802C041C, 27 instructions:
 * true when the roster has no other live player besides this client. */
void port_TObjLobbyTable_FindPlayerByTableAndIdAlt2(CPUState*ctx){
    u32 packet=ctx->gpr[4];
    for(u32 i=0;i<4;i++){
        u32 p=guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTable,g_u32(ctx,packet+PKT_GUILD_CARD+PKT_ENTRY_SIZE*i));
        if(p && (guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,p)&0xFFFF)!=g_u32(ctx,sd(ctx,SD_LOCAL_SLOT))){ctx->gpr[3]=0;return;}
    }ctx->gpr[3]=1;
}
/* PSO3_TObjLobbyTable_ReleaseSeatedPlayer, 802C0488, 23 instructions:
 * release the local player's modal seat lock if this table owns it. */
void port_TObjLobbyTable_ReleaseSeatedPlayer(CPUState*ctx){
    u32 self=ctx->gpr[3],flags=g_u32(ctx,self+Flags);
    if(flags&1){g_w32(ctx,self+Flags,flags&~1u);
        u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,sd(ctx,SD_LOCAL_SLOT)));
        if(p && guest_call(ctx,PSO3_TObj_TestFlag334Bit1,p))guest_call(ctx,PSO3_TObj_GetU16_1C_Thunk3,p);}
}
/* PSO3_ShortCut_Call1547d4ForFlaggedPlayer, 802C04E4, 25 instructions:
 * acquire a modal lock, disabling shortcuts before locking an unlocked player. */
void port_ShortCut_Call1547d4ForFlaggedPlayer(CPUState*ctx){
    u32 self=ctx->gpr[3],flags=g_u32(ctx,self+Flags);
    if(!(flags&1)){g_w32(ctx,self+Flags,flags|1);
        u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,sd(ctx,SD_LOCAL_SLOT)));
        if(p && !guest_call(ctx,PSO3_TObj_TestFlag334Bit1,p)){
            guest_call(ctx,PSO3_ShortCut_Call1547d4IfActive);guest_call(ctx,PSO3_TObjPlayer_GetPosAndU16,p,0xFFFFFFFFu);}}
}

/* PSO3_Lobby_ConfirmLeaveSeat, 802C0548, 226 instructions: choose the native
 * Yes/No, refusal, accepted, all-accepted or waiting-alone popup from E4. */
void port_Lobby_ConfirmLeaveSeat(CPUState*ctx){
    /* Pick the popup state from the roster, then rebuild the prompt window when it changed. */
    u32 self=ctx->gpr[3],packet=ctx->gpr[4],sp=port_frame_enter(ctx,0x20),state;
    if(guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTableAndIdAlt,self,packet,sp+STK_DECLINE_SLOT))state=UI_DECLINED;
    else if(guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTable_Thunk,self,packet))state=UI_ALL_ACCEPTED;
    else if(guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTableAndId,self,packet))state=UI_ACCEPTED_WAIT;
    else if(guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTableAndIdAlt2,self,packet))state=UI_ALONE;
    else state=UI_ASK;
    if(g_u32(ctx,self+UiState)!=state){
        if(g_u32(ctx,self+UiState)==1)guest_call(ctx,PSO3_ShortCut_Call15481cIfActive);
        g_w32(ctx,self+UiState,state);
        int first=!guest_call(ctx,PSO3_WEntry_IsActive_Thunk) && !g_u32(ctx,self+Prompt);
        u32 window=g_u32(ctx,self+Prompt);
        if(!window){window=guest_call(ctx,PSO3_TWindowMessageYesNo_Create,self,g_u32(ctx,sd(ctx,SD_LOCAL_SLOT)));
            g_w32(ctx,self+Prompt,window);}
        else guest_call(ctx,PSO3_Window_Close_Thunk2,window);
        if(g_u32(ctx,self+Prompt)){
            if(state==UI_ASK){
                u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xB7),text=guest_call(ctx,PSO3_Text_GetGroup6,0x76);
                u32 choices=guest_call(ctx,PSO3_Text_GetGroup2,0x4F);
                fp(ctx,1,kc(ctx,KC_F32_241_0));guest_call(ctx,PSO3_Popup_CreateWithYesNo,g_u32(ctx,self+Prompt),choices,text,pos);
                guest_call(ctx,PSO3_TWindowSub_SetMenuCursor,g_u32(ctx,self+Prompt),1);
            }else if(state==UI_DECLINED){
                u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,sp+STK_DECLINE_SLOT));
                if(player){
                    u32 name=guest_call(ctx,vf(ctx,player,0x30),player);
                    u32 format=guest_call(ctx,PSO3_Text_GetGroup6,0x78),buffer=guest_call(ctx,PSO3_StrBuf_GetBase);
                    guest_call(ctx,SDK_sprintf,buffer,format,name);
                    u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xB7);buffer=guest_call(ctx,PSO3_StrBuf_GetBase);
                    fp(ctx,1,kc(ctx,KC_F32_241_0));guest_call(ctx,PSO3_TWindowSub_EnsureSingleItemMenu,g_u32(ctx,self+Prompt),buffer,pos);
                }
            }else{
                u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xB7);
                u32 text=guest_call(ctx,PSO3_Text_GetGroup6,state==UI_ALONE?0x79:state==UI_ACCEPTED_WAIT?0x77:0x7A);
                fp(ctx,1,kc(ctx,KC_F32_241_0));guest_call(ctx,PSO3_TWindowSub_EnsureSingleItemMenu,g_u32(ctx,self+Prompt),text,pos);
            }
        }
        guest_call(ctx,(state==UI_ALONE||state==UI_DECLINED)?PSO3_TObjLobbyTable_ReleaseSeatedPlayer:PSO3_ShortCut_Call1547d4ForFlaggedPlayer,self);
        if(state==UI_ASK)guest_call(ctx,PSO3_ShortCut_Call1547d4IfActive);
        if(first && g_u32(ctx,self+Prompt)){
            guest_call(ctx,PSO3_Window_BeginClose_Thunk2,g_u32(ctx,self+Prompt));
            guest_call(ctx,PSO3_TWindow_ResetOpenState_Thunk,g_u32(ctx,self+Prompt));}
    }
    port_frame_leave(ctx,0x20);
}

/* PSO3_TObjLobbyTable_BuildSeatMenu, 802C08D0, 58 instructions:
 * maintain the roster window in physical seat order; highlight accepted rows. */
void port_TObjLobbyTable_BuildSeatMenu(CPUState*ctx){
    u32 self=ctx->gpr[3],packet=ctx->gpr[4];
    if(!g_u32(ctx,self+Roster)){
        u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xB6);
        g_w32(ctx,self+Roster,guest_call(ctx,PSO3_Heap_AllocThunk22,pos,0x804212FCu));
        if(g_u32(ctx,self+Roster)){
            guest_call(ctx,PSO3_Object_Set74Bit40B,g_u32(ctx,self+Roster));
            guest_call(ctx,PSO3_Object_Set74Bit80B,g_u32(ctx,self+Roster));
            fp(ctx,1,kc(ctx,KC_F32_32300_0));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,self+Roster));}}
    if(g_u32(ctx,self+Roster)){
        guest_call(ctx,PSO3_TWindow_ResetEntries,g_u32(ctx,self+Roster));
        for(u32 i=0;i<4;i++){
            u32 p=guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerByTable,g_u32(ctx,packet+PKT_GUILD_CARD+PKT_ENTRY_SIZE*i));
            if(p){u32 name=guest_call(ctx,vf(ctx,p,0x30),p);
                guest_call(ctx,PSO3_Window_Create16d8b0_Default,g_u32(ctx,self+Roster),name,i);
                if(g_u16(ctx,packet+PKT_STATUS+PKT_ENTRY_SIZE*i)==2)guest_call(ctx,PSO3_TWindowBase_SetEntriesEnabledById,g_u32(ctx,self+Roster),1,i);}
        }
    }
}
/* PSO3_TObjLobbyTable_SendSeatChoice, 802C09B8, 20 instructions: close shortcut
 * mode then send table, seat and Yes/No through the active network protocol. */
void port_TObjLobbyTable_SendSeatChoice(CPUState*ctx){
    u32 table=ctx->gpr[4],seat=ctx->gpr[5],flag=ctx->gpr[6];guest_call(ctx,PSO3_ShortCut_Call15481cIfActive);
    u32 net=g_u32(ctx,sd(ctx,SD_NET_PROTOCOL));if(net)guest_call(ctx,PSO3_Mem_Zero_ThunkB,net,table,seat,flag);
}
/* PSO3_TObjLobbyTable_LeaveTable, 802C0A08, 42 instructions:
 * send E4 leave, dispose windows, and release active table/player ownership. */
void port_TObjLobbyTable_LeaveTable(CPUState*ctx){
    u32 self=ctx->gpr[3],table=ctx->gpr[4],seat=ctx->gpr[5],net=g_u32(ctx,sd(ctx,SD_NET_PROTOCOL));
    if(net){guest_call(ctx,PSO3_Mem_Zero_ThunkA,net,table,seat,0);g_w32(ctx,self+LocalSeat,0xFFFFFFFFu);
        if(g_u32(ctx,self+Prompt)){guest_call(ctx,PSO3_UIObject_DeleteWrap,g_u32(ctx,self+Prompt));g_w32(ctx,self+Prompt,0);}
        if(g_u32(ctx,self+Roster)){guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+Roster));g_w32(ctx,self+Roster,0);}
        if(g_u32(ctx,sd(ctx,SD_ACTIVE_TABLE))==self){
            if(g_u32(ctx,self+UiState)==1)guest_call(ctx,PSO3_ShortCut_Call15481cIfActive);
            guest_call(ctx,PSO3_TObjLobbyTable_ReleaseSeatedPlayer,self);g_w32(ctx,self+UiState,0);g_w32(ctx,sd(ctx,SD_ACTIVE_TABLE),0);}}
}
/* PSO3_TObjLobbyTable_JoinTable, 802C0AB0, 25 instructions:
 * request a physical seat and install the first active table. */
void port_TObjLobbyTable_JoinTable(CPUState*ctx){
    u32 self=ctx->gpr[3],table=ctx->gpr[4],seat=ctx->gpr[5],net=g_u32(ctx,sd(ctx,SD_NET_PROTOCOL));
    if(net){guest_call(ctx,PSO3_Mem_Zero_ThunkA,net,table,seat,1);g_w32(ctx,self+LocalSeat,seat&0xFFFF);
        g_w32(ctx,sd(ctx,SD_DWELL_TIMER),0);if(!g_u32(ctx,sd(ctx,SD_ACTIVE_TABLE)))g_w32(ctx,sd(ctx,SD_ACTIVE_TABLE),self);}
}
/* PSO3_TObjLobbyTable_FindPlayerAtSeat, 802C0B14, 55 instructions:
 * prefer the local player in the seat's XZ radius, otherwise search all slots. */
void port_TObjLobbyTable_FindPlayerAtSeat(CPUState*ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    float radius=(float)ctx->fpr[3];
    wf(ctx,sp+8,(float)(g_f32(ctx,self+TBL_POS_X)+ctx->fpr[1]));wf(ctx,sp+12,kc(ctx,KC_F32_0_0));
    wf(ctx,sp+16,(float)(g_f32(ctx,self+TBL_POS_Z)+ctx->fpr[2]));
    u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,sd(ctx,SD_LOCAL_SLOT))),result=0xFFFF;
    if(p){radius=(float)(radius*radius);guest_call(ctx,PSO3_Vec3_DistXZSq_b,p+PLAYER_POS_X,sp+8);
        if(ctx->fpr[1]<radius)result=g_u32(ctx,sd(ctx,SD_LOCAL_SLOT))&0xFFFF;
        else for(u32 i=0;i<12;i++){p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,i);if(p){
            guest_call(ctx,PSO3_Vec3_DistXZSq_b,p+PLAYER_POS_X,sp+8);if(ctx->fpr[1]<radius){result=i;break;}}}}
    ctx->gpr[3]=result;port_frame_leave(ctx,0x30);
}
/* PSO3_TObjLobbyTable_GetSeatEntry, 802C0BF0, 8 instructions:
 * follow the table model's linked child list to a physical seat node. */
void port_TObjLobbyTable_GetSeatEntry(CPUState*ctx){
    s32 index=(s32)ctx->gpr[4];u32 p=g_u32(ctx,g_u32(ctx,ctx->gpr[3]+TBL_MODEL)+NJ_OBJ_CHILD);
    for(s32 i=0;i<index;i++)p=g_u32(ctx,p+NJ_OBJ_SIBLING);
    ctx->gpr[3]=p;
}
/* PSO3_TObjLobbyTable_InitSeatMask, 802C0C34, 40 instructions:
 * enable the retail one/two/three/four-seat layout (two uses opposite 0/2). */
void port_TObjLobbyTable_InitSeatMask(CPUState*ctx){
    u32 self=ctx->gpr[3],kind=g_u32(ctx,self+Kind);
    for(u32 i=0;i<4;i++)g_w32(ctx,self+SeatMask+4*i,0);
    if(kind>=1 && kind<=4){g_w32(ctx,self+SeatMask,1);
        if(kind>=2)g_w32(ctx,self+SeatMask+8,1);
        if(kind>=3)g_w32(ctx,self+SeatMask+4,1);
        if(kind==4)g_w32(ctx,self+SeatMask+12,1);}
}

/* PSO3_TObjLobbyTable_Render, 802C0CD4, 105 instructions: animate seat lights,
 * hide inactive model pieces, draw the table, then restore its spin field. */
void port_TObjLobbyTable_Render(CPUState*ctx){
    u32 self=ctx->gpr[3];fp(ctx,1,kc(ctx,KC_F32_400_0));fp(ctx,2,kc(ctx,KC_F32_20_0));
    if(!guest_call(ctx,vf(ctx,self,0x28),self))return;
    g_w32(ctx,g_u32(ctx,self+SpinTarget),(u32)((s32)(g_u32(ctx,self+Spin)<<16)/300));
    u32 visible=0;int occupied=0;
    /* Per seat: hide unused model pieces, light active ones (mask 1 = free, 2 = occupied). */
    for(u32 i=0;i<4;i++){
        u32 node=guest_call(ctx,PSO3_TObjLobbyTable_GetSeatEntry,self,i);s32 mask=g_s32(ctx,self+SeatMask+4*i);
        if(mask==0)g_w32(ctx,node,g_u32(ctx,node)|8);
        else if(mask==1 || mask==2){
            g_w32(ctx,node,g_u32(ctx,node)&~8u);
            guest_call(ctx,PSO3_Pair_CallBoth_80149638,g_u32(ctx,node+NJ_OBJ_MODEL),(visible+(mask==1?1:5))&0xFFFF);
            if(mask==2)occupied=1;
            visible++;
        }
    }
    u32 model=guest_call(ctx,PSO3_TObjLobbyTable_GetModel,self);
    g_w32(ctx,model,occupied?g_u32(ctx,model)&~8u:g_u32(ctx,model)|8);
    model=guest_call(ctx,PSO3_TObjLobbyTable_GetRootModel,self);
    g_w32(ctx,model,occupied?g_u32(ctx,model)&~8u:g_u32(ctx,model)|8);
    guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,self+TBL_TEXLIST));guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx,PSO3_Nj_Translate_80388288,self+TBL_POS_X);guest_call(ctx,PSO3_Nj_RotateY_80387898,0,g_u32(ctx,self+TBL_YAW));
    guest_call(ctx,PSO3_Nj_DrawObject_80389B50,g_u32(ctx,self+TBL_MODEL));guest_call(ctx,PSO3_Nj_PopMatrix_80388200);
    g_w32(ctx,g_u32(ctx,self+SpinTarget),0);
}

/* PSO3_TObjLobbyTable_Update, 802C0E78, 177 instructions: rotate seat probes
 * into world space; manage dwell-to-join, choice/cancel and popup visibility. */
void port_TObjLobbyTable_Update(CPUState*ctx){
    u32 self=ctx->gpr[3];s32 local=-1;
    guest_call(ctx,PSO3_Nj_Sin_80384780,0u-g_u32(ctx,self+TBL_YAW));float sn=(float)ctx->fpr[1];
    guest_call(ctx,PSO3_Nj_Cos_8038479C,0u-g_u32(ctx,self+TBL_YAW));float cs=(float)ctx->fpr[1];
    for(u32 i=0;i<4;i++){
        s32 mask=g_s32(ctx,self+SeatMask+4*i);if(mask<1 || mask>2)continue;
        g_w32(ctx,self+SeatMask+4*i,1);u32 node=guest_call(ctx,PSO3_TObjLobbyTable_GetSeatEntry,self,i);
        float z=g_f32(ctx,node+16),x=g_f32(ctx,node+8);
        float sx=(float)(sn*z),cz=(float)(cs*z);
        fp(ctx,1,(float)fma((double)cs,(double)x,-(double)sx));
        fp(ctx,2,(float)fma((double)sn,(double)x,(double)cz));fp(ctx,3,kc(ctx,KC_F32_7_5));
        u32 player=guest_call(ctx,PSO3_TObjLobbyTable_FindPlayerAtSeat,self)&0xFFFF;
        if(player!=0xFFFF){g_w32(ctx,self+SeatMask+4*i,2);
            if(player==g_u32(ctx,sd(ctx,SD_LOCAL_SLOT)))local=(s16)i;}
    }
    if(g_s32(ctx,self+LocalSeat)!=local){
        if(local==-1)guest_call(ctx,PSO3_TObjLobbyTable_LeaveTable,self,g_u32(ctx,self+TableNo)&0xFFFF,g_u32(ctx,self+LocalSeat)&0xFFFF);
        else{u32 age=g_u32(ctx,sd(ctx,SD_DWELL_TIMER));g_w32(ctx,sd(ctx,SD_DWELL_TIMER),age+1);
            if((s32)age>=30)guest_call(ctx,PSO3_TObjLobbyTable_JoinTable,self,g_u32(ctx,self+TableNo)&0xFFFF,(u32)local&0xFFFF);}
    }
    s32 state=g_s32(ctx,self+UiState);
    if(state==1){
        if(guest_call(ctx,PSO3_WindowRef_GetFlag2,g_u32(ctx,self+Prompt))){
            u32 choice=guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,g_u32(ctx,self+Prompt));
            guest_call(ctx,PSO3_TObjLobbyTable_SendSeatChoice,self,g_u32(ctx,self+TableNo)&0xFFFF,g_u32(ctx,self+LocalSeat)&0xFFFF,choice==0);
            g_w32(ctx,self+UiState,2);}
        if(guest_call(ctx,PSO3_WindowRef_GetFlag4,g_u32(ctx,self+Prompt))){
            guest_call(ctx,PSO3_TObjLobbyTable_SendSeatChoice,self,g_u32(ctx,self+TableNo)&0xFFFF,g_u32(ctx,self+LocalSeat)&0xFFFF,0);
            g_w32(ctx,self+UiState,2);}
    }else if(state>=2 && state<=4){
        u32 pad=guest_call(ctx,PSO3_Chat_ResolveSenderId,g_u32(ctx,sd(ctx,SD_LOCAL_SLOT)));
        u32 age=g_u32(ctx,sd(ctx,SD_DWELL_TIMER));g_w32(ctx,sd(ctx,SD_DWELL_TIMER),age+1);
        if((s32)age>=90 && guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+pad*0x50,2)){
            guest_call(ctx,PSO3_TObjLobbyTable_LeaveTable,self,g_u32(ctx,self+TableNo)&0xFFFF,g_u32(ctx,self+LocalSeat)&0xFFFF);
            g_w32(ctx,sd(ctx,SD_DWELL_TIMER),0);}
    }
    if(g_u32(ctx,self+Prompt)){
        u32 active=guest_call(ctx,PSO3_WEntry_IsActive_Thunk);
        guest_call(ctx,active?PSO3_TWindow_OpenWithSE_Thunk5:PSO3_Window_BeginClose_Thunk2,g_u32(ctx,self+Prompt));}
    u32 spin=g_u32(ctx,self+Spin);g_w32(ctx,self+Spin,spin+1);
    if((s32)spin>300)g_w32(ctx,self+Spin,g_u32(ctx,self+Spin)-300);
}

/* PSO3_TObjLobbyTable_Dtor, 802C113C, 35 instructions: close owned windows,
 * destroy the field object and optionally free its allocation. */
void port_TObjLobbyTable_Dtor(CPUState*ctx){
    u32 self=ctx->gpr[3];s16 destroy=(s16)ctx->gpr[4];
    if(self){g_w32(ctx,self+TBL_VTABLE,VTABLE_TObjLobbyTable);
        if(g_u32(ctx,self+Prompt)){guest_call(ctx,PSO3_UIObject_DeleteWrap,g_u32(ctx,self+Prompt));g_w32(ctx,self+Prompt,0);}
        if(g_u32(ctx,self+Roster)){guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+Roster));g_w32(ctx,self+Roster,0);}
        guest_call(ctx,PSO3_TObjFieldBase_Dtor,self,0);if(destroy>0)guest_call(ctx,PSO3_Heap_Free,self);}
    ctx->gpr[3]=self;
}
/* PSO3_TObjLobbyTable_Ctor, 802C11C8, 54 instructions: initialize field/model
 * data, enabled seat layout, UI ownership and the model's spin destination. */
void port_TObjLobbyTable_Ctor(CPUState*ctx){
    u32 self=ctx->gpr[3],parent=ctx->gpr[4],data=ctx->gpr[5];
    guest_call(ctx,PSO3_TObjFieldBase_Ctor,self,parent,data);g_w32(ctx,self+TBL_VTABLE,VTABLE_TObjLobbyTable);
    g_w32(ctx,self,g_u32(ctx,sd(ctx,-0x69F4)));guest_call(ctx,vf(ctx,self,0x1C),self,data);
    g_w32(ctx,self+UiState,0);g_w32(ctx,self+Flags,0);
    g_w32(ctx,self+Kind,g_u32(ctx,self+TBL_DATA_KIND));g_w32(ctx,self+TableNo,g_u32(ctx,self+TBL_DATA_TABLE_NO));
    g_w32(ctx,self+Spin,0);g_w32(ctx,self+SpinTarget,0);g_w32(ctx,self+LocalSeat,0xFFFFFFFFu);
    g_w32(ctx,self+Roster,0);g_w32(ctx,self+Prompt,0);
    g_w32(ctx,self+TBL_MODEL,guest_call(ctx,PSO3_BinModel_GetEntry_8001B6B0,g_u32(ctx,sd(ctx,SD_TABLE_BIN)),0));
    g_w32(ctx,self+TBL_TEXLIST,guest_call(ctx,PSO3_BinModel_GetEntryAux0C_8001B69C,g_u32(ctx,sd(ctx,SD_TABLE_BIN)),0));
    guest_call(ctx,PSO3_TObjLobbyTable_InitSeatMask,self);u32 model=guest_call(ctx,PSO3_TObjLobbyTable_GetRootModel,self);
    g_w32(ctx,model,g_u32(ctx,model)&~2u);g_w32(ctx,self+SpinTarget,model+0x18);ctx->gpr[3]=self;
}
/* PSO3_TObjLobbyTable_Create, 802C12A0, 19 instructions: allocate and construct. */
void port_TObjLobbyTable_Create(CPUState*ctx){
    u32 data=ctx->gpr[3],self=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xE0);
    if(self)self=guest_call(ctx,PSO3_TObjLobbyTable_Ctor,self,g_u32(ctx,sd(ctx,SD_PARENT_OBJ)),data);
    ctx->gpr[3]=self;
}
