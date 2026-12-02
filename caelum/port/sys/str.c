/* Batch94 readable ports: 2026-11-10 recordings audit (menus and UI) (pso_ep3_ports_batch94.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static s32 a94_g1_def(CPUState* c, u32 def, u32 off) { return (s32)(s8)g_u8(c, def + off); }

/* helper from draft 3 */
static u32 a94_g3_pos(u32 x) { return ((0u - x) & ~x) >> 31; }
static u32 a94_g3_le(u32 a, u32 b) { const u32 x = a ^ b; return (u32)(((s32)x >> 1) - (s32)(x & a)) >> 31; }

/* helper from draft 5 */
static void a94_g5_rnd(CPUState* c, u32 sp, u32 off, double scale, u32 out) {
    const u32 r = guest_call(c, SDK_rand) ^ 0x80000000u;      /* rand; xoris r3, r3, 0x8000 */
    c->gpr[3] = r;
    g_w32(c, sp + off + 4, r);
    g_w32(c, sp + off, 0x43300000u);
    const double bias = read_f64(c, G_TWO52_BIAS /* lis -0x7fbf; lfd 0x49f0 */);
    const double k1 = g_f32(c, GUEST_R2 - 0x4864), k2 = g_f32(c, GUEST_R2 - 0x4858), k3 = g_f32(c, GUEST_R2 - 0x4854);
    const double m = (float)(read_f64(c, sp + off) - bias);                      /* fsubs */
    double v = 0;
    if (!ppc_fma(c, k1, m, k2, true, true, false, &v)) v = 0;               /* fmsubs */
    const double t = (float)(scale * v);                                     /* fmuls */
    set_fpr(c, 1, t);
    write_f32(c, out, (float)(k3 * t));                                           /* fmuls; stfs */
}

/* Names for game-object field offsets, stack slots and constants used below (names only; values unchanged). */

/* Priority list (PrioList_InsertAllocated): per-slot records at PRIO_SLOT_TABLE, 0x48-byte source entries. */
#define PRIO_ENTRY_SIZE     0x48u          /* size of one source entry in the uploaded array */
#define PRIO_SLOT_TABLE     G_PRIO_ENTRIES    /* table of slot records, one per priority list */
#define PRIO_SLOT_STRIDE    0x18u          /* size of one slot record */
#define PRIO_ARAM_TABLE     G_DATABUF_BASE    /* table of 8-byte {previous, current} ARAM pool handles per slot */
enum {
    PRIO_SLOT_KEPT_COUNT = 0x04,           /* number of entries whose first s16 is not -1 */
    PRIO_SLOT_BUFFER     = 0x14,           /* heap buffer of 8-byte compact records (kept count * 8 bytes) */
    PRIO_ENTRY_ID        = 0x00,           /* s16 id; -1 marks an unused entry */
    PRIO_ENTRY_SRC_A     = 0x0A,           /* u16 copied to compact record +0 */
    PRIO_ENTRY_SRC_B     = 0x0C,           /* u16 copied to compact record +4 */
    PRIO_ENTRY_SRC_C     = 0x0E,           /* u16 copied to compact record +6 */
};

/* Make-team window object (TWindowMakeTeam). */
enum {
    MAKETEAM_VTABLE      = 0x18,           /* vtable pointer */
    MAKETEAM_BUF_B       = 0x28,           /* heap buffer freed in the destructor */
    MAKETEAM_BUF_A       = 0x2C,           /* heap buffer freed in the destructor */
    MAKETEAM_CHILD_WIN_A = 0x30,           /* child window, closed in the destructor */
    MAKETEAM_CHILD_WIN_B = 0x34,           /* child window, closed in the destructor */
    MAKETEAM_UI_OBJECT   = 0x38,           /* UI object, marked for deletion in the destructor */
};

/* Entry window (TWindow with an array of text entries) and its entry objects. */
enum {
    WINDOW_STATE_FLAGS   = 0x74,           /* u16 state flags (0x100: reset the new entry's f20 state) */
    WINDOW_ENTRY_COUNT   = 0x76,           /* s16 number of entries filled so far (index of the next one) */
    WINDOW_SELECT_INDEX  = 0x78,           /* s16 entry index that may not be selectable (flag 2 is dropped there) */
    WINDOW_ENTRY_CAP     = 0x7A,           /* s16 capacity in entries */
    WINDOW_SLOT_ARRAY    = 0x84,           /* pointer to 8-byte {flags, user value} records, one per entry */
    WINDOW_LINE_HEIGHT   = 0x3C,           /* f32 height used to place entry text vertically */
    WENTRY_Y_POS         = 0x10,           /* f32 y position (entry index * 20.0) */
    WENTRY_OFFSET_C      = 0x0C,           /* f32 offset written after the text is measured */
    WENTRY_HEIGHT        = 0x14,           /* f32 text height */
    WENTRY_WIDTH         = 0x18,           /* f32 measured text width */
    WENTRY_USER_VALUE    = 0x28,           /* u32 caller-supplied value (arg7) */
};
#define WINDOW_ENTRY_HEIGHT_UNITS 0x14     /* 20 pixels per entry row */
#define WINDOW_ENTRY_Y_MAGIC      G_WINDOW_ENTRY_Y_MAGIC /* f64 4503601774854144.0 (0x4330000080000000): int-to-float bias */

/* Indirect-effect controller (TEffIndirectCtrl). */
enum {
    EFFIND_VTABLE       = 0x18,            /* vtable pointer */
    EFFIND_TEX_ADDR     = 0x1C,            /* texture address taken from the loaded texture object */
    EFFIND_INFO         = 0x20,            /* pointer to the indirect info record (byte +7 = texture set id) */
    EFFIND_TEXSET_ID    = 0x24,            /* u8 texture set id */
    EFFIND_INDEX        = 0x25,            /* u8 effect index (low byte of arg4) */
    EFFIND_TEXINFO      = 0x28,            /* 0x24-byte texture info allocation */
    EFFIND_TEXLIST      = 0x2C,            /* 8-byte texture list allocation {names ptr, count} */
    EFFIND_TEXNAMES     = 0x30,            /* texture name table filled by Nj_SetTextureName */
    EFFIND_FIELD_3C     = 0x3C,
    EFFIND_FIELD_40     = 0x40,
    EFFIND_FIELD_44     = 0x44,
    EFFIND_FIELD_46     = 0x46,
    EFFIND_SCALE_A      = 0x48,            /* f32 (initial value f32 0.0) */
    EFFIND_SCALE_B      = 0x4C,            /* f32 (initial value f32 0.0) */
    EFFIND_SCALE_C      = 0x50,            /* f32 (initial value f32 0.0) */
};
#define EFFIND_TEX_STRIDE   0x3E8          /* bytes per indirect texture inside the GVR bundle */

/* Ad-hoc single-player character select (TAdSinglePlyChrSelectGC). */
enum {
    ADCHRSEL_STATE      = 0x20,            /* next state number */
    ADCHRSEL_PARENT     = 0x28,            /* parent object queried for its state */
    ADCHRSEL_BUTTONS    = 0x2C,            /* button-rect list that receives the rects */
};
#define ADCHRSEL_RECT_TABLE G_ADCHRSEL_RECT_TABLE    /* four 8-byte button rects, 0x804122B8 + n * 8 */

/* Player status records: 4 slots of 0x14 bytes at G_PLAYER_VALID (name[0x10], slot, flag, flag2). */
enum {
    PLAYERREC_NAME_LEN  = 0x10,            /* name field size (strncpy length) */
    PLAYERREC_SLOT      = 0x10,            /* u8 slot number */
    PLAYERREC_FLAG_A    = 0x11,            /* u8 set to 1 */
    PLAYERREC_FLAG_B    = 0x12,            /* u8 set to 1 (Str_CopyN only) */
    PLAYERREC_SIZE      = 0x14,
    PLAYERREC_COUNT     = 4,
};

/* AE package object (TAeObject). */
enum {
    AEPKG_VTABLE        = 0x18,
    AEPKG_FIELD_1C      = 0x1C,
    AEPKG_FIELD_20      = 0x20,
    AEPKG_FIELD_24      = 0x24,
    AEPKG_FLAGS         = 0x28,            /* bit 2 is set after construction */
};

/* AE layout radar (TCAeLayRader). */
enum {
    LAYRADER_FIELD_68   = 0x68,
    LAYRADER_VTABLE_EXT = 0x88,            /* secondary vtable-like pointer */
    LAYRADER_SIZE_A     = 0xD8,            /* f32 */
    LAYRADER_SIZE_B     = 0xDC,            /* f32 */
    LAYRADER_SCALE      = 0xE0,            /* f32 */
    LAYRADER_FIELD_E4   = 0xE4,
    LAYRADER_FIELD_E8   = 0xE8,
    LAYRADER_FIELD_EC   = 0xEC,            /* initial 0x8000 */
    LAYRADER_POS_A      = 0xF0,            /* f32 */
    LAYRADER_POS_B      = 0xF4,            /* f32 */
};

/* Pass 2: names for the objects handled by the functions further down. */
#define STK_TEXT_BUF            8           /* stack slot: scratch text buffer (sp + 8) */
#define UIOBJ_LAYOUT_ELEM       0x1C        /* offset of the layout element inside an AE layer / UI object */

/* Main cursor (TMainCursor). */
enum { MAINCURSOR_SLOT = 0x24 };            /* u32 player slot number the cursor belongs to */

/* Struct50 (0x50-byte record). */
enum { STRUCT50_SCALE_A = 0x48, STRUCT50_SCALE_B = 0x4C };   /* two f32 values, both start at 0.0 */

/* Rand_SelectValueAlt2: scratch slots and the output vector. */
enum {
    STK_RAND_X = 0x08, STK_RAND_Y = 0x10, STK_RAND_Z = 0x18,   /* int-to-float scratch doubles, one per drawn value */
    RANDVEC_Y  = 4, RANDVEC_Z = 8,                                /* offsets inside the output float[3] */
};

/* Struct copy with a 13-byte head. */
#define COPY20_HEAD_BYTES       13          /* bytes copied one at a time */
#define COPY20_TAIL_OFFSET      0xD         /* where the block copy starts */
#define COPY20_TAIL_BYTES       7           /* bytes copied by __copy */

/* Assist list object: four slots of u32 at +0x2C (entries), +0x74 (links), +0x94 (others). */
enum {
    ASSIST_SLOT_ENTRY   = 0x2C,             /* entry object of the slot (0 = unused) */
    ASSIST_COUNT        = 0x3C,             /* s32 number of qualifying slots found */
    ASSIST_INDEX_LIST   = 0x40,             /* u32[4] slot indices of the qualifying slots */
    ASSIST_SLOT_LINK    = 0x74,             /* linked object of the slot */
    ASSIST_SLOT_OTHER   = 0x94,             /* other object of the slot (its +0x10 is compared with arg4) */
    ASSIST_LINK_BYTE_4F = 0x4F,             /* s8 of the linked object; positive disqualifies the slot */
    ASSIST_ENTRY_KIND   = 0x8C,             /* s8 kind of the entry (4 = needs other id match, 5 = always) */
    ASSIST_OTHER_ID     = 0x10,             /* s32 id of the other object */
};

/* Rule menu (card battle rules): window at +0x70, rule rows of 0x64 bytes from +0x16C. */
enum {
    RULEMENU_WINDOW     = 0x70,             /* the TWindowMenu of rule names */
    RULEMENU_MODE       = 0xD8,             /* 0 = no entries, 1 = rows 0..0xB, else rows 0xC..0x17 */
    RULEMENU_ENTRY_COUNT = 0xDC,            /* s32 number of menu entries */
    RULEMENU_ROW_ID     = 0x16C,            /* s16 card id of a row */
    RULEMENU_ROW_VALID  = 0x16E,            /* s16 nonzero when the row holds a card */
    RULEMENU_ROW_SIZE   = 0x64,
    RULEMENU_TEXT_SIZE  = 0x4A,             /* bytes of the name buffer */
};
#define RULEMENU_WINDOW_TEMPLATE G_RULEMENU_WINDOW_TEMPLATE    /* template passed to TWindowMenu_Create4 */
#define RULEMENU_SCROLL_RECT     G_RULEMENU_SCROLL_RECT    /* f32 {210.0, 125.0} scroll-bottom position */
enum {
    CARDREC_NAME        = 0x04,             /* card record: name text (single-byte font) */
    CARDREC_NAME_ALT    = 0xA0,             /* card record: name text (other font) */
    CARDREC_TYPE        = 0x44,             /* u8 card type (3 = the type that needs preloading) */
};

/* AE menu object that owns a TAePackage and two ten-entry tables. */
enum {
    AEMENU_PACKAGE      = 0x20,             /* the constructed package */
    AEMENU_TABLE_A      = 0x24,             /* u32[10], cleared */
    AEMENU_TABLE_B      = 0x4C,             /* u32[10], cleared */
};
#define AEPKG_OBJECT_SIZE       0x5C        /* bytes of a TAePackage object */
#define AEMENU_TABLE_ENTRIES    10

/* Message text (typewriter display). */
enum {
    MSGTEXT_CAPACITY    = 0x04,             /* s32 buffer capacity in bytes */
    MSGTEXT_LINE_OFFSETS = 0x0C,            /* s32[] per-line write position */
    MSGTEXT_POS         = 0x44,             /* f32 typewriter position */
    MSGTEXT_SPEED       = 0x48,             /* f32 characters per frame */
    MSGTEXT_FINISHED    = 0x54,             /* s32 nonzero when the text is fully shown */
    MSGTEXT_FLAGS       = 0x58,             /* bit 2: use the fast speed */
    MSGTEXT_SEAT        = 0x64,             /* u32 battle seat whose pad controls the text */
};
enum { SEAT_ENTRY_SIZE = 0x50, SEAT_PAD_OFFSET = 0x20 };   /* seat table: 0x50-byte entries, pad state at +0x20 */

/* Rule select menu (TCCRuleSelectMenu). */
enum { RULESEL_WINDOW_FIRST = 0x60, RULESEL_WINDOW_LAST = 0x68, RULESEL_UI_OBJECT = 0x6C };

/* Menu sequence base (TCCMenuSeqBase) fields shared by its subclasses. */
enum {
    MENUSEQ_VTABLE      = 0x18,             /* vtable pointer */
    MENUSEQ_MODE        = 0x34,             /* s32 menu mode (starts at 1) */
    MENUSEQ_PACKAGE     = 0x60,             /* TAePackage owned by the menu */
};
/* TCCBattlePrepMenu fields (same names as sys/obj_rain.c). */
enum { BPREP_NOTICE_WINDOW = 0x60, BPREP_MAIN_MENU = 0x64, BPREP_REFRESH_OBJ = 0x6C, BATTLEPREP_SCREEN = 0x70 /* paged info screen */ };
#define BATTLEPREP_OBJECT_SIZE      0x174   /* bytes of a TCCBattlePrepMenu */
#define BATTLEPREP_CRYPT_OFFSET     0x88    /* embedded object cleared by V2Crypt_InitZero */
#define MENUSEQ_WHEEL_OBJECT_SIZE   0xAD8   /* bytes of a TCCMenuSeqBase with wheel */

/* Player select window. */
#define PLAYERSEL_WINDOW        G_PLAYERSEL_WINDOW     /* global: the player-select window */
#define PLAYERSEL_COUNT         4                       /* entries (one per player) */
#define PLAYERSEL_TEXT_SIZE     0x18                    /* bytes of the entry text buffer */
#define PLAYERSEL_WINDOW_ARG_A  G_PLAYERSEL_WINDOW_ARG_A
#define PLAYERSEL_WINDOW_ARG_B  G_PLAYERSEL_WINDOW_ARG_B
#define PLAYERSEL_ENTRY_FORMAT  G_PLAYERSEL_ENTRY_FORMAT             /* "%dP:%s" */

/* Message window scroll bar (TWindowMessageScrollBar). */
enum {
    SCROLLBAR_VTABLE    = 0x18,
    SCROLLBAR_OPTIONS   = 0x30,             /* u32 option flags (0x80 is set here) */
    SCROLLBAR_HEIGHT    = 0x3C,             /* f32 window height */
    SCROLLBAR_OBJECT    = 0x94,             /* the 12-byte scroll object */
    SCROLLBAR_OFFSET    = 0x98,             /* f32 scroll offset (starts at 0.0) */
    STK_SCROLL_SIZE     = 0x08,             /* f32 {height - 8.0, 0.0} passed to Object_InitAndClear8 */
};
#define SCROLLBAR_OBJECT_SIZE   0xC

/* Scroll list / file browser list (shared layout of TFileBrowserList and the card list). */
enum {
    SCROLLLIST_ELEM         = 0x2C,         /* layout element object */
    SCROLLLIST_LAYER        = 0x30,         /* AE layer object (rebuilt on cursor changes) */
    SCROLLLIST_CARD         = 0x34,         /* item card object */
    SCROLLLIST_CHILD_A      = 0x38,         /* child UI objects, deleted on reset */
    SCROLLLIST_CHILD_B      = 0x3C,
    SCROLLLIST_CHILD_C      = 0x40,
    SCROLLLIST_SOURCE       = 0x5C,         /* source list; its +0x2C holds the cursor */
    SCROLLLIST_PACKAGE      = 0x64,         /* TAePackage the layers are created from */
    SCROLLLIST_AE_LAYER     = 0x68,         /* AE layer used to place the elements */
    SCROLLLIST_TOP          = 0x74,         /* index of the first visible entry */
    SCROLLLIST_CURSOR_ROW   = 0x78,        /* row of the cursor inside the visible rows */
    SCROLLLIST_ROW_HEIGHT   = 0x7C,        /* height of one row, used for the scroll animation offset */
    SCROLLLIST_LAST_CURSOR  = 0x80,         /* cursor value seen on the previous update */
    SCROLLLIST_ANIM_ACTIVE  = 0x84,         /* nonzero while the scroll animation runs */
    SCROLLLIST_ANIM_MOVES_TOP = 0x88,       /* 1: the animation moves the top entry, 0: the cursor row */
    SCROLLLIST_ANIM_FORWARD = 0x8C,         /* 1 when scrolling forward */
    SCROLLLIST_ANIM_STEPS   = 0x90,         /* frames left (starts at 2) */
    SCROLLLIST_ANIM_OFFSET  = 0x94,         /* current animation offset */
    SCROLLLIST_CURRENT      = 0x98,         /* current source cursor value */
    SCROLLLIST_ELEM_BC      = 0xBC,         /* previous source cursor (layer rebuild trigger) */
    SCROLLLIST_LAYER_DONE   = 0xB8,         /* 1 once the second layer variant was built */
    SCROLLLIST_SOURCE_OBJ   = 0x100,        /* object whose +0x2C gives the cursor on reset */
};
#define SCROLLLIST_VISIBLE_AHEAD  4         /* entries visible after the top one */
#define FILEBROWSER_PARTICLE_PARAMS G_FILEBROWSER_PARTICLE_PARAMS   /* 16-byte particle control block */

/* Rule table of the current game. */
#define RULETABLE_BASE          G_RULE_MENU_BLOCK
#define RULETABLE_OFFSET        0x124       /* the copied rules start at 0x804F2FD4 */

/* Title select, player side (TCCTitleSelPlayerSide). */
enum {
    TITLESEL_ITEMS      = 0x64,             /* u32[3], cleared */
    TITLESEL_SELECTED   = 0xE0,             /* index of the highlighted side */
    TITLESEL_LABELS     = 0x7C,             /* six 0x10-byte label slots, the first word is the text */
    TITLESEL_LABEL_SIZE = 0x10,
    TITLESEL_ALPHA      = 0xF0,             /* u32[2] alpha per side (0xFF for the selected one) */
    TITLESEL_OTHER_SIDE = 0xE4,             /* 1: the other side is active */
    TCSEL_FADE          = 0xDC,             /* the fade object (cleared) */
    TCSEL_VALUE_A       = 0xE8,             /* per-side value, 0x41 for the selected side */
    TCSEL_VALUE_B       = 0xEC,
    TCSEL_BOX_A         = 0x9C,             /* two text-box records of 0x10 bytes */
    TCSEL_BOX_B         = 0xAC,
    TCSEL_BOX_VALUE     = 0xC,              /* value word inside a box record */
};
#define TITLESEL_LABEL_COUNT    6
#define TITLESEL_LABEL_VECS     G_TITLESEL_LABEL_VECS /* six 0x10-byte vectors copied into the labels */
#define TITLESEL_LABEL_STRS     G_TITLESEL_LABEL_STRS /* six string ids */

/* Amem cache read: preload list built from the decks. */
enum {
    PRELOAD_COUNT       = 0x2060,           /* s32 number of entries */
    PRELOAD_LIST        = 0x2064,           /* u32[] entry ids, NUL-terminated */
    STK_PRELOAD_FLAGS   = 0x008,            /* u8 class per distinct card */
    STK_PRELOAD_TMP     = 0x084,            /* s16 copy of the id list */
    STK_PRELOAD_IDS     = 0x17C,            /* s16 distinct card ids, -1 terminated */
    DECKLIST_CARDS      = 0x14,             /* s16 card ids of a client's list */
    PLAYERBLOCK_DECK    = 0x2A,             /* s16 deck card refs of a player block */
};
#define DECKLIST_COUNT          0x1F
#define PRELOAD_ROWS_A          G_PRELOAD_ROWS_A /* rows of 0xC bytes: s16 card id, two entries at +4 and +8 */
#define PRELOAD_ROWS_B          G_PRELOAD_ROWS_B /* same layout, loaded for everybody */
#define PRELOAD_ROW_SIZE        0xC

/* Single player character select and file select menus. */
enum {
    CHRSEL_ELEM         = 0x6C,             /* layout element object */
    FILESEL_NAMES       = 0x190,            /* three 0x10-byte name buffers */
    FILESEL_SELECTED    = 0x1C0,            /* u8 selected slot (0xFF = none) */
    FILESEL_RECORDS     = 0x1C4,            /* four 0x10-byte text records: text, colour, style, ... */
    FILESEL_ELEM        = 0x6C,             /* layout element object */
    FILESEL_LAYER_A     = 0x74,
    FILESEL_LAYER_B     = 0x78,
    FILESEL_SLOTS       = 0x7C,             /* four 0x44-byte save slots (name text at +0) */
    FSEL_LAYER_C7       = 0x64,             /* layer (cleared) */
    FSEL_LAYER_C5       = 0x68,             /* preview layer (cleared) */
    FSEL_SELECTED       = 0x18C,            /* selected slot (cleared) */
};
#define CHRSEL_TEXT_SLOTS       0x1E4       /* text pointers, one per 0x10-byte record */
#define CHRSEL_TEXT_IDS         G_CHRSEL_TEXT_IDS /* layout element ids {mode 1: 176, 175, ...; mode 2 at +8} */
#define FILESEL_NAME_SIZE       0x10
#define FILESEL_SLOT_SIZE       0x44
#define FILESEL_COLOR_DARK      0xFF333333u
#define FILESEL_PACKAGE_NAME    G_FILESEL_PACKAGE_NAME

/* Vertical menu plus yes/no window. */
enum { VYN_MENU = 0x20, VYN_YESNO = 0x24, VYN_PRIORITY = 0x28, VYN_OPTIONS = 0x30 };

/* Yes/no window with a shared task table. */
enum { YNSHARE_VTABLE = 0x18, YNSHARE_FLAG = 0x2C, YNSHARE_TASK_ID = 0x30 };
#define YNSHARE_REFCOUNT        SMALL_DATA(-0x3BE0)     /* number of live windows */
#define YNSHARE_TABLE           SMALL_DATA(-0x3BDC)     /* 5-slot table of live windows */
#define YNSHARE_TABLE_BYTES     20

/* Auction slot texts. */
enum { AUCTION_SLOTS = 0x1C, AUCTION_SLOT_EXTRA = 4 };  /* four 16-byte slots: heap text, extra value */
#define AUCTION_SLOT_COUNT      4
#define AUCTION_TEXT_MAX        0x400

/* Menu string layout (TWindowMenuStringLayout). */
enum {
    STRLAYOUT_VTABLE    = 0x18,
    STRLAYOUT_COLUMNS   = 0x20,             /* s16 constructor argument */
    STRLAYOUT_OPTIONS   = 0x30,             /* u32 option flags */
    STRLAYOUT_CURSOR    = 0x7C,             /* s16 cursor entry */
    STRLAYOUT_SCROLL    = 0x84,             /* WinScroll object or 0 */
    SLMENU_SETTLE       = 0x7E,             /* s16 frames since activation */
    SLMENU_SCROLL_B     = 0x88,             /* scroll object advanced once the fade is over */
};
#define STRLAYOUT_SE_CURSOR     0x51433     /* cursor-move sound id */
#define STRLAYOUT_FLAG_NO_WRAP  1           /* bit of the flags word at WINDOW_STATE_FLAGS */
#define STRLAYOUT_SCROLL_SIZE   0x24        /* bytes of a WinScroll */
#define STRLAYOUT_TEMPLATE_A    G_STRLAYOUT_TEMPLATE_A
#define STRLAYOUT_TEMPLATE_B    G_CARDRULER_HI
#define STRLAYOUT_PAIRS_A       G_STRLAYOUT_PAIRS_A /* float pairs applied to every entry */
#define STRLAYOUT_PAIRS_B       G_STRLAYOUT_PAIRS_B

/* Card effect loading screen (TCCAeEffLoading). */
enum { AEEFF_TIMER = 0xB4, AEEFF_STATE = 0xB8 };

/* String padding. */
#define PADSTR_TMP_SIZE         0x64        /* bytes of the copy of the original text */
#define PADSTR_FORMAT_LEFT      G_PADSTR_FORMAT_LEFT /* "%c%s" */
#define PADSTR_FORMAT_RIGHT     G_PADSTR_FORMAT_RIGHT /* "%s%c" */

/* AE start/repeat layer (TAeStartRepLayer). */
enum {
    STARTREP_VTABLE     = 0x18,
    STARTREP_PARENT     = 0x1C,             /* parent layout owner */
    STARTREP_LAYER_A    = 0x20,             /* first (start) layer */
    STARTREP_LAYER_B    = 0x24,             /* second (repeat) layer */
    STARTREP_SLOT       = 0x28,             /* layout slot id the layers are plugged into */
    STARTREP_STATE      = 0x2C,             /* 0: waiting for layer A, 1: waiting for layer B, 2: done */
    STK_STARTREP_PARAMS = 0x08,             /* {mode a, mode b} copied from the second table */
    STK_STARTREP_KINDS  = 0x10,             /* {kind a, kind b} (overwritten by the ctor arguments) */
};
#define STARTREP_TABLE_A        G_STARTREP_TABLE_A
#define STARTREP_TABLE_B        G_STARTREP_TABLE_B

/** 8009A268 PSO3_TMainCursor_GetOwnerPlayer (9 instructions). Returns the player object for the slot stored at self + 0x24 (tail-style call). */
void port_TMainCursor_GetOwnerPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the cursor stores its player slot number at +0x24; look the player object up */
    guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk14, self + MAINCURSOR_SLOT);
    port_frame_leave(ctx, 0x10);
}

/** 8009A564 PSO3_TMainCursor_PaletteFindSlot_Thunk (8 instructions). Thunk: forwards its arguments to PSO3_TPlyPKEditor_ActionPalette_FindSlotDefault. */
void port_TMainCursor_PaletteFindSlot_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_FindSlotDefault, self, arg4, arg5, arg6);
    port_frame_leave(ctx, 0x10);
}

/** 800E3A9C PSO3_TObjPlayer_PartyHud_Refresh (11 instructions). Clears the party HUD bit set when the global at -0x55C8(r13) is set. */
void port_TObjPlayer_PartyHud_Refresh(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* party HUD object (global at r13-0x55C8); nothing to do while it does not exist */
    const u32 hud = g_u32(ctx, G_SLOT_OBJ_ARRAY_4X18);
    ctx->gpr[3] = hud;
    if (hud) guest_call(ctx, PSO3_Bits32_ClearViaThunk4Alt2, hud);
    port_frame_leave(ctx, 0x10);
}

/** 80123BB4 PSO3_PrioList_InsertAllocated (107 instructions). Rebuilds priority-list slot r3 from the 0x48-byte entry array r4 (r5 bytes) and uploads the data. */
void port_PrioList_InsertAllocated(CPUState* ctx) {
    const u32 idx = ctx->gpr[3], data = ctx->gpr[4], size = ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = idx;
    ctx->gpr[30] = data;
    if (g_u32(ctx, G_PRIO_HEAP) == 0 || g_u32(ctx, G_PRIO_POOL) == 0) {
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[31] = size;
        const u32 count = size / PRIO_ENTRY_SIZE;                    /* divwu. r28, r31, 0x48 */
        ctx->gpr[28] = count;
        const u32 slot = PRIO_SLOT_TABLE + idx * PRIO_SLOT_STRIDE;
        ctx->gpr[27] = slot;
        g_w32(ctx, slot + PRIO_SLOT_KEPT_COUNT, 0);
        if ((s32)count > 0) {
            u32 entry = data;
            for (u32 i = 0; i < count; i++) {
                if (g_s16(ctx, entry + PRIO_ENTRY_ID) != -1) g_w32(ctx, slot + PRIO_SLOT_KEPT_COUNT, g_u32(ctx, slot + PRIO_SLOT_KEPT_COUNT) + 1);
                entry += PRIO_ENTRY_SIZE;
            }
        }
        u32 kept = g_u32(ctx, slot + PRIO_SLOT_KEPT_COUNT);
        u32 buf = guest_call(ctx, PSO3_Heap_AllocFrom_8009E8B4, g_u32(ctx, G_PRIO_HEAP), kept << 3);
        g_w32(ctx, slot + PRIO_SLOT_BUFFER, buf);
        kept = g_u32(ctx, slot + PRIO_SLOT_KEPT_COUNT);
        guest_call(ctx, SDK_memset, g_u32(ctx, slot + PRIO_SLOT_BUFFER), 0, kept << 3);
        {
            u32 src = data, dst = g_u32(ctx, slot + PRIO_SLOT_BUFFER);
            if ((s32)count > 0) {
                for (u32 i = 0; i < count; i++) {
                    if (g_s16(ctx, src + PRIO_ENTRY_ID) != -1) {
                        g_w16(ctx, dst, g_u16(ctx, src + PRIO_ENTRY_SRC_A));
                        g_w16(ctx, dst + 4, g_u16(ctx, src + PRIO_ENTRY_SRC_B));
                        g_w16(ctx, dst + 6, g_u16(ctx, src + PRIO_ENTRY_SRC_C));
                        dst += 8;
                    }
                    src += PRIO_ENTRY_SIZE;
                }
            }
        }
        const u32 cell = PRIO_ARAM_TABLE + idx * 8 + 4;
        ctx->gpr[28] = cell;
        const u32 old = g_u32(ctx, cell);
        if (old != 0) guest_call(ctx, PSO3_PrioList_InsertSorted, g_u32(ctx, G_PRIO_POOL), old);
        const u32 pool = guest_call(ctx, PSO3_MemPool_AllocBySize, g_u32(ctx, G_PRIO_POOL), size);
        g_w32(ctx, cell, pool);
        if ((data & 0x1F) != 0) {
            const u32 tmp = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size);
            ctx->gpr[27] = tmp;
            guest_call(ctx, SDK_memmove, tmp, data, size);
            const u32 dest = g_u32(ctx, cell);
            if (dest != 0) guest_call(ctx, PSO3_Aram_WriteSync_Thunk, g_u32(ctx, G_PRIO_POOL), tmp, dest, size, 0);
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, tmp);
        } else {
            const u32 dest = g_u32(ctx, cell);
            if (dest != 0) guest_call(ctx, PSO3_Aram_WriteSync_Thunk, g_u32(ctx, G_PRIO_POOL), data, dest, size, 0);
        }
        ctx->gpr[3] = 1;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** a94_g5_ helper for 801E1024: one rand() draw -> out = (scale * (k1 * (float)(rand ^ 0x80000000 as int - bias) - k2)) * k3. */

/** 8016B408 PSO3_TWindowMakeTeam_Dtor (45 instructions). Destroys a make-team window: frees two buffers, closes child windows, runs the base dtor and optionally frees self. */
void port_TWindowMakeTeam_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        /* free the two buffers, then release the UI object and both child windows */
        g_w32(ctx, self + MAKETEAM_VTABLE, VTABLE_TWindowMakeTeam);
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + MAKETEAM_BUF_A));
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + MAKETEAM_BUF_B));
        ctx->gpr[3] = g_u32(ctx, self + MAKETEAM_UI_OBJECT);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + MAKETEAM_UI_OBJECT, 0);
        }
        ctx->gpr[3] = g_u32(ctx, self + MAKETEAM_CHILD_WIN_B);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + MAKETEAM_CHILD_WIN_B, 0);
        }
        ctx->gpr[3] = g_u32(ctx, self + MAKETEAM_CHILD_WIN_A);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + MAKETEAM_CHILD_WIN_A, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8016C304 PSO3_TWindow_SetEntryTextAndFlags (102 instructions). Fills the next entry of a window with text, flags and layout; returns 1, or 0 when the window is full. */
void port_TWindow_SetEntryTextAndFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3], text = ctx->gpr[4];
    u32 flags = ctx->gpr[5];
    const u32 arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    s32 idx = g_s16(ctx, self + WINDOW_ENTRY_COUNT);
    ctx->gpr[27] = text;
    ctx->gpr[26] = self;
    ctx->gpr[28] = flags;
    ctx->gpr[29] = arg6;
    ctx->gpr[30] = arg7;
    if (idx >= g_s16(ctx, self + WINDOW_ENTRY_CAP)) {
        ctx->gpr[3] = 0;
    } else {
        const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, (u32)idx);
        ctx->gpr[31] = entry;
        idx = g_s16(ctx, self + WINDOW_ENTRY_COUNT);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0xC, (u32)(idx * WINDOW_ENTRY_HEIGHT_UNITS) ^ 0x80000000u);
        const u32 slot = g_u32(ctx, self + WINDOW_SLOT_ARRAY) + ((u32)idx << 3);
        ctx->gpr[25] = slot;
        ctx->fpr[1] = read_f64(ctx, WINDOW_ENTRY_Y_MAGIC);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 8) - ctx->fpr[1]));
        write_f32(ctx, entry + WENTRY_Y_POS, ctx->fpr[0]);
        g_w32(ctx, entry + WENTRY_USER_VALUE, arg7);
        if (flags & 1) guest_call(ctx, PSO3_WEntry_SetText, entry, text, 0x20);
        else guest_call(ctx, PSO3_WEntry_SetText, entry, text, 0);
        if (flags & 4) guest_call(ctx, PSO3_WEntry_SetFlag1, entry);
        if (flags & 8) guest_call(ctx, PSO3_WEntry_SetFlag40, entry);
        if (flags & 0x40) guest_call(ctx, PSO3_WEntry_SetFlag200, entry);
        if (flags & 2) {
            if (g_s16(ctx, self + WINDOW_ENTRY_COUNT) == g_s16(ctx, self + WINDOW_SELECT_INDEX)) {
                flags &= ~2u;
                ctx->gpr[28] = flags;
            } else {
                guest_call(ctx, PSO3_WEntry_SetFlag8, entry);
            }
        }
        if (g_u16(ctx, self + WINDOW_STATE_FLAGS) & 0x100) guest_call(ctx, PSO3_TWindow_ResetF20, entry);
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x5C80));
        set_fpr(ctx, 3, g_f32(ctx, self + WINDOW_LINE_HEIGHT));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x5C98));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5C84));
        {   /* fmsubs f31 = f2 * f3 - f1 */
            double value;
            if (ppc_fma(ctx, ctx->fpr[2], ctx->fpr[3], ctx->fpr[1], true, true, false, &value)) set_fpr(ctx, 31, value);
        }
        set_fpr(ctx, 1, (float)(ctx->fpr[3] - ctx->fpr[0]));
        guest_call(ctx, PSO3_TWindowText_MeasureWrap, entry);
        set_fpr(ctx, 1, g_f32(ctx, entry + WENTRY_WIDTH));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5C78));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5C90));
            write_f32(ctx, entry + WENTRY_OFFSET_C, ctx->fpr[0]);
        } else {
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x5C80));
            set_fpr(ctx, 0, g_f32(ctx, entry + WENTRY_HEIGHT));
            double value;
            /* fnmsubs f0 = -(f1 * f0 - f31) */
            if (ppc_fma(ctx, ctx->fpr[1], ctx->fpr[0], ctx->fpr[31], true, true, true, &value)) set_fpr(ctx, 0, value);
            write_f32(ctx, entry + WENTRY_OFFSET_C, ctx->fpr[0]);
        }
        g_w32(ctx, slot, flags);
        ctx->gpr[3] = 1;
        g_w32(ctx, slot + 4, arg6);
        g_w16(ctx, self + WINDOW_ENTRY_COUNT, (u16)(g_s16(ctx, self + WINDOW_ENTRY_COUNT) + 1));
    }
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = (float)saved_ps31;
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80193628 PSO3_Struct50_Init (43 instructions). Zeroes the 0x50 byte struct and sets the two floats at 0x48/0x4C. */
void port_Struct50_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* zero every field, in the order the game does it */
    for (u32 i = 0; i < 0x10; i++) g_w8(ctx, self + i, 0);
    for (u32 i = 0; i < 8; i++) g_w8(ctx, self + 0x10 + i, 0);
    g_w8(ctx, self + 0x1C, 0);
    g_w32(ctx, self + 0x18, 0);
    for (u32 i = 0; i < 0xF; i++) g_w8(ctx, self + 0x1D + i, 0);
    g_w32(ctx, self + 0x34, 0);
    g_w8(ctx, self + 0x33, 0);
    g_w8(ctx, self + 0x32, 0);
    g_w8(ctx, self + 0x31, 0);
    g_w8(ctx, self + 0x30, 0);
    g_w32(ctx, self + 0x2C, 0);
    for (u32 i = 0; i < 8; i++) g_w16(ctx, self + 0x38 + i * 2, 0);
    /* both scale floats start at f32 0.0 (constant pool r2-0x53F8) */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x53F8));
    write_f32(ctx, self + STRUCT50_SCALE_B, ctx->fpr[0]);
    write_f32(ctx, self + STRUCT50_SCALE_A, ctx->fpr[0]);
}

/** 80196C5C PSO3_TEffIndirectCtrl_SetupTexture (90 instructions). Constructs the indirect-effect controller, allocates its texture structures and uploads the indirect texture; returns self. */
void port_TEffIndirectCtrl_SetupTexture(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = arg4;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg5);
    g_w32(ctx, self + EFFIND_VTABLE, VTABLE_TEffIndirectCtrl);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TEFFINDIRECTCTRL));
    g_w32(ctx, self + EFFIND_TEXINFO, guest_call(ctx, PSO3_SysAlloc_8002C654, 0x24));
    g_w32(ctx, self + EFFIND_TEXLIST, guest_call(ctx, PSO3_SysAlloc_8002C654, 8));
    ctx->gpr[3] = self;
    if (g_u32(ctx, self + EFFIND_TEXLIST) == 0 || g_u32(ctx, self + EFFIND_TEXINFO) == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
    } else {
        const u32 idx = arg4 & 0xFF;
        ctx->gpr[30] = idx;
        g_w16(ctx, self + EFFIND_FIELD_46, 0);
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x535C));
        write_f32(ctx, self + EFFIND_SCALE_A, ctx->fpr[0]);
        write_f32(ctx, self + EFFIND_SCALE_B, ctx->fpr[0]);
        g_w32(ctx, self + EFFIND_FIELD_3C, 0);
        g_w32(ctx, self + EFFIND_FIELD_40, 0);
        g_w16(ctx, self + EFFIND_FIELD_44, 0);
        write_f32(ctx, self + EFFIND_SCALE_C, ctx->fpr[0]);
        g_w8(ctx, self + EFFIND_INDEX, (u8)arg4);
        g_w32(ctx, self + EFFIND_INFO, guest_call(ctx, PSO3_IndirectInfo_Get, idx));
        ctx->gpr[3] = g_u32(ctx, self + EFFIND_INFO);
        if (ctx->gpr[3] == 0) {
            ctx->gpr[3] = self;
        } else {
            g_w8(ctx, self + EFFIND_TEXSET_ID, g_u8(ctx, ctx->gpr[3] + 7));
            const u32 gvr = guest_call(ctx, PSO3_IndirectTex_GetGvr, g_u8(ctx, self + EFFIND_TEXSET_ID));
            g_w32(ctx, g_u32(ctx, self + EFFIND_TEXLIST), self + EFFIND_TEXNAMES);
            g_w32(ctx, g_u32(ctx, self + EFFIND_TEXLIST) + 4, 1);
            const u32 texName = gvr + idx * EFFIND_TEX_STRIDE;
            ctx->gpr[30] = texName;
            guest_call(ctx, PSO3_Nj_SetTextureInfo, g_u32(ctx, self + EFFIND_TEXINFO), 0, 1, 0x40, 0x40);
            guest_call(ctx, PSO3_Nj_SetTextureName, self + EFFIND_TEXNAMES, g_u32(ctx, self + EFFIND_TEXINFO), texName, 0x08800000u /* lis 0x880 */);
            guest_call(ctx, 0x8038C3ACu, g_u32(ctx, self + EFFIND_TEXLIST));
            u32 p = g_u32(ctx, self + EFFIND_TEXLIST);
            p = g_u32(ctx, p);
            p = g_u32(ctx, p + 8);
            p = g_u32(ctx, p + 0xC);
            g_w32(ctx, self + EFFIND_TEX_ADDR, g_u32(ctx, p + 0x20));
            const u32 info = guest_call(ctx, PSO3_TEffIndirectCtrl_GetInfoPtr, g_u8(ctx, self + EFFIND_TEXSET_ID));
            guest_call(ctx, PSO3_TEffIndirectCtrl_UploadTexture, self, info);
            ctx->gpr[3] = self;
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801A2798 PSO3_TAdSinglePlyChrSelectGC_StateRestoreButtons (61 instructions). Restores button rects or switches state depending on pad input and parent state. */
void port_TAdSinglePlyChrSelectGC_StateRestoreButtons(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    int pressed = guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE /* lis -0x7fb6; addi 0x2918; addi 0x20 */, 2) != 0;
    if (!pressed) pressed = guest_call(ctx, PSO3_Pad_IsPressedWithStick, G_PAD_RECORD_COPY /* lis -0x7fb6; addi 0x2918; addi 0x160 */, 2) != 0;
    if (pressed) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00051426u /* lis 5; addi 0x1426 */, 0, 0, 0);
        g_w32(ctx, self + ADCHRSEL_STATE, 0xB);
    } else if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + ADCHRSEL_PARENT)) == 1) {
        g_w32(ctx, self + ADCHRSEL_STATE, 0);
    } else {
        guest_call(ctx, PSO3_AdSelectMenu_AddButtonRect, g_u32(ctx, self + ADCHRSEL_BUTTONS), ADCHRSEL_RECT_TABLE);
        guest_call(ctx, PSO3_AdSelectMenu_AddButtonRect, g_u32(ctx, self + ADCHRSEL_BUTTONS), ADCHRSEL_RECT_TABLE + 8);
        guest_call(ctx, PSO3_AdSelectMenu_AddButtonRect, g_u32(ctx, self + ADCHRSEL_BUTTONS), ADCHRSEL_RECT_TABLE + 0x10);
        guest_call(ctx, PSO3_AdSelectMenu_AddButtonRect, g_u32(ctx, self + ADCHRSEL_BUTTONS), ADCHRSEL_RECT_TABLE + 0x18);
        g_w32(ctx, self + ADCHRSEL_STATE, 5);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BB058 PSO3_Window_CopyLayoutSlotQ (10 instructions). Clears the global at -0x4B4C(r13), then tail-continues into CopyLayoutSlotJ with the same arguments. */
void port_Window_CopyLayoutSlotQ(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_TITLE_LAYOUT_SLOT_SELECTOR, 0);
    guest_call(ctx, PSO3_Window_CopyLayoutSlotJ, a3, a4, a5, a6);
    port_frame_leave(ctx, 0x10);
}

/** 801E1024 PSO3_Rand_SelectValueAlt2 (64 instructions). Writes three random scaled floats to r4[0..2]; the middle one uses the r13-0x70B0 scale. */
void port_Rand_SelectValueAlt2(CPUState* ctx) {
    const u32 out = ctx->gpr[4];
    const double scale = ctx->fpr[1];
    const u32 saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = out;
    ctx->fpr[31] = scale;
    /* three draws: x and z use the caller's scale (f1), y uses the f32 40.0 at r13-0x70B0 */
    a94_g5_rnd(ctx, sp, STK_RAND_X, scale, out);
    a94_g5_rnd(ctx, sp, STK_RAND_Y, g_f32(ctx, G_BCUR_TRANSLATE_Y) /* f32 40.0 */, out + RANDVEC_Y);
    a94_g5_rnd(ctx, sp, STK_RAND_Z, scale, out + RANDVEC_Z);
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = (double)(float)saved_ps31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 8022C0D4 PSO3_Str_CopyN (38 instructions). For slot r3 in [0,4): resets the 0x14-byte status record, sets default name, flags, and sends a packet. */
void port_Str_CopyN(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[29] = slot;
    if (!((s32)slot < 0 || (s32)slot >= PLAYERREC_COUNT)) {
        const u32 off = slot * PLAYERREC_SIZE;
        const u32 rec = G_PLAYER_VALID + off;
        ctx->gpr[30] = off;
        ctx->gpr[31] = rec;
        guest_call(ctx, PSO3_Struct_InitStatus, rec);
        guest_call(ctx, SDK_strncpy, rec, GUEST_R2 - 0x4160, PLAYERREC_NAME_LEN);
        g_w8(ctx, rec + PLAYERREC_SLOT, slot);
        g_w8(ctx, rec + PLAYERREC_FLAG_A, 1);
        g_w8(ctx, rec + PLAYERREC_FLAG_B, 1);
        guest_call(ctx, PSO3_Packet_Init_Thunk13, sp + 8);
        guest_call(ctx, PSO3_Record24_Copy, sp + 0x18, rec);
        guest_call(ctx, PSO3_Packet_Send_Thunk8, sp + 8);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 8022C2AC PSO3_Str_CopyN10 (33 instructions). For slot (s16)r4 in [0,4): resets the status record, copies name r3+0x10, sets slot and flag. */
void port_Str_CopyN10(CPUState* ctx) {
    const u32 src = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = arg4;
    ctx->gpr[28] = src;
    const s32 slot = (s16)arg4;
    if (!(slot < 0 || slot >= PLAYERREC_COUNT)) {
        const u32 off = (u32)slot * PLAYERREC_SIZE;
        const u32 rec = G_PLAYER_VALID + off;
        ctx->gpr[30] = off;
        ctx->gpr[31] = rec;
        guest_call(ctx, PSO3_Struct_InitStatus, rec);
        guest_call(ctx, SDK_strncpy, rec, src + 0x10, PLAYERREC_NAME_LEN);
        g_w8(ctx, rec + PLAYERREC_SLOT, arg4);
        g_w8(ctx, rec + PLAYERREC_FLAG_A, 1);
        ctx->gpr[3] = rec;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80232CDC PSO3_Mem_CopyStruct_Thunk (42 instructions). Copies the first 13 bytes of a struct byte by byte, then 7 more bytes at +0xD through __copy; returns dst. */
void port_Mem_CopyStruct_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* head: 13 bytes one by one; tail: 7 bytes through __copy */
    for (u32 i = 0; i < COPY20_HEAD_BYTES; i++) g_w8(ctx, self + i, g_u8(ctx, src + i));
    guest_call(ctx, SDK___copy, self + COPY20_TAIL_OFFSET, src + COPY20_TAIL_OFFSET, COPY20_TAIL_BYTES);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802501D8 PSO3_AePackage_CreateAndParse (32 instructions). Constructs an AE package object and parses its data; returns self. */
void port_AePackage_CreateAndParse(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + AEPKG_VTABLE, VTABLE_TAeObject);
    g_w32(ctx, self, g_u32(ctx, G_VTABLE_PTR_AEPACKAGE));
    g_w32(ctx, self + AEPKG_FIELD_1C, 0);
    g_w32(ctx, self + AEPKG_FLAGS, 0);
    guest_call(ctx, PSO3_Object_InitFields2c, self);
    g_w32(ctx, self + AEPKG_FIELD_20, 0);
    g_w32(ctx, self + AEPKG_FIELD_24, 0);
    g_w32(ctx, self + AEPKG_FLAGS, g_u32(ctx, self + AEPKG_FLAGS) | 2);
    guest_call(ctx, PSO3_AePackage_Parse_8024FEE0, self, arg5);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80262D50 PSO3_TCAeLayRader_Ctor (38 instructions). Runs the TCAeFrm ctor, sets vtable and class name, initialises the radar fields and registers the first instance in r13-0x4310. */
void port_TCAeLayRader_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Ctor, self, arg4, arg5, arg6);
    g_w32(ctx, self + LAYRADER_VTABLE_EXT, G_RADAR_VTABLE /* lis -0x7fb8; addi -0x2634 */);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, self, self, G_STR_TCAE_LAY_RADER /* lis -0x7fbe; addi -0x4ca0 */);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3E74));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3E54));
    g_w32(ctx, self + LAYRADER_FIELD_68, 0);
    write_f32(ctx, self + LAYRADER_POS_A, ctx->fpr[1]);
    write_f32(ctx, self + LAYRADER_POS_B, ctx->fpr[1]);
    write_f32(ctx, self + LAYRADER_SIZE_A, ctx->fpr[1]);
    write_f32(ctx, self + LAYRADER_SIZE_B, ctx->fpr[1]);
    write_f32(ctx, self + LAYRADER_SCALE, ctx->fpr[0]);
    g_w32(ctx, self + LAYRADER_FIELD_E4, 0);
    g_w32(ctx, self + LAYRADER_FIELD_EC, 0x8000 /* lis 1; addi -0x8000 */);
    g_w32(ctx, self + LAYRADER_FIELD_E8, 0);
    if (g_u32(ctx, G_RADAR_CURRENT) == 0) g_w32(ctx, G_RADAR_CURRENT, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** Group-1 helper for 8029B40C: sign-extended byte of the default rule table at off. */

/** 802694B8 PSO3_AssistList_Update (59 instructions). Collects the indices of the four slots that qualify, then builds the effect codes; returns the count at +0x3C. */
void port_AssistList_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* start with an empty result list, then test the four slots in order */
    g_w32(ctx, self + ASSIST_COUNT, 0);
    for (u32 idx = 0; idx < 4; idx++) {
        const u32 slot = self + idx * 4;
        const u32 entry = g_u32(ctx, slot + ASSIST_SLOT_ENTRY);
        if (entry == 0) continue;
        /* a slot whose linked object has a positive byte at +0x4F is skipped */
        const u32 link = g_u32(ctx, slot + ASSIST_SLOT_LINK);
        if (link != 0 && g_s8(ctx, link + ASSIST_LINK_BYTE_4F) > 0) continue;
        /* kind 4 qualifies when the other object's id equals arg4, kind 5 always qualifies */
        const s32 kind = g_s8(ctx, entry + ASSIST_ENTRY_KIND);
        u32 take = 0;
        if (kind == 4) {
            const u32 other = g_u32(ctx, slot + ASSIST_SLOT_OTHER);
            if (other != 0 && (s32)arg4 == g_s32(ctx, other + ASSIST_OTHER_ID)) take = 1;
        } else if (kind > 4) {
            if (kind < 6) take = 1;
        }
        if (take) {   /* append the slot index to the result list */
            const u32 count = g_u32(ctx, self + ASSIST_COUNT);
            g_w32(ctx, self + ASSIST_INDEX_LIST + (count << 2), idx);
            g_w32(ctx, self + ASSIST_COUNT, count + 1);
        }
    }
    /* turn the collected slots into effect codes; the return value is the slot count */
    guest_call(ctx, PSO3_AssistList_BuildEffectCodes_80269354, self);
    ctx->gpr[3] = g_u32(ctx, self + ASSIST_COUNT);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028D3C0 PSO3_TWindow_RuleMenu_OpenAlt (102 instructions). Opens the rule menu window (or re-opens the existing one) and fills it with the card names of the entries at +0x16C. The rule rows start at +0x16C, 0x64 bytes each. */
void port_TWindow_RuleMenu_OpenAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    u32 r27, r28, r29, r30;
    ctx->gpr[31] = self;
    /* a window already exists: re-open it and reset its state bits */
    u32 win = g_u32(ctx, self + RULEMENU_WINDOW);
    if (win != 0) {
        guest_call(ctx, PSO3_TWindow_OpenWithSE, win);
        guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, g_u32(ctx, self + RULEMENU_WINDOW));
        guest_call(ctx, PSO3_TWindowMainMenu_Menu_ClearFlag4, g_u32(ctx, self + RULEMENU_WINDOW));
        guest_call(ctx, PSO3_Object_Clear74Bits678B, g_u32(ctx, self + RULEMENU_WINDOW));
        guest_call(ctx, PSO3_Object_Clear74Bits567C, g_u32(ctx, self + RULEMENU_WINDOW));
        ctx->gpr[3] = 1;
        goto done;
    }
    /* no entries: nothing to open; otherwise create the menu window */
    const u32 count = g_u32(ctx, self + RULEMENU_ENTRY_COUNT);
    if ((s32)count <= 0) { ctx->gpr[3] = 0; goto done; }
    win = guest_call(ctx, PSO3_TWindowMenu_Create4, RULEMENU_WINDOW_TEMPLATE, count);
    g_w32(ctx, self + RULEMENU_WINDOW, win);
    if (g_u32(ctx, self + RULEMENU_WINDOW) == 0) { ctx->gpr[3] = 0; goto done; }
    /* add the name of every filled rule row (rows 0..0xB for mode 1, rows 0xC..0x17 otherwise) */
    const u32 mode = g_u32(ctx, self + RULEMENU_MODE);
    if (mode != 0) {
        u32 first = (mode == 1) ? 0 : 0xC;
        r28 = (mode == 1) ? 0xB : 0x17;
        r30 = first * RULEMENU_ROW_SIZE;
        r27 = first;
        ctx->gpr[27] = r27; ctx->gpr[28] = r28; ctx->gpr[30] = r30;
        while ((s32)r27 <= (s32)r28) {
            const u32 row = self + r30;
            if (g_s16(ctx, row + RULEMENU_ROW_VALID) != 0) {
                const u32 id = (u32)(s32)g_s16(ctx, row + RULEMENU_ROW_ID);
                r29 = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, id);
                ctx->gpr[29] = r29;
                if (r29 != 0) {
                    guest_call(ctx, SDK_memset, sp + STK_TEXT_BUF, 0, RULEMENU_TEXT_SIZE);
                    if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) {
                        ctx->cr &= ~0x02000000u;
                        guest_call(ctx, SDK_snprintf, sp + STK_TEXT_BUF, RULEMENU_TEXT_SIZE - 1, GUEST_R2 - 0x3B74 /* "%s" */, r29 + CARDREC_NAME);
                    } else {
                        ctx->cr &= ~0x02000000u;
                        guest_call(ctx, SDK_snprintf, sp + STK_TEXT_BUF, RULEMENU_TEXT_SIZE - 1, GUEST_R2 - 0x3B74 /* "%s" */, r29 + CARDREC_NAME_ALT);
                    }
                    guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + RULEMENU_WINDOW), sp + STK_TEXT_BUF, 5, r27);
                }
            }
            r27++;
            r30 += RULEMENU_ROW_SIZE;
            ctx->gpr[27] = r27; ctx->gpr[30] = r30;
        }
    }
    /* cursor on the first entry, scroll rect {f32 210.0, f32 125.0}, then set the window state bits */
    guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, g_u32(ctx, self + RULEMENU_WINDOW), 0);
    {
        const u32 p = RULEMENU_SCROLL_RECT;
        set_fpr(ctx, 1, g_f32(ctx, p));
        set_fpr(ctx, 2, g_f32(ctx, p + 4));
        guest_call(ctx, PSO3_TWindow_SetScrollBottom, g_u32(ctx, self + RULEMENU_WINDOW), p);
    }
    guest_call(ctx, PSO3_Object_Set74Bit200, g_u32(ctx, self + RULEMENU_WINDOW));
    guest_call(ctx, PSO3_Object_Set74Bit1000, g_u32(ctx, self + RULEMENU_WINDOW));
    ctx->gpr[3] = 1;
done:
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/** 80291D18 PSO3_AePackage_CreateWithAlloc (32 instructions). Allocates and constructs a 0x5C package, stores it at +0x20 and clears two 10-entry tables at +0x24 and +0x4C; returns 0x28. */
void port_AePackage_CreateWithAlloc(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4; ctx->gpr[31] = arg5;
    /* allocate and construct the package (or keep the null pointer when the allocation failed) */
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, AEPKG_OBJECT_SIZE);
    u32 pkg = mem;
    if (mem != 0) pkg = guest_call(ctx, PSO3_AePackage_Ctor, mem, self, arg4, arg5);
    g_w32(ctx, self + AEMENU_PACKAGE, pkg);
    /* clear the two ten-entry tables; r3 returns the byte count (10 * 4 = 0x28) */
    u32 off = 0;
    for (u32 i = 0; i < AEMENU_TABLE_ENTRIES; i++) {
        g_w32(ctx, self + off + AEMENU_TABLE_A, 0);
        g_w32(ctx, self + off + AEMENU_TABLE_B, 0);
        off += 4;
    }
    ctx->gpr[3] = off;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80293CF4 PSO3_TMessageText_AdvanceTypewriter (37 instructions). Advances the typewriter position by one step; returns 1 when already finished, else 0. */
void port_TMessageText_AdvanceTypewriter(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* already finished: report 1 */
    if (g_s32(ctx, self + MSGTEXT_FINISHED) != 0) {
        ctx->gpr[3] = 1;
    } else {
        /* the pad of the controlling seat: pressing button 4 fast-forwards the text */
        const u32 pad = G_BATTLE_SEAT_TABLE /* lis -0x7fb6; addi 0x2ac8 */ + g_u32(ctx, self + MSGTEXT_SEAT) * SEAT_ENTRY_SIZE + SEAT_PAD_OFFSET;
        if (guest_call(ctx, PSO3_Pad_IsPressed, pad, 4) != 0) guest_call(ctx, PSO3_TMessageText_SetFastForward, self, 1);
        /* step = normal speed, or the f32 90.0 constant when flag 2 is set; then advance the position */
        set_fpr(ctx, 1, g_f32(ctx, self + MSGTEXT_SPEED));
        if (g_u32(ctx, self + MSGTEXT_FLAGS) & 2) set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3B18) /* f32 90.0 */);
        set_fpr(ctx, 0, g_f32(ctx, self + MSGTEXT_POS));
        ctx->gpr[3] = 0;
        set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[1]));
        write_f32(ctx, self + MSGTEXT_POS, ctx->fpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80294B30 PSO3_TMessageText_GetLinePtr_Thunk (38 instructions). Appends len bytes of src to line idx of the message text when it fits, then NUL-terminates. */
void port_TMessageText_GetLinePtr_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], src = ctx->gpr[5], len = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self; ctx->gpr[29] = idx; ctx->gpr[30] = src; ctx->gpr[31] = len;
    /* the line buffer; the text is appended at the line's current write position when it fits */
    const u32 line = guest_call(ctx, PSO3_TMessageText_GetLinePtr, self, idx, src, len);
    if (line != 0) {
        const u32 offsets = g_u32(ctx, self + MSGTEXT_LINE_OFFSETS);
        const u32 off = idx << 2;
        const u32 capacity = g_u32(ctx, self + MSGTEXT_CAPACITY);
        u32 pos = g_u32(ctx, offsets + off);
        if ((s32)(pos + len) < (s32)(capacity - 1)) {
            u32 dst = line + pos;
            u32 from = src;
            if ((s32)len > 0) {
                for (u32 n = len; n != 0; n--) {
                    g_w8(ctx, dst, g_u8(ctx, from));
                    from++; pos++; dst++;
                }
            }
            /* store the new write position, then NUL-terminate */
            ctx->gpr[3] = g_u32(ctx, self + MSGTEXT_LINE_OFFSETS);
            g_w32(ctx, ctx->gpr[3] + off, pos);
            g_w8(ctx, dst, 0);
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCCRuleSelectMenu_MenuIndices fields (named in readability round 3). */
enum {
    RULEIDX_NO_TYPE5 = 0xC,   /* s32 menu index of rule kind 3 (no type 5 cards) */
    RULEIDX_DICE_MIN = 0x10,   /* s32 menu index of rule kind 4 (min dice) */
    RULEIDX_DICE_MAX = 0x14,   /* s32 menu index of rule kind 5 (max dice) */
    RULEIDX_NO_DICE_BOOST = 0x18,   /* s32 menu index of rule kind 6 (no dice boost) */
    RULEIDX_NO_DECK_SHUFFLE = 0x1C,   /* s32 menu index of rule kind 7 (0/1 flag, rules byte 5) */
    RULEIDX_NO_DECK_LOOP = 0x20,   /* s32 menu index of rule kind 8 (0/1 flag, rules byte 6) */
    RULEIDX_CHAR_HP = 0x24,   /* s32 menu index of rule kind 9 (HP value 10..35, rules byte 7) */
    RULEIDX_HP_TYPE = 0x28,   /* s32 menu index of rule kind 10 (0..2, rules byte 8) */
    RULEIDX_SPEECH_OFF = 0x2C,   /* s32 menu index of rule kind 11 (speech off, rules byte 0xA) */
    RULEIDX_DICE_EXCHANGE = 0x30,   /* s32 menu index of rule kind 12 (dice exchange, rules byte 0xB) */
};

/* TCCRuleSelectMenu_Rules fields (named in readability round 3). */
enum {
    RULES_NO_DICE_BOOST = 0xC,   /* rule record byte 0xC: 0/1 no dice boost (kind 6) */
    RULES_SPEECH_OFF = 0xA,   /* rule record byte: speech off */
    RULES_DICE_EXCHANGE = 0xB,   /* rule record byte 0xB: 0..2 dice exchange mode (kind 12) */
};

/** 8029B40C PSO3_TCCRuleSelectMenu_RulesToMenuIndices (266 instructions). Maps each rule byte (r3[0..0xB]) to a menu index stored as s32 at out[0..0xC]; a value without a mapping takes the byte of the default table from PSO3_RuleMenu_GetDefaultTableForPlayer. */
void port_TCCRuleSelectMenu_RulesToMenuIndices(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = rules;
    ctx->gpr[31] = out;
    /* the default table (also the return value) supplies the byte for any rule value without a mapping */
    const u32 default_table = guest_call(ctx, PSO3_RuleMenu_GetDefaultTableForPlayer, rules, out);
    s32 rule_value, menu_index;

    /* rule[0] -> out[0]: 0,3,6,12,24 -> 0..4 */
    rule_value = (s8)g_u8(ctx, rules + 0);
    if ((u32)rule_value > 0x18u) menu_index = a94_g1_def(ctx, default_table, 0);
    else switch (rule_value) {
        case 0: menu_index = 0; break;
        case 3: menu_index = 1; break;
        case 6: menu_index = 2; break;
        case 12: menu_index = 3; break;
        case 24: menu_index = 4; break;
        default: menu_index = a94_g1_def(ctx, default_table, 0); break;
    }
    g_w32(ctx, out + 0, (u32)menu_index);

    /* rule[1] -> out[4]: 0,15,20,30,60 -> 0..4 */
    rule_value = (s8)g_u8(ctx, rules + 1);
    switch (rule_value) {
        case 0: menu_index = 0; break;
        case 15: menu_index = 1; break;
        case 20: menu_index = 2; break;
        case 30: menu_index = 3; break;
        case 60: menu_index = 4; break;
        default: menu_index = a94_g1_def(ctx, default_table, 1); break;
    }
    g_w32(ctx, out + 4, (u32)menu_index);

    /* rule[2] -> out[8]: 0..3 as is */
    rule_value = (s8)g_u8(ctx, rules + 2);
    menu_index = (rule_value >= 0 && rule_value < 4) ? rule_value : a94_g1_def(ctx, default_table, 2);
    g_w32(ctx, out + 8, (u32)menu_index);

    /* rule[9] -> out[0xC]: 0/1 */
    rule_value = (s8)g_u8(ctx, rules + 9);
    menu_index = (rule_value == 0 || rule_value == 1) ? rule_value : a94_g1_def(ctx, default_table, 9);
    g_w32(ctx, out + RULEIDX_NO_TYPE5, (u32)menu_index);

    /* rule[3] -> out[0x10]: 0..9 -> 0,0,1..8 */
    rule_value = (s8)g_u8(ctx, rules + 3);
    if ((u32)rule_value > 9u) menu_index = a94_g1_def(ctx, default_table, 3);
    else menu_index = rule_value == 0 ? 0 : rule_value - 1;
    g_w32(ctx, out + RULEIDX_DICE_MIN, (u32)menu_index);

    /* rule[4] -> out[0x14]: 0..9 -> 5,0,1..8 */
    rule_value = (s8)g_u8(ctx, rules + 4);
    if ((u32)rule_value > 9u) menu_index = a94_g1_def(ctx, default_table, 4);
    else menu_index = rule_value == 0 ? 5 : rule_value - 1;
    g_w32(ctx, out + RULEIDX_DICE_MAX, (u32)menu_index);

    /* rule[0xC] -> out[0x18]: 0/1 */
    rule_value = (s8)g_u8(ctx, rules + RULES_NO_DICE_BOOST);
    menu_index = (rule_value == 0 || rule_value == 1) ? rule_value : a94_g1_def(ctx, default_table, 0xC);
    g_w32(ctx, out + RULEIDX_NO_DICE_BOOST, (u32)menu_index);

    /* rule[5] -> out[0x1C]: 0/1 */
    rule_value = (s8)g_u8(ctx, rules + 5);
    menu_index = (rule_value == 0 || rule_value == 1) ? rule_value : a94_g1_def(ctx, default_table, 5);
    g_w32(ctx, out + RULEIDX_NO_DECK_SHUFFLE, (u32)menu_index);

    /* rule[6] -> out[0x20]: 0/1 */
    rule_value = (s8)g_u8(ctx, rules + 6);
    menu_index = (rule_value == 0 || rule_value == 1) ? rule_value : a94_g1_def(ctx, default_table, 6);
    g_w32(ctx, out + RULEIDX_NO_DECK_LOOP, (u32)menu_index);

    /* rule[7] -> out[0x24]: 0,10,15,20,25,30,35 -> 1,0,1,2,3,4,5 */
    rule_value = (s8)g_u8(ctx, rules + 7);
    if ((u32)rule_value > 0x23u) menu_index = a94_g1_def(ctx, default_table, 7);
    else switch (rule_value) {
        case 0: menu_index = 1; break;
        case 10: menu_index = 0; break;
        case 15: menu_index = 1; break;
        case 20: menu_index = 2; break;
        case 25: menu_index = 3; break;
        case 30: menu_index = 4; break;
        case 35: menu_index = 5; break;
        default: menu_index = a94_g1_def(ctx, default_table, 7); break;
    }
    g_w32(ctx, out + RULEIDX_CHAR_HP, (u32)menu_index);

    /* rule[8] -> out[0x28]: 0..2 as is */
    rule_value = (s8)g_u8(ctx, rules + 8);
    menu_index = (rule_value >= 0 && rule_value < 3) ? rule_value : a94_g1_def(ctx, default_table, 8);
    g_w32(ctx, out + RULEIDX_HP_TYPE, (u32)menu_index);

    /* rule[0xA] -> out[0x2C]: 0/1 */
    rule_value = (s8)g_u8(ctx, rules + RULES_SPEECH_OFF);
    menu_index = (rule_value == 0 || rule_value == 1) ? rule_value : a94_g1_def(ctx, default_table, 0xA);
    g_w32(ctx, out + RULEIDX_SPEECH_OFF, (u32)menu_index);

    /* rule[0xB] -> out[0x30]: 0..2 as is */
    rule_value = (s8)g_u8(ctx, rules + RULES_DICE_EXCHANGE);
    menu_index = (rule_value >= 0 && rule_value < 3) ? rule_value : a94_g1_def(ctx, default_table, 0xB);
    g_w32(ctx, out + RULEIDX_DICE_EXCHANGE, (u32)menu_index);

    ctx->gpr[3] = default_table;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029D008 PSO3_TCCRuleSelectMenu_CloseWindows (34 instructions). Closes the windows at +0x60/+0x64/+0x68 and deletes the UI object at +0x6C, clearing each field. */
void port_TCCRuleSelectMenu_CloseWindows(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* the three windows */
    for (u32 off = RULESEL_WINDOW_FIRST; off <= RULESEL_WINDOW_LAST; off += 4) {
        const u32 w = g_u32(ctx, self + off);
        ctx->gpr[3] = w;
        if (w != 0) {
            guest_call(ctx, PSO3_Window_Close, w);
            g_w32(ctx, self + off, 0);
        }
    }
    /* then the UI object */
    const u32 obj = g_u32(ctx, self + RULESEL_UI_OBJECT);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_DeleteWrap, obj);
        g_w32(ctx, self + RULESEL_UI_OBJECT, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029E42C PSO3_TCCBattlePrepMenu_NewMode1 (16 instructions). Allocates and constructs a battle prep menu (mode 1); returns it, or 0 when the allocation fails. */
void port_TCCBattlePrepMenu_NewMode1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, BATTLEPREP_OBJECT_SIZE);
    /* construct in the allocation (mode argument 1); a failed allocation returns 0 */
    u32 result = obj;
    if (obj != 0) result = guest_call(ctx, PSO3_TCCBattlePrepMenu_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), 1);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/* TCCBattlePrepMenu fields (named in readability round 3). */
enum {
    BPM_WHEEL = 0x68,   /* -> player-select wheel object (0 = none) */
    BPM_REGISTER_COUNTDOWN = 0x80,   /* s32 frames until RuleMenu_RegisterPlayers reruns (reset 0x1E) */
    BPM_TALK = 0x7C,   /* -> NpcTalk object created in StateInit */
    BPM_FLAGS = 0x170,   /* u32 flags (bit0 = launch chosen) */
    BPM_WAIT_START_COUNT = 0x84,   /* s32 times the wait-start state went on to state 10 (max 3) */
};

/** 8029E5F0 PSO3_TCCBattlePrepMenu_Ctor (45 instructions). Base ctor, vtable, field init; announces ready flag in a card battle. Returns self. */
void port_TCCBattlePrepMenu_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base constructor, then this class's vtable and embedded state */
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self);
    g_w32(ctx, self + MENUSEQ_VTABLE, VTABLE_TCCBattlePrepMenu);
    guest_call(ctx, PSO3_V2Crypt_InitZero, self + BATTLEPREP_CRYPT_OFFSET);
    g_w32(ctx, self, g_u32(ctx, G_TCCBATTLEPREPMENU_CLASS_PTR));
    /* initial field values */
    g_w32(ctx, self + MENUSEQ_MODE, 1);
    g_w32(ctx, self + 0x38, 0);
    g_w32(ctx, self + BPREP_MAIN_MENU, 0);
    g_w32(ctx, self + BPREP_NOTICE_WINDOW, 0);
    g_w32(ctx, self + BPM_WHEEL, 0);
    g_w32(ctx, self + BPREP_REFRESH_OBJ, 0);
    g_w32(ctx, self + BATTLEPREP_SCREEN, 0);
    g_w32(ctx, G_PANEL, 0);
    g_w32(ctx, self + BPM_REGISTER_COUNTDOWN, 0x1E);
    g_w32(ctx, self + BPM_TALK, 0);
    g_w32(ctx, self + 0x74, 0);
    g_w32(ctx, self + BPM_FLAGS, 0);
    g_w32(ctx, G_PREP_GLOBAL_FLAGS, 0);
    g_w32(ctx, self + BPM_WAIT_START_COUNT, 0);
    guest_call(ctx, PSO3_TCCMenuSeqBase_SetGlobalMenuFlags, 2, 0, 1);
    /* in a card battle tell the other side this player is ready */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        const u32 net = g_u32(ctx, G_NET_OBJECT);
        ctx->gpr[3] = net;
        if (net != 0) guest_call(ctx, PSO3_Net_SendReadyFlagOn, net);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029E744 PSO3_TCCMenuSeqBase_CreateWithWheel (18 instructions). Allocates 0xAD8 bytes and, when the allocation succeeded, constructs a TCCMenuSeqBase (with wheel) in it; returns the object or null. */
void port_TCCMenuSeqBase_CreateWithWheel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* allocate, then construct only when the allocation succeeded */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, MENUSEQ_WHEEL_OBJECT_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_TCCMenuSeqBase_ConstructWithWheel, obj, self);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AA2BC PSO3_PlayerSelectWindow_Build (76 instructions). Creates/resets the player-select window and adds four named entries. */
void port_PlayerSelectWindow_Build(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* skipped when the story-mode word is 2; otherwise create the window or clear the existing one */
    if ((s32)g_u32(ctx, G_STORY_MODE_WORD_EZ) != 2) {
        u32 win = g_u32(ctx, PLAYERSEL_WINDOW);
        if (win == 0) {
            win = guest_call(ctx, PSO3_Heap_AllocThunk22, PLAYERSEL_WINDOW_ARG_A, PLAYERSEL_WINDOW_ARG_B);
            g_w32(ctx, PLAYERSEL_WINDOW, win);
            const u32 title = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x28, 0x13);
            guest_call(ctx, PSO3_TWindow_CreateHelper84, g_u32(ctx, PLAYERSEL_WINDOW), title);
            guest_call(ctx, PSO3_Object_Set74Bit40B, g_u32(ctx, PLAYERSEL_WINDOW));
            guest_call(ctx, PSO3_Object_Set74Bit80B, g_u32(ctx, PLAYERSEL_WINDOW));
        } else {
            guest_call(ctx, PSO3_TWindow_ResetEntries, win);
        }
        /* one entry per player: "<n>P:<name>" */
        if (g_u32(ctx, PLAYERSEL_WINDOW) != 0) {
            u32 i = 0;
            ctx->gpr[30] = 0;
            do {
                u32 name = 0;
                ctx->gpr[31] = 0;
                /* card battle: only players with the rule flag set have a name; otherwise every player has one */
                if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
                    if (guest_call(ctx, PSO3_RuleFlags_Test, i, 1) != 0)
                        name = guest_call(ctx, PSO3_NameString_Get, 0, i);
                } else {
                    name = guest_call(ctx, PSO3_NameString_Get, 1, i);
                }
                ctx->gpr[31] = name;
                if (name != 0) {
                    guest_call(ctx, SDK_memset, sp + STK_TEXT_BUF, 0, PLAYERSEL_TEXT_SIZE);
                    ctx->cr &= ~0x02000000u;                                     /* crclr 6 */
                    guest_call(ctx, SDK_snprintf, sp + STK_TEXT_BUF, PLAYERSEL_TEXT_SIZE - 1, PLAYERSEL_ENTRY_FORMAT, i + 1, name);
                    guest_call(ctx, PSO3_Window_Create16d8b0_Default, g_u32(ctx, PLAYERSEL_WINDOW), sp + STK_TEXT_BUF, i);
                }
                i++;
                ctx->gpr[30] = i;
            } while ((s32)i < PLAYERSEL_COUNT);
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802B5478 PSO3_TWindowMessageScrollBar_Ctor (39 instructions). Constructs the message window scroll bar and allocates its 12-byte scroll object; returns self. */
void port_TWindowMessageScrollBar_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TWindowMessage_Ctor, self, arg4, arg6, arg5);
    /* constants: f32 8.0 (margin) and f32 0.0; then vtable and class tag */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3824) /* f32 8.0 */);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3838) /* f32 0.0 */);
    g_w32(ctx, self + SCROLLBAR_VTABLE, VTABLE_TWindowMessageScrollBar);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWMESSAGESCROLLBAR_CLASS_PTR));
    /* scroll object parameters: {window height - 8.0, 0.0} */
    set_fpr(ctx, 2, g_f32(ctx, self + SCROLLBAR_HEIGHT));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
    write_f32(ctx, sp + STK_SCROLL_SIZE + 4, ctx->fpr[0]);
    write_f32(ctx, sp + STK_SCROLL_SIZE, ctx->fpr[1]);
    const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, SCROLLBAR_OBJECT_SIZE);
    u32 obj = mem;
    if (mem != 0) obj = guest_call(ctx, PSO3_Object_InitAndClear8, mem, sp + STK_SCROLL_SIZE);
    g_w32(ctx, self + SCROLLBAR_OBJECT, obj);
    ctx->gpr[3] = self;
    /* set option flag 0x80 and start scrolled to f32 0.0 */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3838));
    g_w32(ctx, self + SCROLLBAR_OPTIONS, g_u32(ctx, self + SCROLLBAR_OPTIONS) | 0x80);
    write_f32(ctx, self + SCROLLBAR_OFFSET, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* ScrollList fields (named in readability round 3). */
enum {
    ANIMATING = 0xA0,   /* u32 set to 1 whenever the cursor is set (animating flag) */
};

/** 802B70AC PSO3_ScrollList_ResetCursorAndLayout (79 instructions). Resets the scroll list state, clears four layout elements, frees three child UI objects, resets the cursor and repositions the item card from rows * columns. */
void port_ScrollList_ResetCursorAndLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* reset the animation / cursor state */
    g_w32(ctx, self + SCROLLLIST_CURRENT, guest_call(ctx, PSO3_Object_Get2c, g_u32(ctx, self + SCROLLLIST_SOURCE_OBJ)));
    g_w32(ctx, self + 0x9C, 0xFFFFFFFFu);
    g_w32(ctx, self + ANIMATING, 1);
    g_w32(ctx, self + 0xA4, 0);
    g_w32(ctx, self + 0xA8, 0);
    g_w32(ctx, self + 0xB0, 0);
    g_w32(ctx, self + SCROLLLIST_ELEM_BC, 0xFFFFFFFFu);
    g_w32(ctx, self + 0xC0, 0xFFFFFFFFu);
    /* clear four layout element slots */
    if (g_u32(ctx, self + SCROLLLIST_ELEM)) {
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x23);
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x25);
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x4F);
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x4D);
    }
    /* free the three child UI objects */
    if (g_u32(ctx, self + SCROLLLIST_CHILD_A)) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + SCROLLLIST_CHILD_A)); g_w32(ctx, self + SCROLLLIST_CHILD_A, 0); }
    if (g_u32(ctx, self + SCROLLLIST_CHILD_B)) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + SCROLLLIST_CHILD_B)); g_w32(ctx, self + SCROLLLIST_CHILD_B, 0); }
    if (g_u32(ctx, self + SCROLLLIST_CHILD_C)) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + SCROLLLIST_CHILD_C)); g_w32(ctx, self + SCROLLLIST_CHILD_C, 0); }
    guest_call(ctx, PSO3_ScrollList_SetCursor, self, 0xFFFFFFFFu);
    /* park the item card at the position given by rows * columns (as a float) */
    const u32 card = g_u32(ctx, self + SCROLLLIST_CARD);
    if (card) {
        const u32 cells = g_u32(ctx, self + SCROLLLIST_CURSOR_ROW) * g_u32(ctx, self + SCROLLLIST_ROW_HEIGHT);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0xC, cells ^ 0x80000000u);
        set_fpr(ctx, 2, read_f64(ctx, G_BIAS_80420BC0 /* lis -0x7fbe; lfd 0xbc0 */));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3818) /* f32 0.0 */);
        set_fpr(ctx, 0, read_f64(ctx, sp + 8));
        set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[2]));
        guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, card + UIOBJ_LAYOUT_ELEM);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802B8A54 PSO3_LayoutElem_UpdateAeAndText (80 instructions). Rebuilds the AE layer and its text when the current card entry changed or the old layer is flagged. */
void port_LayoutElem_UpdateAeAndText(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[27] = self;
    /* decide whether a new layer is needed: the source cursor changed (variant 1), or the old layer finished (variant 2) */
    const u32 prev = g_u32(ctx, self + SCROLLLIST_ELEM_BC);
    u32 cur = guest_call(ctx, PSO3_Object_Get2c, g_u32(ctx, self + SCROLLLIST_SOURCE));
    u32 rebuild = 0, kind = 0, textId = 0, mode = 0;   /* r31, r30, r29, r28 */
    if (cur != prev) {
        g_w32(ctx, self + SCROLLLIST_ELEM_BC, cur);
        g_w32(ctx, self + SCROLLLIST_LAYER_DONE, 0);
        rebuild = 1; kind = 0xD8; textId = 0x161; mode = 0x10;
    } else if (g_s32(ctx, self + SCROLLLIST_LAYER_DONE) == 0) {
        const u32 layer = g_u32(ctx, self + SCROLLLIST_LAYER);
        ctx->gpr[3] = layer;
        if (layer != 0) {
            if ((s32)guest_call(ctx, PSO3_CardObjFlags_Test80, layer + UIOBJ_LAYOUT_ELEM) != 0) {
                g_w32(ctx, self + SCROLLLIST_LAYER_DONE, 1);
                rebuild = 1; kind = 0xDA; textId = 0x152; mode = 1;
            }
        }
    }
    ctx->gpr[28] = mode; ctx->gpr[29] = textId; ctx->gpr[30] = kind; ctx->gpr[31] = rebuild;
    /* replace the layer: delete the old one, create the new one and plug it into the layout element */
    if (rebuild != 0) {
        const u32 old = g_u32(ctx, self + SCROLLLIST_LAYER);
        if (old != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old);
            g_w32(ctx, self + SCROLLLIST_LAYER, 0);
        }
        u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + SCROLLLIST_PACKAGE), kind, mode);
        g_w32(ctx, self + SCROLLLIST_LAYER, layer);
        guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + SCROLLLIST_LAYER) + UIOBJ_LAYOUT_ELEM);
        u32 link = g_u32(ctx, self + SCROLLLIST_LAYER);
        if (link != 0) link += UIOBJ_LAYOUT_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x39, link, 0);
        /* position the text from the AE layer element of the current entry */
        u32 entry = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk9, g_u32(ctx, self + SCROLLLIST_SOURCE), 0xFFFFFFFFu);
        u32 idx = guest_call(ctx, PSO3_Menu_MapIndex19, entry);
        guest_call(ctx, PSO3_AeLayer_GetElement10_8024FC64, g_u32(ctx, self + SCROLLLIST_AE_LAYER), idx, sp + 0xC, sp + 8);
        guest_call(ctx, PSO3_LayoutElem_SetText_8024F038, g_u32(ctx, self + SCROLLLIST_LAYER) + UIOBJ_LAYOUT_ELEM, textId, sp + 0xC, g_u32(ctx, sp + 8));
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802B8D0C PSO3_TFileBrowserList_UpdateLayout (214 instructions). Tracks the list cursor, runs the scroll animation (+0x84..+0x94), positions the card object and shows the up/down arrows. */
void port_TFileBrowserList_UpdateLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    u32 r28 = 0, r31 = 0;
    ctx->gpr[30] = self;
    /* the cursor of the source list changed since the last update: accept the move (and animate it) or reset the cursor */
    u32 r27 = g_u32(ctx, self + SCROLLLIST_LAST_CURSOR);
    u32 r29 = guest_call(ctx, PSO3_Object_Get2c, g_u32(ctx, self + SCROLLLIST_SOURCE));
    ctx->gpr[27] = r27; ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[31] = r31;
    if (r27 != r29) {
        int accept = 0;
        if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide) == 0) {
            if (guest_call(ctx, PSO3_Gx_Flush2, r27 - r29) == 1) accept = 1;
        }
        if (!accept) {
            guest_call(ctx, PSO3_ScrollList_SetCursor, self, 0xFFFFFFFFu);
        } else {
            g_w32(ctx, self + SCROLLLIST_LAST_CURSOR, r29);
            r28 = 1;
            if ((s32)r29 > (s32)r27) r31 = 1;
            ctx->gpr[28] = r28; ctx->gpr[31] = r31;
        }
    }
    /* arrow state: up arrow when the top entry is positive, down arrow when entries remain below the visible rows */
    r27 = g_u32(ctx, self + SCROLLLIST_TOP) + SCROLLLIST_VISIBLE_AHEAD;
    ctx->gpr[27] = r27;
    u32 cnt1 = guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, g_u32(ctx, self + SCROLLLIST_SOURCE)) - 1;
    u32 r4f = a94_g3_pos(g_u32(ctx, self + SCROLLLIST_TOP));
    u32 r5f = a94_g3_le(cnt1, r27);
    /* a move was accepted: start a two-frame scroll animation (forward when the cursor went down) */
    if (r28 != 0) {
        g_w32(ctx, self + SCROLLLIST_ANIM_ACTIVE, 1);
        g_w32(ctx, self + SCROLLLIST_ANIM_STEPS, 2);
        g_w32(ctx, self + SCROLLLIST_ANIM_OFFSET, 0);
        g_w32(ctx, self + SCROLLLIST_ANIM_FORWARD, r31);
        const u32 r6 = g_u32(ctx, self + SCROLLLIST_ANIM_FORWARD);
        u32 flag = 0;
        if (r6 != 0 && r5f != 0 && (s32)g_u32(ctx, self + SCROLLLIST_CURSOR_ROW) >= 2) flag = 1;
        else if (r6 == 0 && r4f != 0 && (s32)g_u32(ctx, self + SCROLLLIST_CURSOR_ROW) <= 2) flag = 1;
        g_w32(ctx, self + SCROLLLIST_ANIM_MOVES_TOP, flag & 0xFF);
    }
    /* run the animation: when the steps are used up the top entry (or the cursor row) moves by one; otherwise compute the offset */
    if (g_u32(ctx, self + SCROLLLIST_ANIM_ACTIVE) != 0) {
        const u32 step = g_u32(ctx, self + SCROLLLIST_ANIM_STEPS) - 1;
        g_w32(ctx, self + SCROLLLIST_ANIM_STEPS, step);
        if ((s32)step < 0) {
            u32 dir = 0xFFFFFFFFu;
            g_w32(ctx, self + SCROLLLIST_ANIM_ACTIVE, 0);
            if (g_u32(ctx, self + SCROLLLIST_ANIM_FORWARD) != 0) dir = 1;
            if (g_u32(ctx, self + SCROLLLIST_ANIM_MOVES_TOP) != 0) g_w32(ctx, self + SCROLLLIST_TOP, g_u32(ctx, self + SCROLLLIST_TOP) + dir);
            else g_w32(ctx, self + SCROLLLIST_CURSOR_ROW, g_u32(ctx, self + SCROLLLIST_CURSOR_ROW) + dir);
        } else {
            const u32 phase = 2 - g_u32(ctx, self + SCROLLLIST_ANIM_STEPS);
            const u32 rowh = g_u32(ctx, self + SCROLLLIST_ROW_HEIGHT);
            const double bias = read_f64(ctx, G_BIAS_80420BC0 /* lis -0x7fbe; lfd 0xbc0 */);
            set_fpr(ctx, 3, bias);
            g_w32(ctx, sp + 0x20, 0x43300000u);
            g_w32(ctx, sp + 0x24, phase ^ 0x80000000u);
            set_fpr(ctx, 0, read_f64(ctx, sp + 0x20));
            g_w32(ctx, sp + 0x1C, rowh ^ 0x80000000u);
            set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[3]));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x37E0) /* f32 0.5: animation scale */);
            g_w32(ctx, sp + 0x18, 0x43300000u);
            set_fpr(ctx, 2, read_f64(ctx, sp + 0x18));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[3]));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
            u64 bits = 0;
            if (!ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) port_branch("TFileBrowserList_UpdateLayout: float conversion refused");
            g_w32(ctx, sp + 0x28, (u32)(bits >> 32));
            g_w32(ctx, sp + 0x2C, (u32)bits);
            g_w32(ctx, self + SCROLLLIST_ANIM_OFFSET, (u32)bits);
        }
    }
    {
        const u32 r6 = g_u32(ctx, self + SCROLLLIST_CURSOR_ROW), r5 = g_u32(ctx, self + SCROLLLIST_ROW_HEIGHT);
        const u32 prod = r6 * r5;
        g_w32(ctx, sp + 0x28, 0x43300000u);
        set_fpr(ctx, 1, read_f64(ctx, G_BIAS_80420BC0 /* lis -0x7fbe; lfd 0xbc0 */));
        g_w32(ctx, sp + 0x2C, prod ^ 0x80000000u);
        set_fpr(ctx, 0, read_f64(ctx, sp + 0x28));
        set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[1]));
        if (g_u32(ctx, self + SCROLLLIST_ANIM_ACTIVE) != 0 && g_u32(ctx, self + SCROLLLIST_ANIM_MOVES_TOP) == 0) {
            u32 sign = 0xFFFFFFFFu;
            const u32 off = g_u32(ctx, self + SCROLLLIST_ANIM_OFFSET);
            if (g_u32(ctx, self + SCROLLLIST_ANIM_FORWARD) != 0) sign = 1;
            const u32 scaled = off * sign;
            g_w32(ctx, sp + 0x28, 0x43300000u);
            set_fpr(ctx, 1, read_f64(ctx, G_BIAS_80420BC0 /* lis -0x7fbe; lfd 0xbc0 */));
            g_w32(ctx, sp + 0x2C, scaled ^ 0x80000000u);
            set_fpr(ctx, 0, read_f64(ctx, sp + 0x28));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
            set_fpr(ctx, 2, (float)(ctx->fpr[2] + ctx->fpr[0]));
        }
    }
    /* position the item card (x = f32 0.0 plus the animation offset computed above) */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3818) /* f32 0.0 */);
    guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, g_u32(ctx, self + SCROLLLIST_CARD) + UIOBJ_LAYOUT_ELEM);
    if (guest_call(ctx, PSO3_Object_Get34B, g_u32(ctx, self + SCROLLLIST_SOURCE)) != 0) {
        /* copy the 16-byte particle parameter block to the stack and apply it to the card */
        const u32 src = FILEBROWSER_PARTICLE_PARAMS; /* lis -0x7fbe; addi 0xaa0 */
        const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 0xC);
        g_w32(ctx, sp + 8, w0);
        g_w32(ctx, sp + 0xC, w1);
        g_w32(ctx, sp + 0x10, w2);
        g_w32(ctx, sp + 0x14, w3);
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + SCROLLLIST_CARD) + UIOBJ_LAYOUT_ELEM, sp + 8, w1, w0, src);
    }
    r27 = g_u32(ctx, self + SCROLLLIST_TOP) + SCROLLLIST_VISIBLE_AHEAD;
    cnt1 = guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, g_u32(ctx, self + SCROLLLIST_SOURCE)) - 1;
    r29 = a94_g3_pos(g_u32(ctx, self + SCROLLLIST_TOP));
    r31 = a94_g3_le(cnt1, r27);
    ctx->gpr[27] = r27; ctx->gpr[29] = r29; ctx->gpr[31] = r31;
    /* clear both arrow elements, then show the ones that apply (text ids 0x3C / 0x3D) */
    guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x33);
    guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x31);
    if (r29 != 0) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x33, 0x3C);
    if (r31 != 0) guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + SCROLLLIST_ELEM) + UIOBJ_LAYOUT_ELEM, 0x31, 0x3D);
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 802C514C PSO3_Mem_CopyStruct_Thunk3 (18 instructions). Copies the struct at r3 into the rule table at 0x804F2FD4, then sets or clears the global 4080 bit 0 by whether it equals the default table. */
void port_Mem_CopyStruct_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* copy the rules into the current rule table, then flag whether they still equal the default table */
    const u32 table = RULETABLE_BASE /* lis -0x7fb1; addi 0x2eb0 */ + RULETABLE_OFFSET;   /* 0x804F2FD4 */
    guest_call(ctx, PSO3_Mem_CopyStruct_Thunk, table, self);
    if ((s32)guest_call(ctx, PSO3_RuleMenu_CompareDefaultTable) != 0) guest_call(ctx, PSO3_Global_Set4080Bit0);
    else guest_call(ctx, PSO3_Global_Clear4080Bit0);
    port_frame_leave(ctx, 0x10);
}

/** 802C7C8C PSO3_TCCTitleSelPlayerSide_Ctor (111 instructions). Base ctor, field/table init, six label slots, AePackage creation. Returns self. */
void port_TCCTitleSelPlayerSide_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, arg4, 6);
    g_w32(ctx, self + MENUSEQ_VTABLE, VTABLE_TCCTitleSelPlayerSide);
    g_w32(ctx, self, g_u32(ctx, G_TCCTITLESELPLAYERSIDE_CLASS_PTR));
    /* clear the package and item slots */
    g_w32(ctx, self + MENUSEQ_PACKAGE, 0);
    for (u32 i = 0; i < 3; i++) g_w32(ctx, self + TITLESEL_ITEMS + i * 4, 0);
    g_w32(ctx, self + TCSEL_FADE, 0);
    g_w32(ctx, self + TITLESEL_SELECTED, 0);
    g_w32(ctx, self + TITLESEL_OTHER_SIDE, 1);
    /* per side: the selected side is fully opaque (0xFF) */
    for (u32 i = 0; i < 2; i++) {
        g_w32(ctx, self + 0x70 + i * 4, 0);
        if ((s32)i == (s32)g_u32(ctx, self + TITLESEL_SELECTED)) {
            g_w32(ctx, self + TITLESEL_ALPHA + i * 4, 0xFF);
            g_w32(ctx, self + TCSEL_VALUE_A + i * 4, 0x41);
        } else {
            g_w32(ctx, self + TITLESEL_ALPHA + i * 4, 0);
            g_w32(ctx, self + TCSEL_VALUE_A + i * 4, 0);
        }
    }
    g_w32(ctx, self + 0x78, 0);
    /* six labels: copy the template vector, then store the label text (string ids 0x29 / 0x26, or the r13-0x69C4 text for the last one) */
    const u32 vecs = TITLESEL_LABEL_VECS;
    const u32 strs = TITLESEL_LABEL_STRS;
    ctx->gpr[28] = vecs;
    for (u32 i = 0; (s32)i < TITLESEL_LABEL_COUNT; i++) {
        ctx->gpr[27] = i; ctx->gpr[29] = i * 0x10; ctx->gpr[30] = i * 4;
        guest_call(ctx, PSO3_Vec3_Copy_ThunkN, self + TITLESEL_LABELS + i * TITLESEL_LABEL_SIZE, vecs + i * 0x10);
        if (i == 1) {
            const u32 s = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, g_u32(ctx, strs + i * 4));
            g_w32(ctx, self + TITLESEL_LABELS + i * TITLESEL_LABEL_SIZE, s);
        } else if (i != 5) {
            const u32 s = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, g_u32(ctx, strs + i * 4));
            g_w32(ctx, self + TITLESEL_LABELS + i * TITLESEL_LABEL_SIZE, s);
        } else {
            g_w32(ctx, self + TITLESEL_LABELS + i * TITLESEL_LABEL_SIZE, g_u32(ctx, SMALL_DATA(-0x69C4)));
        }
    }
    g_w32(ctx, self + TCSEL_BOX_A + TCSEL_BOX_VALUE, g_u32(ctx, self + TCSEL_VALUE_A));
    g_w32(ctx, self + TCSEL_BOX_B + TCSEL_BOX_VALUE, g_u32(ctx, self + TCSEL_VALUE_B));
    /* create the AE package; the menu then enters state 1 */
    u32 pkg = guest_call(ctx, PSO3_Heap_Alloc_80134514, AEPKG_OBJECT_SIZE);
    if (pkg != 0) {
        const u32 r5 = g_u32(ctx, GUEST_R2 - 0x35D0);
        pkg = guest_call(ctx, PSO3_AePackage_Ctor, pkg, self, r5, 0);
    }
    g_w32(ctx, self + MENUSEQ_PACKAGE, pkg);
    guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 1);
    ctx->gpr[3] = self;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802CA6E4 PSO3_TAmemCacheRead_BuildPreloadList (258 instructions). Collects the type-3 card ids of all players' decks (dedup), orders them by ownership class, and appends the preload entries of the matching table rows to the list at self + 0x2064 (count at +0x2060), NUL-terminated. */
void port_TAmemCacheRead_BuildPreloadList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[15];
    for (unsigned i = 0; i < 15; i++) saved[i] = ctx->gpr[17 + i];
    const u32 sp = port_frame_enter(ctx, 0x2C0);
    const u32 buf = sp + STK_PRELOAD_IDS;      /* s16 card ids, -1 terminated */
    const u32 tmp = sp + STK_PRELOAD_TMP;       /* s16 copy of buf */
    const u32 flags = sp + STK_PRELOAD_FLAGS;        /* u8 class per entry */
    ctx->gpr[21] = self;
    s32 n = 0;
    /* collect distinct type-3 card ids from each client's list */
    for (s32 p = 0; p < 4; p++) {
        const u32 list = guest_call(ctx, PSO3_CardClient_GetField18C, (u32)(s32)(s16)p);
        if (list == 0) continue;
        const u32 obj0 = g_u32(ctx, G_PLAYER_TABLE /* lis -0x7fb3; addi 0x6c30 */ + (u32)p * 4);
        if ((s32)guest_call(ctx, PSO3_Object_Get20D, obj0) != 1) continue;
        for (s32 j = 0; j < DECKLIST_COUNT; j++) {
            const s32 card = g_s16(ctx, list + (u32)j * 2 + DECKLIST_CARDS);
            const u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)card);
            if (rec == 0 || g_u8(ctx, rec + CARDREC_TYPE) != 3) continue;
            int fresh = 1;
            for (s32 k = 0; k < n; k++)
                if (card == g_s16(ctx, buf + (u32)k * 2)) fresh = 0;
            if (fresh) {
                g_w16(ctx, buf + (u32)n * 2, (u32)card);
                n++;
            }
        }
    }
    g_w16(ctx, buf + (u32)n * 2, 0xFFFFu);
    const s32 ref = (s8)g_u8(ctx, G_GAME_TURN_SE_MODE /* lis -0x7fb3; addi 0x6f40 */ + 0x12);   /* r27 */
    /* classify each entry: 0 = not held, 1/2 = held by a player (2 when the ruler check matches) */
    for (s32 k = 0; k < n; k++) {
        u32 cls = 0;
        for (s32 pl = 0; pl < 4; pl++) {
            const u32 obj = g_u32(ctx, G_PLAYER_TABLE + (u32)pl * 4);
            if ((s32)guest_call(ctx, PSO3_Object_Get20D, obj) != 1) continue;
            const u32 blk = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)pl);
            if (blk == 0) continue;
            int hit = 0;
            for (s32 q = 1; q < 7; q++) {
                const u32 cref = (u32)g_s16(ctx, blk + (u32)q * 2 + PLAYERBLOCK_DECK);
                const s32 deck = (s16)guest_call(ctx, PSO3_CardRef_ToDeckCardId, cref);
                if (deck == g_s16(ctx, buf + (u32)k * 2)) {
                    const s32 r = (s32)guest_call(ctx, PSO3_TCardRuler_Get24, obj);
                    cls = (r == ref) + 1;
                    hit = 1;
                    break;
                }
            }
            if (hit) break;
        }
        g_w8(ctx, flags + (u32)k, cls);
        g_w16(ctx, tmp + (u32)k * 2, (u32)g_s16(ctx, buf + (u32)k * 2));
    }
    /* regroup: class 2 first, then class 1, then class 0 */
    s32 m = 0;
    for (s32 k = 0; k < n; k++)
        if (g_u8(ctx, flags + (u32)k) == 2) { g_w16(ctx, buf + (u32)m * 2, (u32)g_s16(ctx, tmp + (u32)k * 2)); m++; }
    for (s32 k = 0; k < n; k++)
        if (g_u8(ctx, flags + (u32)k) == 1) { g_w16(ctx, buf + (u32)m * 2, (u32)g_s16(ctx, tmp + (u32)k * 2)); m++; }
    for (s32 k = 0; k < n; k++)
        if (g_s8(ctx, flags + (u32)k) == 0) { g_w16(ctx, buf + (u32)m * 2, (u32)g_s16(ctx, tmp + (u32)k * 2)); m++; }
    g_w16(ctx, buf + (u32)m * 2, 0xFFFFu);
    /* append the two preload entries of each matching row of table 0x80484418 */
    for (u32 off = 0; ; off += 2) {
        const s32 id = g_s16(ctx, buf + off);
        if (id == -1) break;
        const u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)id);
        if (rec == 0 || g_u8(ctx, rec + CARDREC_TYPE) != 3) continue;
        u32 row = PRELOAD_ROWS_A /* lis -0x7fb8; addi 0x4418 */;
        while ((s16)g_s16(ctx, row) > 0) {
            if (g_s16(ctx, row) == id) {
                for (s32 e = 0; e < 2 && g_s32(ctx, self + PRELOAD_COUNT) < 0x7C; e++) {
                    const u32 entry = g_u32(ctx, row + (u32)e * 4 + 4);
                    if (entry != 0) {
                        const u32 cnt = g_u32(ctx, self + PRELOAD_COUNT);
                        g_w32(ctx, self + PRELOAD_COUNT, cnt + 1);
                        g_w32(ctx, self + cnt * 4 + PRELOAD_LIST, entry);
                    }
                }
                break;
            }
            row += PRELOAD_ROW_SIZE;
        }
    }
    /* then every row of table 0x80484400 (id >= 0), whoever owns the card */
    for (u32 row = PRELOAD_ROWS_B /* lis -0x7fb8; addi 0x4400 */; g_s16(ctx, row) >= 0; row += PRELOAD_ROW_SIZE) {
        for (s32 e = 0; e < 2 && g_s32(ctx, self + PRELOAD_COUNT) < 0x7E; e++) {
            const u32 entry = g_u32(ctx, row + (u32)e * 4 + 4);
            if (entry != 0) {
                const u32 cnt = g_u32(ctx, self + PRELOAD_COUNT);
                g_w32(ctx, self + PRELOAD_COUNT, cnt + 1);
                g_w32(ctx, self + cnt * 4 + PRELOAD_LIST, entry);
            }
        }
    }
    /* NUL-terminate the list */
    const u32 count = g_u32(ctx, self + PRELOAD_COUNT);
    ctx->gpr[3] = self + (count << 2);
    g_w32(ctx, ctx->gpr[3] + PRELOAD_LIST, 0);
    for (unsigned i = 0; i < 15; i++) ctx->gpr[17 + i] = saved[i];
    port_frame_leave(ctx, 0x2C0);
}

/** 802DC26C PSO3_TAdSinglePlyChrSelect_SetInfoText (35 instructions). Stores text r5 for slot r4 and, in modes 1/2, sets the boxed text on the layout element. */
void port_TAdSinglePlyChrSelect_SetInfoText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], text = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + (idx << 4);
    /* remember the text of the record; modes 1 and 2 also show it in the layout element */
    g_w32(ctx, self + (idx << 4) + CHRSEL_TEXT_SLOTS, text);
    const u32 mode = g_u32(ctx, self + MENUSEQ_MODE);
    if ((s32)mode == 1 || (s32)mode == 2) {
        u32 elem = g_u32(ctx, self + CHRSEL_ELEM);
        ctx->gpr[3] = elem;
        if (elem != 0) {
            const u32 isTwo = (mode != 1);                                       /* subfic/addic/subfe */
            elem += UIOBJ_LAYOUT_ELEM;
            const u32 table = CHRSEL_TEXT_IDS /* lis -0x7fbe; addi 0x3ad8 */ + (isTwo << 3);
            const u32 str = g_u32(ctx, table + (idx << 2));
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, str, self + (((idx + 2) << 4) + FILESEL_RECORDS));
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802DC5A4 PSO3_TCCAdAeSinglePlyFileSelect_ClearNames (88 instructions). Clears the three 16-byte name buffers and the matching layout texts. */
void port_TCCAdAeSinglePlyFileSelect_ClearNames(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* no slot selected; clear the three name buffers and give each the default name (r2-0x32CC) */
    g_w8(ctx, self + FILESEL_SELECTED, 0xFF);
    guest_call(ctx, SDK_memset, self + FILESEL_NAMES, 0, 3 * FILESEL_NAME_SIZE);
    guest_call(ctx, SDK_strncpy, self + FILESEL_NAMES, GUEST_R2 - 0x32CC, FILESEL_NAME_SIZE);
    guest_call(ctx, SDK_strncpy, self + FILESEL_NAMES + FILESEL_NAME_SIZE, GUEST_R2 - 0x32CC, FILESEL_NAME_SIZE);
    guest_call(ctx, SDK_strncpy, self + FILESEL_NAMES + 2 * FILESEL_NAME_SIZE, GUEST_R2 - 0x32CC, FILESEL_NAME_SIZE);
    /* modes 1 and 2: refresh the three name texts in the layout element and clear the marker */
    const u32 mode = g_u32(ctx, self + MENUSEQ_MODE);
    if ((s32)mode == 1 || (s32)mode == 2) {
        static const u32 ids1[3] = { 0xBA, 0xB9, 0xB8 }, ids2[3] = { 0x4E, 0x4F, 0x50 };
        const u32* ids = (s32)mode == 1 ? ids1 : ids2;
        for (u32 i = 0; i < 3; i++) {
            u32 elem = g_u32(ctx, self + FILESEL_ELEM);
            ctx->gpr[3] = elem;
            if (elem != 0) elem += UIOBJ_LAYOUT_ELEM;
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, ids[i], self + FILESEL_NAMES + i * FILESEL_NAME_SIZE);
        }
        const u32 elem = g_u32(ctx, self + FILESEL_ELEM);
        ctx->gpr[3] = elem;
        if (elem != 0) guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, elem + UIOBJ_LAYOUT_ELEM, (s32)mode == 1 ? 0xAC : 0x42);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_PREV_STATE = 0x38,   /* s32 previous menu state (-1 at start) */
};

/** 802DD018 PSO3_TCCAdAeSinglePlyFileSelect_Ctor (116 instructions). Constructs the single-player file select menu: clears fields, fetches slot/title strings and creates the AE package and two layers; returns self. */
void port_TCCAdAeSinglePlyFileSelect_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* base constructor, vtable and initial field values */
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, arg4, 0x10);
    g_w32(ctx, self + MENUSEQ_VTABLE, VTABLE_TCCAdAeSinglePlyFileSelect);
    g_w32(ctx, self, g_u32(ctx, G_TCCAD_AE_SINGLE_PLY_FILE_SELECT_VTABLE_PTR));
    g_w32(ctx, self + MENUSEQ_MODE, 1);
    g_w32(ctx, self + MENUSEQ_PREV_STATE, 0xFFFFFFFFu);
    g_w32(ctx, self + FSEL_LAYER_C7, 0);
    g_w32(ctx, self + FSEL_LAYER_C5, 0);
    g_w32(ctx, self + FILESEL_ELEM, 0);
    g_w32(ctx, self + FILESEL_LAYER_A, 0);
    g_w32(ctx, self + FILESEL_LAYER_B, 0);
    g_w32(ctx, self + FSEL_SELECTED, 0);
    g_w8(ctx, self + FILESEL_SELECTED, 0xFF);
    guest_call(ctx, SDK_memset, self + FILESEL_NAMES, 0, 3 * FILESEL_NAME_SIZE);
    g_w32(ctx, G_AE_SINGLE_FILE_SELECT_UPDATE_COUNT, 0);
    /* clear the four save slots, then give each its default name text */
    guest_call(ctx, SDK_memset, self + FILESEL_SLOTS, 0, 4 * FILESEL_SLOT_SIZE);
    ctx->gpr[29] = 0;
    u32 off = 0;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[30] = off;
        ctx->gpr[28] = i;
        g_w32(ctx, self + off + FILESEL_SLOTS + 0x40, 0);
        const u32 str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0xE, 0x1C);
        guest_call(ctx, SDK_strncpy, self + off + FILESEL_SLOTS, str, 0x13);
        off += FILESEL_SLOT_SIZE;
    }
    ctx->gpr[28] = 4;
    ctx->gpr[30] = off;
    /* four text records: dark colour, style 1/1/2/2, texts 0 and 1 from string table 0x26, the others empty */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + FILESEL_RECORDS + 4 + i * 0x10, FILESEL_COLOR_DARK /* lis -0xcd; addi 0x3333 */);
    g_w32(ctx, self + FILESEL_RECORDS + 8, 1);
    g_w32(ctx, self + FILESEL_RECORDS + 0x18, 1);
    g_w32(ctx, self + FILESEL_RECORDS + 0x28, 2);
    g_w32(ctx, self + FILESEL_RECORDS + 0x38, 2);
    g_w32(ctx, self + FILESEL_RECORDS, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 0));
    g_w32(ctx, self + FILESEL_RECORDS + 0x10, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 1));
    g_w32(ctx, self + FILESEL_RECORDS + 0x20, 0);
    g_w32(ctx, self + FILESEL_RECORDS + 0x30, 0);
    /* load the AE package (menu state 3 when it fails), then create the two layers */
    g_w32(ctx, self + MENUSEQ_PACKAGE, guest_call(ctx, PSO3_AePackage_CreateForLang, self, FILESEL_PACKAGE_NAME /* lis -0x7fbe; addi 0x3b40 */, 1, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)));
    if (g_u32(ctx, self + MENUSEQ_PACKAGE) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
    g_w32(ctx, self + FILESEL_LAYER_A, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MENUSEQ_PACKAGE), 0x1F, 1));
    ctx->gpr[3] = g_u32(ctx, self + FILESEL_LAYER_A);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_CardObjFlags_Set80, ctx->gpr[3] + UIOBJ_LAYOUT_ELEM);
    g_w32(ctx, self + FILESEL_LAYER_B, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MENUSEQ_PACKAGE), 0x24, 1));
    ctx->gpr[3] = g_u32(ctx, self + FILESEL_LAYER_B);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_CardObjFlags_Set80, ctx->gpr[3] + UIOBJ_LAYOUT_ELEM);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802E9548 PSO3_Struct58_Copy (42 instructions). Copies a 0x58-byte struct from r4 to r3 (words, floats at 0x20/0x24/0x2C-0x38, tail words 0x3C-0x54). */
void port_Struct58_Copy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    /* words 0x00-0x1C, f32 0x20 and 0x24 through the float path, word 0x28, f32 0x2C-0x38, words 0x3C-0x54 */
    for (u32 off = 0; off <= 0x1C; off += 4) g_w32(ctx, dst + off, g_u32(ctx, src + off));
    write_f32(ctx, dst + 0x20, g_f32(ctx, src + 0x20));
    write_f32(ctx, dst + 0x24, g_f32(ctx, src + 0x24));
    g_w32(ctx, dst + 0x28, g_u32(ctx, src + 0x28));
    for (u32 off = 0x2C; off <= 0x38; off += 4) write_f32(ctx, dst + off, g_f32(ctx, src + off));
    for (u32 off = 0x3C; off <= 0x50; off += 4) g_w32(ctx, dst + off, g_u32(ctx, src + off));
    g_w32(ctx, dst + 0x54, g_u32(ctx, src + 0x54));
}

/* TWindowMenu fields (named in readability round 3). */
enum {
    MENU_HIDDEN = 0x94,   /* u32 nonzero = menu is not drawn (Render skips it) */
};

/** 802EC558 PSO3_TWindowMenu_CreateVerticalYesNo (76 instructions). Builds a vertical menu window plus a yes/no window and detaches both from their parent. */
void port_TWindowMenu_CreateVerticalYesNo(CPUState* ctx) {
    const u32 self = ctx->gpr[3], scroll = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], arg8 = ctx->gpr[8], arg9 = ctx->gpr[9];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->fpr[31] = ctx->fpr[1];
    ctx->gpr[27] = self; ctx->gpr[28] = arg5; ctx->gpr[29] = arg7; ctx->gpr[30] = arg8; ctx->gpr[31] = arg9;
    /* the vertical menu window (with a scroll template when one is given) */
    if (scroll == 0) g_w32(ctx, self + VYN_MENU, guest_call(ctx, PSO3_TWindowMenu_Create, arg6, 1, g_u32(ctx, self + VYN_OPTIONS)));
    else g_w32(ctx, self + VYN_MENU, guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll, arg6, 1, scroll, g_u32(ctx, self + VYN_OPTIONS)));
    /* copy the priority value to the window (+0x94) when set */
    ctx->gpr[3] = g_u32(ctx, self + VYN_MENU);
    if (ctx->gpr[3] != 0) {
        const u32 v = g_u32(ctx, self + VYN_PRIORITY);
        if (v != 0) g_w32(ctx, ctx->gpr[3] + MENU_HIDDEN, v);
    }
    guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + VYN_MENU), arg5, 0x21, 0);
    guest_call(ctx, PSO3_TWindowBase_SetFlag40, g_u32(ctx, self + VYN_MENU));
    guest_call(ctx, PSO3_TWindow_SetFlag74Bit7, g_u32(ctx, self + VYN_MENU));
    /* lay the entries out vertically, then build the yes/no window */
    ctx->fpr[1] = ctx->fpr[31];
    guest_call(ctx, PSO3_TWindow_LayoutEntriesVertical, g_u32(ctx, self + VYN_MENU));
    g_w32(ctx, self + VYN_YESNO, guest_call(ctx, PSO3_TWindowMenu_CreateYesNo, arg7, g_u32(ctx, self + VYN_OPTIONS), arg8, arg9));
    ctx->gpr[3] = g_u32(ctx, self + VYN_YESNO);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Object_Set74Bit200, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, self + VYN_YESNO);
    if (ctx->gpr[3] != 0) {
        const u32 v = g_u32(ctx, self + VYN_PRIORITY);
        if (v != 0) g_w32(ctx, ctx->gpr[3] + MENU_HIDDEN, v);
    }
    /* detach both windows from their parent */
    ctx->gpr[3] = g_u32(ctx, self + VYN_MENU);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TObject_SetParent, ctx->gpr[3], 0);
    ctx->gpr[3] = g_u32(ctx, self + VYN_YESNO);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TObject_SetParent, ctx->gpr[3], 0);
    ctx->fpr[31] = saved_f31;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802EC688 PSO3_TWindowMenu_CreateVerticalYesNo_Thunk (17 instructions). Calls CreateVerticalYesNo with the arguments shifted up one register and r4 = 0. */
void port_TWindowMenu_CreateVerticalYesNo_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* arguments shift up one register; the scroll template (r4) is 0 and a6 is passed twice */
    guest_call(ctx, PSO3_TWindowMenu_CreateVerticalYesNo, a3, 0, a4, a5, a6, a7, a8, a6);
    port_frame_leave(ctx, 0x10);
}

/** 802ECA34 PSO3_TWindowMessageYesNoTaskShare_Ctor (52 instructions). Runs the YesNo window ctor, sets vtable, stores the task id and registers this window in the shared 5-slot table (allocated on first use, refcount at r13-0x3BE0). */
void port_TWindowMessageYesNoTaskShare_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    /* base ctor, vtable and the task id */
    guest_call(ctx, PSO3_TWindowMessageYesNo_Ctor, self, arg4, arg5, arg6);
    g_w32(ctx, self + YNSHARE_VTABLE, VTABLE_TWindowMessageYesNoTaskShare);
    g_w32(ctx, self + 0, g_u32(ctx, G_TWINDOW_MESSAGE_YES_NO_TASK_SHARE_VTABLE_PTR));
    g_w32(ctx, self + YNSHARE_TASK_ID, arg5);
    /* the first window allocates the shared 5-slot table */
    const u32 count = g_u32(ctx, YNSHARE_REFCOUNT) + 1;
    g_w32(ctx, YNSHARE_REFCOUNT, count);
    if ((s32)count == 1) {
        g_w32(ctx, YNSHARE_TABLE, guest_call(ctx, PSO3_OperatorNew_800A5494, YNSHARE_TABLE_BYTES));
        for (u32 off = 0; off < YNSHARE_TABLE_BYTES; off += 4) {
            const u32 table = g_u32(ctx, YNSHARE_TABLE);
            if (table) g_w32(ctx, table + off, 0);
        }
    }
    /* register this window in the first free slot */
    const u32 table = g_u32(ctx, YNSHARE_TABLE);
    if (table) {
        for (u32 off = 0; off < YNSHARE_TABLE_BYTES; off += 4) {
            if (g_u32(ctx, table + off) == 0) { g_w32(ctx, table + off, self); break; }
        }
    }
    g_w8(ctx, self + YNSHARE_FLAG, arg6);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F5784 PSO3_AuctionSlot_SetText (42 instructions). Replaces the heap copy of the text for slot 0..3 (16-byte entries from +0x1C) and stores the extra value at +4 of the entry. */
void port_AuctionSlot_SetText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], text = ctx->gpr[4], index = ctx->gpr[5], extra = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = text; ctx->gpr[29] = extra;
    /* slots 0..3 only: free the old text copy, then store a heap copy of the new text */
    if ((s32)index >= 0 && (s32)index < AUCTION_SLOT_COUNT) {
        const u32 slot = self + ((index << 4) + AUCTION_SLOTS);
        ctx->gpr[31] = slot;
        const u32 old = g_u32(ctx, slot);
        ctx->gpr[3] = old;
        if (old != 0) {
            guest_call(ctx, PSO3_OperatorDelete_800A546C, old);
            g_w32(ctx, slot, 0);
        }
        if (text != 0) {
            const u32 len = guest_call(ctx, PSO3_strnlen, text, AUCTION_TEXT_MAX);
            ctx->gpr[30] = len;
            g_w32(ctx, slot, guest_call(ctx, PSO3_OperatorNew_800A5494, len + 1));
            guest_call(ctx, SDK_strncpy, g_u32(ctx, slot), text, len);
            g_w8(ctx, len + g_u32(ctx, slot), 0);
            ctx->gpr[3] = 0;
        }
        g_w32(ctx, slot + AUCTION_SLOT_EXTRA, extra);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F70B4 PSO3_TWindowMenuStringLayout_CursorDownSkipping (35 instructions). Plays the cursor sound and moves the cursor (+0x7C) down to the next selectable entry, wrapping unless flag bit 0 of +0x74 is set. */
void port_TWindowMenuStringLayout_CursorDownSkipping(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* cursor sound, then step down until a selectable entry is found */
    guest_call(ctx, PSO3_SE_Play_80130608, STRLAYOUT_SE_CURSOR /* lis 5; addi 0x1433 */, 0, 0, 0);
    u32 r31 = (u32)(s32)g_s16(ctx, self + STRLAYOUT_CURSOR);
    u32 r3 = 0;
    for (;;) {
        r31 += 1;
        ctx->gpr[31] = r31;
        const s32 limit = g_s16(ctx, self + WINDOW_ENTRY_CAP);
        r3 = (u32)(s32)(s16)r31;
        ctx->gpr[3] = r3;
        if (!((s32)r3 < limit)) {
            if (g_u16(ctx, self + WINDOW_STATE_FLAGS) & STRLAYOUT_FLAG_NO_WRAP) break;   /* no wrap: stop at the end */
            r31 = 0;
            ctx->gpr[31] = r31;
        }
        const s32 cur = g_s16(ctx, self + STRLAYOUT_CURSOR);
        const u32 r4 = (u32)(s32)(s16)r31;
        if ((s32)r4 == cur) break;
        r3 = guest_call(ctx, PSO3_TWindowMenu_IsEntrySelectable, self, r4);
        if (r3 != 0) {
            g_w16(ctx, self + STRLAYOUT_CURSOR, r31 & 0xFFFF);
            break;
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F7140 PSO3_TWindowMenuStringLayout_CursorUpSkipping (35 instructions). Plays the cursor sound and moves the cursor up to the previous selectable entry, wrapping to the last entry when the wrap flag (bit 0 of +0x74) is clear. */
void port_TWindowMenuStringLayout_CursorUpSkipping(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* cursor sound, then step up until a selectable entry is found */
    ctx->gpr[3] = guest_call(ctx, PSO3_SE_Play_80130608, STRLAYOUT_SE_CURSOR /* lis 5; addi 0x1433 */, 0, 0, 0);
    ctx->gpr[31] = (u32)g_s16(ctx, self + STRLAYOUT_CURSOR);
    for (;;) {
        ctx->gpr[31] += 0xFFFFFFFFu;   /* addi r31, r31, -1 (not narrowed) */
        if ((s16)ctx->gpr[31] < 0) {
            if (g_u16(ctx, self + WINDOW_STATE_FLAGS) & STRLAYOUT_FLAG_NO_WRAP) break;   /* no wrap: stop at the top */
            ctx->gpr[3] = (u32)g_s16(ctx, self + WINDOW_ENTRY_CAP);   /* wrap to the last entry */
            ctx->gpr[31] = (u32)(s32)(s16)(ctx->gpr[3] - 1);
        }
        const s16 cur = g_s16(ctx, self + STRLAYOUT_CURSOR);
        const u32 index = (u32)(s32)(s16)ctx->gpr[31];
        ctx->gpr[4] = index;
        if ((s32)index == (s32)cur) break;
        ctx->gpr[3] = guest_call(ctx, PSO3_TWindowMenu_IsEntrySelectable, self, index);
        if (ctx->gpr[3] != 0) { g_w16(ctx, self + STRLAYOUT_CURSOR, ctx->gpr[31]); break; }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F7BC4 PSO3_TWindowMenuStringLayout_Ctor (65 instructions). Runs the TWindowAdditionEx ctor, sets vtable and menu fields, initialises every entry's float pairs and, when a scroll template is given, allocates a WinScroll and sets flag 0x40. */
void port_TWindowMenuStringLayout_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = arg5; ctx->gpr[25] = arg4; ctx->gpr[31] = self; ctx->gpr[27] = arg7;
    guest_call(ctx, PSO3_TWindowAdditionEx_Ctor, self, STRLAYOUT_TEMPLATE_A /* lis -0x7fb8; addi 0x6484 */, (u32)(s32)(s16)arg5, arg6, arg7, STRLAYOUT_TEMPLATE_B /* lis -0x7fb8 */);
    g_w32(ctx, self + STRLAYOUT_VTABLE, VTABLE_TWindowMenuStringLayout);
    ctx->gpr[28] = 0;
    ctx->gpr[29] = STRLAYOUT_PAIRS_A /* lis -0x7fbd; addi -0x3c20 */;
    ctx->gpr[30] = STRLAYOUT_PAIRS_B /* lis -0x7fbd; addi -0x3c10 */;
    g_w32(ctx, self + 0, g_u32(ctx, G_TWINDOW_MENU_STRING_LAYOUT_VTABLE_PTR));
    /* menu state: no entries filled, cursor on entry 0, arg4 entries, arg5 columns */
    g_w16(ctx, self + WINDOW_ENTRY_COUNT, 0);
    g_w16(ctx, self + WINDOW_SELECT_INDEX, 0);
    g_w16(ctx, self + WINDOW_ENTRY_CAP, arg4);
    g_w16(ctx, self + STRLAYOUT_CURSOR, 0);
    g_w16(ctx, self + WINDOW_STATE_FLAGS, 0);
    g_w16(ctx, self + SLMENU_SETTLE, 0);
    g_w16(ctx, self + STRLAYOUT_COLUMNS, arg5);
    g_w32(ctx, self + STRLAYOUT_SCROLL, 0);
    g_w32(ctx, self + SLMENU_SCROLL_B, 0);
    /* give every entry its float pairs */
    for (;;) {
        ctx->gpr[3] = (u32)g_s16(ctx, self + WINDOW_ENTRY_CAP);
        if (!((s32)ctx->gpr[28] < (s32)ctx->gpr[3])) break;
        const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, ctx->gpr[28]);
        guest_call(ctx, PSO3_Object_SetFloatPairs4, entry, STRLAYOUT_PAIRS_A, STRLAYOUT_PAIRS_B, 4);
        ctx->gpr[28]++;
    }
    /* a scroll template: allocate a WinScroll and set option flag 0x40 */
    if (arg7) {
        u32 scroll = guest_call(ctx, PSO3_SysAlloc_8002C654, STRLAYOUT_SCROLL_SIZE);
        if (scroll) scroll = guest_call(ctx, PSO3_WinScroll_Ctor, scroll, arg7, (u32)g_s16(ctx, self + STRLAYOUT_COLUMNS));
        g_w32(ctx, self + STRLAYOUT_SCROLL, scroll);
        g_w32(ctx, self + STRLAYOUT_OPTIONS, g_u32(ctx, self + STRLAYOUT_OPTIONS) | 0x40);
    }
    ctx->gpr[3] = self;
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802FA918 PSO3_TCCAeEffLoading_Tick (18 instructions). Per-frame: plays the weighted card-pack pick, updates the particle controller, and counts the +0xB4 timer down to zero. */
void port_TCCAeEffLoading_Tick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_CardPack_PlayWeightedPick, self);
    guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_Thunk, self);
    /* count the timer down to zero */
    const u32 timer = g_u32(ctx, self + AEEFF_TIMER);
    ctx->gpr[3] = timer;
    if ((s32)timer > 0) g_w32(ctx, self + AEEFF_TIMER, timer - 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FAB80 PSO3_TCCAeEffLoading_UpdateStates (17 instructions). State 0 creates the layers, state 1 ticks. */
void port_TCCAeEffLoading_UpdateStates(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 state = (s32)g_u32(ctx, self + AEEFF_STATE);
    if (state == 1) guest_call(ctx, PSO3_TCCAeEffLoading_Tick, self);
    else if (state == 0) guest_call(ctx, PSO3_TCCAeEffLoading_CreateLayers, self);
    port_frame_leave(ctx, 0x10);
}

/** 8030699C PSO3_Str_PadWithCharToWidth (57 instructions). Pads the string in buf with the character until its rendered width reaches width (left- or right-padded by flag), within size bytes. */
void port_Str_PadWithCharToWidth(CPUState* ctx) {
    const u32 right = ctx->gpr[3], buf = ctx->gpr[4], ch = (u32)(s32)(s8)ctx->gpr[5], width = ctx->gpr[6], size = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    ctx->gpr[27] = right; ctx->gpr[28] = buf; ctx->gpr[29] = width; ctx->gpr[30] = ch; ctx->gpr[31] = size;
    /* keep adding one pad character (left when right == 0, else right) until the rendered width reaches width or the buffer is full */
    u32 w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, buf);
    while ((s32)w < (s32)width) {
        const u32 len = guest_call(ctx, SDK_strlen, buf);
        if ((s32)len > (s32)size) break;
        /* copy the current text to the scratch buffer, then rebuild buf with one more character */
        guest_call(ctx, SDK_memset, sp + STK_TEXT_BUF, 0, PADSTR_TMP_SIZE);
        guest_call(ctx, SDK_strncpy, sp + STK_TEXT_BUF, buf, PADSTR_TMP_SIZE - 1);
        guest_call(ctx, SDK_memset, buf, 0, size);
        ctx->cr &= ~0x02000000u;
        if ((s32)right == 0)
            guest_call(ctx, SDK_snprintf, buf, size, PADSTR_FORMAT_LEFT /* lis -0x7fbd; addi -0x30e8 */, ch, sp + STK_TEXT_BUF);
        else {
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, SDK_snprintf, buf, size, PADSTR_FORMAT_RIGHT /* lis -0x7fbd; addi -0x30e0 */, sp + STK_TEXT_BUF, ch);
        }
        w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, buf);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x90);
}

/** 803071B8 PSO3_TAeStartRepLayer_Update (68 instructions). State machine (+0x2C): state 0 and 1 hand the layer link over to the child layer at +0x20 / +0x24 once its flag is set, or delete self when the layer is missing. */
void port_TAeStartRepLayer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* state 0: plug layer A into the parent; state 1: when A finished, plug layer B in; a missing layer deletes the object */
    const s32 state = g_s32(ctx, self + STARTREP_STATE);
    if (state == 0) {
        const u32 layer = g_u32(ctx, self + STARTREP_LAYER_A);
        if (layer == 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        } else {
            const u32 parent = g_u32(ctx, self + STARTREP_PARENT);
            if (parent != 0) guest_call(ctx, PSO3_LayoutElem_SetKind4, parent + UIOBJ_LAYOUT_ELEM, g_u32(ctx, self + STARTREP_SLOT), layer + UIOBJ_LAYOUT_ELEM, 0);
            else guest_call(ctx, PSO3_Object_Clear4Bits678, layer + UIOBJ_LAYOUT_ELEM);
            g_w32(ctx, self + STARTREP_STATE, 1);
        }
    } else if (state == 1) {
        if ((s32)guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + STARTREP_LAYER_A) + UIOBJ_LAYOUT_ELEM) != 0) {
            guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + STARTREP_LAYER_A) + UIOBJ_LAYOUT_ELEM);
            const u32 layer = g_u32(ctx, self + STARTREP_LAYER_B);
            if (layer == 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
            } else {
                const u32 parent = g_u32(ctx, self + STARTREP_PARENT);
                if (parent != 0) guest_call(ctx, PSO3_LayoutElem_SetKind4, parent + UIOBJ_LAYOUT_ELEM, g_u32(ctx, self + STARTREP_SLOT), layer + UIOBJ_LAYOUT_ELEM, 0);
                else guest_call(ctx, PSO3_Object_Clear4Bits678, layer + UIOBJ_LAYOUT_ELEM);
                g_w32(ctx, self + STARTREP_STATE, 2);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 803072C8 PSO3_TAeStartRepLayer_Ctor (72 instructions). Constructs the object, installs its vtable and creates two Ae layers from a pair of 8 byte tables; returns self. */
void port_TAeStartRepLayer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], pkg = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[28] = self; ctx->gpr[29] = pkg; ctx->gpr[25] = a6; ctx->gpr[24] = a7; ctx->gpr[30] = a8; ctx->gpr[31] = a9;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, pkg, a6, a7, a8, a9);
    g_w32(ctx, self + STARTREP_VTABLE, VTABLE_TAeStartRepLayer);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_PTR_TAESTARTREPLAYER));
    g_w32(ctx, self + STARTREP_STATE, 0);
    /* without a package the object deletes itself */
    if (pkg == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
    } else {
        for (u32 i = 0; i < 2; i++) g_w32(ctx, self + STARTREP_LAYER_A + i * 4, 0);
        g_w32(ctx, self + STARTREP_PARENT, a6);
        /* two {kind, mode} pairs: kinds start from table A but are overwritten by the ctor arguments a8/a9, modes come from table B */
        const u32 tabA = STARTREP_TABLE_A; /* lis -0x7fbd; addi -0x3114 */
        const u32 tabB = STARTREP_TABLE_B; /* lis -0x7fbd; addi -0x310c */
        ctx->gpr[25] = sp + STK_STARTREP_KINDS;
        g_w32(ctx, self + STARTREP_SLOT, a7);
        ctx->gpr[26] = sp + STK_STARTREP_PARAMS;
        const u32 a0 = g_u32(ctx, tabA), a1 = g_u32(ctx, tabA + 4);
        g_w32(ctx, sp + STK_STARTREP_KINDS, a0);
        const u32 b0 = g_u32(ctx, tabB), b1 = g_u32(ctx, tabB + 4);
        g_w32(ctx, sp + STK_STARTREP_KINDS + 4, a1);
        g_w32(ctx, sp + STK_STARTREP_KINDS, a8);
        g_w32(ctx, sp + STK_STARTREP_KINDS + 4, a9);
        g_w32(ctx, sp + STK_STARTREP_PARAMS, b0);
        g_w32(ctx, sp + STK_STARTREP_PARAMS + 4, b1);
        /* create both layers and set their flag 0x80 */
        for (u32 i = 0; i < 2; i++) {
            const u32 off = i * 4;
            ctx->gpr[24] = i; ctx->gpr[27] = off;
            const u32 p = g_u32(ctx, sp + STK_STARTREP_KINDS + off);
            const u32 q = g_u32(ctx, sp + STK_STARTREP_PARAMS + off);
            const u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, pkg, p, q);
            g_w32(ctx, self + STARTREP_LAYER_A + off, layer);
            const u32 stored = g_u32(ctx, self + STARTREP_LAYER_A + off);
            if (stored != 0) guest_call(ctx, PSO3_CardObjFlags_Set80, stored + UIOBJ_LAYOUT_ELEM);
        }
        ctx->gpr[3] = self;
    }
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}
