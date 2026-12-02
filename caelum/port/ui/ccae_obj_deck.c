/* Batch48: Symbol Chat, keyboard input and card/deck menu support. */
#include "port.h"
#include <math.h>

#define C48(off) g_f32(ctx,GUEST_R2-(off))
/* Keyboard state object (PSO3_Kbd_*, G_KBD_STATE): byte queue of typed raw codes,
   held-key bitmap and eight auto-repeat slots of {key, countdown}. */
enum {
    KBD_QUEUE_COUNT = 0x02,       /* u8 number of queued raw codes (max 8) */
    KBD_QUEUE = 0x85,             /* u8[8] queued raw key codes */
    KBD_HELD_BITS = 0x90,         /* u32[4] bitmap of keys held by the previous scan */
    KBD_REPEAT = 0xA0,            /* 8 slots of 2 bytes: key code, repeat countdown */
    KBD_QUEUE_CAPACITY = 8,
    KBD_REPEAT_SLOTS = 8,
    KBD_REPEAT_DELAY = 0x23,      /* 35 ticks before the first repeat */
    KBD_REPEAT_INTERVAL = 6       /* ticks between repeats */
};
#define KBD_REPEATABLE_MASK G_KBD_REPEATABLE_MASK /* bitmap of key codes that auto-repeat (+ off) */
/* TCCAeObjDeck (a card deck shown in the deck menu) field offsets. */
enum {
    DECK_OWNER = 0x1C,            /* owner object passed to the constructor */
    DECK_TYPE = 0x20,             /* deck type taken from the first card's record (0 or 1), -1 when empty */
    DECK_NAME = 0x24,             /* char[0x19] deck title */
    DECK_CARDS = 0x44,            /* s16[50] card ids */
    DECK_FIRST_CARD_ID = 0xA8,    /* id of the first card added */
    DECK_CARD_COUNT = 0xAC,       /* number of cards in the deck */
    DECK_DATE = 0xB0,             /* date/time of the deck */
    DECK_DIRTY_FLAGS = 0x348,     /* bit 3: summaries need a refresh */
    DECK_MAX_CARDS = 50,
    DECK_MAX_CARD_ID = 0x2F0,
    DECK_DIRTY_SUMMARY = 8,
    CARDREC_KIND = 0x44           /* s8 card-record kind; only 0 and 1 may start a deck */
};
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{float f;u32 u;}x={(float)v};g_w32(ctx,at,x.u);}
static double ma48(CPUState* ctx,double a,double c,double b){double v;if(!ppc_fma(ctx,a,c,b,true,false,false,&v))port_branch("batch48 fused operation refused");return v;}
static void release48(CPUState* ctx,u32 at,u32 fn){u32 p=g_u32(ctx,at);ctx->gpr[3]=p;if(p){guest_call(ctx,fn,p);g_w32(ctx,at,0);}}
static float cv48(CPUState* ctx,u32 at,u32 low,u32 bias){union{u64 u;double d;}x={((u64)0x43300000u<<32)|low},b={((u64)g_u32(ctx,bias)<<32)|g_u32(ctx,bias+4)};g_w32(ctx,at,0x43300000);g_w32(ctx,at+4,low);return (float)(x.d-b.d);}
/* TText buffer (UTF-16 word buffer) field offsets; the buffer pointer is at +0. */
enum {
    TEXTBUF_LENGTH = 0x04,        /* number of UTF-16 code units in the text */
    TEXTBUF_COUNT = 0x10          /* running count of units appended / decoded */
};
#define TEXT_ESCAPE_CHAR 9        /* control byte that introduces a language tag or stage-control suffix */
/* Character-file header built on the stack by MemCard_FillCharacterFileHeader. */
enum {
    STK_HDR = 0x08,               /* 0x60-byte header buffer (title first) */
    STK_HDR_NAME = 0x1A,          /* second string inside the header */
    STK_HDR_BLOCK = 0x3C,         /* 16 bytes copied from the file record */
    HDR_SIZE = 0x60,
    SAVE_FILE_SIZE = 0xE28C       /* size of a character save file */
};
/* TCDeckEdit (deck editor) field offsets. */
enum {
    DECKEDIT_LAYER_A = 0x68,      /* animated layer holding the scrollbar / list art */
    DECKEDIT_LAYER_B = 0x6C,      /* animated layer holding the 18 card slots */
    DECKEDIT_SORT_WINDOW = 0xA8,  /* TCCWindowSelDeckSort created by BindBones */
    DECKEDIT_ROW_HEIGHT = 0x280,  /* f32 distance between the first two slot rows */
    DECKEDIT_XFORM_288 = 0x288,   /* transform record of layer element 0x43 */
    DECKEDIT_SLOT_XFORMS = 0x2B8, /* 18 transform records, stride 0x30 */
    DECKEDIT_SORT_ARG = 0x678,    /* object handed to the sort window constructor */
    DECKEDIT_WINDOW_BASE = 0xCFC, /* index of the first card in the visible window */
    DECKEDIT_ENTRY_COUNT = 0xD34, /* number of selectable entries */
    DECKEDIT_CARD_OBJS = 0x1904,  /* u32[0x2F1] per-card display objects */
    DECKEDIT_SLOT_COUNT = 18
};
#define DECKEDIT_SLOT_IDS G_CDE_MODE_ELEM_TABLE /* u32[18] layer element ids of the card slots */
/* Stack slots of BindBones: the transform record (vec3 pair) read back to get the row height. */
enum { STK_XFORM = 0x08, STK_XFORM_Y0 = 0x0C, STK_XFORM_Y1 = 0x18 };
/* Pointer-to-member-function table used by Ptmf_DispatchState. */
enum {
    PTMF_COPY = 0x3C,             /* offset of the writable copy behind the original table */
    PTMF_COUNT = 15,
    PTMF_SIZE = 12,               /* bytes per ptmf entry */
    MSG_STATE = 4                 /* u16 at message+4: state index (low byte) */
};
#define PTMF_TABLE G_PTMF_TABLE    /* original dispatch table */
/* TCShopDeckSequence field offsets. */
enum {
    SHOPSEQ_WINDOW_A = 0x38,
    SHOPSEQ_WINDOW_B = 0x3C,
    SHOPSEQ_UI_OBJ_B = 0x40,
    SHOPSEQ_UI_OBJ_A = 0x44,
    STK_PACKET = 0x08,            /* closing packet built on the stack */
    STK_PACKET_FLAG = 0x10
};
#define SHOP_NPC_SLOTS G_SHOP_NPC_SLOTS /* u32[] per-NPC-area open shop sequence */
/* WEntry (card list row) field offsets. */
enum {
    WENTRY_FLAGS = 0x02,          /* u16 row flags (0x45 always set, 0x80 = dimmed) */
    WENTRY_ROW_X = 0x0C,          /* f32 row x offset */
    WENTRY_CARD_ID = 0x1C,
    WENTRY_NAME = 0x24,           /* owned-string handle of the card name */
    WENTRY_COLOR_A = 0x34,
    WENTRY_COLOR_B = 0x38,
    CARDREC_RESTRICT_KIND = 0x93  /* u8 kind used to dim restricted cards */
};
#define WENTRY_COLOR_NORMAL 0xFFFFFFFFu
#define WENTRY_COLOR_DIM 0xFF909090u
#define WENTRY_ROW_X_CONST 0x5E74 /* f32 -36.0: row x offset */
/* TOptionRumble field offsets. */
enum {
    OPTRUMBLE_STATE = 0x1C,       /* s8 update state 0..5 */
    OPTRUMBLE_OWNER = 0x24,
    OPTRUMBLE_MENU = 0x28,        /* option menu window */
    OPTRUMBLE_SUBMENU = 0x2C      /* rumble selection child window */
};
/* Constant-pool offsets for C48(): the f32 lives at GUEST_R2 - offset. */
enum {
    CP_F32_0_0 = 0x3B34,          /* f32 0.0 */
    CP_F32_0_5 = 0x3B38,          /* f32 0.5: page-flip step */
    CP_F32_0_0_B = 0x2B84,        /* f32 0.0 */
    CP_F32_2_0 = 0x2B88,          /* f32 2.0 */
    CP_F32_19_0 = 0x5D0C,         /* f32 19.0: widget row pitch */
    CP_F32_10_0 = 0x5D00,         /* f32 10.0: row y offset */
    CP_F32_26_0 = 0x5CF4,         /* f32 26.0: light height offset */
    CP_F32_M0_5 = 0x6588,         /* f32 -0.5: facing-dot threshold */
    CP_F32_1_256 = 0x5DA8         /* f32 0.00390625 (1/256): half-scale for kind-five draw entries */
};
#define INT_TO_F64_BIAS_A G_INT_TO_F64_BIAS_A /* f64 0x4330000080000000: signed int -> double bias */
#define INT_TO_F64_BIAS_B G_DBL_I2F_MAGIC_A /* f64 bias for the same int -> double trick (SmoothParam) */
/* TObject / TAeLayer common offsets. */
enum {
    OBJ_VTABLE = 0x18,            /* vtable pointer */
    VT_SLOT9 = 0x24,              /* vtable slot 9 (byte offset) */
    OBJ_POS = 0x38,               /* vec3 world position (shop generator, player) */
    OBJ_YAW = 0x60,               /* s32 yaw angle (player) */
    AELAYER_ELEM = 0x1C           /* layout element embedded in a TAeLayer / card object */
};
/* TWindowEffectLight spawn (Effect_SpawnAtWidgetKind): widget row position. */
enum {
    WFX_BASE_X = 0x44, WFX_BASE_Y = 0x48,
    STK_FX_MAGIC = 0x08, STK_FX_POS = 0x0C, STK_FX_POS_Y = 0x10, STK_FX_CVT = 0x18
};
/* TShopGenerator range check stack slots. */
enum { STK_FACING = 0x08, STK_TO_SHOP = 0x14 };
#define FACING_VEC_INIT G_FACING_VEC_INIT /* vec3 initial facing vector (copied to the stack) */
/* TCDeckEditSubBase (deck editor submenu, select-card) fields. */
enum {
    SUBDECK_ARG_B = 0x3C, SUBDECK_ARG_A = 0x40, SUBDECK_ARG_C = 0x44,
    SUBDECK_OWNED_COUNTS = 0x48,  /* object with the per-card owned counts */
    SUBDECK_USED_COPY = 0x50,     /* copy of the counts table (0xBC4 bytes) */
    SUBDECK_USED_COPY_SIZE = 0xBC4,
    SUBDECK_DECK_TYPE = 0xC24,    /* deck type of the deck being edited, -1 if none */
    SUBDECK_HISTOGRAM = 0xD3C,    /* card count histogram of the deck */
    SUBDECK_DECK = 0x1900,        /* deck object being edited (0 = none) */
    DECKEDIT_FLAGS = 0x2558,      /* bit 4 set by Object_Set2558Bit4, 0x20 = repeat handled */
    DECKEDIT_PACKAGE = 0x24C8,
    DECKEDIT_REPEAT_TICKS = 0x2568, /* ticks the direction has been held */
    DECKEDIT_REPEAT_THRESHOLD = 15
};
/* TAeIconDeckInfo / deck info panel fields. */
enum {
    DECKINFO_GENERATION = 0x20,   /* generation of the deck the cache was built from */
    DECKINFO_TYPE = 0x24,         /* deck type 0/1 (selects the active layer), -1 none */
    DECKINFO_TITLE = 0x28,        /* char[0x18] deck title */
    DECKINFO_CARD_NAME = 0x41,    /* char[10] localized name of the first card */
    DECKINFO_COUNTS = 0x4C,       /* 18 digit-word fields, stride 8 */
    DECKINFO_DATE = 0xDC,         /* char[15] formatted date */
    DECKINFO_BASE_LAYER = 0xF0,
    DECKINFO_TYPE_LAYERS = 0xF4,  /* u32[2] layer per deck type */
    DECKINFO_FLAGS = 0x130,       /* bit 1 = text dirty, bit 2 = hidden */
    DECKINFO_TEXT_DIRTY = 1,
    DECKINFO_HIDDEN = 2
};
#define DECKINFO_DATE_FMT G_DECKINFO_DATE_FMT /* snprintf format of the deck date */
/* Popup with Yes/No child. */
enum {
    POPUP_LAYOUT = 0x1C, POPUP_MENU = 0x20, POPUP_YESNO = 0x24, POPUP_OWNER_FLAGS = 0x28,
    WINDOW_OWNER_FLAGS = 0x94,
    STK_POS_PAIR = 0x08
};
/* Smooth parameter (value moving towards a target over time). */
enum {
    SMOOTH_FROM = 0x28, SMOOTH_TO = 0x30, SMOOTH_TARGET = 0x34, SMOOTH_CUR_INDEX = 0x38,
    SMOOTH_SPEED_REF = 0x3C, SMOOTH_SPEED = 0x40, SMOOTH_ACCEL = 0x44, SMOOTH_TIME = 0x48,
    SMOOTH_MODE = 0x5C,
    STK_CVT_TIME = 0x08, STK_CVT_TARGET = 0x10
};
/* Deck editor fields (more of TCDeckEdit, see DECKEDIT_* above). */
enum {
    DECKEDIT_ROOT_LAYER = 0x60,
    DECKEDIT_OBJ_70 = 0x70,
    DECKEDIT_SEL_LAYERS = 0x74,   /* u32[4] selection layers, one per 4-byte stride */
    DECKEDIT_OBJ_84 = 0x84,
    DECKEDIT_SCROLLBAR = 0x88,
    DECKEDIT_SCROLL_LAYER_A = 0x8C,
    DECKEDIT_SCROLL_LAYER_B = 0x90,
    DECKEDIT_OBJ_94 = 0x94,
    DECKEDIT_DECK_LAYER = 0xB0,
    DECKEDIT_LAYER_LIST = 0xC8,   /* u32[26] layers */
    DECKEDIT_BUFFER = 0x134,
    DECKEDIT_LIST_COUNT = 0x130,  /* number of list entries (scrollbar pages = (n-1)/3+1) */
    DECKEDIT_STATE = 0x624,       /* editor state index */
    DECKEDIT_OWNFLAGS = 0x63C,
    DECKEDIT_SHARED_ROOT = 4,     /* root layer is owned elsewhere */
    DECKEDIT_SEL_PREV_MODE = 0x640,
    DECKEDIT_SEL_MODE = 0x650,
    DECKEDIT_SEL_BLOCKED = 0x660,
    DECKSEL_MODE_BLOCKED = 4,
    DECKSEL_MODE_UNBLOCK = 5
};
/* Scrollbar construction. */
enum {
    SCROLLBAR_ELEM_B = 0x108, SCROLLBAR_ELEM_A = 0x10A, SCROLLBAR_ELEM_XFORM = 0x10B,
    STK_BAR_B = 0x08, STK_BAR_A = 0x10, STK_BAR_XFORM = 0x18, STK_BAR_XFORM_END = 0x3C
};
#define SCROLLBAR_DEFAULT_A G_SCROLLBAR_DEFAULT_A
#define SCROLLBAR_DEFAULT_B G_SCROLLBAR_DEFAULT_B
#define SELTABLE_MODE2 G_SELTABLE_MODE2    /* layer element ids by selection mode (stride 8) */
#define SELTABLE_MODE3 G_SELTABLE_MODE3
#define SELTABLE_BLOCKED G_SELTABLE_BLOCKED
#define SELTABLE_UNBLOCK G_SELTABLE_UNBLOCK
#define SELPARENT_ELEMS G_SELPARENT_ELEMS   /* u32[4] parent element ids */
/* Sound voice table (SE_VoiceRequest). */
enum {
    VOICE_STRIDE = 0xA0, VOICE_SLOTS = 32,
    VOICE_AGE = 0x98, VOICE_STATE = 0x04, VOICE_ID_HI = 0x10, VOICE_ID_LO = 0x14, VOICE_PRIORITY = 0x3C, VOICE_OWNER = 0x88
};
#define VOICE_TABLE G_ENVSOUND_TABLE
/* Sound effect channel table (SE_Play). */
enum {
    SECH_STRIDE = 0x28, SECH_COUNT = 40,
    SECH_ID = 0x04, SECH_POS_PTR = 0x08, SECH_POS_COPY = 0x0C, SECH_TIMER = 0x18, SECH_VOLUME = 0x1A
};
/* Text table special ids (TextTable_GetEntryById). */
enum {
    TEXTID_SYSTEM = -50,          /* mode-specific system entry */
    TEXTID_SPECIAL_40 = -40, TEXTID_SPECIAL_45 = -45, TEXTID_SPECIAL_60 = -60,
    TEXTID_SPECIAL_70 = -70, TEXTID_SPECIAL_80 = -80, TEXTID_SPECIAL_90 = -90,
    TEXTENT_SIZE = 8
};
/* TCardTexLoad (card texture loader) fields. */
enum {
    TEX_CLOSING = 0x1C, TEX_BUFFER = 0x20, TEX_STATE = 0x24, TEX_AGE = 0x26,
    TEX_CUR_ID = 0x28, TEX_ADXF = 0x2C, TEX_RETRY_ID = 0x44, TEX_REQ_ID = 0x48,
    TEX_SIZE = 0x4C, TEX_CALLBACK = 0x50,
    TEX_COUNT = 0x137A,           /* number of card textures */
    TEX_BUFFER_SIZE = 0x9800,
    TEX_AFS_PARTITION = 0xB3,
    TEX_AGE_LIMIT = 0x1770,
    TEXSTATE_LOADING = 1, TEXSTATE_AGING = 2, TEXSTATE_READY = 3
};
/* ARAM file cache (File_ReadBlockToAram). */
enum {
    FCACHE_COUNT = 0x04, FCACHE_ENTRIES = 0x0C, FCACHE_ENTRY_SIZE = 0x14,
    FCENT_ARAM_OFS = 0x08, FCENT_SIZE = 0x0C, FCENT_EXTRA = 0x10
};
/* Deck additions. */
enum {
    STK_OLD_CARDS = 0x08,         /* copy of the old card id list (0x64 bytes) */
    DECK_LAYER = 0xB8,
    DECK_TEXTBOXES = 0x190,       /* 5 text boxes, stride 0x10 */
    DECK_TEXTBOX_FLAGS = 0x1D8,
    DECK_CATEGORY_COUNTS = 0x1E0, /* u32[18] per-category card counters */
    DECK_CATEGORIES = 18,
    DECK_DIRTY_REMOVED = 0x10,    /* cards were dropped on rebuild */
    DECK_LAYER_ELEM_ID = 0x54,
    DECK_TEXTBOX_ELEM_FIRST = 0x5E,
    CARDREC_TYPE = 0x96           /* s16 card-record type (category lookup) */
};
#define DECK_TEXTBOX_INIT G_DECK_TEXTBOX_INIT
/* TCardDetailPage fields. */
enum {
    DETAIL_CUR_LAYER = 0x20, DETAIL_PREV_LAYER = 0x24, DETAIL_NEXT_LAYER = 0x28,
    DETAIL_PAGE = 0x2C, DETAIL_LAST_PAGE = 0x30, DETAIL_SLOT_STATE = 0x34,
    DETAIL_SLOT_STATE_SAVED = 0x80, DETAIL_FLIP_TIMER = 0xCC,
    DETAIL_ANIM_STATE = 0xE8, DETAIL_PENDING = 0xF0
};
/* Save file crypt. */
enum { SAVE_FILE_SEED = 0xE288 };  /* u32 seed stored after the encrypted data */
/* Cached text resource table (StrTable3c30_FindOrCreate). */
enum {
    STRTAB_ENTRIES = 0x1C, STRTAB_GROUPS = 0x5C, STRTAB_KEEPALIVE = 0x9C,
    STRTAB_SLOTS = 16, STRTAB_ENTRY_SIZE = 0x20
};
#define STRTAB_DEFAULT_STR G_STRTAB_DEFAULT_STR
/* NameString_Get source kinds. */
enum {
    NAMEKIND_SEAT = 0, NAMEKIND_REMOTE_A = 1, NAMEKIND_LOCAL = 2, NAMEKIND_REMOTE_B = 3, NAMEKIND_CARD = 4,
    IDENT_NAME = 0x370,           /* char[] player name inside an identity record */
    IDENT_LOCAL = 0xFFFF          /* identity id of the local player */
};
/* TAdjustDeck state. */
enum {
    ADJDECK_OWNER = 0x1C, ADJDECK_RECORD_COUNT = 0x84, ADJDECK_VALIDATE_OUT = 0x88,
    ADJDECK_STATE = 0x674, ADJDECK_RESULT_FLAGS = 0x678,
    ADJ_RESULT_REPAIRED = 1, ADJ_RESULT_DATE_UPDATED = 2,
    OPPREC_SIZE = 0x84, OPPREC_CARDS = 0x14, OPPREC_DATE = 0x7C,
    BATSTATS_RECORDS = 0x12E0,
    VALIDATE_ERROR_MASK = 0x7FF, VALIDATE_DATE_STALE = 0x80000,
    STK_VALIDATE_ARG = 0x08
};
/* WEntryArray fields. */
enum { WEARR_ITEMS = 0x04, WEARR_BLOCK = 0x08, WENTRY_KIND_COUNT = 14 };
/* Word filter table. */
enum { BADWORD_ENTRY_SIZE = 0x14 };
#define BADWORD_TABLE G_BADWORD_TABLE      /* 0x14-byte entries: lower-case bad word */
#define BADWORD_MASK_CHARS G_BADWORD_MASK_CHARS /* replacement characters */
/* TCCAeObjCard text. */
enum {
    CARDOBJ_KIND = 0x33, CARDOBJ_LABEL = 0x38, CARDOBJ_OUT = 0x3C, CARDOBJ_COUNT_A = 0x40,
    CARDOBJ_COUNT_B = 0x44, CARDOBJ_PAGE = 0x46, CARDOBJ_FLAGS = 0x49, CARDOBJ_MODE = 0x4A,
    TEXTLABEL_COLOR = 4
};
#define UI_COLOR_YELLOW 0xFFFFFF00u
#define UI_COLOR_LIGHT_BLUE 0xFF6666FFu
#define UI_COLOR_WHITE 0xFFFFFFFFu
/* TAeViewCardImage fields. */
enum {
    VIEWIMG_PARTICLE_LAYER = 0x24, VIEWIMG_LAYER_E = 0x2C, VIEWIMG_FADE = 0x30,
    VIEWIMG_LAYERS = 0x20, VIEWIMG_FLAGS = 0xDC,
    STK_PARTICLE_PARAMS = 0x08
};
#define VIEWIMG_INIT_VEC G_VIEWIMG_INIT_VEC
/* TWindowSubSymbolChat fields. */
enum {
    SYMCHAT_STATE = 0x1C, SYMCHAT_ROW_COL = 0x1E, SYMCHAT_SLOT_ID = 0x20, SYMCHAT_SYMBOL = 0x28,
    SYMCHAT_PARENT = 0x2C, SYMCHAT_PREVIEW = 0x30, SYMCHAT_PREVIEW_B = 0x34, SYMCHAT_MENU = 0x38,
    SYMCHAT_MAIN_MENU = 0x3C, SYMCHAT_CONFIRM = 0x40, SYMCHAT_SOUND_WINDOW = 0x44,
    SYMCHAT_FACE_WINDOW = 0x48, SYMCHAT_PARTS_LIST = 0x4C, SYMCHAT_PARTS_SET = 0x50,
    SYMCHAT_HELP = 0x54, SYMCHAT_KEYBOARD = 0x58
};
/** 8002EE88 PSO3_Text_AppendShift (23 instructions). Shift the UTF-16 tail right by one code unit, including its terminator. */
void port_Text_AppendShift(CPUState* ctx){u32 text=ctx->gpr[3],tail=g_u32(ctx,text)+g_u32(ctx,text+TEXTBUF_LENGTH)*2,rest=0;while(g_u16(ctx,tail)){tail+=2;rest++;}do{g_w16(ctx,tail+2,g_u16(ctx,tail));tail-=2;}while(rest--);g_w32(ctx,text+TEXTBUF_COUNT,g_u32(ctx,text+TEXTBUF_COUNT)+1);}
/** 8002E9E4 PSO3_Text_ConvertToU16 (56 instructions). Decode the selected language and Shift-JIS byte pairs into the existing word buffer. */
void port_Text_ConvertToU16(CPUState* ctx){u32 text=ctx->gpr[3],src=ctx->gpr[4],dst=g_u32(ctx,text),count=0;g_w32(ctx,text+TEXTBUF_COUNT,0);g_w32(ctx,text+TEXTBUF_LENGTH,0);if(!src)return;int is_japanese=!g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK);if(g_u8(ctx,src)==TEXT_ESCAPE_CHAR){int tag=g_s8(ctx,src+1);src+=2;if((tag=='J'&&!is_japanese)||(tag=='E'&&is_japanese))return;}while(g_u8(ctx,src)){u32 ch=g_u8(ctx,src++);if(is_japanese&&((ch&0xE0)==0x80||(ch&0xE0)==0xE0))ch=(ch<<8)|g_u8(ctx,src++);g_w16(ctx,dst,ch);dst+=2;g_w32(ctx,text+TEXTBUF_COUNT,++count);}g_w16(ctx,dst,0);g_w32(ctx,text+TEXTBUF_LENGTH,count);}
/** 8008D110 PSO3_Kbd_QueueKey (34 instructions). Exclude layout control codes and append at most eight key codes. */
void port_Kbd_QueueKey(CPUState* ctx){u32 s=ctx->gpr[3],raw=ctx->gpr[4],c=raw&255;int layout=guest_call(ctx,PSO3_Kbd_GetLayoutKind_8008D108,G_KBD_STATE)&255;if((layout&&c==0x5B)||((raw-0x54)&255)<=2||c==0x57)return;u32 n=g_u8(ctx,s+KBD_QUEUE_COUNT);if(n<KBD_QUEUE_CAPACITY){g_w8(ctx,s+KBD_QUEUE_COUNT,n+1);g_w8(ctx,s+KBD_QUEUE+n,raw);}}
/** 8008D198 PSO3_Kbd_PruneRepeat (25 instructions). Reset released keys in the eight repeat slots. */
void port_Kbd_PruneRepeat(CPUState* ctx){u32 s=ctx->gpr[3];for(int i=0;i<KBD_REPEAT_SLOTS;i++){u32 p=s+KBD_REPEAT+2*i;if(!guest_call(ctx,PSO3_Kbd_IsKeyDown_8008D0CC,s,g_u8(ctx,p))){g_w8(ctx,p,0);g_w8(ctx,p+1,KBD_REPEAT_DELAY);}}}
/** 8008D1FC PSO3_Kbd_TickRepeat (40 instructions). Tick the first matching slot, or seed every empty slot as the original does. */
void port_Kbd_TickRepeat(CPUState* ctx){u32 s=ctx->gpr[3],c=ctx->gpr[4];for(int i=0;i<KBD_REPEAT_SLOTS;i++){u32 p=s+KBD_REPEAT+2*i;if(g_u8(ctx,p)==(c&255)){g_w8(ctx,p+1,g_u8(ctx,p+1)-1);if(g_s8(ctx,p+1)<=0){guest_call(ctx,PSO3_Kbd_QueueKey,s,c);g_w8(ctx,p+1,g_u8(ctx,p+1)+KBD_REPEAT_INTERVAL);}return;}}for(int i=0;i<KBD_REPEAT_SLOTS;i++){u32 p=s+KBD_REPEAT+2*i;if(!g_u8(ctx,p)){g_w8(ctx,p,c);g_w8(ctx,p+1,KBD_REPEAT_DELAY);}}ctx->gpr[3]=KBD_REPEAT_DELAY;}
/** 8008D29C PSO3_Kbd_ProcessRawCode (46 instructions). Ignore release codes and update the held-key bitmap with layout-gated queue/repeat handling. */
void port_Kbd_ProcessRawCode(CPUState* ctx){u32 s=ctx->gpr[3],raw=ctx->gpr[4],bits=ctx->gpr[5],c=raw&255;if(!c||(raw&0x80))return;u32 off=((raw&127)>>5)*4,mask=1u<<(raw&31);if(g_u32(ctx,KBD_REPEATABLE_MASK+off)&mask){if(!((g_u32(ctx,s+KBD_HELD_BITS+off)|g_u32(ctx,bits+off))&mask))guest_call(ctx,PSO3_Kbd_QueueKey,s,raw);guest_call(ctx,PSO3_Kbd_TickRepeat,s,raw);}g_w32(ctx,bits+off,g_u32(ctx,bits+off)|mask);}
/** 802EBC7C PSO3_TCCAeObjDeck_Ctor (60 instructions). Initialize deck ownership, card slots, title, date and animated layer. */
void port_TCCAeObjDeck_Ctor(CPUState* ctx){u32 s=ctx->gpr[3],owner=ctx->gpr[5],layer=ctx->gpr[6],name=ctx->gpr[7],cards=ctx->gpr[8],v=ctx->gpr[9],date=ctx->gpr[10];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,s+OBJ_VTABLE,VTABLE_TCCAeObjDeck);g_w32(ctx,s,g_u32(ctx,SMALL_DATA(-0x6718)));g_w32(ctx,s+DECK_OWNER,owner);g_w32(ctx,s+DECK_FIRST_CARD_ID,0);g_w32(ctx,s+DECK_DIRTY_FLAGS,0);g_w32(ctx,s+DECK_TYPE,-1);g_w32(ctx,s+DECK_LAYER,0);guest_call(ctx,PSO3_TCCAeObjDeck_ClearCards,s);g_w32(ctx,s+0x40,v);guest_call(ctx,SDK_strncpy,s+DECK_NAME,name,0x19);if(cards)for(int i=0;i<DECK_MAX_CARDS;i++)guest_call(ctx,PSO3_TCCAeObjDeck_AddCard,s,(u32)g_s16(ctx,cards+2*i),0);if(date)guest_call(ctx,PSO3_TCCAeObjDeck_CopyDeckHeader,s+DECK_DATE,date);else guest_call(ctx,PSO3_DateTime_Get,s+DECK_DATE);guest_call(ctx,PSO3_TCCAeObjDeck_CreateLayer,s,layer);ctx->gpr[3]=s;}
/* MemCard fields (named in readability round 3). */
enum {
    CFREC_GUILDCARD_NAME = 0x150,   /* string "GUILDCARD_FILE" in the file record */
    CFREC_DATA_SYSTEM = 0x120,   /* 16 bytes of header data copied from the file record */
};

/** 80119228 PSO3_MemCard_FillCharacterFileHeader (61 instructions). Build the character-file metadata in the original guest stack buffer. */
void port_MemCard_FillCharacterFileHeader(CPUState* ctx){u32 sp=port_frame_enter(ctx,0x70),file_rec=G_CF_FILE_REC;guest_call(ctx,SDK_memset,sp+STK_HDR,0,HDR_SIZE);guest_call(ctx,SDK_strcpy,sp+STK_HDR,file_rec+(g_s8(ctx,G_MC_ACTIVE_SLOT)>=0?0xAC:0x74));guest_call(ctx,SDK_strcpy,sp+STK_HDR_NAME,file_rec+CFREC_GUILDCARD_NAME);guest_call(ctx,SDK_memmove,sp+STK_HDR_BLOCK,file_rec+CFREC_DATA_SYSTEM,0x10);int mode=g_s8(ctx,G_MC_ACTIVE_SLOT)>=0;guest_call(ctx,PSO3_MemCard_SetFileBannerIcon,sp+STK_HDR,mode?6:1);g_w16(ctx,sp+0x54,1);g_w16(ctx,sp+0x56,1);g_w32(ctx,sp+0x58,0);g_w16(ctx,sp+0x5C,0);g_w32(ctx,sp+0x60,g_u32(ctx,G_CARD_CHAR_IMAGE));g_w32(ctx,sp+0x64,SAVE_FILE_SIZE);guest_call(ctx,PSO3_MemCard_BuildFile,g_u32(ctx,G_CARD_FILE_BUF),sp+STK_HDR,mode);guest_call(ctx,PSO3_Stub_Nop_CE,sp+STK_HDR);port_frame_leave(ctx,0x70);}
/** 8027D864 PSO3_CharCtl_BindBones (61 instructions). Resolve deck-editor layout transforms and initialize sorting and state. */
void port_CharCtl_BindBones(CPUState* ctx){u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x50);guest_call(ctx,PSO3_TCDeckEdit_BuildMainLayout,self);for(int i=0;i<DECKEDIT_SLOT_COUNT;i++)guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,g_u32(ctx,self+DECKEDIT_LAYER_B)+AELAYER_ELEM,g_u32(ctx,DECKEDIT_SLOT_IDS+4*i),self+DECKEDIT_SLOT_XFORMS+0x30*i);guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,g_u32(ctx,self+DECKEDIT_LAYER_A)+AELAYER_ELEM,0x43,self+DECKEDIT_XFORM_288);guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,g_u32(ctx,self+DECKEDIT_LAYER_B)+AELAYER_ELEM,g_u32(ctx,DECKEDIT_SLOT_IDS),sp+STK_XFORM);set_fpr(ctx,1,(float)(g_f32(ctx,sp+STK_XFORM_Y1)-g_f32(ctx,sp+STK_XFORM_Y0)));guest_call(ctx,PSO3_fabs);write_f32(ctx,self+DECKEDIT_ROW_HEIGHT,ctx->fpr[1]);u32 sort_window=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xB8);if(sort_window)sort_window=guest_call(ctx,PSO3_TCCWindowSelDeckSort_Ctor,sort_window,self,self+DECKEDIT_SORT_ARG);g_w32(ctx,self+DECKEDIT_SORT_WINDOW,sort_window);guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,7);guest_call(ctx,PSO3_PushState624,self,1);guest_call(ctx,PSO3_BGM_PlayFile_8013125C,g_u32(ctx,G_DECKEDIT_BGM_FILE));port_frame_leave(ctx,0x50);}
/** 80154BAC PSO3_BattleHud_SetStageText (62 instructions). Parse the stage-control suffix and choose the battle-specific fallback. */
void port_BattleHud_SetStageText(CPUState* ctx){u32 text=ctx->gpr[4],out=ctx->gpr[5],cursor=text;g_w32(ctx,out,0);while(g_u8(ctx,cursor)&&g_u8(ctx,cursor)!=TEXT_ESCAPE_CHAR)cursor++;if(!g_u8(ctx,cursor)){ctx->gpr[3]=text;return;}cursor++;if((s8)guest_call(ctx,PSO3_Battle_GetStageFlag4418,9)>0){u32 ctrl=g_u8(ctx,cursor),flags=0;for(int i=0;i<4;i++)if(!(ctrl&(1u<<i)))flags|=0x100u<<i;g_w32(ctx,out,flags);if(guest_call(ctx,PSO3_Scene_GetCurrentSubIfCardBattle,(u32)(s32)(s8)ctrl))cursor++;else{ctx->gpr[3]=guest_call(ctx,PSO3_Text_GetGroup2,0x155);return;}}ctx->gpr[3]=cursor;}
/** 802A43EC PSO3_Ptmf_DispatchState (63 instructions). Lazily copy the member-function dispatch table and invoke its selected entry. */
void port_Ptmf_DispatchState(CPUState* ctx){u32 self=ctx->gpr[3],arg=ctx->gpr[4],table=PTMF_TABLE;if(!g_s8(ctx,G_PTMF_TABLE_COPY_DONE)){for(int i=0;i<PTMF_COUNT;i++)g_w32(ctx,table+PTMF_COPY+4*i,g_u32(ctx,table+4*i));g_w8(ctx,G_PTMF_TABLE_COPY_DONE,1);}u32 entry=table+PTMF_COPY+(g_u16(ctx,arg+MSG_STATE)&255)*PTMF_SIZE;if(guest_call(ctx,SDK___ptmf_test,entry)){ctx->gpr[12]=entry;guest_call(ctx,SDK___ptmf_scall,self,arg);}}
/** 80271AA4 PSO3_TCShopDeckSequence_Dtor (63 instructions). Close shop children, clear the NPC slot and send its original closing packet. */
void port_TCShopDeckSequence_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],delete_flags=ctx->gpr[4];if(s){u32 sp=port_frame_enter(ctx,0x30);g_w32(ctx,s+OBJ_VTABLE,VTABLE_TCShopDeckSequence);guest_call(ctx,PSO3_TShopSequence_OnClose,s);release48(ctx,s+SHOPSEQ_UI_OBJ_A,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+SHOPSEQ_UI_OBJ_B,PSO3_UIObject_MarkForDelete_80017B74);guest_call(ctx,PSO3_Window_CloseViaThunk7Alt,s);release48(ctx,s+SHOPSEQ_WINDOW_A,PSO3_Window_Close);release48(ctx,s+SHOPSEQ_WINDOW_B,PSO3_Window_Close);u32 npc_area_id=guest_call(ctx,PSO3_TShopSequence_GetNpcAreaId,s);g_w32(ctx,SHOP_NPC_SLOTS+4*npc_area_id,0);guest_call(ctx,PSO3_GetGlobalByte6CC8ViaThunk,sp+STK_PACKET);g_w8(ctx,sp+STK_PACKET_FLAG,0);guest_call(ctx,PSO3_Net_PrepareAndSend,sp+STK_PACKET);guest_call(ctx,PSO3_TShopSequence_Dtor,s,0);if((s16)delete_flags>0)guest_call(ctx,PSO3_Heap_Free,s);port_frame_leave(ctx,0x30);}ctx->gpr[3]=s;}
/** 8016025C PSO3_WEntry_SetCardNameAndOwned (64 instructions). Populate a card row, owned count and restricted-card tint/flags. */
void port_WEntry_SetCardNameAndOwned(CPUState* ctx){u32 row=ctx->gpr[3],card_rec=ctx->gpr[4],count=ctx->gpr[5],card_id=ctx->gpr[6],a=ctx->gpr[7],b=ctx->gpr[8],kind=g_u8(ctx,card_rec+CARDREC_RESTRICT_KIND);int restricted=(b&&(kind==4||((kind-11)&255)<=2||kind==3))||(a&&(s32)count<=1);write_f32(ctx,row+WENTRY_ROW_X,C48(WENTRY_ROW_X_CONST));u32 name=guest_call(ctx,PSO3_TCShopTradeSequence_CardRec_GetName,card_rec);g_w32(ctx,row+WENTRY_NAME,guest_call(ctx,PSO3_WEntry_SetOwnedStr,row,name,g_u32(ctx,row+WENTRY_NAME),0,0));guest_call(ctx,PSO3_WEntry_SetOwnedStrCount_Thunk,row,count);g_w32(ctx,row+WENTRY_COLOR_A,restricted?WENTRY_COLOR_DIM:WENTRY_COLOR_NORMAL);g_w32(ctx,row+WENTRY_COLOR_B,restricted?WENTRY_COLOR_DIM:WENTRY_COLOR_NORMAL);g_w32(ctx,row+WENTRY_CARD_ID,card_id);g_w16(ctx,row+WENTRY_FLAGS,g_u16(ctx,row+WENTRY_FLAGS)|0x45|(restricted?0x80:0));}
/** 80168630 PSO3_Effect_SpawnAtWidgetKind (65 instructions). Derive a widget row position and spawn its type-specific light. */
void port_Effect_SpawnAtWidgetKind(CPUState* ctx){u32 s=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],kind=ctx->gpr[31],sp=port_frame_enter(ctx,0x30);u32 i=guest_call(ctx,PSO3_Math_Index16);guest_call(ctx,PSO3_FileType_GetMagic,s,i,sp+STK_FX_MAGIC,0);guest_call(ctx,PSO3_FileType_ComputeScaledMagic,s,a,b);write_f32(ctx,sp+STK_FX_POS,(float)(g_f32(ctx,s+WFX_BASE_X)+(float)ctx->fpr[1]));float row=cv48(ctx,sp+STK_FX_CVT,b^0x80000000,INT_TO_F64_BIAS_A);float y=(float)ma48(ctx,C48(CP_F32_19_0),row,g_f32(ctx,s+WFX_BASE_Y));y=(float)(C48(CP_F32_10_0)+y);write_f32(ctx,sp+STK_FX_POS_Y,(float)(C48(CP_F32_26_0)+y));switch(g_u32(ctx,sp+STK_FX_MAGIC)){case 1:kind=3;break;case 2:kind=4;break;case 4:kind=5;break;case 10:kind=6;break;}guest_call(ctx,PSO3_TWindowEffectLight_Create,sp+STK_FX_POS,kind,g_u32(ctx,G_GAME_HUD_SEAT));port_frame_leave(ctx,0x30);}
/** 80284DF0 PSO3_TCDeckEditSubBase_Ctor (65 instructions). Initialize the deck submenu and materialize owned/used card histograms. */
void port_TCDeckEditSubBase_Ctor(CPUState* ctx){u32 s=ctx->gpr[3],a=ctx->gpr[4],parent=ctx->gpr[5],b=ctx->gpr[6],deck=ctx->gpr[7],counts=ctx->gpr[8],c=ctx->gpr[9],copy=ctx->gpr[10],flag=g_u32(ctx,ctx->gpr[1]+8);guest_call(ctx,PSO3_TObject_Ctor_80134A60,s,parent);g_w32(ctx,s+OBJ_VTABLE,VTABLE_TCDeckEdit_SubMenu_SelectCard);g_w32(ctx,s,g_u32(ctx,G_CLASSNAME_TCDECKEDIT_SUBMENU_SELECTCARD));g_w32(ctx,s+DECKEDIT_PACKAGE,0);g_w32(ctx,s+SUBDECK_ARG_A,a);g_w32(ctx,s+DECKEDIT_FLAGS,0);g_w32(ctx,s+SUBDECK_ARG_B,b);g_w32(ctx,s+SUBDECK_DECK,deck);g_w32(ctx,s+SUBDECK_OWNED_COUNTS,counts);g_w32(ctx,s+0xC20,0);g_w32(ctx,s+SUBDECK_ARG_C,c);g_w32(ctx,s+SUBDECK_DECK_TYPE,deck?guest_call(ctx,PSO3_Object_Get20C,deck):0xFFFFFFFF);if(flag)guest_call(ctx,PSO3_Object_Set2558Bit4,s);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectCard_ResetFields,s);if(g_u32(ctx,s+SUBDECK_DECK)){if(copy)guest_call(ctx,SDK_memmove,s+SUBDECK_USED_COPY,copy,SUBDECK_USED_COPY_SIZE);else guest_call(ctx,PSO3_CardCount_DumpAll,g_u32(ctx,s+SUBDECK_OWNED_COUNTS),s+SUBDECK_USED_COPY);guest_call(ctx,PSO3_Card_CountHistogram,g_u32(ctx,s+SUBDECK_DECK),s+SUBDECK_HISTOGRAM);}ctx->gpr[3]=s;}
/** 8012D5F4 PSO3_TShopGenerator_CheckRangeAndFacing (66 instructions). Require distance and the player's transformed facing-vector dot threshold. */
void port_TShopGenerator_CheckRangeAndFacing(CPUState* ctx){u32 s=ctx->gpr[3],p=ctx->gpr[4],sp=port_frame_enter(ctx,0x40);float range=ctx->fpr[1];guest_call(ctx,PSO3_Vec3_DistSq,p+OBJ_POS,s+OBJ_POS);if(!(ctx->fpr[1]<=(float)(range*range))){ctx->gpr[3]=0;port_frame_leave(ctx,0x40);return;}for(int i=0;i<3;i++)g_w32(ctx,sp+STK_FACING+4*i,g_u32(ctx,FACING_VEC_INIT+4*i));guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,G_NJ_ENVMAP_MATRIX);guest_call(ctx,PSO3_Nj_RotateY_80387898,0,g_u32(ctx,p+OBJ_YAW));guest_call(ctx,PSO3_Nj_CalcVector_80387438,0,sp+STK_FACING,sp+STK_FACING);guest_call(ctx,PSO3_Nj_PopMatrix_80388200);for(int i=0;i<3;i++)write_f32(ctx,sp+STK_TO_SHOP+4*i,(float)(g_f32(ctx,s+OBJ_POS+4*i)-g_f32(ctx,p+OBJ_POS+4*i)));guest_call(ctx,PSO3_Nj_Vec3_Normalize,sp+STK_TO_SHOP);guest_call(ctx,PSO3_Nj_Vec3_Dot_80387044,sp+STK_FACING,sp+STK_TO_SHOP);ctx->gpr[3]=!(ctx->fpr[1]>C48(CP_F32_M0_5));port_frame_leave(ctx,0x40);}
/** 8030F364 PSO3_TAeIconDeckInfo_UpdateLayerVisibility (67 instructions). Refresh dirty text and propagate hidden state to the active deck layers. */
void port_TAeIconDeckInfo_UpdateLayerVisibility(CPUState* ctx){u32 s=ctx->gpr[3];if(g_u32(ctx,s+DECKINFO_FLAGS)&DECKINFO_TEXT_DIRTY){guest_call(ctx,PSO3_LayoutElem_SetTextAndClearAe,s);g_w32(ctx,s+DECKINFO_FLAGS,g_u32(ctx,s+DECKINFO_FLAGS)&~1u);}u32 fn=(g_u32(ctx,s+DECKINFO_FLAGS)&DECKINFO_HIDDEN)?PSO3_CardObjFlags_Set20_8024F244:PSO3_AeFlags4_ClearE0,k=g_u32(ctx,s+DECKINFO_TYPE),p;if(k<=1&&(p=g_u32(ctx,s+DECKINFO_TYPE_LAYERS+4*k)))guest_call(ctx,fn,p+AELAYER_ELEM);if((p=g_u32(ctx,s+DECKINFO_BASE_LAYER)))guest_call(ctx,fn,p+AELAYER_ELEM);}
/** 8019488C PSO3_Popup_CreateWithYesNo (69 instructions). Build a message menu and Yes/No child once, sharing layout and owner flags. */
void port_Popup_CreateWithYesNo(CPUState* ctx){u32 s=ctx->gpr[3],scroll=ctx->gpr[4],text=ctx->gpr[5],pos=ctx->gpr[6];float gap=ctx->fpr[1];if(g_u32(ctx,s+POPUP_MENU)||g_u32(ctx,s+POPUP_YESNO)){ctx->gpr[3]=pos;return;}u32 sp=port_frame_enter(ctx,0x20),w=scroll?guest_call(ctx,PSO3_TWindowMenu_CreateWithScroll,pos,1,scroll,g_u32(ctx,s+POPUP_LAYOUT)):guest_call(ctx,PSO3_TWindowMenu_Create,pos,1,g_u32(ctx,s+POPUP_LAYOUT));g_w32(ctx,s+POPUP_MENU,w);if(w&&g_u32(ctx,s+POPUP_OWNER_FLAGS))g_w32(ctx,w+WINDOW_OWNER_FLAGS,g_u32(ctx,s+POPUP_OWNER_FLAGS));guest_call(ctx,PSO3_TWindow_AddItem,w,text,0x21,0);guest_call(ctx,PSO3_TWindowBase_SetFlag40,w);guest_call(ctx,PSO3_TWindow_SetFlag74Bit7,w);set_fpr(ctx,1,gap);guest_call(ctx,PSO3_TWindow_LayoutEntriesVertical,w);guest_call(ctx,PSO3_Object_GetPosPair,s,sp+STK_POS_PAIR);w=guest_call(ctx,PSO3_TWindowMenu_CreateYesNo,sp+STK_POS_PAIR,g_u32(ctx,s+POPUP_LAYOUT),0,0);g_w32(ctx,s+POPUP_YESNO,w);if(w&&g_u32(ctx,s+POPUP_OWNER_FLAGS))g_w32(ctx,w+WINDOW_OWNER_FLAGS,g_u32(ctx,s+POPUP_OWNER_FLAGS));port_frame_leave(ctx,0x20);}
/** 802EB118 PSO3_TCCAeObjDeck_AddCard (70 instructions). Validate and append a card, establish first-card deck type and refresh or defer summaries. */
void port_TCCAeObjDeck_AddCard(CPUState* ctx){u32 s=ctx->gpr[3],raw=ctx->gpr[4],update=ctx->gpr[5];s32 id=(s16)raw;if(id<=-1||id>DECK_MAX_CARD_ID||g_s32(ctx,s+DECK_CARD_COUNT)>=DECK_MAX_CARDS){ctx->gpr[3]=0;return;}u32 rec=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,raw);if(!rec){ctx->gpr[3]=0;return;}if(!g_u32(ctx,s+DECK_CARD_COUNT)){s32 kind=g_s8(ctx,rec+CARDREC_KIND);if(kind!=0&&kind!=1){ctx->gpr[3]=0;return;}g_w32(ctx,s+DECK_TYPE,kind);g_w32(ctx,s+DECK_FIRST_CARD_ID,id);}u32 n=g_u32(ctx,s+DECK_CARD_COUNT);g_w32(ctx,s+DECK_CARD_COUNT,n+1);g_w16(ctx,s+DECK_CARDS+2*n,raw);if(update){guest_call(ctx,PSO3_TCCAeObjDeck_CountCardsByType,s);guest_call(ctx,PSO3_TCCAeObjDeck_RefreshSummaryText,s);}else g_w32(ctx,s+DECK_DIRTY_FLAGS,g_u32(ctx,s+DECK_DIRTY_FLAGS)|DECK_DIRTY_SUMMARY);ctx->gpr[3]=1;}
/** 8017A1C0 PSO3_TOptionRumble_Update (71 instructions). Advance the in-game option menu and its rumble selection child. */
void port_TOptionRumble_Update(CPUState* ctx){u32 s=ctx->gpr[3];switch(g_s8(ctx,s+OPTRUMBLE_STATE)){case 0:case 1:release48(ctx,s+OPTRUMBLE_SUBMENU,PSO3_Window_Close);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,s+OPTRUMBLE_MENU));g_w8(ctx,s+OPTRUMBLE_STATE,2);case 2:if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,s+OPTRUMBLE_MENU))){u32 p=g_u32(ctx,s+OPTRUMBLE_OWNER);guest_call(ctx,g_u32(ctx,g_u32(ctx,p+OBJ_VTABLE)+VT_SLOT9),p);g_w8(ctx,s+OPTRUMBLE_STATE,5);}else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,s+OPTRUMBLE_MENU)))g_w8(ctx,s+OPTRUMBLE_STATE,3);break;case 3:{u32 id=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+OPTRUMBLE_MENU));g_w32(ctx,s+OPTRUMBLE_SUBMENU,guest_call(ctx,PSO3_TOptionRumble_CreateOptionSubMenu,s,id));g_w8(ctx,s+OPTRUMBLE_STATE,4);}case 4:guest_call(ctx,PSO3_TOptionRumble_OnRumbleOptionChanged,s);guest_call(ctx,PSO3_TOptionRumble_ApplySelectedOption,s);if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_b,g_u32(ctx,s+OPTRUMBLE_SUBMENU)))g_w8(ctx,s+OPTRUMBLE_STATE,1);break;}}
/** 8030EFBC PSO3_DeckInfoPanel_Refresh (73 instructions). Cache deck title, localized card name, counts and date when its generation changes. */
void port_DeckInfoPanel_Refresh(CPUState* ctx){u32 s=ctx->gpr[3],d=ctx->gpr[4],check=ctx->gpr[5];if(!d)return;if(check==1&&guest_call(ctx,PSO3_Object_Get40B,d)==g_u32(ctx,s+DECKINFO_GENERATION))return;g_w32(ctx,s+DECKINFO_TYPE,guest_call(ctx,PSO3_Object_Get20C,d));u32 p=guest_call(ctx,PSO3_Object_GetAt24,d);guest_call(ctx,SDK_strncpy,s+DECKINFO_TITLE,p,0x18);p=guest_call(ctx,PSO3_CardSlot_GetWheelPosition,d);p=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,p);if(p)guest_call(ctx,SDK_strncpy,s+DECKINFO_CARD_NAME,p+(g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)?0xBF:0xB4),10);for(int i=0;i<DECK_CATEGORIES;i++){p=guest_call(ctx,PSO3_Table_GetSlot1e0,d,i);guest_call(ctx,PSO3_Number_ToDigitWords,p,s+DECKINFO_COUNTS+8*i,2,1);}p=guest_call(ctx,PSO3_Object_GetAtB0,d);ctx->cr&=~(1u<<25);guest_call(ctx,SDK_snprintf,s+DECKINFO_DATE,15,DECKINFO_DATE_FMT,g_u16(ctx,p),g_u8(ctx,p+2),g_u8(ctx,p+3));g_w32(ctx,s+DECKINFO_GENERATION,guest_call(ctx,PSO3_Object_Get40B,d));g_w32(ctx,s+DECKINFO_FLAGS,g_u32(ctx,s+DECKINFO_FLAGS)|1);}
/** 80306C6C PSO3_SmoothParam_UpdateTowardsA (73 instructions). Select the motion direction and recompute distance and acceleration when target/time changes. */
void port_SmoothParam_UpdateTowardsA(CPUState* ctx){u32 s=ctx->gpr[3],time=ctx->gpr[4],target=ctx->gpr[5];float factor=ctx->fpr[1];int changed=g_u32(ctx,s+SMOOTH_TARGET)!=target;if(changed){u32 mode=g_u32(ctx,s+SMOOTH_MODE);if((s32)target<=g_s32(ctx,s+SMOOTH_CUR_INDEX)){if(mode==0||mode==3)guest_call(ctx,PSO3_Object_Set5cOne,s);}else if(mode==2||mode==1)guest_call(ctx,PSO3_Object_Set5cThree,s);g_w32(ctx,s+SMOOTH_TARGET,target);}if(changed||g_u32(ctx,s+SMOOTH_TIME)!=time){u32 sp=port_frame_enter(ctx,0x40);set_fpr(ctx,1,(float)(g_f32(ctx,s+SMOOTH_TO)-g_f32(ctx,s+SMOOTH_FROM)));guest_call(ctx,PSO3_fabsf_80013FE8);float distance=ctx->fpr[1],time_f=cv48(ctx,sp+STK_CVT_TIME,time^0x80000000,INT_TO_F64_BIAS_B),target_f=cv48(ctx,sp+STK_CVT_TARGET,g_u32(ctx,s+SMOOTH_TARGET)^0x80000000,INT_TO_F64_BIAS_B);float speed=(float)(distance*(float)(time_f/target_f));write_f32(ctx,s+SMOOTH_SPEED,speed);write_f32(ctx,s+SMOOTH_ACCEL,(float)(factor*(float)(g_f32(ctx,s+SMOOTH_SPEED)-g_f32(ctx,s+SMOOTH_SPEED_REF))));g_w32(ctx,s+SMOOTH_TIME,time);port_frame_leave(ctx,0x40);}}
/** 8027ABC4 PSO3_TAeScrollBar_Create (75 instructions). Construct the deck-list scrollbar from its two animated layers and transformed endpoints. */
void port_TAeScrollBar_Create(CPUState* ctx){u32 s=ctx->gpr[3];if(g_u32(ctx,s+DECKEDIT_SCROLLBAR))return;u32 sp=port_frame_enter(ctx,0x50);g_w32(ctx,s+DECKEDIT_SCROLL_LAYER_A,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+DECKEDIT_ROOT_LAYER),SCROLLBAR_ELEM_A,1));g_w32(ctx,s+DECKEDIT_SCROLL_LAYER_B,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+DECKEDIT_ROOT_LAYER),SCROLLBAR_ELEM_B,1));u32 layer_a=g_u32(ctx,s+DECKEDIT_SCROLL_LAYER_A),layer_b=g_u32(ctx,s+DECKEDIT_SCROLL_LAYER_B);if(layer_a&&layer_b){guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,layer_a+AELAYER_ELEM,SCROLLBAR_ELEM_XFORM,sp+STK_BAR_XFORM);for(int i=0;i<2;i++){g_w32(ctx,sp+STK_BAR_A+4*i,g_u32(ctx,SCROLLBAR_DEFAULT_A+4*i));g_w32(ctx,sp+STK_BAR_B+4*i,g_u32(ctx,SCROLLBAR_DEFAULT_B+4*i));}for(int i=0;i<2;i++){g_w32(ctx,sp+STK_BAR_A+4*i,g_u32(ctx,sp+STK_BAR_XFORM+4*i));g_w32(ctx,sp+STK_BAR_B+4*i,g_u32(ctx,sp+STK_BAR_XFORM_END+4*i));}s32 n=g_s32(ctx,s+DECKEDIT_LIST_COUNT);u32 pages=n>0?(n-1)/3+1:0,p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x60);if(p)p=guest_call(ctx,PSO3_TAeScrollBar_Ctor,p,g_u32(ctx,s+DECKEDIT_SCROLL_LAYER_B),g_u32(ctx,s+DECKEDIT_SCROLL_LAYER_A),sp+STK_BAR_A,sp+STK_BAR_B,pages,2);g_w32(ctx,s+DECKEDIT_SCROLLBAR,p);}port_frame_leave(ctx,0x50);}
/* SE voice record fields (named in readability round 3). */
enum {
    VOICE_NO_HANDLE = 0xC,   /* u32 nonzero: voice has no sound-lib handle (FX controls skipped) */
    VOICE_VOLUME_ADD_A = 0x40,   /* s32 volume term summed into the voice level (+0x28) */
    VOICE_VOLUME_ADD_B = 0x44,   /* s32 volume term summed into the voice level (+0x28) */
};

/** 8014B624 PSO3_SE_VoiceRequest (76 instructions). Reuse an eligible voice with raised priority or initialize the first free voice slot. */
void port_SE_VoiceRequest(CPUState* ctx){u32 id=ctx->gpr[3],owner=ctx->gpr[4],priority=ctx->gpr[5],arg=ctx->gpr[6],base=VOICE_TABLE,hi=id>>16,lo=id&65535;for(int i=0;i<VOICE_SLOTS;i++){u32 p=base+VOICE_STRIDE*i;s32 state=g_s32(ctx,p+VOICE_STATE);if((state==-1||state==1)&&!g_u32(ctx,p+VOICE_NO_HANDLE)&&g_u32(ctx,p+VOICE_ID_HI)==hi&&g_u32(ctx,p+VOICE_ID_LO)==lo&&g_s32(ctx,p+VOICE_AGE)<=2){if(g_s32(ctx,p+VOICE_PRIORITY)<(s32)priority)g_w32(ctx,p+VOICE_PRIORITY,priority);ctx->gpr[3]=i;return;}}for(int i=0;i<VOICE_SLOTS;i++){u32 p=base+VOICE_STRIDE*i;if(!g_u32(ctx,p+VOICE_STATE)){guest_call(ctx,PSO3_Rng_NextLCG_Thunk5,p,0,hi,lo,arg);g_w32(ctx,p+VOICE_PRIORITY,priority);g_w32(ctx,p+VOICE_VOLUME_ADD_A,0);g_w32(ctx,p+VOICE_VOLUME_ADD_B,0);g_w32(ctx,p+VOICE_OWNER,owner);g_w32(ctx,p+0x1C,0);ctx->gpr[3]=i;return;}}ctx->gpr[3]=(u32)-6;}
/** 80280CA0 PSO3_TCDeckEdit_SetCurrentEntryClamped (76 instructions). Keep the selected card in the two-row window and invalidate cards when the window moves. */
void port_TCDeckEdit_SetCurrentEntryClamped(CPUState* ctx){u32 self=ctx->gpr[3];s32 index=ctx->gpr[4];if(index<0||index>=g_s32(ctx,self+DECKEDIT_ENTRY_COUNT))return;s32 base=(index/4)*4,col=index-base;guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,self,col);s32 old_base=g_s32(ctx,self+DECKEDIT_WINDOW_BASE);if(base==old_base+4){col+=4;base=old_base;if(col<3||col>=8)col=4;guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,self,col);}if(g_s32(ctx,self+DECKEDIT_ENTRY_COUNT)-base<=4&&base>=4){s32 v=col+4;base-=4;if(v>=8)v=0;guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,self,v);}if(base/4!=g_s32(ctx,self+DECKEDIT_WINDOW_BASE)/4){for(int i=0;i<DECK_MAX_CARD_ID+1;i++){u32 p=g_u32(ctx,self+DECKEDIT_CARD_OBJS+4*i);if(p)guest_call(ctx,PSO3_Object_Set32Two,p);}g_w32(ctx,self+DECKEDIT_WINDOW_BASE,base);guest_call(ctx,PSO3_TCDeckEdit_Set255C,self,9);}}
/* SpriteWidget fields (named in readability round 3). */
enum {
    SPRW_POS = 0xC,   /* Vec2 (x,y) position, copied from descriptor +4 */
    SPRW_SIZE = 0x14,   /* Vec2 (w,h) size, copied from descriptor +0xC */
    SPRW_UV_LEFT = 0x20,   /* f32 left texture coord (origin x * 1/256 in mode 5) */
    SPRW_UV_TOP = 0x24,   /* f32 top texture coord (origin y * 1/256 in mode 5) */
    SPRW_UV_RIGHT = 0x28,   /* f32 right texture coord (left + width, scaled) */
    SPRW_UV_BOTTOM = 0x2C,   /* f32 bottom texture coord (top + height, scaled) */
    SPRW_SIZE_Y = 0x18,   /* f32 height (second half of the size Vec2) */
};

/* SpriteDesc fields (named in readability round 3). */
enum {
    SPRD_SIZE = 0xC,   /* Vec2 (w,h) size copied into widget +0x14 */
    SPRD_UV_LEFT = 0x14,   /* f32 left texture coord / x origin of the sprite rect */
    SPRD_UV_TOP = 0x18,   /* f32 top texture coord / y origin of the sprite rect */
};

/** 80162348 PSO3_Vec2_GetCopy (77 instructions). Construct a draw entry from the global layout record, including the kind-five half-scale form. */
void port_Vec2_GetCopy(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,PSO3_Vt8045b170_Ctor,s);g_w32(ctx,s+8,G_VTABLE_TSPRITEWIDGET);u32 p=g_u32(ctx,G_WIDGET_DEFAULTS_PTR);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,s+SPRW_POS,p+4);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,s+SPRW_SIZE,p+SPRD_SIZE);if(g_u32(ctx,p)==5){float scale=C48(CP_F32_1_256);write_f32(ctx,s+SPRW_UV_LEFT,(float)(g_f32(ctx,p+SPRD_UV_LEFT)*scale));write_f32(ctx,s+SPRW_UV_TOP,(float)(g_f32(ctx,p+SPRD_UV_TOP)*scale));write_f32(ctx,s+SPRW_UV_RIGHT,(float)((float)(g_f32(ctx,p+SPRD_UV_LEFT)+g_f32(ctx,s+SPRW_SIZE))*scale));write_f32(ctx,s+SPRW_UV_BOTTOM,(float)((float)(g_f32(ctx,p+SPRD_UV_TOP)+g_f32(ctx,s+SPRW_SIZE_Y))*scale));g_w32(ctx,s+0x1C,g_u32(ctx,p+0x1C));for(int i=0;i<3;i++)g_w32(ctx,s+0x30+4*i,g_u32(ctx,p+0x20+4*i));g_w16(ctx,s+2,g_u32(ctx,p+0x2C));}else{for(int i=0;i<4;i++)g_w32(ctx,s+SPRW_UV_LEFT+4*i,g_u32(ctx,p+SPRD_UV_LEFT+4*i));g_w32(ctx,s+0x1C,g_u32(ctx,p+0x24));for(int i=0;i<3;i++)g_w32(ctx,s+0x30+4*i,g_u32(ctx,p+0x28+4*i));g_w16(ctx,s+2,g_u32(ctx,p+0x34));}ctx->gpr[3]=s;}
/** 801C8024 PSO3_TextTable_GetEntryById (77 instructions). Resolve normal and special negative text IDs with the mode-specific system entry. */
void port_TextTable_GetEntryById(CPUState* ctx){s32 id=ctx->gpr[3];u32 p=0;if(id==TEXTID_SYSTEM){s32 mode=g_s32(ctx,G_TEXTTBL_MODE);p=g_u32(ctx,G_WORDSEL_TEXT_ENTRIES)+(mode==0?0x8C0:mode==3?0x928:0x920);}else if(id>=0&&id<g_s32(ctx,G_WORDSEL_TEXT_ENTRY_COUNT))p=g_u32(ctx,G_WORDSEL_TEXT_ENTRIES)+TEXTENT_SIZE*id;else{int off=-1;switch(id){case TEXTID_SPECIAL_40:off=0;break;case TEXTID_SPECIAL_45:off=8;break;case TEXTID_SPECIAL_60:off=0x10;break;case TEXTID_SPECIAL_70:off=0x18;break;case TEXTID_SPECIAL_80:off=0x20;break;case TEXTID_SPECIAL_90:off=0x28;break;}if(off>=0)p=g_u32(ctx,G_TEXTTBL_ENTRIES)+off;}ctx->gpr[3]=p;}
/** 80227D94 PSO3_TCardTexLoad_Request (83 instructions). Reuse a texture or start its ARAM/AFS request with the original asynchronous states. */
void port_TCardTexLoad_Request(CPUState* ctx){u32 s=ctx->gpr[3],id=ctx->gpr[4],cb=ctx->gpr[5];ctx->gpr[3]=0;if(g_u32(ctx,s+TEX_CLOSING)||(s32)id<0||(s32)id>=TEX_COUNT||!g_u32(ctx,s+TEX_BUFFER))return;if(id==g_u32(ctx,s+TEX_CUR_ID)){g_w32(ctx,s+TEX_CALLBACK,cb);ctx->gpr[3]=1;return;}guest_call(ctx,PSO3_TCardTexLoad_Release,s);g_w32(ctx,s+TEX_REQ_ID,id);if(guest_call(ctx,PSO3_File_ReadBlockToAram_ThunkA,0,id&65535,g_u32(ctx,s+TEX_BUFFER),TEX_BUFFER_SIZE,0)){g_w32(ctx,s+TEX_SIZE,-1);g_w8(ctx,s+TEX_STATE,TEXSTATE_READY);g_w32(ctx,s+TEX_CALLBACK,cb);ctx->gpr[3]=1;return;}g_w32(ctx,s+TEX_CUR_ID,id);u32 p=guest_call(ctx,SDK_ADXF_OpenAfs,TEX_AFS_PARTITION,id);g_w32(ctx,s+TEX_ADXF,p);if(!p){g_w32(ctx,s+TEX_RETRY_ID,id);g_w32(ctx,s+TEX_CALLBACK,cb);ctx->gpr[3]=1;return;}g_w32(ctx,s+TEX_RETRY_ID,-1);g_w32(ctx,s+TEX_SIZE,guest_call(ctx,SDK_ADXF_GetFsizeByte,p));g_w8(ctx,s+TEX_STATE,TEXSTATE_LOADING);s32 n=guest_call(ctx,SDK_ADXF_GetFsizeSct,g_u32(ctx,s+TEX_ADXF));if(n<0){guest_call(ctx,PSO3_TCardTexLoad_Release,s);ctx->gpr[3]=0;return;}g_w32(ctx,s+TEX_CALLBACK,cb);guest_call(ctx,SDK_ADXF_ReadNw,g_u32(ctx,s+TEX_ADXF),n,g_u32(ctx,s+TEX_BUFFER));ctx->gpr[3]=1;}
/** 802E52BC PSO3_File_ReadBlockToAram (83 instructions). Locate a cached block, check aligned capacity and complete its ARQ transfer. */
void port_File_ReadBlockToAram(CPUState* ctx){u32 s=ctx->gpr[3],key=ctx->gpr[4],dest=ctx->gpr[5],cap=ctx->gpr[6],out=ctx->gpr[7],entry=0;ctx->gpr[3]=0;if(!g_u32(ctx,s+FCACHE_ENTRIES))return;for(s32 i=0;i<g_s32(ctx,s+FCACHE_COUNT);i++){u32 p=g_u32(ctx,s+FCACHE_ENTRIES)+FCACHE_ENTRY_SIZE*i;if(guest_call(ctx,PSO3_MapKey_Equals,s,key,p)){entry=p;break;}}if(!entry){ctx->gpr[3]=0;return;}u32 size=(g_u32(ctx,entry+FCENT_SIZE)+31)&~31u;if(out)g_w32(ctx,out,g_u32(ctx,entry+FCENT_EXTRA));if(size>cap){ctx->gpr[3]=0;return;}u32 sp=port_frame_enter(ctx,0x50);g_w32(ctx,SMALL_DATA(-0x3C9C),1);guest_call(ctx,SDK_DCStoreRange,dest,size);guest_call(ctx,SDK_DCInvalidateRange,dest,size);guest_call(ctx,SDK_DCFlushRange,dest,size);guest_call(ctx,SDK_ARQPostRequest,sp+8,6,1,1,g_u32(ctx,entry+FCENT_ARAM_OFS)+g_u32(ctx,SMALL_DATA(-0x3CA8)),dest,size,PSO3_Global_Clear3c9c);guest_call(ctx,PSO3_Object_PollLoop);guest_call(ctx,SDK_DCInvalidateRange,dest,size);ctx->gpr[3]=1;port_frame_leave(ctx,0x50);}
/** 8027D958 PSO3_CharCtl_TickState (63 instructions). Dispatch the deck-editor state and retain the ordered main-menu input/update sequence. */
void port_CharCtl_TickState(CPUState* ctx){u32 s=ctx->gpr[3],state=g_u32(ctx,s+DECKEDIT_STATE);static const u32 fn[13]={PSO3_CharCtl_BindBones,PSO3_TCDeckEdit_OpenAdjustDeckWithScroll,0,0,PSO3_TCDeckEdit_HandleConfirmWindow,PSO3_CharCtl_TickSubState,PSO3_TCDeckEdit_SnapshotAndPush,PSO3_TCDeckEdit_OpenPopupFromGlobal42A0Alt,PSO3_TCDeckEdit_OpenPopupFromGlobal42A0Alt3,PSO3_TCDeckEdit_PushStateWithFadeAlt,PSO3_TCDeckEdit_PushStateWithTradeResult,PSO3_TCDeckEdit_SaveAndPushState,PSO3_TCDeckEdit_PushStateIfMemCardIdle};if(state==2||state==3){u32 handled=guest_call(ctx,PSO3_TCDeckEdit_MainMenu_HandleCursorInput,s);guest_call(ctx,PSO3_TCDeckEdit_MainMenu_SetState618IfMode,s);guest_call(ctx,PSO3_TCDeckEdit_MainMenu_CloseAndClear,s);if(!handled){u32 dirty=guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,s);guest_call(ctx,dirty?PSO3_TCDeckEdit_MainMenu_HandleInputAlt:PSO3_TCDeckEdit_MainMenu_HandleInput,s);}}else if(state<13)guest_call(ctx,fn[state],s);else if(state==13)g_w32(ctx,s+DECKEDIT_OWNFLAGS,g_u32(ctx,s+DECKEDIT_OWNFLAGS)|1);}
/** 802EAEE0 PSO3_TCCAeObjDeck_RebuildCardsUsable (85 instructions). Replace the character and retain usable cards, marking incompatible removals. */
void port_TCCAeObjDeck_RebuildCardsUsable(CPUState* ctx){u32 s=ctx->gpr[3],id=ctx->gpr[4],old=g_u32(ctx,s+DECK_TYPE),n=g_u32(ctx,s+DECK_CARD_COUNT),sp=port_frame_enter(ctx,0x90);guest_call(ctx,SDK_memmove,sp+STK_OLD_CARDS,s+DECK_CARDS,DECK_MAX_CARDS*2);guest_call(ctx,PSO3_TCCAeObjDeck_ClearCards,s);if(guest_call(ctx,PSO3_TCCAeObjDeck_AddCard,s,id,0)){int changed=g_u32(ctx,s+DECK_TYPE)!=old;if(guest_call(ctx,PSO3_IsCardId2beOr2bf,id)){u32 p=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,id);if(p&&!g_s8(ctx,p+CARDREC_KIND))changed=1;}for(s32 i=1;i<(s32)n;i++){u32 card=(u32)g_s16(ctx,sp+STK_OLD_CARDS+2*i);if(changed){u32 p=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,card);if(!p)continue;s32 kind=g_s8(ctx,p+CARDREC_KIND);if(kind==2||kind==3){g_w32(ctx,s+DECK_DIRTY_FLAGS,g_u32(ctx,s+DECK_DIRTY_FLAGS)|DECK_DIRTY_REMOVED);continue;}}u32 battle=guest_call(ctx,PSO3_GetBattleController4414_8022B82C);if(!guest_call(ctx,PSO3_Card_IsUsableByChar,battle,card,id))g_w32(ctx,s+DECK_DIRTY_FLAGS,g_u32(ctx,s+DECK_DIRTY_FLAGS)|DECK_DIRTY_REMOVED);else guest_call(ctx,PSO3_TCCAeObjDeck_AddCard,s,card,0);}guest_call(ctx,PSO3_TCCAeObjDeck_UpdateMenuFlags,s);g_w32(ctx,s+DECK_DIRTY_FLAGS,g_u32(ctx,s+DECK_DIRTY_FLAGS)|DECK_DIRTY_SUMMARY);}port_frame_leave(ctx,0x90);}
/* Finish a page-flip animation (prev=0: next page, prev=1: previous page): once the flip timer runs out, swap in the new page layer and apply pending sprite/card changes. */
static void flip48(CPUState* ctx,int prev){u32 s=ctx->gpr[3];float f=(float)(g_f32(ctx,s+DETAIL_FLIP_TIMER)-C48(CP_F32_0_5));write_f32(ctx,s+DETAIL_FLIP_TIMER,f);if(f>=C48(CP_F32_0_0))return;write_f32(ctx,s+DETAIL_FLIP_TIMER,C48(CP_F32_0_0));if(g_u32(ctx,s+DETAIL_ANIM_STATE)!=3){guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,s+DETAIL_CUR_LAYER)+AELAYER_ELEM);g_w32(ctx,s+DETAIL_PAGE,prev?0:1);g_w32(ctx,s+DETAIL_CUR_LAYER,g_u32(ctx,s+(prev?DETAIL_PREV_LAYER:DETAIL_NEXT_LAYER)));if(prev){guest_call(ctx,PSO3_TCardDetailPage_ApplyCardSpriteFlags,s);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,s,3);g_w32(ctx,s+DETAIL_ANIM_STATE,0);}else{guest_call(ctx,PSO3_TCardDetailPage_Set_EC,s,5);guest_call(ctx,PSO3_TCardDetailPage_ApplyCardSpriteFlags,s);}}else{if(g_u32(ctx,s+DETAIL_PENDING)&0x60){guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,s+DETAIL_CUR_LAYER)+AELAYER_ELEM);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,s,prev?5:3);}u32 flags=g_u32(ctx,s+DETAIL_PENDING);if(flags&0x20){g_w32(ctx,s+DETAIL_CUR_LAYER,g_u32(ctx,s+DETAIL_PREV_LAYER));guest_call(ctx,PSO3_TCardDetailPage_ApplyCardSpriteFlags,s);g_w32(ctx,s+DETAIL_PENDING,g_u32(ctx,s+DETAIL_PENDING)&~0x20u);g_w32(ctx,s+DETAIL_PENDING,g_u32(ctx,s+DETAIL_PENDING)|8);}else if(flags&0x40){g_w32(ctx,s+DETAIL_CUR_LAYER,g_u32(ctx,s+(g_s32(ctx,s+DETAIL_PAGE)>0?DETAIL_NEXT_LAYER:DETAIL_PREV_LAYER)));guest_call(ctx,PSO3_TCardDetailPage_ApplyCardSpriteFlags,s);g_w32(ctx,s+DETAIL_PENDING,g_u32(ctx,s+DETAIL_PENDING)&~0x40u);guest_call(ctx,PSO3_CardSlotState_Copy_801EDB50,s+DETAIL_SLOT_STATE,s+DETAIL_SLOT_STATE_SAVED);}else{guest_call(ctx,PSO3_CardSlotState_Copy_801EDB50,s+DETAIL_SLOT_STATE,s+DETAIL_SLOT_STATE_SAVED);if(prev){if(g_s32(ctx,s+DETAIL_PAGE)>g_s32(ctx,s+DETAIL_LAST_PAGE))g_w32(ctx,s+DETAIL_PAGE,g_u32(ctx,s+DETAIL_LAST_PAGE));}else g_w32(ctx,s+DETAIL_PAGE,0);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,s,prev?5:3);}if(prev)g_w32(ctx,s+DETAIL_ANIM_STATE,0);}guest_call(ctx,PSO3_AeAnim_ResetChannelFrames_8024EEAC,g_u32(ctx,s+DETAIL_CUR_LAYER)+AELAYER_ELEM);}
/** 80290D28 PSO3_TCardDetailPage_State4_FlipToNextPage (87 instructions). Finish the next-page animation and apply pending sprite/card changes. */
void port_TCardDetailPage_State4_FlipToNextPage(CPUState* ctx){flip48(ctx,0);}
/** 80290B68 PSO3_TCardDetailPage_State6_FlipToPrevPage (94 instructions). Finish the previous-page animation, clamp its page and reset animation channels. */
void port_TCardDetailPage_State6_FlipToPrevPage(CPUState* ctx){flip48(ctx,1);}
/** 80118334 PSO3_SaveFile_CryptBlockWithCRC (88 instructions). Apply the original CRC, stream cipher and LFG transformations with temporary save-slot copies. */
void port_SaveFile_CryptBlockWithCRC(CPUState* ctx){u32 s=ctx->gpr[3],crypt=G_CRYPT_STATE;g_w32(ctx,s+SAVE_FILE_SEED,guest_call(ctx,PSO3_V2Crypt_Next_8002A73C,crypt));g_w32(ctx,s,0);g_w32(ctx,s,guest_call(ctx,PSO3_CRC32,s,SAVE_FILE_SIZE));guest_call(ctx,PSO3_V2Crypt_Init,crypt,g_u32(ctx,s+SAVE_FILE_SEED));guest_call(ctx,PSO3_V2Crypt_Crypt,crypt,s,SAVE_FILE_SEED);guest_call(ctx,PSO3_V2Crypt_Init,crypt,g_u32(ctx,G_CRYPT_SEEDS));guest_call(ctx,PSO3_LFG_DecryptInPlace,crypt,s,SAVE_FILE_SIZE);u32 a=guest_call(ctx,PSO3_SysAlloc_8002C654,SAVE_FILE_SIZE);if(a)a=guest_call(ctx,PSO3_StructD2C8_Ctor,a);u32 b=guest_call(ctx,PSO3_SysAlloc_8002C654,SAVE_FILE_SIZE);if(b)b=guest_call(ctx,PSO3_StructD2C8_Ctor,b);guest_call(ctx,PSO3_SaveSlot_Copy,a,s);guest_call(ctx,PSO3_SaveSlot_Copy,b,s);guest_call(ctx,PSO3_V2Crypt_Init,crypt,g_u32(ctx,G_SAVE_CRYPT_SEED_B));guest_call(ctx,PSO3_LFG_Init,crypt);guest_call(ctx,PSO3_LFG_EncryptBuffer,crypt,a,b,SAVE_FILE_SIZE);guest_call(ctx,PSO3_SaveSlot_Copy,s,b);guest_call(ctx,PSO3_SysFree_8002C634,b);guest_call(ctx,PSO3_SysFree_8002C634,a);}
/** 80227EFC PSO3_TCardTexLoad_Update (89 instructions). Poll AFS loading, retry failed requests, upload ready data and retire closing loaders. */
void port_TCardTexLoad_Update(CPUState* ctx){u32 s=ctx->gpr[3];if(g_u32(ctx,s+TEX_CLOSING)){if(g_u8(ctx,s+TEX_STATE)==TEXSTATE_LOADING){s32 status=guest_call(ctx,SDK_ADXF_GetStat,g_u32(ctx,s+TEX_ADXF));if(status==1||status==3||status==4)guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,s);}else guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,s);return;}if(g_s32(ctx,s+TEX_RETRY_ID)>=0){u32 id=g_u32(ctx,s+TEX_CUR_ID);guest_call(ctx,PSO3_TCardTexLoad_Release,s);guest_call(ctx,PSO3_TCardTexLoad_Request,s,id,g_u32(ctx,s+TEX_CALLBACK));return;}s32 state=g_s8(ctx,s+TEX_STATE);if(state==TEXSTATE_LOADING){s32 status=guest_call(ctx,SDK_ADXF_GetStat,g_u32(ctx,s+TEX_ADXF));if(status==3){guest_call(ctx,SDK_ADXF_Close,g_u32(ctx,s+TEX_ADXF));g_w8(ctx,s+TEX_STATE,TEXSTATE_READY);if(guest_call(ctx,PSO3_GetGlobal5DDC_8001B7E0))guest_call(ctx,PSO3_TCardTexLoad_DecodeAndUpload,s);}else if(status==1||status==4){u32 id=g_u32(ctx,s+TEX_CUR_ID);guest_call(ctx,PSO3_TCardTexLoad_Release,s);guest_call(ctx,PSO3_TCardTexLoad_Request,s,id,g_u32(ctx,s+TEX_CALLBACK));}}else if(state==TEXSTATE_READY){if(guest_call(ctx,PSO3_GetGlobal5DDC_8001B7E0))guest_call(ctx,PSO3_TCardTexLoad_DecodeAndUpload,s);}else if(state==TEXSTATE_AGING&&g_u16(ctx,s+TEX_AGE)<TEX_AGE_LIMIT)g_w16(ctx,s+TEX_AGE,g_u16(ctx,s+TEX_AGE)+1);}
/* Destroy the editor's 26 card layers, its deck layer and the transient UI objects (selection layers, scrollbar, A/B layers). */
static void destroy_layers48(CPUState* ctx,u32 s){for(int i=0;i<=25;i++){u32 p=g_u32(ctx,s+DECKEDIT_LAYER_LIST+4*i);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_TCCAeObjDeck_DestroyLayer,p);}u32 p=g_u32(ctx,s+DECKEDIT_DECK_LAYER);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_TCCAeObjDeck_DestroyLayer,p);for(int i=0;i<4;i++)release48(ctx,s+DECKEDIT_SEL_LAYERS+4*i,PSO3_UIObject_MarkForDelete_80017B74);static const u32 offsets[]={DECKEDIT_SCROLLBAR,DECKEDIT_SCROLL_LAYER_A,DECKEDIT_SCROLL_LAYER_B,DECKEDIT_LAYER_B,DECKEDIT_LAYER_A,DECKEDIT_OBJ_70};for(int i=0;i<6;i++)release48(ctx,s+offsets[i],PSO3_UIObject_MarkForDelete_80017B74);}
/** 8027A6DC PSO3_TCCAeObjDeck_DestroyLayerAndSelf (92 instructions). Release deck layers and the editor's transient UI resources in original order. */
void port_TCCAeObjDeck_DestroyLayerAndSelf(CPUState* ctx){u32 s=ctx->gpr[3];destroy_layers48(ctx,s);release48(ctx,s+DECKEDIT_ROOT_LAYER,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+DECKEDIT_OBJ_84,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+DECKEDIT_OBJ_94,PSO3_UIObject_MarkForDelete_80017B74);}
/** 802E6DB4 PSO3_StrTable3c30_FindOrCreate (93 instructions). Find a cached text resource or allocate into the last vacant slot with original default strings. */
void port_StrTable3c30_FindOrCreate(CPUState* ctx){u32 s=ctx->gpr[3],group=ctx->gpr[4],id=ctx->gpr[5];if(!g_s8(ctx,G_STRTABLE_DEFAULT_STR_A_INIT)){g_w8(ctx,G_STRTABLE_DEFAULT_STR_A_INIT,1);g_w32(ctx,G_STRTABLE_DEFAULT_STR_A,STRTAB_DEFAULT_STR);}if(!g_s8(ctx,G_STRTABLE_DEFAULT_STR_B_INIT)){g_w8(ctx,G_STRTABLE_DEFAULT_STR_B_INIT,1);g_w32(ctx,G_STRTABLE_DEFAULT_STR_B,STRTAB_DEFAULT_STR);}if((s32)group<0||(s32)id<0){ctx->gpr[3]=g_u32(ctx,G_STRTABLE_DEFAULT_STR_A);return;}int empty=-1;for(int i=0;i<STRTAB_SLOTS;i++){u32 p=g_u32(ctx,s+STRTAB_ENTRIES+4*i);if(p&&g_u32(ctx,s+STRTAB_GROUPS+4*i)==group){g_w32(ctx,s+STRTAB_KEEPALIVE+4*i,2);p=guest_call(ctx,PSO3_TCardPsoText2_ResetViaThunk2,p,id);if(!p&&!id)p=g_u32(ctx,G_STRTABLE_DEFAULT_STR_B);ctx->gpr[3]=p;return;}if(!p)empty=i;}if(empty>=0){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,STRTAB_ENTRY_SIZE);if(p)p=guest_call(ctx,PSO3_Object_CtorThunk4,p,(u32)(s32)(s16)group);g_w32(ctx,s+STRTAB_ENTRIES+4*empty,p);if(p){g_w32(ctx,s+STRTAB_GROUPS+4*empty,group);g_w32(ctx,s+STRTAB_KEEPALIVE+4*empty,2);ctx->gpr[3]=id?0:g_u32(ctx,G_STRTABLE_DEFAULT_STR_B);return;}}ctx->gpr[3]=id?0:g_u32(ctx,G_STRTABLE_DEFAULT_STR_A);}
/** 802A4FE8 PSO3_NameString_Get (93 instructions). Resolve identity, local/remote player or localized card names for the requested source kind. */
void port_NameString_Get(CPUState* ctx){s32 kind=ctx->gpr[3],id=ctx->gpr[4];u32 p=0;if(kind!=NAMEKIND_LOCAL&&id==-1)id=0;switch(kind){case NAMEKIND_LOCAL:p=guest_call(ctx,PSO3_GetCurrentIdentity_8011B56C,IDENT_LOCAL)+IDENT_NAME;break;case NAMEKIND_REMOTE_A:case NAMEKIND_REMOTE_B:p=guest_call(ctx,PSO3_GetCurrentIdentity_8011B56C,id);if(p&&guest_call(ctx,SDK_strcmp,p+IDENT_NAME,g_u32(ctx,SMALL_DATA(-0x6A74))))p+=IDENT_NAME;else p=0;break;case NAMEKIND_CARD:p=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)(s32)(s16)id);if(p)p+=g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)?0xA0:4;break;case NAMEKIND_SEAT:if((u32)id==g_u32(ctx,G_GAME_HUD_SEAT))p=guest_call(ctx,PSO3_GetCurrentIdentity_8011B56C,IDENT_LOCAL)+IDENT_NAME;else if(guest_call(ctx,PSO3_Scene_GetCurrentId_802304C4)==0x1C){p=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,id);if(p)p=guest_call(ctx,PSO3_PlayerBattleCtx_GetName,p);}else if(g_s8(ctx,G_SC_OWNED_FLAGS+id))p=G_HUMOR_BATTLE_PLAYERS+id*0x43C+0x390;else p=G_SYNC_RECORDS+id*0x48C+0xC8;break;default:p=g_u32(ctx,SMALL_DATA(-0x6A78));break;}ctx->gpr[3]=p;}
/** 802EB2AC PSO3_TCCAeObjDeck_CreateLayer (95 instructions). Bind the deck title and count text boxes, then initialize visibility and summary text. */
void port_TCCAeObjDeck_CreateLayer(CPUState* ctx){u32 s=ctx->gpr[3],owner=ctx->gpr[4];if(g_u32(ctx,s+DECK_LAYER))return;g_w32(ctx,s+DECK_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,owner,DECK_LAYER_ELEM_ID,1));guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,g_u32(ctx,s+DECK_LAYER)+AELAYER_ELEM);for(int i=0;i<5;i++)guest_call(ctx,PSO3_Vec3_Copy_ThunkN,s+DECK_TEXTBOXES+0x10*i,DECK_TEXTBOX_INIT+0x10*i);static const u32 textoff[]={0x338,0,0x318,0x328,0x24};for(int i=0;i<5;i++){u32 t=i==1?(g_u32(ctx,s+DECK_TYPE)?0x308:0x2F8):textoff[i];g_w32(ctx,s+DECK_TEXTBOXES+0x10*i,s+t);if(i==4)g_w32(ctx,s+DECK_TEXTBOX_FLAGS,g_u32(ctx,s+DECK_TEXTBOX_FLAGS)|0x20);u32 layer=g_u32(ctx,s+DECK_LAYER);guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,layer?layer+AELAYER_ELEM:0,DECK_TEXTBOX_ELEM_FIRST - i,s+DECK_TEXTBOXES+0x10*i);}guest_call(ctx,PSO3_TCCAeObjDeck_UpdateMenuFlags,s);guest_call(ctx,PSO3_TCCAeObjDeck_CountCardsByType,s);guest_call(ctx,PSO3_TCCAeObjDeck_RefreshSummaryText,s);g_w32(ctx,s+DECK_DIRTY_FLAGS,g_u32(ctx,s+DECK_DIRTY_FLAGS)|DECK_DIRTY_SUMMARY);}
/** 8030BE10 PSO3_TAdjustDeck_State_ValidateDecks (99 instructions). Validate copies of saved decks, apply repairs and choose the resulting adjustment state. */
void port_TAdjustDeck_State_ValidateDecks(CPUState* ctx){u32 s=ctx->gpr[3],stats=guest_call(ctx,PSO3_GetBattleStats,g_u32(ctx,s+ADJDECK_OWNER));if(!stats){g_w32(ctx,s+ADJDECK_STATE,4);return;}g_w32(ctx,s+ADJDECK_RECORD_COUNT,guest_call(ctx,PSO3_OpponentRecords_CountValid,stats,-1));u32 copy=guest_call(ctx,PSO3_OperatorNew_800A5494,g_u32(ctx,s+ADJDECK_RECORD_COUNT)*OPPREC_SIZE);for(s32 i=0;i<g_s32(ctx,s+ADJDECK_RECORD_COUNT);i++)guest_call(ctx,PSO3_Struct84_Copy,copy+OPPREC_SIZE*i,stats+BATSTATS_RECORDS+OPPREC_SIZE*i);u32 sp=port_frame_enter(ctx,0x30);g_w32(ctx,sp+STK_VALIDATE_ARG,0);for(s32 i=0;i<g_s32(ctx,s+ADJDECK_RECORD_COUNT);i++){u32 p=copy+OPPREC_SIZE*i,n=guest_call(ctx,PSO3_List_CountValidCards,p),flags=guest_call(ctx,PSO3_Deck_Validate,g_u32(ctx,s+ADJDECK_OWNER),0,p+OPPREC_CARDS,n,s+ADJDECK_VALIDATE_OUT,sp+STK_VALIDATE_ARG,1);if(flags&VALIDATE_ERROR_MASK){guest_call(ctx,PSO3_BattleStats_InitOneRecord,p);g_w32(ctx,s+ADJDECK_RESULT_FLAGS,g_u32(ctx,s+ADJDECK_RESULT_FLAGS)|ADJ_RESULT_REPAIRED);if(flags&VALIDATE_DATE_STALE)g_w32(ctx,s+ADJDECK_RESULT_FLAGS,g_u32(ctx,s+ADJDECK_RESULT_FLAGS)|ADJ_RESULT_DATE_UPDATED);}else if(flags&VALIDATE_DATE_STALE){guest_call(ctx,PSO3_DateTime_Get,p+OPPREC_DATE);g_w32(ctx,s+ADJDECK_RESULT_FLAGS,g_u32(ctx,s+ADJDECK_RESULT_FLAGS)|ADJ_RESULT_DATE_UPDATED);}}guest_call(ctx,PSO3_BattleStats_InitOpponentRecordsThunk,s,copy);if(copy)guest_call(ctx,PSO3_OperatorDelete_800A546C,copy);u32 flags=g_u32(ctx,s+ADJDECK_RESULT_FLAGS);g_w32(ctx,s+ADJDECK_STATE,(flags&1)?1:(flags&2)?2:4);port_frame_leave(ctx,0x30);}
/** 80130608 PSO3_SE_Play (102 instructions). Allocate and kick a sound channel, preserving duplicate suppression, position and channel flags. */
void port_SE_Play(CPUState* ctx){u32 id=ctx->gpr[3],pos=ctx->gpr[4],vol=ctx->gpr[5],flags=ctx->gpr[6],base=G_SE_TABLE;g_w32(ctx,G_SE_LAST_CHANNEL,-1);if(!g_u32(ctx,G_SND_SYSTEM_ON)||id==0xF0000){ctx->gpr[3]=-1;return;}for(int i=0;i<SECH_COUNT;i++){u32 p=base+SECH_STRIDE*i;if((g_u32(ctx,p)&0x400)&&g_u32(ctx,p+SECH_ID)==id&&g_s16(ctx,p+SECH_TIMER)>=0x94){ctx->gpr[3]=-1;return;}}s32 channel=guest_call(ctx,PSO3_SE_StartById,id,pos,vol,flags);if(channel>=0){u32 p=base+SECH_STRIDE*channel;if(pos){guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,p+SECH_POS_COPY,pos);guest_call(ctx,PSO3_EnvSound_SetField88_Thunk,channel,p+SECH_POS_COPY);}g_w32(ctx,p,(g_u32(ctx,p)&g_u32(ctx,GUEST_R2-0x6560))|((flags&1)?0x2000:0));g_w32(ctx,p+SECH_POS_PTR,pos);g_w16(ctx,p+SECH_TIMER,0x96);g_w16(ctx,p+SECH_VOLUME,vol);g_w32(ctx,p+SECH_ID,id);g_w32(ctx,p+0x1C,0);if(guest_call(ctx,PSO3_SE_ChannelKick,channel,0)==1){g_w32(ctx,G_SE_LAST_CHANNEL,channel);g_w32(ctx,p,g_u32(ctx,p)|0x600);ctx->gpr[3]=channel;return;}}ctx->gpr[3]=-1;}
/** 802EB4C0 PSO3_TCCAeObjDeck_CountCardsByType (103 instructions). Rebuild the deck's eighteen category counters using the original card-class dispatch. */
void port_TCCAeObjDeck_CountCardsByType(CPUState* ctx){u32 s=ctx->gpr[3];for(int i=0;i<DECK_CATEGORIES;i++)g_w32(ctx,s+DECK_CATEGORY_COUNTS+4*i,0);static const s8 category[41]={-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,5,6,7,8,-1,-1,-1,-1,-1,-1,-1,3,3,4,0,1,2,-1,-1,-1,9,10,11,12,9,-1,-1,-1,-1,-1,16};for(s32 i=0;i<g_s32(ctx,s+DECK_CARD_COUNT);i++){s32 id=g_s16(ctx,s+DECK_CARDS+2*i);if(id<=0)continue;u32 p=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,id);if(!p)continue;s32 kind=g_s8(ctx,p+CARDREC_KIND),type=g_s16(ctx,p+CARDREC_TYPE);if(kind>=0&&kind<2)continue;if((u32)type<=40&&category[type]>=0){u32 at=s+DECK_CATEGORY_COUNTS+4*category[type];g_w32(ctx,at,g_u32(ctx,at)+1);}}}
/** 802827CC PSO3_TCDeckEdit_AdvanceCurrentEntry (106 instructions). Advance selection/scroll transitions and retain the repeat timer until its threshold. */
void port_TCDeckEdit_AdvanceCurrentEntry(CPUState* ctx){u32 s=ctx->gpr[3];if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,1)||guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,3)){if(guest_call(ctx,PSO3_CardSlot_IsNextPlayable,s)){if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,3))guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,s,4);guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,5);}else{if(g_s32(ctx,s+DECKEDIT_REPEAT_TICKS)<DECKEDIT_REPEAT_THRESHOLD){guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,0);return;}if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,3))guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,s,4);guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,7);g_w32(ctx,s+DECKEDIT_FLAGS,g_u32(ctx,s+DECKEDIT_FLAGS)|0x20);}}else if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,2)||guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,4)){if(guest_call(ctx,PSO3_Object_CheckIndexAtLeast4,s)){if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,4))guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,s,3);guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,6);}else{if(g_s32(ctx,s+DECKEDIT_REPEAT_TICKS)<DECKEDIT_REPEAT_THRESHOLD){guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,0);return;}if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,s,4))guest_call(ctx,PSO3_TCDeckEdit_SetCurrentEntry,s,3);guest_call(ctx,PSO3_TCDeckEdit_Set255C,s,8);g_w32(ctx,s+DECKEDIT_FLAGS,g_u32(ctx,s+DECKEDIT_FLAGS)|0x20);}}g_w32(ctx,s+DECKEDIT_REPEAT_TICKS,0);}
/** 8015EE84 PSO3_WEntryArray_Free (117 instructions). Destroy a homogeneous entry array or reverse-delete individual polymorphic entries. */
void port_WEntryArray_Free(CPUState* ctx){u32 s=ctx->gpr[3],n=g_u32(ctx,s);if(!n)return;if(g_u32(ctx,s+WEARR_BLOCK)){u32 p=g_u32(ctx,g_u32(ctx,s+WEARR_ITEMS));s32 kind=(s8)guest_call(ctx,PSO3_Object_GetSigned0,p);static const u32 dtor[WENTRY_KIND_COUNT]={PSO3_TGaugeBar_Dtor,PSO3_TGaugeDelayed_Dtor,PSO3_TTypewriterText_Dtor,PSO3_TNumberWidget_Dtor,PSO3_TValueAnimator_Dtor,PSO3_TSpriteWidget_Dtor,PSO3_TSpriteWidget_Dtor,PSO3_TIconRow_Dtor,PSO3_TPairText_Dtor,PSO3_TSegmentBar_Dtor,PSO3_TStatCompare_Dtor,PSO3_TWinIconWidget_Dtor,PSO3_TAnonVt08480148_Dtor,PSO3_TTextDrawBuffer_Dtor};if((u32)kind<WENTRY_KIND_COUNT)guest_call(ctx,SDK___destroy_new_array,g_u32(ctx,s+WEARR_BLOCK),dtor[kind]);g_w32(ctx,s+WEARR_BLOCK,0);}else for(u32 i=n;i>0;i--){u32 p=g_u32(ctx,g_u32(ctx,s+WEARR_ITEMS)+4*(i-1));if(p)guest_call(ctx,g_u32(ctx,g_u32(ctx,p+8)+8),p,1);}guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,s+WEARR_ITEMS));g_w32(ctx,s,0);g_w32(ctx,s+WEARR_ITEMS,0);}
/** 8027C358 PSO3_TCDeckEdit_ReplaceAeLayer (117 instructions). Reconcile four selection layers with pending/blocked states and attach replacements. */
void port_TCDeckEdit_ReplaceAeLayer(CPUState* ctx){u32 s=ctx->gpr[3];for(int i=0;i<4;i++){u32 p=s+4*i,blocked=g_u32(ctx,p+DECKEDIT_SEL_BLOCKED),mode=g_u32(ctx,p+DECKEDIT_SEL_MODE);if(blocked&&mode!=DECKSEL_MODE_BLOCKED)g_w32(ctx,p+DECKEDIT_SEL_MODE,4);else if(!blocked&&mode==DECKSEL_MODE_BLOCKED)g_w32(ctx,p+DECKEDIT_SEL_MODE,5);}for(int i=0;i<4;i++){u32 p=s+4*i,mode=g_u32(ctx,p+DECKEDIT_SEL_MODE);if(!mode||mode==g_u32(ctx,p+DECKEDIT_SEL_PREV_MODE))continue;release48(ctx,p+DECKEDIT_SEL_LAYERS,PSO3_UIObject_MarkForDelete_80017B74);u32 table=0;if(mode==DECKSEL_MODE_BLOCKED)table=SELTABLE_BLOCKED+8*i;else if(mode==DECKSEL_MODE_UNBLOCK)table=SELTABLE_UNBLOCK+8*i;else if(mode==2)table=SELTABLE_MODE2+8*i;else if(mode==3)table=SELTABLE_MODE3+8*i;if(table)g_w32(ctx,p+DECKEDIT_SEL_LAYERS,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+DECKEDIT_ROOT_LAYER),g_u32(ctx,table),0x10));u32 layer=g_u32(ctx,p+DECKEDIT_SEL_LAYERS);if(layer){guest_call(ctx,PSO3_CardObjFlags_Set80,layer+AELAYER_ELEM);u32 parent=g_u32(ctx,s+DECKEDIT_LAYER_A);if(parent){layer=g_u32(ctx,p+DECKEDIT_SEL_LAYERS);guest_call(ctx,PSO3_LayoutElem_SetKind4,parent+AELAYER_ELEM,g_u32(ctx,SELPARENT_ELEMS+4*i),layer?layer+AELAYER_ELEM:0,0);}}g_w32(ctx,p+DECKEDIT_SEL_PREV_MODE,g_u32(ctx,p+DECKEDIT_SEL_MODE));}}
/** 8012FD44 PSO3_WordFilter_MaskBadWords (119 instructions). Normalize a scratch copy, repeatedly mask table matches, and retain original output casing elsewhere. */
void port_WordFilter_MaskBadWords(CPUState* ctx){u32 src=ctx->gpr[3],dest=ctx->gpr[4],sp=port_frame_enter(ctx,0x120),buf=sp+8,n=0;g_w8(ctx,buf,32);while(g_u8(ctx,src+n)){u32 c=g_u8(ctx,src+n),lower=c;int v=(s8)c;if(v>='A'&&v<='z')lower=(v&0x5F)+32;g_w8(ctx,dest+n,c);g_w8(ctx,buf+1+n,lower);n++;}g_w8(ctx,buf+1+n,32);g_w8(ctx,buf+2+n,0);g_w8(ctx,dest+n,0);if(g_u8(ctx,buf+1)==TEXT_ESCAPE_CHAR){g_w8(ctx,buf+1,32);u32 c=g_u8(ctx,buf+2);if(c=='j'||c=='e')g_w8(ctx,buf+2,32);}u32 word=BADWORD_TABLE;while(g_u8(ctx,word)){for(;;){s32 match=-1;for(u32 i=0;g_u8(ctx,buf+i);i++){u32 j=0;while(g_s8(ctx,buf+i+j)==g_s8(ctx,word+j)){if(!g_s8(ctx,word+j+1))match=i;j++;}}if(match<0)break;for(u32 j=0;g_u8(ctx,word+j);j++)if(g_s8(ctx,word+j)!=32){u32 c=g_u8(ctx,BADWORD_MASK_CHARS+j);g_w8(ctx,buf+match+j,c);if(match+(s32)j>0&&g_s8(ctx,dest+match+j-1))g_w8(ctx,dest+match+j-1,c);}}word+=BADWORD_ENTRY_SIZE;}ctx->gpr[3]=word;port_frame_leave(ctx,0x120);}
/** 8027AF38 PSO3_TCCAeObjDeck_Destroy (120 instructions). Release the editor's complete owned resources while respecting shared-layout ownership. */
void port_TCCAeObjDeck_Destroy(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,PSO3_Widget_ReleaseFour,s);destroy_layers48(ctx,s);if(!(g_u32(ctx,s+DECKEDIT_OWNFLAGS)&DECKEDIT_SHARED_ROOT))release48(ctx,s+DECKEDIT_ROOT_LAYER,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+DECKEDIT_OBJ_84,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+DECKEDIT_OBJ_94,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+DECKEDIT_SORT_WINDOW,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,G_DECKEDIT_YESNO_POPUP,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+DECKEDIT_BUFFER,PSO3_SysFree_8002C634);release48(ctx,s+DECKEDIT_DECK_LAYER,PSO3_UIObject_MarkForDelete_80017B74);}
/** 802F0624 PSO3_TCCAeObjCard_FormatCardText (121 instructions). Format card count/page text and choose the original availability tint. */
void port_TCCAeObjCard_FormatCardText(CPUState* ctx){u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_Number_ToDigitWords,(u32)g_s16(ctx,s+CARDOBJ_COUNT_B),sp+0x10,2,1);guest_call(ctx,PSO3_Number_ToDigitWords,(u32)g_s16(ctx,s+CARDOBJ_COUNT_A),sp+8,2,1);s32 mode=g_s8(ctx,s+CARDOBJ_MODE);u32 label=g_u32(ctx,s+CARDOBJ_LABEL),out=g_u32(ctx,s+CARDOBJ_OUT);if(mode==0){if(label){s32 n=g_s16(ctx,s+CARDOBJ_COUNT_A);g_w32(ctx,label+TEXTLABEL_COLOR,n>=3?UI_COLOR_YELLOW:n>0?UI_COLOR_LIGHT_BLUE:UI_COLOR_WHITE);}if(out){ctx->cr&=~(1u<<25);guest_call(ctx,SDK_sprintf,out,G_STR_PCT_S_PCT_S_B6AC,sp+8,sp+0x10);}}else if(mode==2){if(label)g_w32(ctx,label+TEXTLABEL_COLOR,(g_u8(ctx,s+CARDOBJ_FLAGS)&1)?UI_COLOR_YELLOW:UI_COLOR_WHITE);if(out){u32 p=guest_call(ctx,PSO3_Text27_GetOrDefault,0x13);ctx->cr&=~(1u<<25);guest_call(ctx,SDK_sprintf,out,G_STR_PCT_S_PCT_S_B6B4,p,sp+0x10);}}else if(mode==1||mode==3||mode==4){if(label)g_w32(ctx,label+TEXTLABEL_COLOR,-1);if(out){if(mode==3&&g_u8(ctx,s+CARDOBJ_KIND)==4)guest_call(ctx,SDK_strncpy,out,G_STR_NO,11);else{ctx->cr&=~(1u<<25);guest_call(ctx,SDK_sprintf,out,G_STR_NO_PCT_D,(u32)(g_s16(ctx,s+CARDOBJ_PAGE)+1));}}}port_frame_leave(ctx,0x20);}
/** 80312CB0 PSO3_TAeViewCardImage_UpdateAndClear (65 instructions). Reveal all ready card-view layers and reset their pending flags and animation depth. */
void port_TAeViewCardImage_UpdateAndClear(CPUState* ctx){u32 s=ctx->gpr[3];if(!guest_call(ctx,PSO3_TAeViewCardImage_AreResourcesReady,s))return;u32 sp=port_frame_enter(ctx,0x20);g_w32(ctx,s+VIEWIMG_FLAGS,g_u32(ctx,s+VIEWIMG_FLAGS)&~1u);write_f32(ctx,s+VIEWIMG_FADE,C48(CP_F32_0_0_B));for(int i=0;i<4;i++)g_w32(ctx,sp+STK_PARTICLE_PARAMS+4*i,g_u32(ctx,VIEWIMG_INIT_VEC+4*i));guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,s+VIEWIMG_PARTICLE_LAYER)+AELAYER_ELEM,sp+STK_PARTICLE_PARAMS);for(int i=0;i<4;i++){guest_call(ctx,PSO3_CardObj_ApplyDisplayAndAe,g_u32(ctx,s+VIEWIMG_LAYERS+4*i)+AELAYER_ELEM);guest_call(ctx,PSO3_AeFlags4_ClearE0,g_u32(ctx,s+VIEWIMG_LAYERS+4*i)+AELAYER_ELEM);}set_fpr(ctx,1,C48(CP_F32_2_0));guest_call(ctx,PSO3_Ae_SetF30_8024F298,g_u32(ctx,s+VIEWIMG_LAYER_E)+AELAYER_ELEM);g_w32(ctx,s+VIEWIMG_FLAGS,g_u32(ctx,s+VIEWIMG_FLAGS)&~4u);guest_call(ctx,PSO3_Flags4_ClearBit1,s);port_frame_leave(ctx,0x20);}
static u32 field48(CPUState* ctx,u32 s,u32 off){return g_u32(ctx,s+off);}
static void state48(CPUState* ctx,u32 s,u32 state){g_w8(ctx,s+SYMCHAT_STATE,state);}
static void ensure48(CPUState* ctx,u32 s,u32 off,u32 ctor){if(!g_u32(ctx,s+off))g_w32(ctx,s+off,guest_call(ctx,ctor,s));}
static void help48(CPUState* ctx,u32 s){if(!g_u32(ctx,s+SYMCHAT_HELP)){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x78);if(p)p=guest_call(ctx,PSO3_TWindowSubSymbolChatHelp_Ctor,p,G_SYMCHAT_SELECTED_BYTE,G_SD_SYMCHAT_MIRROR_FLAG);g_w32(ctx,s+SYMCHAT_HELP,p);}}
static void colors48(CPUState* ctx,u32 s){guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_SetColorRefs,g_u32(ctx,s+SYMCHAT_HELP),G_SD_SYMCHAT_MODE_WORD,G_SYMCHAT_MODE_WORD2);}
static void menu48(CPUState* ctx,u32 s,u32 off,u32 cancel,int reset){u32 p=g_u32(ctx,s+off);if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,p))state48(ctx,s,cancel);else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,s+off))){if(reset)g_w16(ctx,s+SYMCHAT_ROW_COL,0);state48(ctx,s,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,s+off)));}}
static void save_row48(CPUState* ctx,u32 s){u32 p=g_u32(ctx,s+SYMCHAT_PARTS_LIST);ctx->gpr[3]=p;if(p){g_w16(ctx,s+SYMCHAT_ROW_COL,guest_call(ctx,PSO3_Window_GetRowColPacked,p));guest_call(ctx,PSO3_Window_Close,g_u32(ctx,s+SYMCHAT_PARTS_LIST));g_w32(ctx,s+SYMCHAT_PARTS_LIST,0);}}
/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_DST_X = 0x34,   /* f32 pair: target x/y the window animates to */
    WINDOW_FRAMES_LEFT = 0x54,   /* s32 frames until the target is reached */
};

/* TWindowChatSymbol fields (named in readability round 3). */
enum {
    SYMWIN_FLAG = 0x68,   /* u32 flag set to 1 for the slot preview */
};

/** 8017E1D0 PSO3_TWindowSubSymbolChat_Update (886 instructions). Drive Symbol Chat slot selection, face/part/color/sound editing, copy/overwrite and title keyboard with original child ownership and fallthrough transitions. */
void port_TWindowSubSymbolChat_Update(CPUState* ctx){
 u32 s=ctx->gpr[3],old30=ctx->gpr[30],old31=ctx->gpr[31];ctx->gpr[31]=s;
 switch(g_u8(ctx,s+SYMCHAT_STATE)){
 case 0:case 1:
  release48(ctx,s+SYMCHAT_SYMBOL,PSO3_TWindowSubSymbolChat_Symbol_ClearDirty);release48(ctx,s+SYMCHAT_CONFIRM,PSO3_UIObject_DeleteWrap);release48(ctx,s+SYMCHAT_MAIN_MENU,PSO3_Window_Close);
  if(!field48(ctx,s,SYMCHAT_PREVIEW))g_w32(ctx,s+SYMCHAT_PREVIEW,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePreviewWindow,s,0));guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));g_w32(ctx,s+SYMCHAT_MENU,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreateSlotMenu,s));state48(ctx,s,2);
 case 2:{u32 id=guest_call(ctx,PSO3_Window_GetCurrentEntry,field48(ctx,s,SYMCHAT_MENU));guest_call(ctx,PSO3_GameData_GetEntry58ViaThunk,field48(ctx,s,SYMCHAT_PREVIEW),id);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,field48(ctx,s,SYMCHAT_MENU))){u32 p=field48(ctx,s,SYMCHAT_PARENT);guest_call(ctx,g_u32(ctx,g_u32(ctx,p+OBJ_VTABLE)+VT_SLOT9),p);state48(ctx,s,42);}
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,field48(ctx,s,SYMCHAT_MENU))){id=guest_call(ctx,PSO3_Window_GetCurrentEntry,field48(ctx,s,SYMCHAT_MENU));g_w32(ctx,s+SYMCHAT_SLOT_ID,id);guest_call(ctx,PSO3_GameData_GetEntry58ViaThunk2,field48(ctx,s,SYMCHAT_SLOT_ID));u32 p=guest_call(ctx,PSO3_Global_Get5d70);g_w32(ctx,s+SYMCHAT_SYMBOL,p);guest_call(ctx,PSO3_SE_Play_Thunk4,p);guest_call(ctx,PSO3_TWindowSubSymbolChat_Symbol_SetDirty,field48(ctx,s,SYMCHAT_SYMBOL));guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));state48(ctx,s,3);}break;}
 case 3:release48(ctx,s+SYMCHAT_MAIN_MENU,PSO3_Window_Close);
 case 4:
  release48(ctx,s+SYMCHAT_KEYBOARD,PSO3_UIObject_MarkForDelete_80017B74);release48(ctx,s+SYMCHAT_SOUND_WINDOW,PSO3_Window_Close);release48(ctx,s+SYMCHAT_CONFIRM,PSO3_UIObject_DeleteWrap);release48(ctx,s+SYMCHAT_HELP,PSO3_Window_Close);release48(ctx,s+SYMCHAT_PARTS_LIST,PSO3_Window_Close);release48(ctx,s+SYMCHAT_FACE_WINDOW,PSO3_Window_Close);release48(ctx,s+SYMCHAT_PREVIEW_B,PSO3_Window_Close);release48(ctx,s+SYMCHAT_MENU,PSO3_Window_Close);
  if(!field48(ctx,s,SYMCHAT_PREVIEW)){g_w32(ctx,s+SYMCHAT_PREVIEW,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePreviewWindow,s,0));guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect_Thunk,field48(ctx,s,SYMCHAT_PREVIEW),field48(ctx,s,SYMCHAT_SYMBOL));}
  {u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x83);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,field48(ctx,s,SYMCHAT_PREVIEW)+WINDOW_DST_X,pos);g_w32(ctx,field48(ctx,s,SYMCHAT_PREVIEW)+WINDOW_FRAMES_LEFT,6);}
  ensure48(ctx,s,SYMCHAT_MAIN_MENU,PSO3_TWindowSubSymbolChat_CreateMainMenu);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,field48(ctx,s,SYMCHAT_MAIN_MENU));guest_call(ctx,PSO3_TWindowMenu_UndoStartClose,field48(ctx,s,SYMCHAT_MAIN_MENU));state48(ctx,s,5);
 case 5:menu48(ctx,s,SYMCHAT_MAIN_MENU,1,0);break;
 case 6:
  guest_call(ctx,PSO3_TWindowMenu_StartClose,field48(ctx,s,SYMCHAT_MAIN_MENU));release48(ctx,s+SYMCHAT_HELP,PSO3_Window_Close);release48(ctx,s+SYMCHAT_FACE_WINDOW,PSO3_Window_Close);ensure48(ctx,s,SYMCHAT_MENU,PSO3_TWindowSubSymbolChat_CreateEditMenu);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,field48(ctx,s,SYMCHAT_MENU));state48(ctx,s,7);
 case 7:guest_call(ctx,PSO3_TWindowSubSymbolChat_UpdatePreviewWindow,s);menu48(ctx,s,SYMCHAT_MENU,4,0);break;
 case 8:
  if(!field48(ctx,s,SYMCHAT_FACE_WINDOW)){u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x70);ctx->gpr[30]=p;if(p){u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x85);p=guest_call(ctx,PSO3_TWindowSubSymbolChatFaceType_Ctor,p,pos,G_SYMCHAT_SELECTED_BYTE);ctx->gpr[30]=p;}g_w32(ctx,s+SYMCHAT_FACE_WINDOW,p);}
  help48(ctx,s);guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_SetFlag2,field48(ctx,s,SYMCHAT_HELP));state48(ctx,s,9);
 case 9:
  if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Face_IsCancelled,field48(ctx,s,SYMCHAT_FACE_WINDOW)))state48(ctx,s,6);
  else if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Face_IsConfirmed,field48(ctx,s,SYMCHAT_FACE_WINDOW))){u32 id=guest_call(ctx,PSO3_TWindowSubSymbolChat_Face_GetSelectedIndex,field48(ctx,s,SYMCHAT_FACE_WINDOW));guest_call(ctx,PSO3_Slot_SetPackedFlags2,field48(ctx,s,SYMCHAT_SYMBOL),id,(u32)g_s8(ctx,G_SYMCHAT_SELECTED_BYTE));guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));state48(ctx,s,4);}break;
 case 10:
  release48(ctx,s+SYMCHAT_PARTS_SET,PSO3_Window_Close);release48(ctx,s+SYMCHAT_HELP,PSO3_Window_Close);release48(ctx,s+SYMCHAT_PARTS_LIST,PSO3_Window_Close);guest_call(ctx,PSO3_TWindowMenu_StartClose,field48(ctx,s,SYMCHAT_MAIN_MENU));ensure48(ctx,s,SYMCHAT_MENU,PSO3_TWindowSubSymbolChat_CreateFaceMenu);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,field48(ctx,s,SYMCHAT_MENU));state48(ctx,s,11);
 case 11:menu48(ctx,s,SYMCHAT_MENU,4,1);break;
 case 12:
  g_w32(ctx,G_SD_SYMCHAT_MIRROR_FLAG,0);release48(ctx,s+SYMCHAT_PARTS_SET,PSO3_Window_Close);if(!field48(ctx,s,SYMCHAT_PARTS_LIST)){g_w32(ctx,s+SYMCHAT_PARTS_LIST,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePartsWindow,s));guest_call(ctx,PSO3_TWindowPart_SetScaledRectFromEntry,field48(ctx,s,SYMCHAT_PARTS_LIST),G_SD_SYMCHAT_MIRROR_FLAG);}guest_call(ctx,PSO3_Float_ClampGap_Thunk,field48(ctx,s,SYMCHAT_PARTS_LIST),(u32)g_s16(ctx,s+SYMCHAT_ROW_COL));help48(ctx,s);
  {s32 count=guest_call(ctx,PSO3_Table_CountFree12Default);guest_call(ctx,count>1?PSO3_TWindowSubSymbolChat_Help_SetFlag1:PSO3_TWindowSubSymbolChat_Help_ClearFlag1,field48(ctx,s,SYMCHAT_HELP));}colors48(ctx,s);state48(ctx,s,13);
 case 13:if(guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsCancelled,field48(ctx,s,SYMCHAT_PARTS_LIST)))state48(ctx,s,10);else if(guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsConfirmed,field48(ctx,s,SYMCHAT_PARTS_LIST)))state48(ctx,s,14);break;
 case 14:
  save_row48(ctx,s);if(!field48(ctx,s,SYMCHAT_PARTS_SET)){g_w32(ctx,s+SYMCHAT_PARTS_SET,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePartsSetWindow,s));guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_UpdateAndFlag,field48(ctx,s,SYMCHAT_PARTS_SET),G_SD_SYMCHAT_MIRROR_FLAG);}state48(ctx,s,15);
 case 15:
  if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Parts_IsCancelled,field48(ctx,s,SYMCHAT_PARTS_SET)))state48(ctx,s,12);
  else if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Parts_IsConfirmed,field48(ctx,s,SYMCHAT_PARTS_SET))){guest_call(ctx,PSO3_TWindowSubSymbolChat_ApplyFacePartPos,s);guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));if((s32)guest_call(ctx,PSO3_Table_CountFree12Default)>0)state48(ctx,s,12);else{guest_call(ctx,PSO3_TWindowSubSymbolChat_FillFaceMenu,s,field48(ctx,s,SYMCHAT_MENU));state48(ctx,s,10);}}break;
 case 16:
  g_w32(ctx,G_SD_SYMCHAT_MIRROR_FLAG,0);release48(ctx,s+SYMCHAT_PARTS_SET,PSO3_Window_Close);if(!field48(ctx,s,SYMCHAT_PARTS_LIST)){g_w32(ctx,s+SYMCHAT_PARTS_LIST,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePartsWindow,s));guest_call(ctx,PSO3_Window_SetModeC0,field48(ctx,s,SYMCHAT_PARTS_LIST),G_SYMCHAT_SELECTED_BYTE);}guest_call(ctx,PSO3_Float_ClampGap_Thunk,field48(ctx,s,SYMCHAT_PARTS_LIST),(u32)g_s16(ctx,s+SYMCHAT_ROW_COL));help48(ctx,s);guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_SetFlag2,field48(ctx,s,SYMCHAT_HELP));colors48(ctx,s);state48(ctx,s,17);
 case 17:if(guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsCancelled,field48(ctx,s,SYMCHAT_PARTS_LIST)))state48(ctx,s,10);else if(guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsConfirmed,field48(ctx,s,SYMCHAT_PARTS_LIST)))state48(ctx,s,18);break;
 case 18:
  save_row48(ctx,s);if(!field48(ctx,s,SYMCHAT_PARTS_SET)){g_w32(ctx,s+SYMCHAT_PARTS_SET,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePartsSetWindow,s));guest_call(ctx,PSO3_TWindowSubSymbolChatPartsSet_UpdatePreview_Thunk,field48(ctx,s,SYMCHAT_PARTS_SET),G_SYMCHAT_SELECTED_BYTE);}state48(ctx,s,19);
 case 19:
  if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Parts_IsCancelled,field48(ctx,s,SYMCHAT_PARTS_SET)))state48(ctx,s,16);else if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Parts_IsConfirmed,field48(ctx,s,SYMCHAT_PARTS_SET))){guest_call(ctx,PSO3_TWindowSubSymbolChat_ApplyPartsSetCorner,s);guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));state48(ctx,s,16);}break;
 case 20:
  release48(ctx,s+SYMCHAT_HELP,PSO3_Window_Close);release48(ctx,s+SYMCHAT_PARTS_LIST,PSO3_Window_Close);guest_call(ctx,PSO3_TWindowMenu_StartClose,field48(ctx,s,SYMCHAT_MAIN_MENU));ensure48(ctx,s,SYMCHAT_MENU,PSO3_TWindowSubSymbolChat_CreatePartsMenu);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,field48(ctx,s,SYMCHAT_MENU));state48(ctx,s,21);
 case 21:menu48(ctx,s,SYMCHAT_MENU,4,1);break;
 case 22:case 26:
  g_w32(ctx,G_SD_SYMCHAT_MIRROR_FLAG,0);release48(ctx,s+SYMCHAT_PARTS_SET,PSO3_Window_Close);if(!field48(ctx,s,SYMCHAT_PARTS_LIST)){g_w32(ctx,s+SYMCHAT_PARTS_LIST,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePartsWindow,s));guest_call(ctx,PSO3_Window_SetMode2FromCounts,field48(ctx,s,SYMCHAT_PARTS_LIST));}guest_call(ctx,PSO3_Float_ClampGap_Thunk,field48(ctx,s,SYMCHAT_PARTS_LIST),(u32)g_s16(ctx,s+SYMCHAT_ROW_COL));help48(ctx,s);guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_ClearFlag4,field48(ctx,s,SYMCHAT_HELP));guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_ClearFlag2,field48(ctx,s,SYMCHAT_HELP));guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_ClearFlag1,field48(ctx,s,SYMCHAT_HELP));state48(ctx,s,23);
 case 23:case 27:
  if(guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsCancelled,field48(ctx,s,SYMCHAT_PARTS_LIST)))state48(ctx,s,20);else if(guest_call(ctx,PSO3_TWindowSubSymbolChat_PartsList_IsConfirmed,field48(ctx,s,SYMCHAT_PARTS_LIST)))guest_call(ctx,PSO3_TWindowSubSymbolChat_OnPartsListConfirm,s);break;
 case 24:
  save_row48(ctx,s);ensure48(ctx,s,SYMCHAT_PARTS_SET,PSO3_TWindowSubSymbolChat_CreatePartsSetWindow);if(guest_call(ctx,PSO3_TWindow_SetEntryFlag2,field48(ctx,s,SYMCHAT_PARTS_SET),G_SYMCHAT_SELECTED_BYTE,G_SD_SYMCHAT_MIRROR_FLAG))guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_SetFlag2,field48(ctx,s,SYMCHAT_HELP));else if((s32)guest_call(ctx,PSO3_Table_CountFree12Default)>0)guest_call(ctx,PSO3_TWindowSubSymbolChat_Help_SetFlag1,field48(ctx,s,SYMCHAT_HELP));colors48(ctx,s);state48(ctx,s,25);
 case 25:if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Parts_IsCancelled,field48(ctx,s,SYMCHAT_PARTS_SET)))state48(ctx,s,22);else if(guest_call(ctx,PSO3_TWindowSubSymbolChat_Parts_IsConfirmed,field48(ctx,s,SYMCHAT_PARTS_SET))){guest_call(ctx,PSO3_TWindowSubSymbolChat_ApplyPartToSymbol,s);guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));state48(ctx,s,22);}break;
 case 28:state48(ctx,s,29);
 case 29:guest_call(ctx,PSO3_Slot_Init28,field48(ctx,s,SYMCHAT_SYMBOL));guest_call(ctx,PSO3_TWindowSubSymbolChat_Symbol_SetDirty,field48(ctx,s,SYMCHAT_SYMBOL));guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));state48(ctx,s,4);break;
 case 30:
  release48(ctx,s+SYMCHAT_MENU,PSO3_Window_Close);release48(ctx,s+SYMCHAT_MAIN_MENU,PSO3_Window_Close);if(!field48(ctx,s,SYMCHAT_PREVIEW_B))g_w32(ctx,s+SYMCHAT_PREVIEW_B,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreatePreviewWindow,s,1));g_w32(ctx,field48(ctx,s,SYMCHAT_PREVIEW_B)+SYMWIN_FLAG,1);g_w32(ctx,s+SYMCHAT_MENU,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreateSlotMenu,s));guest_call(ctx,PSO3_TWindowSubSymbolChat_RestoreSlotCursor,s);state48(ctx,s,31);
 case 31:{u32 id=guest_call(ctx,PSO3_Window_GetCurrentEntry,field48(ctx,s,SYMCHAT_MENU));guest_call(ctx,PSO3_GameData_GetEntry58ViaThunk,field48(ctx,s,SYMCHAT_PREVIEW_B),id);if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,field48(ctx,s,SYMCHAT_MENU)))state48(ctx,s,4);else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,field48(ctx,s,SYMCHAT_MENU))){id=guest_call(ctx,PSO3_Window_GetCurrentEntry,field48(ctx,s,SYMCHAT_MENU));u32 p=guest_call(ctx,PSO3_GameData_GetEntry58,id);guest_call(ctx,PSO3_TWindowSubSymbolChat_Symbol_CopyThunk,p,field48(ctx,s,SYMCHAT_SYMBOL));state48(ctx,s,4);}break;}
 case 32:state48(ctx,s,33);
 case 33:{u32 p=guest_call(ctx,PSO3_TWindowSubSymbolChat_GetClipboardSymbol);guest_call(ctx,PSO3_TWindowSubSymbolChat_Symbol_CopyThunk,field48(ctx,s,SYMCHAT_SYMBOL),p);guest_call(ctx,PSO3_TWindowSubSymbolChat_Symbol_SetFlag1,field48(ctx,s,SYMCHAT_SYMBOL));guest_call(ctx,PSO3_TWindowSubSymbolChat_Symbol_SetDirty,field48(ctx,s,SYMCHAT_SYMBOL));p=guest_call(ctx,PSO3_Text_GetGroup2,0xD8);guest_call(ctx,PSO3_Str_CopyN12,field48(ctx,s,SYMCHAT_SYMBOL),p);guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect,field48(ctx,s,SYMCHAT_PREVIEW));state48(ctx,s,4);break;}
 case 34:
  guest_call(ctx,PSO3_TWindowMenu_StartClose,field48(ctx,s,SYMCHAT_MAIN_MENU));release48(ctx,s+SYMCHAT_CONFIRM,PSO3_UIObject_DeleteWrap);ensure48(ctx,s,SYMCHAT_MENU,PSO3_TWindowSubSymbolChat_CreateColorMenu);guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,field48(ctx,s,SYMCHAT_MENU));state48(ctx,s,35);
 case 35:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,field48(ctx,s,SYMCHAT_MENU)))state48(ctx,s,4);else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,field48(ctx,s,SYMCHAT_MENU))){u32 id=guest_call(ctx,PSO3_Window_GetCurrentEntry,field48(ctx,s,SYMCHAT_MENU));guest_call(ctx,PSO3_SE_Play_Thunk3,id);state48(ctx,s,36);}break;
 case 36:g_w32(ctx,s+SYMCHAT_CONFIRM,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreateOverwriteConfirm));state48(ctx,s,37);
 case 37:
  if(guest_call(ctx,PSO3_WindowRef_GetFlag4,field48(ctx,s,SYMCHAT_CONFIRM)))state48(ctx,s,34);else if(guest_call(ctx,PSO3_WindowRef_GetFlag2,field48(ctx,s,SYMCHAT_CONFIRM))){if(!guest_call(ctx,PSO3_WindowRef_GetCurrentEntry,field48(ctx,s,SYMCHAT_CONFIRM))){u32 id=guest_call(ctx,PSO3_Window_GetCurrentEntry,field48(ctx,s,SYMCHAT_MENU));guest_call(ctx,PSO3_Slot_SetBits5,field48(ctx,s,SYMCHAT_SYMBOL),id);state48(ctx,s,4);}else state48(ctx,s,34);}break;
 case 38:guest_call(ctx,PSO3_TWindowMenu_StartClose,field48(ctx,s,SYMCHAT_MAIN_MENU));ensure48(ctx,s,SYMCHAT_SOUND_WINDOW,PSO3_TWindowSubSymbolChat_CreateSoundSelectWindow);state48(ctx,s,39);
 case 39:if(guest_call(ctx,PSO3_TWindowBase_GetFlag4_b,field48(ctx,s,SYMCHAT_SOUND_WINDOW))){u32 id=guest_call(ctx,PSO3_TWindow_GetEntryAndWEntry1C_Thunk,field48(ctx,s,SYMCHAT_SOUND_WINDOW));guest_call(ctx,PSO3_Slot_SetBit9,field48(ctx,s,SYMCHAT_SYMBOL),id);state48(ctx,s,4);}break;
 case 40:release48(ctx,s+SYMCHAT_MAIN_MENU,PSO3_Window_Close);release48(ctx,s+SYMCHAT_PREVIEW,PSO3_Window_Close);g_w32(ctx,s+SYMCHAT_KEYBOARD,guest_call(ctx,PSO3_TWindowSubSymbolChat_CreateTitleKeyboard,s));state48(ctx,s,41);
 case 41:if(guest_call(ctx,PSO3_Object_ProcessSub20C,field48(ctx,s,SYMCHAT_KEYBOARD)))state48(ctx,s,4);else if(guest_call(ctx,PSO3_Object_ProcessSub20B,field48(ctx,s,SYMCHAT_KEYBOARD))){u32 p=guest_call(ctx,PSO3_TWindowChat_NewEncodedInput,field48(ctx,s,SYMCHAT_KEYBOARD));ctx->gpr[30]=p;guest_call(ctx,PSO3_Str_CopyN12,field48(ctx,s,SYMCHAT_SYMBOL),p);guest_call(ctx,PSO3_OperatorDelete_800A546C,p);state48(ctx,s,4);}break;
 }
 ctx->gpr[30]=old30;ctx->gpr[31]=old31;
}
