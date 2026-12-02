/* Batch49: lobby menu state machine, deck sorting/text and player/object adapters. */
#include "port.h"
#include <math.h>

#define C49(off) g_f32(ctx,GUEST_R2-(off))
/* CardBase object (this = r3): fields used by the appear/remove animation. */
enum{CARDBASE_VTABLE=0x18,CARDBASE_FRAME_LIMIT=0x1E,CARDBASE_PENDING_UPDATE=0x20,CARDBASE_FRAME=0x24,CARDBASE_ALPHA=0x28,CARDBASE_STATE=0x32,CARDBASE_LAYER_AE=0x1C};
/* Lobby constant pool (r2-x): f32 0.03 = alpha fade step, f32 0.0 = alpha floor, f32 450.0 = trade-wait frame count, f32 148.0 = trade list scroll. */
enum{C49_FADE_STEP=0x3090,C49_FADE_MIN=0x308C,C49_TRADE_WAIT_FRAMES=0x59F8,C49_TRADE_LIST_SCROLL=0x59F4};
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{float f;u32 u;}x={(float)v};g_w32(ctx,at,x.u);}
static float cv49(CPUState* ctx,u32 at,u32 low){union{u64 u;double d;}x={((u64)0x43300000u<<32)|low},b={((u64)g_u32(ctx,G_DBL_I2F_MAGIC_A)<<32)|g_u32(ctx,0x8042CF2C)};g_w32(ctx,at,0x43300000);g_w32(ctx,at+4,low);return (float)(x.d-b.d);}
static void release49(CPUState* ctx,u32 at,u32 fn){u32 p=g_u32(ctx,at);ctx->gpr[3]=p;if(p){guest_call(ctx,fn,p);g_w32(ctx,at,0);}}
/** 802F0EC0 PSO3_TCCAeObjCardBase_Update (123 instructions). Drive the card layer's appear/remove animation and process pending virtual layout updates. */
void port_TCCAeObjCardBase_Update(CPUState* ctx){
 u32 s=ctx->gpr[3],layer=guest_call(ctx,PSO3_TCCAeObjCardBase_Get_2C,s);if(!layer)return;
 switch(g_s8(ctx,s+CARDBASE_STATE)){
 case 1:guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,layer+CARDBASE_LAYER_AE,8,0x1D);g_w8(ctx,s+CARDBASE_STATE,0);break;
 /* State 2: Main menu: poll cancel (notify parent) or confirm (go to the chosen state). */
 case 2:guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,layer+CARDBASE_LAYER_AE,8);g_w8(ctx,s+CARDBASE_STATE,0);guest_call(ctx,PSO3_TCCAeObjCardBase_ReleaseSlot,s);break;
 /* State 3: Guild card list: COM card preview plus player list. */
 case 3:guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,layer+CARDBASE_LAYER_AE,8,0x1D);g_w16(ctx,s+CARDBASE_FRAME,g_s16(ctx,s+CARDBASE_FRAME)+1);if(g_s16(ctx,s+CARDBASE_FRAME)>g_s16(ctx,s+CARDBASE_FRAME_LIMIT)){guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,layer+CARDBASE_LAYER_AE,8,0x1F);guest_call(ctx,PSO3_AeAnim_SetMode_8024F1E4,layer+CARDBASE_LAYER_AE,0);guest_call(ctx,PSO3_AeFlags4_Clear161,layer+CARDBASE_LAYER_AE);guest_call(ctx,PSO3_CardObjFlags_Set80,layer+CARDBASE_LAYER_AE);g_w8(ctx,s+CARDBASE_STATE,4);g_w16(ctx,s+CARDBASE_FRAME,0);}break;
 /* State 4: Poll the player list. */
 case 4:if(guest_call(ctx,PSO3_CardObjFlags_Test80,layer+CARDBASE_LAYER_AE)){guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,layer+CARDBASE_LAYER_AE,8);g_w8(ctx,s+CARDBASE_STATE,5);}break;
 /* State 6: Poll the second list; cancel goes back to 3, confirm copies the entry and goes to 7. */
 case 6:{u32 sp=port_frame_enter(ctx,0x20);for(int i=0;i<4;i++)g_w32(ctx,sp+8+4*i,g_u32(ctx,G_CARDBASE_PARTICLE_PARAMS+4*i));g_w32(ctx,sp+8,g_u32(ctx,s+CARDBASE_ALPHA));guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,layer+CARDBASE_LAYER_AE,sp+8);write_f32(ctx,s+CARDBASE_ALPHA,(float)(g_f32(ctx,s+CARDBASE_ALPHA)-C49(C49_FADE_STEP)));if(!(g_f32(ctx,s+CARDBASE_ALPHA)>=C49(C49_FADE_MIN))){write_f32(ctx,s+CARDBASE_ALPHA,C49(C49_FADE_MIN));g_w8(ctx,s+CARDBASE_STATE,2);}port_frame_leave(ctx,0x20);break;}
 /* State 7: Rebuild the second list as a vertical menu (falls into 8). */
 case 7:guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,layer+CARDBASE_LAYER_AE,8,0x21);g_w8(ctx,s+CARDBASE_STATE,0);break;
 }
 if(g_u32(ctx,s+CARDBASE_PENDING_UPDATE)){guest_call(ctx,g_u32(ctx,g_u32(ctx,s+CARDBASE_VTABLE)+0x1C),s);guest_call(ctx,g_u32(ctx,g_u32(ctx,s+CARDBASE_VTABLE)+0x18),s);g_w32(ctx,s+CARDBASE_PENDING_UPDATE,0);}
}
/* Card condition checker object (this = r3): deck edit screen and the selected card object. */
enum{CCOND_DECK=0x28,CCOND_OBJ=0x2C};
/** 8027E61C PSO3_Card_CheckCondition (124 instructions). Determine category availability using character restrictions and the deck panel counts. */
void port_Card_CheckCondition(CPUState* ctx){
 u32 s=ctx->gpr[3],deck=g_u32(ctx,s+CCOND_DECK),obj=g_u32(ctx,s+CCOND_OBJ);s32 cat=ctx->gpr[4];if(!deck||cat<0||cat>=6){ctx->gpr[3]=0;return;}if(cat==5){ctx->gpr[3]=1;return;}
 int special=0;if(obj){u32 id=guest_call(ctx,PSO3_CardSlot_GetWheelPosition,obj);special=guest_call(ctx,PSO3_IsCardId2beOr2bf,id)!=0;}
 if(special&&cat==1){ctx->gpr[3]=0;return;}
 if(obj&&cat==0){u32 a=guest_call(ctx,PSO3_TCDeckEdit_GetPanel138,g_u32(ctx,s+CCOND_DECK),0),b=guest_call(ctx,PSO3_TCDeckEdit_GetPanel138,g_u32(ctx,s+CCOND_DECK),1),c=guest_call(ctx,PSO3_TCDeckEdit_GetPanel138,g_u32(ctx,s+CCOND_DECK),2);u32 kind=guest_call(ctx,PSO3_Object_Get20C,g_u32(ctx,s+CCOND_OBJ));u32 value=special?(kind?a-b:a-b-c):(kind?a-b:a-c);ctx->gpr[3]=(s32)value>0;}
 else ctx->gpr[3]=(s32)guest_call(ctx,PSO3_TCDeckEdit_GetPanel138,g_u32(ctx,s+CCOND_DECK),cat)>0;
}
/* Deck info panel (this = r3): variant flag, two variant elements, layout root, three text slots (0x10 bytes each) and the category-count strings. */
enum{DECKINFO_KIND=0x24,DECKINFO_COUNT_TEXT=0x4C,DECKINFO_LAYOUT=0xF0,DECKINFO_ELEM_A=0xF4,DECKINFO_ELEM_B=0xF8,DECKINFO_TEXT_SLOTS=0xFC,DECKINFO_SLOT_SIZE=0x10,DECKINFO_AE_OFF=0x1C};
/* Stack: three layout element ids copied from the table. */
enum{STK_DECKINFO_IDS=8};
/** 8030F0E0 PSO3_LayoutElem_SetTextAndClearAe (126 instructions). Select the deck information variant and bind its title, name, date and category-count text elements. */
void port_LayoutElem_SetTextAndClearAe(CPUState* ctx){
 u32 s=ctx->gpr[3],kind=g_u32(ctx,s+DECKINFO_KIND),p=g_u32(ctx,s+DECKINFO_ELEM_A);if(p)guest_call(ctx,kind?PSO3_CardObjFlags_Set20_8024F244:PSO3_AeFlags4_ClearE0,p+DECKINFO_AE_OFF);p=g_u32(ctx,s+DECKINFO_ELEM_B);if(p)guest_call(ctx,kind?PSO3_AeFlags4_ClearE0:PSO3_CardObjFlags_Set20_8024F244,p+DECKINFO_AE_OFF);if(!g_u32(ctx,s+DECKINFO_LAYOUT))return;
 u32 sp=port_frame_enter(ctx,0x30);for(int i=0;i<3;i++)g_w32(ctx,sp+STK_DECKINFO_IDS+4*i,g_u32(ctx,G_DECKINFO_SLOT_LAYOUT_IDS+4*i));static const u32 texts[]={0x28,0x41,0xDC};for(int i=0;i<3;i++){u32 at=s+DECKINFO_TEXT_SLOTS+DECKINFO_SLOT_SIZE*i;g_w32(ctx,at,s+texts[i]);g_w32(ctx,at+4,-1);if(!i)g_w32(ctx,at+8,g_u32(ctx,at+8)|0x20);p=g_u32(ctx,s+DECKINFO_LAYOUT);guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,p?p+DECKINFO_AE_OFF:0,g_u32(ctx,sp+STK_DECKINFO_IDS+4*i),at);}
 for(int i=0;i<11;i++){s32 index=g_s32(ctx,(g_u32(ctx,s+DECKINFO_KIND)?G_DECKINFO_TEXT_INDEX_KIND1:G_DECKINFO_TEXT_INDEX_KIND0)+4*i);u32 id=g_u32(ctx,G_DECKINFO_TEXT_LAYOUT_IDS+4*i),layer=g_u32(ctx,s+DECKINFO_LAYOUT);if(index>=0)guest_call(ctx,PSO3_LayoutElem_SetTextWrapped,layer?layer+DECKINFO_AE_OFF:0,id,s+DECKINFO_COUNT_TEXT+8*index);else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,layer+DECKINFO_AE_OFF,id);}
 port_frame_leave(ctx,0x30);
}
/* Deck edit screen (this = r3): deck object pointer array, count and sort settings. */
enum{DECKEDIT_DECKS=0xC8,DECKEDIT_COUNT=0x130,DECKEDIT_SORT_STATE=0x678,DECKEDIT_SORT_MODE=0x67C,DECKEDIT_SORT_ORDER=0x684};
/* Sort record (0x54 bytes): original index, full flag, sort key (number or name), header (date) words. */
enum{DECKREC_SIZE=0x54,DECKREC_FULL=4,DECKREC_KEY=8,DECKREC_HEADER=0x48,DECKREC_TIME=0x50};
/* Stack: copy of the deck pointer array and the sorter object. */
enum{STK_SNAP_SORTER=8,STK_SNAP_DECKS=0x24};
/** 80279A84 PSO3_TCDeckEdit_SnapshotDeck (127 instructions). Snapshot deck sort keys, sort through the original comparator, and reorder the original deck object pointers. */
void port_TCDeckEdit_SnapshotDeck(CPUState* ctx){
 u32 s=ctx->gpr[3],arg=ctx->gpr[4],first=!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,s),n=g_u32(ctx,s+DECKEDIT_COUNT)-first,copy=guest_call(ctx,PSO3_OperatorNew_800A5494,n*DECKREC_SIZE),sp=port_frame_enter(ctx,0xC0);guest_call(ctx,SDK_memmove,sp+STK_SNAP_DECKS,s+DECKEDIT_DECKS,0x68);guest_call(ctx,SDK_memset,copy,0,n*DECKREC_SIZE);
 for(s32 i=0;i<(s32)n;i++){u32 at=copy+DECKREC_SIZE*i;g_w32(ctx,at,i);u32 deck=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj,s,first+i);if(!deck)continue;g_w32(ctx,at+DECKREC_FULL,guest_call(ctx,PSO3_TCCAeObjDeck_IsDeckFull,deck));u32 p=guest_call(ctx,PSO3_Object_GetAtB0,deck);guest_call(ctx,PSO3_TCCAeObjDeck_CopyDeckHeader,at+DECKREC_HEADER,p);u32 mode=g_u32(ctx,s+DECKEDIT_SORT_MODE);if(mode==1){p=guest_call(ctx,PSO3_Object_GetAt24B,deck);guest_call(ctx,SDK_strncpy,at+DECKREC_KEY,p,0x3F);}else if(mode==2||mode==3){p=guest_call(ctx,PSO3_CardSlot_GetWheelPosition,deck);s32 rank=guest_call(ctx,PSO3_CardWheel_FindRank,p,0x18);if((mode==2&&g_u32(ctx,s+DECKEDIT_SORT_ORDER)==1)||(mode==3&&!g_u32(ctx,s+DECKEDIT_SORT_ORDER)))rank+=rank<12?12:-12;g_w32(ctx,at+DECKREC_KEY,rank);}}
 guest_call(ctx,PSO3_Vt80486574_Ctor,sp+STK_SNAP_SORTER);guest_call(ctx,PSO3_Object_InitWithPair,sp+STK_SNAP_SORTER,s+DECKEDIT_SORT_STATE,n,copy);guest_call(ctx,PSO3_VSortList_QuickSort_Thunk,sp+STK_SNAP_SORTER);guest_call(ctx,PSO3_Table_LookupWrapped18,s,arg);for(s32 i=0;i<(s32)n;i++){u32 index=g_u32(ctx,copy+DECKREC_SIZE*i);g_w32(ctx,s+DECKEDIT_DECKS+4*(first+i),g_u32(ctx,sp+STK_SNAP_DECKS+4*(first+index)));}if(copy)guest_call(ctx,PSO3_OperatorDelete_800A546C,copy);port_frame_leave(ctx,0xC0);
}
/* Comparator object (this = r3): fullness mode at +0, record count, record array and virtual tie-breaker. */
enum{CMP_COUNT=0x10,CMP_RECORDS=0x14,CMP_VTABLE=0x18};
static void compare49(CPUState* ctx,int b){
 u32 s=ctx->gpr[3],reverse=ctx->gpr[7],force=ctx->gpr[8];s32 first=ctx->gpr[4],second=ctx->gpr[5],key=ctx->gpr[6],n=g_s32(ctx,s+CMP_COUNT);if(first<0||second<0||first>=n||second>=n){ctx->gpr[3]=0;return;}
 u32 base=g_u32(ctx,s+CMP_RECORDS),a=base+DECKREC_SIZE*second,z=base+DECKREC_SIZE*first,mode=g_u32(ctx,s),av=g_u32(ctx,a+DECKREC_FULL),zv=g_u32(ctx,z+DECKREC_FULL);if(mode||force){if(mode==1){if(av&&!zv){ctx->gpr[3]=0;return;}if(!av&&zv){ctx->gpr[3]=1;return;}}else if(mode==2){if(av&&!zv){ctx->gpr[3]=1;return;}if(!av&&zv){ctx->gpr[3]=0;return;}}}
 if(key==0){if(b){s32 c=guest_call(ctx,SDK_memcmp,a+DECKREC_HEADER,z+DECKREC_HEADER,8);ctx->gpr[3]=reverse?c>0:c<0;}else{av=g_u32(ctx,a+DECKREC_TIME);zv=g_u32(ctx,z+DECKREC_TIME);ctx->gpr[3]=reverse?(s32)zv>(s32)av:(s32)av>(s32)zv;}return;}
 if(key==1){s32 c=guest_call(ctx,SDK_strncmp,a+DECKREC_KEY,z+DECKREC_KEY,0x40);if(c){ctx->gpr[3]=reverse?c<0:c>0;return;}}
 else if(key>=2&&key<(b?4:8)){av=g_u32(ctx,a+DECKREC_KEY);zv=g_u32(ctx,z+DECKREC_KEY);if(av!=zv){ctx->gpr[3]=reverse?(s32)zv>(s32)av:(s32)av>(s32)zv;return;}}
 else{ctx->gpr[3]=0;return;}
 guest_call(ctx,g_u32(ctx,g_u32(ctx,s+CMP_VTABLE)+8),s,first,second,0,0,1);
}
/** 802F9264 PSO3_TEntryComparatorB_CompareEntries (144 instructions). Order deck records by fullness, date, name or rank, using virtual date comparison to break ties. */
void port_TEntryComparatorB_CompareEntries(CPUState* ctx){compare49(ctx,1);}
/** 802F9020 PSO3_TEntryComparatorA_CompareEntries (145 instructions). Order deck records by fullness, numeric key or name, using the original virtual tie-breaker. */
void port_TEntryComparatorA_CompareEntries(CPUState* ctx){compare49(ctx,0);}
/* IME state (this = r3): UTF-16 composition buffer pointer, its length in characters and the mode flags. */
enum{IME_BUFFER=0x88,IME_LENGTH=0x8C,IME_FLAGS=0xB8,IME_FLAG_KATAKANA=8};
/* Romaji to kana converters (hiragana / katakana) and the Shift-JIS small tsu used for doubled consonants. */
#define IME_CONVERT_HIRAGANA 0x80395D28
#define IME_CONVERT_KATAKANA 0x80395D5C
#define SJIS_HIRA_SMALL_TSU 0x82C1
#define SJIS_KATA_SMALL_TSU 0x8362
/* Stack: romaji letters copied out of the buffer and the converter output. */
enum{STK_IME_KANA=8,STK_IME_ROMAJI=0x10};
/** 80164C58 PSO3_Ime_ConvertTrailingKana (141 instructions). Convert up to four trailing roman letters, including doubled consonants and deferred solitary N. */
void port_Ime_ConvertTrailingKana(CPUState* ctx){
 u32 s=ctx->gpr[3],force=ctx->gpr[4],n=g_u32(ctx,s+IME_LENGTH);if(!n)return;u32 sp=port_frame_enter(ctx,0x30),p=g_u32(ctx,s+IME_BUFFER)+2*n-2,letters=0; s32 left=(s32)n>4?4:(s32)n;
 while(1){if(!guest_call(ctx,PSO3_Text_CharToLetterClass,g_u16(ctx,p)))break;--left;++letters;p-=2;if(left<=0)break;}
 p+=2;for(u32 i=0;i<letters;i++)g_w8(ctx,sp+STK_IME_ROMAJI+i,g_u16(ctx,p+2*i));g_w8(ctx,sp+STK_IME_ROMAJI+letters,0);u32 text=sp+STK_IME_ROMAJI;u32 span=letters*2;
 while(letters){u32 c=g_u8(ctx,text);if(!force&&letters==1&&(c=='n'||c=='N'))break;int kata=(g_u32(ctx,s+IME_FLAGS)&IME_FLAG_KATAKANA)!=0;u32 result=guest_call(ctx,kata?IME_CONVERT_KATAKANA:IME_CONVERT_HIRAGANA,text,sp+STK_IME_KANA);
  if(result&&letters>1&&g_s8(ctx,text)==g_s8(ctx,text+1))g_w16(ctx,g_u32(ctx,s+IME_BUFFER)+g_u32(ctx,s+IME_LENGTH)*2-span,kata?SJIS_KATA_SMALL_TSU:SJIS_HIRA_SMALL_TSU);
  text++;letters--;span-=2;if(result)continue;
  u32 dest=g_u32(ctx,s+IME_BUFFER)+g_u32(ctx,s+IME_LENGTH)*2-(letters+1)*2,out=0;for(u32 q=sp+STK_IME_KANA;g_s8(ctx,q);q+=2){g_w16(ctx,dest,g_u16(ctx,q));dest+=2;out++;}u32 remove=letters+1-out;guest_call(ctx,PSO3_Text_DeleteAt,s+IME_BUFFER,g_u32(ctx,s+IME_LENGTH)-remove,remove);g_w32(ctx,s+IME_LENGTH,g_u32(ctx,s+IME_LENGTH)-remove);break;
 }
 port_frame_leave(ctx,0x30);
}
/* f32 10.0 (decimal base) and the two stack scratch slots of the 10^n helper. */
enum{C49_TEN=0x2D18,STK_POW_A=8,STK_POW_B=0x10};
static s32 pow49(CPUState* ctx,u32 sp,s32 digits,int first){set_fpr(ctx,1,C49(C49_TEN));set_fpr(ctx,2,cv49(ctx,sp+(first?STK_POW_A:STK_POW_B),(u32)digits^0x80000000));guest_call(ctx,PSO3_TEditor_ExpTenToF);u64 bits;if(!ppc_fctiw(ctx,ctx->fpr[1],true,&bits))port_branch("batch49 decimal conversion refused");u32 at=sp+(first?STK_POW_B:STK_POW_A);g_w32(ctx,at,bits>>32);g_w32(ctx,at+4,bits);return (s32)bits;}
static s32 div49(s32 a,s32 b){return !b||(a==(s32)0x80000000u&&b==-1)?0:a/b;}
/* Digit word tables: leading-zero row, normal row (+0x50), sign row (+0xA0); each variant is a pointer table of 0x28 bytes (sign rows 8). */
#define NUMW_TABLE G_NUMW_TABLE
enum{NUMW_NORMAL_OFF=0x50,NUMW_SIGNS_OFF=0xA0,NUMW_ROW_SIZE=0x28,NUMW_SIGN_ROW_SIZE=8};
/* flags: 1 = alternate table, 4 = print sign, 8 = skip leading zeros. r2-x 0x2D14 is an empty string that resets the destination. */
enum{NUMW_ALT_TABLE=1,NUMW_SIGNED=4,NUMW_SKIP_LEADING_ZERO=8,C49_EMPTY_STR=0x2D14};
/** 80306A80 PSO3_Number_ToDigitWords (123 instructions). Format capped signed numbers through the original digit/sign string tables and leading-zero modes. */
void port_Number_ToDigitWords(CPUState* ctx){
 u32 input=ctx->gpr[3],dest=ctx->gpr[4],flags=ctx->gpr[6];s32 width=ctx->gpr[5],sign=-1;if(flags&NUMW_SIGNED){sign=input>>31;width--;}
 u32 sp=port_frame_enter(ctx,0x60);s32 cap=pow49(ctx,sp,width,1),value=guest_call(ctx,PSO3_Gx_Flush2,input);if(value>=cap)value=cap-1;u32 variant=(flags&NUMW_ALT_TABLE)^1,base=NUMW_TABLE,leading=base+variant*NUMW_ROW_SIZE,normal=base+NUMW_NORMAL_OFF+variant*NUMW_ROW_SIZE,signs=base+NUMW_SIGNS_OFF,signoff=variant*NUMW_SIGN_ROW_SIZE+(u32)sign*4;int started=0;guest_call(ctx,SDK_strcpy,dest,GUEST_R2-C49_EMPTY_STR);
 for(s32 digit=width-1;digit>=0;digit--){s32 power=pow49(ctx,sp,digit,0),v=div49(value,power);if(!started&&v>0){started=1;if(sign!=-1)guest_call(ctx,SDK_strcat,dest,g_u32(ctx,signs+signoff));}value=(u32)value-(u32)div49(value,power)*(u32)power;
  if(digit>0){if((flags&NUMW_SKIP_LEADING_ZERO)&&!started&&v==0)continue;guest_call(ctx,SDK_strcat,dest,g_u32(ctx,(started?normal:leading)+(u32)v*4));}
  else{if(!started&&sign!=-1)guest_call(ctx,SDK_strcat,dest,g_u32(ctx,signs+signoff));guest_call(ctx,SDK_strcat,dest,g_u32(ctx,normal+(u32)v*4));}
 }
 port_frame_leave(ctx,0x60);
}
/** 8009BBF4 PSO3_Record_TestNotBit2_Thunk (8 instructions). Forward to the original Record TestNotBit2 Thunk helper. */
void port_Record_TestNotBit2_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Record_TestNotBit2);}
/** 800D15FC PSO3_Field_Load_Thunk (8 instructions). Forward to the original Field Load Thunk helper. */
void port_Field_Load_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Field_Load);}
/** 800D4EB0 PSO3_TObjPlayer_ClearBits_Thunk (8 instructions). Forward to the original TObjPlayer ClearBits Thunk helper. */
void port_TObjPlayer_ClearBits_Thunk(CPUState* ctx){guest_call(ctx,PSO3_TObjPlayer_ClearBits);}
/** 800D4ED0 PSO3_TObjPlayer_ClearBits (8 instructions). Forward to the original TObjPlayer ClearBits helper. */
void port_TObjPlayer_ClearBits(CPUState* ctx){guest_call(ctx,PSO3_Bits32_Clear_80019AAC);}
/** 8006B898 PSO3_TItemLoad_Update (8 instructions). Forward to the original TItemLoad Update helper. */
void port_TItemLoad_Update(CPUState* ctx){guest_call(ctx,PSO3_TItemLoad_TickLoaders);}
/** 800D2F40 PSO3_Flag_Set0_Thunk (8 instructions). Forward to the original Flag Set0 Thunk helper. */
void port_Flag_Set0_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Flag_Set0);}
/** 800E94BC PSO3_PlayerAct_Idle_Interrupt (8 instructions). Forward to the original PlayerAct Idle Interrupt helper. */
void port_PlayerAct_Idle_Interrupt(CPUState* ctx){guest_call(ctx,PSO3_TObjPlayer_CheckInterrupts);}
/** 8009C6FC PSO3_Record_ClearBit2_Thunk (8 instructions). Forward to the original Record ClearBit2 Thunk helper. */
void port_Record_ClearBit2_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Record_ClearBit2);}
/** 8009C72C PSO3_Record_SetByte1_Thunk2 (8 instructions). Forward to the original Record SetByte1 Thunk2 helper. */
void port_Record_SetByte1_Thunk2(CPUState* ctx){guest_call(ctx,PSO3_Record_SetByte1);}
/** 8009C74C PSO3_Record_SetByte0_Thunk2 (8 instructions). Forward to the original Record SetByte0 Thunk2 helper. */
void port_Record_SetByte0_Thunk2(CPUState* ctx){guest_call(ctx,PSO3_Record_SetByte0);}
/** 800E8C84 PSO3_PlayerAct_Walk_Interrupt (8 instructions). Forward to the original PlayerAct Walk Interrupt helper. */
void port_PlayerAct_Walk_Interrupt(CPUState* ctx){guest_call(ctx,PSO3_TObjPlayer_CheckInterrupts);}
/** 800F07C8 PSO3_ByteSwap16At2_Thunk26 (8 instructions). Forward to the original ByteSwap16At2 Thunk26 helper. */
void port_ByteSwap16At2_Thunk26(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16AtPlus2_Dup);}
/** 800E8328 PSO3_PlayerAct_Run_Interrupt (8 instructions). Forward to the original PlayerAct Run Interrupt helper. */
void port_PlayerAct_Run_Interrupt(CPUState* ctx){guest_call(ctx,PSO3_TObjPlayer_CheckInterrupts);}
/** 800CB7F8 PSO3_TObjPlayer_Controller_Call19513c (8 instructions). Forward to the original TObjPlayer Controller Call19513c helper. */
void port_TObjPlayer_Controller_Call19513c(CPUState* ctx){guest_call(ctx,PSO3_PlyMotion_IsClassGroupValid_Thunk);}
/** 8003D09C PSO3_ByteSwap16At2_Thunk29 (8 instructions). Forward to the original ByteSwap16At2 Thunk29 helper. */
void port_ByteSwap16At2_Thunk29(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16AtPlus2);}
/** 800F476C PSO3_ByteSwap16InPlace_Thunk17 (8 instructions). Forward to the original ByteSwap16InPlace Thunk17 helper. */
void port_ByteSwap16InPlace_Thunk17(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16InPlace_Thunk9);}
/** 800944FC PSO3_ByteSwap16At2_Thunk28 (8 instructions). Forward to the original ByteSwap16At2 Thunk28 helper. */
void port_ByteSwap16At2_Thunk28(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16AtPlus2);}
/** 800CC0BC PSO3_TObjPlayer_GetCurrentSub (8 instructions). Forward to the original TObjPlayer GetCurrentSub helper. */
void port_TObjPlayer_GetCurrentSub(CPUState* ctx){guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);}
/** 800D2F90 PSO3_Flag_Set1_Thunk (8 instructions). Forward to the original Flag Set1 Thunk helper. */
void port_Flag_Set1_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Flag_Set1);}
/** 800260A0 PSO3_Array_Clear40Bytes (8 instructions). Clear ten words and return the original end pointer. */
void port_Array_Clear40Bytes(CPUState* ctx){u32 p=ctx->gpr[3];for(int i=0;i<10;i++)g_w32(ctx,p+4*i,0);ctx->gpr[3]=p+40;}
/** 80029294 PSO3_ByteSwapU16At2U32At4Alt14 (8 instructions). Forward to the original ByteSwapU16At2U32At4Alt14 helper. */
void port_ByteSwapU16At2U32At4Alt14(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap_U16At2_U32At4);}
/** 800F3310 PSO3_ByteSwap16At2_Thunk21 (8 instructions). Forward to the original ByteSwap16At2 Thunk21 helper. */
void port_ByteSwap16At2_Thunk21(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16AtPlus2_Dup);}
/** 800F33A8 PSO3_ByteSwap16At2_Thunk20 (8 instructions). Forward to the original ByteSwap16At2 Thunk20 helper. */
void port_ByteSwap16At2_Thunk20(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16AtPlus2_Dup);}
/** 800F3548 PSO3_ByteSwap16At2_Thunk19 (8 instructions). Forward to the original ByteSwap16At2 Thunk19 helper. */
void port_ByteSwap16At2_Thunk19(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16AtPlus2_Dup);}
/** 8000EFF8 PSO3_TNpcGroupA_TestFlag800 (9 instructions). Apply the fixed 0x800 mask through the original flag helper. */
void port_TNpcGroupA_TestFlag800(CPUState* ctx){guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,ctx->gpr[3],0x800);}
/** 8000F01C PSO3_TNpcGroupA_TestFlag200 (9 instructions). Apply the fixed 0x200 mask through the original flag helper. */
void port_TNpcGroupA_TestFlag200(CPUState* ctx){guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,ctx->gpr[3],0x200);}
/** 800CD334 PSO3_TObjPlayer_IsFlag30_2000000 (9 instructions). Apply the fixed 0x2000000 mask through the original flag helper. */
void port_TObjPlayer_IsFlag30_2000000(CPUState* ctx){guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,ctx->gpr[3],0x2000000);}
/** 800355C8 PSO3_TParticleCtrl_CopyVelocityTo (9 instructions). Copy the particle velocity subrecord through the original twelve-byte helper. */
void port_TParticleCtrl_CopyVelocityTo(CPUState* ctx){guest_call(ctx,PSO3_Copy12Bytes,ctx->gpr[3]+0x98);}
/** 800CFBB4 PSO3_TObj_TestFlags334_Thunk4 (9 instructions). Apply the fixed 0x400 mask through the original flag helper. */
void port_TObj_TestFlags334_Thunk4(CPUState* ctx){guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x400);}
/* TObjCardCityDoor fields (named in readability round 3). */
enum {
    DOOR_SE_POS = 0x38,   /* f32[3] world position of the door */
};

/** 800B9558 PSO3_TObjCardCityDoor_IsPlayerNear (9 instructions). Test door proximity using its world-position field. */
void port_TObjCardCityDoor_IsPlayerNear(CPUState* ctx){guest_call(ctx,PSO3_TObjCardCityDoor_AnyPlayerWithinRadius,ctx->gpr[3],ctx->gpr[3]+DOOR_SE_POS);}
/* TObjPlayer fields (named in readability round 3). */
enum {
    PLAYER_ACTION_LIST = 0x340,   /* embedded action list (List450b10) of the player object */
};

/** 800D01BC PSO3_Object_UpdateAt340 (9 instructions). Test the nested object state at offset 0x340. */
void port_Object_UpdateAt340(CPUState* ctx){guest_call(ctx,PSO3_Object_TestBit0,ctx->gpr[3]+PLAYER_ACTION_LIST);}
/** 800CDF50 PSO3_TObjPlayer_TestFlag334_4 (9 instructions). Apply the fixed 0x4 mask through the original flag helper. */
void port_TObjPlayer_TestFlag334_4(CPUState* ctx){guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x4);}
/** 8003D068 PSO3_TObj_TestFlag334Bit1 (9 instructions). Apply the fixed 0x1 mask through the original flag helper. */
void port_TObj_TestFlag334Bit1(CPUState* ctx){guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x1);}
/** 8000EFC8 PSO3_TNpcGroupA_TestFlag1000 (9 instructions). Apply the fixed 0x1000 mask through the original flag helper. */
void port_TNpcGroupA_TestFlag1000(CPUState* ctx){guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,ctx->gpr[3],0x1000);}
/** 800D42EC PSO3_TObjPlayer_ClearFlags334_Thunk5 (9 instructions). Apply the fixed 0x2000000 mask through the original flag helper. */
void port_TObjPlayer_ClearFlags334_Thunk5(CPUState* ctx){guest_call(ctx,PSO3_TObjPlayer_ClearFlags334,ctx->gpr[3],0x2000000);}
/** 800D7500 PSO3_TObjPlayer_TestFlag334_30 (9 instructions). Apply the fixed 0x30 mask through the original flag helper. */
void port_TObjPlayer_TestFlag334_30(CPUState* ctx){guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x30);}
/** 800CD048 PSO3_TObjPlayer_TestFlag334_800000 (9 instructions). Apply the fixed 0x800000 mask through the original flag helper. */
void port_TObjPlayer_TestFlag334_800000(CPUState* ctx){guest_call(ctx,PSO3_TObj_TestFlags334,ctx->gpr[3],0x800000);}
/** 800CB52C PSO3_TObjPlayer_TestBit4 (9 instructions). Apply the fixed 0x4 mask through the original flag helper. */
void port_TObjPlayer_TestBit4(CPUState* ctx){guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3],0x4);}
/** 800CDE7C PSO3_TObjPlayer_GetLocalPlayer (9 instructions). Look up the local player using the current player slot. */
void port_TObjPlayer_GetLocalPlayer(CPUState* ctx){guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,G_GAME_HUD_SEAT));}
/** 800DCDF4 PSO3_Bits32_Test_Thunk12 (9 instructions). Apply the fixed 0x1 mask through the original flag helper. */
void port_Bits32_Test_Thunk12(CPUState* ctx){guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3],0x1);}
/** 800DCE18 PSO3_Bits32_Test_Thunk11 (9 instructions). Apply the fixed 0x2 mask through the original flag helper. */
void port_Bits32_Test_Thunk11(CPUState* ctx){guest_call(ctx,PSO3_Bits32_Test_8001968C,ctx->gpr[3],0x2);}
/* Lobby menu object (this = r3): current state byte, selected entry and the child windows it owns (0 = not open). */
enum{LOBBY_STATE=0x1C,LOBBY_ENTRY=0x24,LOBBY_WIN_MAIN=0x60,LOBBY_WIN_LIST=0x64,LOBBY_WIN_LIST2=0x68,LOBBY_WIN_MESSAGE=0x6C,LOBBY_WIN_POPUP=0x70,LOBBY_WIN_COMCARD=0x74,LOBBY_WIN_SORT=0x78,LOBBY_WIN_QUEST=0x7C,LOBBY_WIN_KEYBOARD=0x80,LOBBY_WIN_CARDLIST=0x84};
/* Lobby object: message window argument, flags (bit 1 = battle request sent), trade counters, trade data pointer and wait counter; parent object at +0x5C. */
enum{LOBBY_FLAGS=0x1D,LOBBY_MESSAGE_ARG=0x28,LOBBY_WAIT_FRAMES=0x2C,LOBBY_TRADE_COUNTERS=0x30,LOBBY_TRADE_DATA=0x58,LOBBY_PARENT=0x5C,LOBBY_FLAG_BATTLE_REQUESTED=2};
/* Parent vtable pointer, game data trade counters (same layout as LOBBY_TRADE_COUNTERS), trade confirm entry size, size of the user sort window object, stack scratch for the int->float bias conversion. */
enum{PARENT_VTABLE=0x18,GAMEDATA_TRADE_COUNTERS=0x128C,TRADECONF_ENTRY_SIZE=0xD4,LOBBY_SORT_WINDOW_SIZE=0x68,STK_LOBBY_CVT=8};
#define W49(off) g_u32(ctx,s+(off))
#define WIN49(fn,off) guest_call(ctx,(fn),W49(off))
/* Helpers: set the next lobby state; close/release a child window slot; create it if missing; poll menu result (cancel -> back, confirm -> chosen state or current entry). */
static void state49(CPUState* ctx,u32 s,u32 state){g_w8(ctx,s+LOBBY_STATE,state);}
static void close49(CPUState* ctx,u32 s,u32 off){release49(ctx,s+off,PSO3_Window_Close);}
static void ensure49(CPUState* ctx,u32 s,u32 off,u32 fn){if(!W49(off))g_w32(ctx,s+off,guest_call(ctx,fn,s));}
static void message49(CPUState* ctx,u32 s,u32 fn){if(!W49(LOBBY_WIN_MESSAGE)){g_w32(ctx,s+LOBBY_WIN_MESSAGE,guest_call(ctx,fn,s));g_w32(ctx,s+LOBBY_MESSAGE_ARG,-1);}}
static void menu49(CPUState* ctx,u32 s,u32 off,u32 back,int selected){if(WIN49(PSO3_TWindowBase_GetFlag4,off))state49(ctx,s,back);else if(WIN49(PSO3_TWindowBase_GetFlag2,off))state49(ctx,s,selected<0?WIN49(PSO3_Window_GetCurrentEntry,off):(u32)selected);}
static int pad49(CPUState* ctx,u32 mask){return guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,mask)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,mask);}
static void notify49(CPUState* ctx,u32 s){u32 p=W49(LOBBY_PARENT);guest_call(ctx,g_u32(ctx,g_u32(ctx,p+PARENT_VTABLE)+0x24),p);state49(ctx,s,79);}
static void sync49(CPUState* ctx,u32 s,u32 fn){guest_call(ctx,fn,W49(LOBBY_WIN_CARDLIST),W49(LOBBY_WIN_COMCARD),s+LOBBY_ENTRY);}
static void card_preview49(CPUState* ctx,u32 s,u32 fn){if(!W49(LOBBY_WIN_COMCARD)){g_w32(ctx,s+LOBBY_ENTRY,WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_CARDLIST));g_w32(ctx,s+LOBBY_WIN_COMCARD,guest_call(ctx,fn,W49(LOBBY_ENTRY)));}}
/* Yes/no popup for a battle request: cancel/No goes back, Yes sends the request for the current entry and flags the lobby. */
static void battle_confirm49(CPUState* ctx,u32 s,u32 off,u32 request,u32 back){
 if(WIN49(PSO3_WindowRef_GetFlag4,LOBBY_WIN_POPUP))state49(ctx,s,back);
 else if(WIN49(PSO3_WindowRef_GetFlag2,LOBBY_WIN_POPUP)){if(!WIN49(PSO3_WindowRef_GetCurrentEntry,LOBBY_WIN_POPUP)){u32 id=WIN49(PSO3_Window_GetCurrentEntry,off);guest_call(ctx,request,id);g_w8(ctx,s+LOBBY_FLAGS,g_u8(ctx,s+LOBBY_FLAGS)|LOBBY_FLAG_BATTLE_REQUESTED);state49(ctx,s,1);}else state49(ctx,s,back);}
}
/** 801769A8 PSO3_LobbyMenu_StateMachine (1573 instructions). Drive all lobby menu states: guild cards, mail, searches/trades, keyboard edits and battle invitations, preserving child ownership and same-update transitions. */
void port_LobbyMenu_StateMachine(CPUState* ctx){
 u32 s=ctx->gpr[3],saved_r29=ctx->gpr[29],saved_r30=ctx->gpr[30],saved_r31=ctx->gpr[31],sp=port_frame_enter(ctx,0x20);ctx->gpr[31]=s;
 switch(g_u8(ctx,s+LOBBY_STATE)){
 /* State 0: Reset: close every child window, show the main menu (falls into state 2). */
 case 0:case 1:
  guest_call(ctx,PSO3_SendTradeCounters_Thunk,s);release49(ctx,s+LOBBY_WIN_KEYBOARD,PSO3_UIObject_MarkForDelete_80017B74);close49(ctx,s,LOBBY_WIN_QUEST);release49(ctx,s+LOBBY_WIN_POPUP,PSO3_UIObject_DeleteWrap);close49(ctx,s,LOBBY_WIN_CARDLIST);close49(ctx,s,LOBBY_WIN_LIST2);close49(ctx,s,LOBBY_WIN_LIST);close49(ctx,s,LOBBY_WIN_SORT);close49(ctx,s,LOBBY_WIN_COMCARD);close49(ctx,s,LOBBY_WIN_MESSAGE);
  ensure49(ctx,s,LOBBY_WIN_MAIN,PSO3_QuestListWindow_Build);message49(ctx,s,PSO3_TWindowMessage_CreateWithLayoutAlt);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_MAIN);state49(ctx,s,2);
 case 2:{u32 id=WIN49(PSO3_TWindowMainMenu_GetCounter7c,LOBBY_WIN_MAIN);guest_call(ctx,PSO3_TWindow_AddGroup2Line,s,(u32)(s32)(s16)id);if(WIN49(PSO3_TWindowBase_GetFlag4,LOBBY_WIN_MAIN))notify49(ctx,s);else if(WIN49(PSO3_TWindowBase_GetFlag2,LOBBY_WIN_MAIN)){close49(ctx,s,LOBBY_WIN_MESSAGE);state49(ctx,s,WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_MAIN));}break;}
 case 3:
  close49(ctx,s,LOBBY_WIN_LIST2);if(!W49(LOBBY_WIN_COMCARD)){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x89);g_w32(ctx,s+LOBBY_WIN_COMCARD,guest_call(ctx,PSO3_TWindowComCard_Create,pos));}ensure49(ctx,s,LOBBY_WIN_LIST,PSO3_Window_BuildPlayerListMenuF);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_LIST);WIN49(PSO3_TWindowMenu_UndoStartClose,LOBBY_WIN_LIST);state49(ctx,s,4);
 case 4:menu49(ctx,s,LOBBY_WIN_LIST,1,-1);break;
 /* State 5: Open the second player list. */
 case 5:ensure49(ctx,s,LOBBY_WIN_LIST2,PSO3_Window_BuildPlayerListMenuA);WIN49(PSO3_TWindowMenu_StartClose,LOBBY_WIN_LIST);state49(ctx,s,6);
 case 6:if(WIN49(PSO3_TWindowBase_GetFlag4,LOBBY_WIN_LIST2))state49(ctx,s,3);else if(WIN49(PSO3_TWindowBase_GetFlag2,LOBBY_WIN_LIST2)){u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_LIST2);guest_call(ctx,PSO3_LobbySlot_CopyFields_Thunk,id);state49(ctx,s,7);}break;
 case 7:close49(ctx,s,LOBBY_WIN_LIST2);ensure49(ctx,s,LOBBY_WIN_LIST2,PSO3_Window_BuildVerticalMenuWithItems);state49(ctx,s,8);
 /* State 8: Wait for a pad button to return to 3. */
 case 8:if(pad49(ctx,6))state49(ctx,s,3);break;
 /* State 9: Open the on-screen keyboard for the lobby text (falls into 10). */
 case 9:close49(ctx,s,LOBBY_WIN_LIST);close49(ctx,s,LOBBY_WIN_COMCARD);close49(ctx,s,LOBBY_WIN_MAIN);g_w32(ctx,s+LOBBY_WIN_KEYBOARD,guest_call(ctx,PSO3_TKeyBoardControl_CreateAtLayout,s));state49(ctx,s,10);
 /* State 10: Keyboard result: cancel -> 1, confirm -> mask bad words and store the text. */
 case 10:
  if(WIN49(PSO3_Object_ProcessSub20C,LOBBY_WIN_KEYBOARD))state49(ctx,s,1);else if(WIN49(PSO3_Object_ProcessSub20B,LOBBY_WIN_KEYBOARD)){u32 text=WIN49(PSO3_TWindowChat_NewEncodedInput,LOBBY_WIN_KEYBOARD);ctx->gpr[29]=text;u32 dest=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_WordFilter_MaskBadWords,text,dest);u32 obj=guest_call(ctx,PSO3_Global_Get5d40);ctx->gpr[30]=obj;dest=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_Str_CopyN8,obj,dest);guest_call(ctx,PSO3_OperatorDelete_800A546C,text);state49(ctx,s,1);}break;
 /* State 11: Card list with message window and COM card preview. */
 case 11:
  close49(ctx,s,LOBBY_WIN_LIST);if(!W49(LOBBY_WIN_MESSAGE)){g_w32(ctx,s+LOBBY_WIN_MESSAGE,guest_call(ctx,PSO3_TWindowMessage_CreateWithLayout,s));WIN49(PSO3_TWindow_ResetOpenState,LOBBY_WIN_MESSAGE);g_w32(ctx,s+LOBBY_MESSAGE_ARG,-1);}ensure49(ctx,s,LOBBY_WIN_CARDLIST,PSO3_TWindowSubComCardList_CreateAtLayout);card_preview49(ctx,s,PSO3_UiLayout_GetWidgetPos_Thunk2);
  {u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xA1);guest_call(ctx,PSO3_Vec2_Copy_Thunk7,W49(LOBBY_WIN_MESSAGE),pos);}WIN49(PSO3_Window_BeginClose,LOBBY_WIN_MESSAGE);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_CARDLIST);state49(ctx,s,12);
 /* State 12: Card list loop: sync selection, toggle message window with the pad, poll menu. */
 case 12:
  sync49(ctx,s,PSO3_TWindowSub_SyncSelection);{u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_CARDLIST);guest_call(ctx,PSO3_TWindow_AddLine_Thunk,s,id);}if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,0x400)){if(WIN49(PSO3_TWindow_IsIdleAndNotFlag4,LOBBY_WIN_MESSAGE))WIN49(PSO3_Window_BeginClose,LOBBY_WIN_MESSAGE);else WIN49(PSO3_TWindow_OpenWithSE,LOBBY_WIN_MESSAGE);}menu49(ctx,s,LOBBY_WIN_CARDLIST,1,13);break;
 /* State 13: Open the scrolling quest/player list. */
 case 13:
  close49(ctx,s,LOBBY_WIN_MESSAGE);release49(ctx,s+LOBBY_WIN_POPUP,PSO3_UIObject_DeleteWrap);close49(ctx,s,LOBBY_WIN_LIST2);close49(ctx,s,LOBBY_WIN_COMCARD);ensure49(ctx,s,LOBBY_WIN_LIST,PSO3_QuestWindow_BuildScrollingList);WIN49(PSO3_TWindowMenu_UndoStartClose,LOBBY_WIN_LIST);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_LIST);state49(ctx,s,14);
 /* State 14: Poll that list. */
 case 14:menu49(ctx,s,LOBBY_WIN_LIST,11,-1);break;
 /* State 15: Send our guild card to the current entry (falls into 16). */
 case 15:guest_call(ctx,PSO3_RoomSlot_SendGuildCardForCurrentEntry,s);state49(ctx,s,16);
 /* State 16: Return to 11. */
 case 16:state49(ctx,s,11);break;
 /* State 17: Show the message window for the current entry (falls into 18). */
 case 17:
  close49(ctx,s,LOBBY_WIN_LIST);message49(ctx,s,PSO3_TWindowMessage_CreateWithLayout);{u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_CARDLIST);guest_call(ctx,PSO3_TWindow_AddLine_Thunk,s,id);}state49(ctx,s,18);
 /* State 18: Wait for a pad button to return to 11. */
 case 18:if(pad49(ctx,6))state49(ctx,s,11);break;
 /* State 19: Open the keyboard to rename the current entry (falls into 20). */
 case 19:
  close49(ctx,s,LOBBY_WIN_LIST);if(W49(LOBBY_WIN_CARDLIST)){g_w32(ctx,s+LOBBY_ENTRY,WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_CARDLIST));close49(ctx,s,LOBBY_WIN_CARDLIST);}close49(ctx,s,LOBBY_WIN_MAIN);g_w32(ctx,s+LOBBY_WIN_KEYBOARD,guest_call(ctx,PSO3_TKeyBoardControl_Create,s,W49(LOBBY_ENTRY)));state49(ctx,s,20);
 /* State 20: Keyboard result: mask bad words and set the lobby slot name. */
 case 20:
  if(WIN49(PSO3_Object_ProcessSub20C,LOBBY_WIN_KEYBOARD))state49(ctx,s,1);else if(WIN49(PSO3_Object_ProcessSub20B,LOBBY_WIN_KEYBOARD)){u32 text=WIN49(PSO3_TWindowChat_NewEncodedInput,LOBBY_WIN_KEYBOARD);ctx->gpr[29]=text;u32 dest=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_WordFilter_MaskBadWords,text,dest);dest=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_LobbySlot_SetName,W49(LOBBY_ENTRY),dest);guest_call(ctx,PSO3_OperatorDelete_800A546C,text);state49(ctx,s,1);}break;
 /* State 21: Open the yes/no popup (falls into 22). */
 case 21:WIN49(PSO3_TWindowMenu_StartClose,LOBBY_WIN_LIST);g_w32(ctx,s+LOBBY_WIN_POPUP,guest_call(ctx,PSO3_Popup_CreateYesNoA,s));state49(ctx,s,22);
 /* State 22: Yes: remove the player and clear the room slot; No/cancel: back to 13. */
 case 22:if(WIN49(PSO3_WindowRef_GetFlag4,LOBBY_WIN_POPUP))state49(ctx,s,13);else if(WIN49(PSO3_WindowRef_GetFlag2,LOBBY_WIN_POPUP)){if(!WIN49(PSO3_WindowRef_GetCurrentEntry,LOBBY_WIN_POPUP)){u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_CARDLIST);guest_call(ctx,PSO3_LobbyRoom_RemovePlayerAndClear,id);state49(ctx,s,1);}else state49(ctx,s,13);}break;
 /* State 25: Refresh the card list (falls into 26). */
 case 25:WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_CARDLIST);state49(ctx,s,26);
 /* State 26: Sync and poll the card list. */
 case 26:sync49(ctx,s,PSO3_TWindowSub_SyncSelection);menu49(ctx,s,LOBBY_WIN_CARDLIST,1,27);break;
 /* State 27: Rebuild card list with preview (falls into 28). */
 case 27:
  close49(ctx,s,LOBBY_WIN_LIST);ensure49(ctx,s,LOBBY_WIN_CARDLIST,PSO3_TWindowSubComCardList_CreateAtLayout);card_preview49(ctx,s,PSO3_UiLayout_GetWidgetPos_Thunk2);WIN49(PSO3_Window_GetCurrentEntry_Thunk,LOBBY_WIN_CARDLIST);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_CARDLIST);state49(ctx,s,28);
 /* State 28: Card list: cancel -> 1, confirm -> fill the chosen player slot and rebuild the page. */
 case 28:
  sync49(ctx,s,PSO3_TWindowSub_SyncSelection);if(WIN49(PSO3_TWindowBase_GetFlag4,LOBBY_WIN_CARDLIST)){WIN49(PSO3_TWindowMenu_ClearSecondaryCursor,LOBBY_WIN_CARDLIST);state49(ctx,s,1);}else if(WIN49(PSO3_TWindowBase_GetFlag2,LOBBY_WIN_CARDLIST)){u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_CARDLIST);ctx->gpr[29]=id;u32 row=WIN49(PSO3_Object_GetSignedHalf7e,LOBBY_WIN_CARDLIST);guest_call(ctx,PSO3_Lobby_GetAndFillPlayerSlot,(u32)(s32)(s16)row,id);WIN49(PSO3_TWindowMenu_ClearSecondaryCursor,LOBBY_WIN_CARDLIST);WIN49(PSO3_TWindowSubComCardList_RebuildPage,LOBBY_WIN_CARDLIST);state49(ctx,s,25);}break;
 /* State 29: Open the scroll menu with items and the counter menu (falls into 30). */
 case 29:
  close49(ctx,s,LOBBY_WIN_LIST);close49(ctx,s,LOBBY_WIN_SORT);g_w32(ctx,s+LOBBY_WIN_LIST2,guest_call(ctx,PSO3_Window_BuildScrollMenuWithItems,s));guest_call(ctx,PSO3_TWindow_AddItem,W49(LOBBY_WIN_LIST2),GUEST_R2-0x59FC,0x15,-1);guest_call(ctx,PSO3_TWindowMainMenu_BuildCounterMenu,s,W49(LOBBY_WIN_LIST2));state49(ctx,s,30);
 /* State 30: Poll the scroll menu; confirm finds the slot and goes to 31. */
 case 30:
  if(guest_call(ctx,PSO3_Global_Get4fc4Bit1_80151518))guest_call(ctx,PSO3_TWindowMainMenu_BuildCounterMenu,s,W49(LOBBY_WIN_LIST2));if(WIN49(PSO3_TWindowBase_GetFlag4,LOBBY_WIN_LIST2))state49(ctx,s,1);else if(WIN49(PSO3_TWindowBase_GetFlag2,LOBBY_WIN_LIST2)){u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_LIST2);guest_call(ctx,PSO3_Table_FindSlotAndCopyDefault,id);state49(ctx,s,31);}break;
 /* State 31: Create the user sort window and the player list (falls into 32). */
 case 31:
  close49(ctx,s,LOBBY_WIN_LIST2);if(!W49(LOBBY_WIN_SORT)){u32 data=guest_call(ctx,PSO3_Global_GetAddr38c160);ctx->gpr[30]=data;u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,LOBBY_SORT_WINDOW_SIZE);ctx->gpr[29]=p;if(p){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x92);p=guest_call(ctx,PSO3_TWindowUserSort_Ctor,p,pos,data);ctx->gpr[29]=p;}g_w32(ctx,s+LOBBY_WIN_SORT,p);}ensure49(ctx,s,LOBBY_WIN_LIST,PSO3_Window_BuildPlayerListMenuC);state49(ctx,s,32);
 /* State 32: Poll the player list. */
 case 32:menu49(ctx,s,LOBBY_WIN_LIST,29,-1);break;
 /* State 33: Short mail: open the keyboard (falls into 34). */
 case 33:
  release49(ctx,s+LOBBY_WIN_POPUP,PSO3_UIObject_DeleteWrap);close49(ctx,s,LOBBY_WIN_LIST2);close49(ctx,s,LOBBY_WIN_LIST);close49(ctx,s,LOBBY_WIN_SORT);close49(ctx,s,LOBBY_WIN_MAIN);ensure49(ctx,s,LOBBY_WIN_KEYBOARD,PSO3_TWindowSubShortMail_CreateKeyboard);{u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC7);guest_call(ctx,PSO3_Object_SetTargetPos,W49(LOBBY_WIN_KEYBOARD),pos);}WIN49(PSO3_Object_ProcessSub20,LOBBY_WIN_KEYBOARD);WIN49(PSO3_TWindow_OpenWithSE_Thunk,LOBBY_WIN_KEYBOARD);state49(ctx,s,34);
 /* State 34: Short mail keyboard: cancel -> 1, confirm -> 35. */
 case 34:if(WIN49(PSO3_Object_ProcessSub20C,LOBBY_WIN_KEYBOARD))state49(ctx,s,1);else if(WIN49(PSO3_Object_ProcessSub20B,LOBBY_WIN_KEYBOARD))state49(ctx,s,35);break;
 /* State 35: Close the keyboard and ask for send confirmation (falls into 36). */
 case 35:{u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0xC8);guest_call(ctx,PSO3_Object_SetTargetPos,W49(LOBBY_WIN_KEYBOARD),pos);WIN49(PSO3_Window_BeginClose_Thunk,LOBBY_WIN_KEYBOARD);g_w32(ctx,s+LOBBY_WIN_POPUP,guest_call(ctx,PSO3_TWindowSubShortMail_ConfirmSend,s,W49(0x20)));state49(ctx,s,36);}
 /* State 36: Send confirmation popup: Yes sends the mail, No goes back to 33. */
 case 36:if(WIN49(PSO3_WindowRef_GetFlag4,LOBBY_WIN_POPUP))state49(ctx,s,33);else if(WIN49(PSO3_WindowRef_GetFlag2,LOBBY_WIN_POPUP)){if(!WIN49(PSO3_WindowRef_GetCurrentEntry,LOBBY_WIN_POPUP)){guest_call(ctx,PSO3_TWindowChat_MaskAndFreeInput,s);state49(ctx,s,1);}else state49(ctx,s,33);}break;
 /* State 37: Trade setup: copy net config and reset the wait counter (falls into 38). */
 case 37:{u32 p=guest_call(ctx,PSO3_Global_GetAddr38c160);guest_call(ctx,PSO3_NetConfig_CopyThunk,p);WIN49(PSO3_Window_ApplyPreset_ThunkK,0x20);g_w32(ctx,s+LOBBY_WAIT_FRAMES,0);state49(ctx,s,38);}
 /* State 38: Wait for the trade-wait frame count (450), then notify the parent. */
 case 38:{u32 count=W49(LOBBY_WAIT_FRAMES);float f=cv49(ctx,sp+STK_LOBBY_CVT,count^0x80000000);/* This path uses the lobby constant pool's identical signed conversion bias. */g_w32(ctx,s+LOBBY_WAIT_FRAMES,count+1);if(!(f<=C49(C49_TRADE_WAIT_FRAMES))){WIN49(PSO3_Window_ApplyPreset_ThunkJ,0x20);notify49(ctx,s);}break;}
 /* State 39: Request the trade/search options if not loaded (falls into 40; state 51 goes to 52). */
 case 39:case 51:
  if(!guest_call(ctx,PSO3_TradeDataPtr_Get))guest_call(ctx,PSO3_Net_SndC0_ChoiceSearchOptionsReq,g_u32(ctx,G_NET_OBJECT));state49(ctx,s,g_u8(ctx,s+LOBBY_STATE)==39?40:52);
 /* State 40: Wait for trade data (pad cancels); copy it to the trade counters and game data. */
 case 40:case 52:
  if(pad49(ctx,2)){guest_call(ctx,PSO3_SE_Play_80130608,0x51426,0,0,0);state49(ctx,s,1);}if(guest_call(ctx,PSO3_TradeDataPtr_Get)){if(!W49(LOBBY_TRADE_DATA)){g_w32(ctx,s+LOBBY_TRADE_DATA,guest_call(ctx,PSO3_TradeDataPtr_Get));u32 game=guest_call(ctx,PSO3_GetCurrentGameData,0xFFFF);ctx->gpr[29]=game;guest_call(ctx,PSO3_WriteTradeData,s+LOBBY_TRADE_COUNTERS,W49(LOBBY_TRADE_DATA));guest_call(ctx,PSO3_WriteTradeData,game+GAMEDATA_TRADE_COUNTERS,W49(LOBBY_TRADE_DATA));}state49(ctx,s,g_u8(ctx,s+LOBBY_STATE)==40?41:53);}break;
 /* State 41: Open the trade category list. */
 case 41:
  close49(ctx,s,LOBBY_WIN_LIST);ensure49(ctx,s,LOBBY_WIN_QUEST,PSO3_Window_BuildQuestListWithScroll);set_fpr(ctx,1,C49(C49_TRADE_LIST_SCROLL));WIN49(PSO3_Object_SetFloat40B,LOBBY_WIN_QUEST);WIN49(PSO3_TWindowMakeTeam_ClearFlag74Bit1,LOBBY_WIN_QUEST);state49(ctx,s,42);
 /* State 42: Poll the category list. */
 case 42:if(WIN49(PSO3_TWindowMakeTeam_IsFlag74Bit2,LOBBY_WIN_QUEST))state49(ctx,s,1);else if(WIN49(PSO3_TWindowChoiceSetting_GetFlag2,LOBBY_WIN_QUEST))state49(ctx,s,WIN49(PSO3_TWindow_GetEntry_Thunk4,LOBBY_WIN_QUEST)?43:45);break;
 /* State 43: Open the trade item list for the chosen category (falls into 44). */
 case 43:WIN49(PSO3_TWindow_GetEntry_Thunk,LOBBY_WIN_QUEST);{u32 id=WIN49(PSO3_TWindow_GetEntry_Thunk4,LOBBY_WIN_QUEST);g_w32(ctx,s+LOBBY_WIN_LIST,guest_call(ctx,PSO3_TWindow_TradeList_Open,s,s+LOBBY_TRADE_COUNTERS,id));}state49(ctx,s,44);
 /* State 44: Poll the item list; confirm applies the entry. */
 case 44:if(WIN49(PSO3_TWindowBase_GetFlag4,LOBBY_WIN_LIST))state49(ctx,s,41);else if(WIN49(PSO3_TWindowBase_GetFlag2,LOBBY_WIN_LIST)){u32 item=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_LIST);ctx->gpr[29]=item;u32 id=WIN49(PSO3_TWindow_GetEntry_Thunk4,LOBBY_WIN_QUEST);guest_call(ctx,PSO3_TWindowBase_ApplyEntriesById,s,s+LOBBY_TRADE_COUNTERS,id,item);state49(ctx,s,41);}break;
 /* State 45: Send the packed trade counters (falls into 46). */
 case 45:guest_call(ctx,PSO3_RankingData_Free);guest_call(ctx,PSO3_PackTradeCountersAndSend,s,s+LOBBY_TRADE_COUNTERS);state49(ctx,s,46);
 /* State 46: Wait for the trade confirm reply. */
 case 46:if(pad49(ctx,2)){guest_call(ctx,PSO3_SE_Play_80130608,0x51426,0,0,0);state49(ctx,s,41);}if(guest_call(ctx,PSO3_TradeConfirm_Get))state49(ctx,s,47);break;
 /* State 47: Open the trade player menu and message (falls into 48). */
 case 47:
  close49(ctx,s,LOBBY_WIN_LIST);close49(ctx,s,LOBBY_WIN_QUEST);ensure49(ctx,s,LOBBY_WIN_LIST2,PSO3_Window_BuildTradePlayerMenu);message49(ctx,s,PSO3_TWindowMessage_CreateWithLayoutAlt2);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_LIST2);state49(ctx,s,48);
 /* State 48: Poll the trade player menu. */
 case 48:{u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_LIST2);guest_call(ctx,PSO3_Window_AddTradeConfirmLine,s,id);menu49(ctx,s,LOBBY_WIN_LIST2,1,49);break;}
 /* State 49: Show the chosen player profile list (falls into 50). */
 case 49:
  close49(ctx,s,LOBBY_WIN_MESSAGE);if(!W49(LOBBY_WIN_LIST)){u32 id=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_LIST2);ctx->gpr[29]=id;u32 data=guest_call(ctx,PSO3_TradeConfirm_Get);guest_call(ctx,PSO3_NetConfig_BuildProfileString,data+4+id*TRADECONF_ENTRY_SIZE);g_w32(ctx,s+LOBBY_WIN_LIST,guest_call(ctx,PSO3_Window_BuildPlayerListMenuD,s));}state49(ctx,s,50);
 /* State 50: Poll the profile list. */
 case 50:menu49(ctx,s,LOBBY_WIN_LIST,47,-1);break;
 /* State 53: Open the info label list (falls into 54). */
 case 53:
  close49(ctx,s,LOBBY_WIN_LIST);ensure49(ctx,s,LOBBY_WIN_QUEST,PSO3_TWindow_InfoLabel_Open);set_fpr(ctx,1,C49(C49_TRADE_LIST_SCROLL));WIN49(PSO3_Object_SetFloat40B,LOBBY_WIN_QUEST);WIN49(PSO3_TWindowMakeTeam_ClearFlag74Bit1,LOBBY_WIN_QUEST);state49(ctx,s,54);
 /* State 54: Poll the info label list. */
 case 54:if(WIN49(PSO3_TWindowMakeTeam_IsFlag74Bit2,LOBBY_WIN_QUEST))state49(ctx,s,1);else if(WIN49(PSO3_TWindowChoiceSetting_GetFlag2,LOBBY_WIN_QUEST))state49(ctx,s,55);break;
 /* State 55: Open the item list for our own trade counters (falls into 56). */
 case 55:
  WIN49(PSO3_TWindow_GetEntry_Thunk,LOBBY_WIN_QUEST);{u32 game=guest_call(ctx,PSO3_GetCurrentGameData,0xFFFF);ctx->gpr[29]=game;u32 id=WIN49(PSO3_TWindow_GetEntry_Thunk4,LOBBY_WIN_QUEST);g_w32(ctx,s+LOBBY_WIN_LIST,guest_call(ctx,PSO3_TWindow_TradeList_Open,s,game+GAMEDATA_TRADE_COUNTERS,id));}state49(ctx,s,56);
 /* State 56: Poll the item list; confirm applies the entry to game data. */
 case 56:
  if(WIN49(PSO3_TWindowBase_GetFlag4,LOBBY_WIN_LIST))state49(ctx,s,53);else if(WIN49(PSO3_TWindowBase_GetFlag2,LOBBY_WIN_LIST)){u32 game=guest_call(ctx,PSO3_GetCurrentGameData,0xFFFF);ctx->gpr[29]=game;u32 item=WIN49(PSO3_Window_GetCurrentEntry,LOBBY_WIN_LIST);ctx->gpr[30]=item;u32 id=WIN49(PSO3_TWindow_GetEntry_Thunk4,LOBBY_WIN_QUEST);guest_call(ctx,PSO3_TWindowBase_ApplyEntriesById,s,game+GAMEDATA_TRADE_COUNTERS,id,item);state49(ctx,s,53);}break;
 /* State 57: Open the scroll list for battle requests (falls into 58). */
 case 57:close49(ctx,s,LOBBY_WIN_LIST2);close49(ctx,s,LOBBY_WIN_COMCARD);close49(ctx,s,LOBBY_WIN_CARDLIST);ensure49(ctx,s,LOBBY_WIN_LIST,PSO3_Window_BuildScrollListMenu);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_LIST);state49(ctx,s,58);
 /* State 58: Poll the list. */
 case 58:menu49(ctx,s,LOBBY_WIN_LIST,1,-1);break;
 /* State 59: Open the card list for rated battle requests (falls into 60). */
 case 59:release49(ctx,s+LOBBY_WIN_POPUP,PSO3_UIObject_DeleteWrap);close49(ctx,s,LOBBY_WIN_LIST);close49(ctx,s,LOBBY_WIN_MESSAGE);ensure49(ctx,s,LOBBY_WIN_CARDLIST,PSO3_TWindowSubComCardList_CreateMenuAtRoom);card_preview49(ctx,s,PSO3_TWindowSubComCardList_SetLayoutForRoom);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_CARDLIST);state49(ctx,s,60);
 /* State 60: Poll the card list. */
 case 60:sync49(ctx,s,PSO3_Lobby_GetRoomSlot_Thunk);menu49(ctx,s,LOBBY_WIN_CARDLIST,57,61);break;
 /* State 61: Ask for rated battle confirmation (falls into 62). */
 case 61:close49(ctx,s,LOBBY_WIN_COMCARD);ensure49(ctx,s,LOBBY_WIN_POPUP,PSO3_Popup_CreateYesNoWithLayout);state49(ctx,s,62);
 /* State 62: Yes/no popup for the rated battle request. */
 case 62:battle_confirm49(ctx,s,LOBBY_WIN_CARDLIST,PSO3_Lobby_RequestRatedBattle,59);break;
 /* State 63: Open the player list for free battles (falls into 64). */
 case 63:g_w32(ctx,s+LOBBY_WIN_LIST2,guest_call(ctx,PSO3_Window_BuildPlayerListMenuE,s));state49(ctx,s,64);
 /* State 64: Poll the player list. */
 case 64:menu49(ctx,s,LOBBY_WIN_LIST2,57,-1);break;
 /* State 65: Open the card list for free battles (falls into 66). */
 case 65:release49(ctx,s+LOBBY_WIN_POPUP,PSO3_UIObject_DeleteWrap);close49(ctx,s,LOBBY_WIN_LIST2);close49(ctx,s,LOBBY_WIN_LIST);ensure49(ctx,s,LOBBY_WIN_CARDLIST,PSO3_TWindowSubComCardList_CreateAtLayout);card_preview49(ctx,s,PSO3_UiLayout_GetWidgetPos_Thunk2);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_CARDLIST);state49(ctx,s,66);
 /* State 66: Poll the card list. */
 case 66:sync49(ctx,s,PSO3_TWindowSub_SyncSelection);menu49(ctx,s,LOBBY_WIN_CARDLIST,1,67);break;
 /* State 67: Ask for free battle confirmation (falls into 68). */
 case 67:close49(ctx,s,LOBBY_WIN_COMCARD);ensure49(ctx,s,LOBBY_WIN_POPUP,PSO3_Popup_CreateYesNoB);state49(ctx,s,68);
 /* State 68: Yes/no popup for the free battle request. */
 case 68:battle_confirm49(ctx,s,LOBBY_WIN_CARDLIST,PSO3_Lobby_RequestFreeBattle,65);break;
 /* State 69: Spectate: close the list (falls into 70). */
 case 69:close49(ctx,s,LOBBY_WIN_LIST);
 /* State 70: Open the spectate list (falls into 71). */
 case 70:release49(ctx,s+LOBBY_WIN_POPUP,PSO3_UIObject_DeleteWrap);close49(ctx,s,LOBBY_WIN_LIST2);ensure49(ctx,s,LOBBY_WIN_LIST,PSO3_Window_BuildPlayerListMenuB);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_LIST);state49(ctx,s,71);
 /* State 71: Poll the spectate list. */
 case 71:menu49(ctx,s,LOBBY_WIN_LIST,1,72);break;
 /* State 72: Ask for spectate confirmation (falls into 73). */
 case 72:ensure49(ctx,s,LOBBY_WIN_POPUP,PSO3_Popup_CreateYesNoB);state49(ctx,s,73);
 /* State 73: Yes/no popup for the spectate request. */
 case 73:battle_confirm49(ctx,s,LOBBY_WIN_LIST,PSO3_Lobby_RequestSpectate,70);break;
 /* State 74: Trainer battle: close the list (falls into 75). */
 case 74:close49(ctx,s,LOBBY_WIN_LIST);
 /* State 75: Open the trainer list (falls into 76). */
 case 75:release49(ctx,s+LOBBY_WIN_POPUP,PSO3_UIObject_DeleteWrap);close49(ctx,s,LOBBY_WIN_LIST2);ensure49(ctx,s,LOBBY_WIN_LIST,PSO3_TWindow_BuildScrollingTextList);WIN49(PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,LOBBY_WIN_LIST);state49(ctx,s,76);
 /* State 76: Poll the trainer list. */
 case 76:menu49(ctx,s,LOBBY_WIN_LIST,1,77);break;
 /* State 77: Ask for trainer battle confirmation (falls into 78). */
 case 77:ensure49(ctx,s,LOBBY_WIN_POPUP,PSO3_Popup_CreateYesNoB);state49(ctx,s,78);
 /* State 78: Yes/no popup for the trainer battle request. */
 case 78:battle_confirm49(ctx,s,LOBBY_WIN_LIST,PSO3_Lobby_RequestTrainerBattle,75);break;
 }
 ctx->gpr[29]=saved_r29;ctx->gpr[30]=saved_r30;ctx->gpr[31]=saved_r31;port_frame_leave(ctx,0x20);
}
