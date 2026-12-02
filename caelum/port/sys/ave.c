/* rp2f.c - readable ports of region-specific vendor functions (they differ between the PAL, USA and Japan discs;
 * these are the PAL bodies). Vendor code (>= 0x80317000): PORT_BRIEF_SDK.md rules (mem_read / mem_write, r3 traced on
 * every path, frames mirrored, LR mirrored).
 *
 *   0x803A31C4  Ave_BuildProviderList            fill the default ISP / provider name table for a language
 *   0x803A5AEC  Ave_GetProfileString_E3C         copy the current profile's provider string (+0xE3C) to a buffer
 *   0x803E0C54  MZ_SetDiscErrorMessages          put the disc-error texts of a language in the browser shared memory
 *               (game_symbols.c calls it "Disc_DrawErrorMessage"; it draws nothing and touches no hardware)
 */
#include "port.h"

static inline u32 read_u32(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline s32 rd16s(CPUState* ctx, u32 a) { return (s32)(s16)mem_read16(ctx, a); }
static inline void write_u32(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline void wr8(CPUState* ctx, u32 a, u32 v) { mem_write8(ctx, a, v); }

/* ---- callees ---- */
static const u32 F_memset   = SDK_memset;
static const u32 F_strncpy  = SDK_strncpy;
static const u32 F_strlen   = SDK_strlen;

/* ================================================================================================================= */
/* Ave_BuildProviderList                                                                                             */
/* ================================================================================================================= */

static const u32 D_ProviderNames  = G_NTINF_DEFAULT_NAMES;   /* char[6][0x20] default provider / ISP names */
static const u32 D_MailAccount    = G_NTINF_DEFAULT_HOST;   /* char[0x20] default mail account name */
static const u32 G_ModemCountry   = SMALL_DATA(-0x2F98);  /* u8 modem country code of the language (T.35-like values) */

enum { PROVIDER_COUNT = 6, PROVIDER_NAME_LEN = 0x20 };
/* stack slots of Ave_BuildProviderList's 0x20-byte frame: saved r31 / r30 / r29 */
enum { BPL_STK_R31 = 0x1C, BPL_STK_R30 = 0x18, BPL_STK_R29 = 0x14 };

/* one language's defaults: the six provider names, the mail account name, the country byte, and the return
 * addresses of the seven strncpy calls of its block in the original (LR mirror) */
typedef struct {
    u32 name[PROVIDER_COUNT];
    u32 mail;
    u8  country;
    u32 lr[PROVIDER_COUNT + 1];
} ProviderDefaults;

/* "ISP 0".."ISP 5" in small data */
#define ISP_NAMES { G_STR_ISP_0, G_STR_ISP_1, G_STR_ISP_2, G_STR_ISP_3, G_STR_ISP_4, G_STR_ISP_5 }
/* "Provider 0".."Provider 5" */
#define PROVIDER_N_NAMES { G_STR_PROVIDER_0, G_STR_PROVIDER_1, G_STR_PROVIDER_2, G_STR_PROVIDER_3, G_STR_PROVIDER_4, G_STR_PROVIDER_5 }

/* Japanese (Shift-JIS "isao.net provider", "provider 1".."5", "isao.net mail account") - every language code that
 * is not 0..5 or 0x80 */
static const ProviderDefaults PD_Japan = {
    { G_STR_ISAO_NET_PROVIDER_JP, G_STR_PROVIDER_JP_1, G_STR_PROVIDER_JP_2, G_STR_PROVIDER_JP_3, G_STR_PROVIDER_JP_4, G_STR_PROVIDER_JP_5 }, G_STR_ISAO_NET_MAIL_ACCOUNT_JP, 0x00,
    { 0x803A327Cu, 0x803A3290u, 0x803A32A4u, 0x803A32B8u, 0x803A32CCu, 0x803A32E0u, 0x803A32F8u } };
/* 0x80 (US English): "Provider n", "isao.net Mail Account" */
static const ProviderDefaults PD_Us = { PROVIDER_N_NAMES, G_STR_ISAO_NET_MAIL_ACCOUNT, 0xB5,
    { 0x803A3318u, 0x803A332Cu, 0x803A3340u, 0x803A3354u, 0x803A3368u, 0x803A337Cu, 0x803A3390u } };
/* 0 (English) */
static const ProviderDefaults PD_English = { PROVIDER_N_NAMES, G_STR_ISAO_NET_MAIL_ACCOUNT, 0xB4,
    { 0x803A33B0u, 0x803A33C4u, 0x803A33D8u, 0x803A33ECu, 0x803A3400u, 0x803A3414u, 0x803A3428u } };
/* 1 (German): "ISP n" */
static const ProviderDefaults PD_German = { ISP_NAMES, G_STR_ISAO_NET_MAIL_ACCOUNT, 0x42,
    { 0x803A3444u, 0x803A3454u, 0x803A3464u, 0x803A3474u, 0x803A3484u, 0x803A3494u, 0x803A34A8u } };
/* 2 (French) */
static const ProviderDefaults PD_French = { ISP_NAMES, G_STR_ISAO_NET_MAIL_ACCOUNT, 0x3D,
    { 0x803A34C4u, 0x803A34D4u, 0x803A34E4u, 0x803A34F4u, 0x803A3504u, 0x803A3514u, 0x803A3528u } };
/* 3 (Spanish) */
static const ProviderDefaults PD_Spanish = { ISP_NAMES, G_STR_ISAO_NET_MAIL_ACCOUNT, 0xA0,
    { 0x803A3544u, 0x803A3554u, 0x803A3564u, 0x803A3574u, 0x803A3584u, 0x803A3594u, 0x803A35A8u } };
/* 4 (Italian) - same country byte as English */
static const ProviderDefaults PD_Italian = { ISP_NAMES, G_STR_ISAO_NET_MAIL_ACCOUNT, 0xB4,
    { 0x803A35C4u, 0x803A35D4u, 0x803A35E4u, 0x803A35F4u, 0x803A3604u, 0x803A3614u, 0x803A3628u } };
/* 5 (Dutch) */
static const ProviderDefaults PD_Dutch = { ISP_NAMES, G_STR_ISAO_NET_MAIL_ACCOUNT, 0x7B,
    { 0x803A3644u, 0x803A3654u, 0x803A3664u, 0x803A3674u, 0x803A3684u, 0x803A3694u, 0x803A36A8u } };

/** Ave_BuildProviderList(language) - clear the default provider name table (6 x 0x20 bytes at 0x80494F40) and the
 * mail account name (0x20 bytes at 0x80495000), then fill them with the defaults of the language (low byte of r3:
 * 0 English, 1 German, 2 French, 3 Spanish, 4 Italian, 5 Dutch, 0x80 US English, anything else Japanese) with
 * strncpy(dst, src, 0x20), and store the language's modem country byte at r13-0x2F98 (0 Japan, 0xB5 US, 0xB4 English
 * and Italian, 0x42 German, 0x3D French, 0xA0 Spanish, 0x7B Dutch). r3 = the last strncpy's result (the mail
 * account buffer). Original 0x803A31C4 Ave_BuildProviderList (32-byte frame, r29-r31 saved), 322 instr. */
void port_Ave_BuildProviderList(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 language = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* prologue: save the callee-saved registers the original uses */
    write_u32(ctx, sp + BPL_STK_R31, s31);
    write_u32(ctx, sp + BPL_STK_R30, s30);
    write_u32(ctx, sp + BPL_STK_R29, s29);

    /* clear the provider name table and the mail account name */
    ctx->gpr[29] = language;
    ctx->gpr[30] = D_ProviderNames;
    guest_call(ctx, F_memset, D_ProviderNames, 0, PROVIDER_COUNT * PROVIDER_NAME_LEN);
    ctx->lr = SDK_Ave_BuildProviderList + 0x34;
    ctx->gpr[31] = D_MailAccount;
    guest_call(ctx, F_memset, D_MailAccount, 0, PROVIDER_NAME_LEN);
    ctx->lr = SDK_Ave_BuildProviderList + 0x4C;

    /* pick the language's defaults (low byte of the language code) */
    const ProviderDefaults* pd;
    switch (language & 0xFFu) {
    case 0:    pd = &PD_English; break;
    case 1:    pd = &PD_German;  break;
    case 2:    pd = &PD_French;  break;
    case 3:    pd = &PD_Spanish; break;
    case 4:    pd = &PD_Italian; break;
    case 5:    pd = &PD_Dutch;   break;
    case 0x80: pd = &PD_Us;      break;
    default:   pd = &PD_Japan;   break;   /* includes 0x90 */
    }

    /* copy the six provider names, then the mail account name, then store the modem country byte */
    for (int i = 0; i < PROVIDER_COUNT; i++) {
        guest_call(ctx, F_strncpy, D_ProviderNames + (u32)i * PROVIDER_NAME_LEN, pd->name[i], PROVIDER_NAME_LEN);
        ctx->lr = pd->lr[i];
    }
    guest_call(ctx, F_strncpy, D_MailAccount, pd->mail, PROVIDER_NAME_LEN);   /* r3 = this result */
    ctx->lr = pd->lr[PROVIDER_COUNT];
    ctx->gpr[0] = pd->country;
    wr8(ctx, G_ModemCountry, pd->country);

    /* epilogue: restore registers */
    ctx->gpr[31] = s31;
    ctx->gpr[30] = s30;
    ctx->gpr[29] = s29;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/* ================================================================================================================= */
/* Ave_GetProfileString_E3C                                                                                          */
/* ================================================================================================================= */

static const u32 G_AveNetInfo   = SMALL_DATA(-0x2F60);    /* u32 -> the AVE network-info block */
static const u32 F_Ave_GetState4 = 0x803A43E4u;    /* returns the state word r13-0x2F7C (query only) */
static const u32 F_Ave_GetState2 = 0x803A441Cu;    /* returns the state word r13-0x2F78 (query only) */
enum {
    NI_CUR_PROFILE   = 0x02,    /* s16 index of the current profile (0..5) */
    NI_PROFILES      = 0x28,    /* 0x28-byte profile entries */
    NI_PROFILE_SIZE  = 0x28,
    PF_PROVIDER      = 0x02,    /* s16 (in a profile entry) index of its provider record (0..5) */
    NI_PROVIDERS     = 0xE3C,   /* provider records: 0x124 bytes each; +0xE3C is the string this function reads */
    NI_PROVIDER_SIZE = 0x124,
    NI_SLOTS         = 6,
    GPS_STK_R31      = 0x14,    /* saved r31 / r30 in Ave_GetProfileString_E3C's 0x18-byte frame */
    GPS_STK_R30      = 0x10
};

/* address of the current profile's string at block + provider * 0x124 + 0xE3C (indices re-read each time, as the
 * original does; lha sign-extends) */
static u32 cur_provider_string(CPUState* ctx)
{
    const u32 ni = read_u32(ctx, G_AveNetInfo);
    const s32 prof = rd16s(ctx, ni + NI_CUR_PROFILE);
    const s32 prov = rd16s(ctx, ni + (u32)(prof * NI_PROFILE_SIZE) + NI_PROFILES + PF_PROVIDER);
    return ni + (u32)(prov * NI_PROVIDER_SIZE) + NI_PROVIDERS;
}

/* the body of Ave_GetProfileString_E3C between prologue and epilogue: returns the result code (see below) */
static u32 provider_string_copy(CPUState* ctx, u32 buf, u32 size)
{
    const u32 st4a = guest_call(ctx, F_Ave_GetState4);
    ctx->lr = 0x803A5B0Cu;
    if (st4a == 0) return (u32)-1;
    const u32 st2 = guest_call(ctx, F_Ave_GetState2);
    ctx->lr = 0x803A5B20u;
    if (st2 == 0) {
        const u32 st4 = guest_call(ctx, F_Ave_GetState4);
        ctx->lr = 0x803A5B2Cu;
        if (st4 == 1) return (u32)-5;
    }
    const u32 ni = read_u32(ctx, G_AveNetInfo);
    const s32 prof = rd16s(ctx, ni + NI_CUR_PROFILE);
    if (prof < 0 || prof >= NI_SLOTS) return (u32)-3;
    const s32 prov = rd16s(ctx, ni + (u32)(prof * NI_PROFILE_SIZE) + NI_PROFILES + PF_PROVIDER);
    if (prov < 0 || prov >= NI_SLOTS) return (u32)-3;
    if ((s32)size <= 0) return (u32)-2;

    guest_call(ctx, F_memset, buf, 0, size);
    ctx->lr = 0x803A5BA8u;
    guest_call(ctx, F_strncpy, buf, cur_provider_string(ctx), size - 1);
    ctx->lr = 0x803A5BD4u;
    const u32 len = guest_call(ctx, F_strlen, cur_provider_string(ctx));
    ctx->lr = 0x803A5BF8u;
    return (size > len) ? 0u : (u32)-2;   /* cmplw: unsigned */
}

/** Ave_GetProfileString_E3C(buf, size) - copy the 0x20-byte string at +0xE3C of the current profile's provider record
 * into buf. Returns -1 when the AVE state word (0x803A43E4) is 0; -5 when the second state word (0x803A441C) is 0 and
 * the first is 1; -3 when the current profile index or its provider index is outside 0..5; -2 when size <= 0
 * (signed). Otherwise memset(buf, 0, size), strncpy(buf, str, size - 1), and r3 = 0 when size > strlen(str)
 * (unsigned), else -2 (truncated). Neighbours 0x803A587C / 0x803A59B4 do the same for +0xDDC / +0xE1C. Original
 * 0x803A5AEC (unnamed, AVE area; 24-byte frame, r30/r31 saved), 78 instr. */
void port_Ave_GetProfileString_E3C(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 buf = ctx->gpr[3], size = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x18);
    write_u32(ctx, sp + GPS_STK_R31, s31);
    write_u32(ctx, sp + GPS_STK_R30, s30);
    ctx->gpr[30] = buf;
    ctx->gpr[31] = size;

    const u32 result = provider_string_copy(ctx, buf, size);

    ctx->gpr[3] = result;
    ctx->gpr[31] = s31;
    ctx->gpr[30] = s30;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* ================================================================================================================= */
/* MZ_SetDiscErrorMessages                                                                                           */
/* ================================================================================================================= */

static const u32 G_MzShmOpen      = SMALL_DATA(-0x2C40);  /* s32 non-zero once the browser shared memory is open */
static const u32 G_MzShm          = SMALL_DATA(-0x2C30);  /* u32 -> the browser shared-memory block */
static const u32 D_DiscErrTexts   = 0x80433B78u;   /* the disc-error texts of all languages (base kept in r31) */
static const u32 F_MZ_SetDiscErrorText = 0x803E0AA4u; /* (index 0..4, text): copy text to shm + 0x8C + index * 0x100 */
enum { SHM_LANGUAGE = 2, DISC_ERR_COUNT = 5, MZ_STK_R31 = 0xC /* saved r31 in the 0x10-byte frame */ };

/* one language: the text offsets (from D_DiscErrTexts) of messages 0..4 (cover open, insert disc, insert disc,
 * cannot read, fatal error) and the address of its block in the original (the calls return to block + 0xC + 0xC*k) */
typedef struct { u16 text[DISC_ERR_COUNT]; u32 block; } DiscErrSet;

static const DiscErrSet DE_Japan   = { { 0x000, 0x050, 0x08C, 0x110, 0x154 }, 0x803E0CD8u };  /* 0x90, Shift-JIS */
static const DiscErrSet DE_Us      = { { 0x1B8, 0x210, 0x210, 0x230, 0x2A0 }, 0x803E0D18u };  /* 0x80 */
static const DiscErrSet DE_English = { { 0x1B8, 0x210, 0x210, 0x230, 0x2A0 }, 0x803E0D58u };  /* 0 */
static const DiscErrSet DE_French  = { { 0x31C, 0x33C, 0x33C, 0x368, 0x3F0 }, 0x803E0D98u };  /* 2 */
static const DiscErrSet DE_German  = { { 0x480, 0x4A4, 0x4A4, 0x4D4, 0x550 }, 0x803E0DD8u };  /* 1 */
static const DiscErrSet DE_Spanish = { { 0x5EC, 0x5FC, 0x5FC, 0x620, 0x698 }, 0x803E0E18u };  /* 3 */
static const DiscErrSet DE_Italian = { { 0x720, 0x740, 0x740, 0x770, 0x7EC }, 0x803E0E58u };  /* 4 */
static const DiscErrSet DE_Dutch   = { { 0x1B8, 0x210, 0x210, 0x230, 0x2A0 }, 0x803E0E98u };  /* 5: English texts */

/** MZ_SetDiscErrorMessages(language) - part of the browser-launch (MZ) shared-memory library next to
 * MZ_LaunchBrowser: if the shared memory is open, store the language byte at shm + 2 and copy the five disc-error
 * messages of that language (0 English, 1 German, 2 French, 3 Spanish, 4 Italian, 5 Dutch -> English texts, 0x80 US
 * English, 0x90 Japanese; any other value copies nothing) with MZ_SetDiscErrorText(i, text). r3 = -1 when the shared
 * memory is not open, else 0. No hardware access. Original 0x803E0C54 (game_symbols.c: "Disc_DrawErrorMessage", a
 * wrong name; 16-byte frame, r31 saved = text base), 166 instr. */
void port_MZ_SetDiscErrorMessages(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    const u32 s31 = ctx->gpr[31];
    const u32 language = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    write_u32(ctx, sp + MZ_STK_R31, s31);
    ctx->gpr[31] = D_DiscErrTexts;

    /* shared memory not open: result -1; otherwise store the language and copy the five messages */
    u32 result = 0;
    if (read_u32(ctx, G_MzShmOpen) == 0) {
        result = (u32)-1;
    } else {
        wr8(ctx, read_u32(ctx, G_MzShm) + SHM_LANGUAGE, language);
        const DiscErrSet* set;
        switch (language & 0xFFu) {
        case 0:    set = &DE_English; break;
        case 1:    set = &DE_German;  break;
        case 2:    set = &DE_French;  break;
        case 3:    set = &DE_Spanish; break;
        case 4:    set = &DE_Italian; break;
        case 5:    set = &DE_Dutch;   break;
        case 0x80: set = &DE_Us;      break;
        case 0x90: set = &DE_Japan;   break;
        default:   set = 0;           break;
        }
        if (set) {
            for (u32 i = 0; i < DISC_ERR_COUNT; i++) {
                guest_call(ctx, F_MZ_SetDiscErrorText, i, D_DiscErrTexts + set->text[i]);
                ctx->lr = set->block + 0xC + 0xC * i;
            }
        }
    }

    ctx->gpr[3] = result;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}
