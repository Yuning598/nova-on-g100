/* plat_g100.c - camera layer for NOVA on the original Panasonic DC-G100, build 1.31.
 * Derived from NOVA-on-G100D's plat_g100d.c (SodaPromise) and NOVA (frxncyyy and contributors);
 * MIT with the Commons Clause, see LICENSE. RAM only: nothing here writes to the camera's flash.
 * Differences from the G100D: one 428 KB memory block, 1280-pixel overlay rows, button events
 * instead of a constant key scan (kept events must be handed back), and no
 * grain or video hooks yet. */
#include "g100.h"
#include "plat.h"
#include "menu.h"
#include "feat.h"
#include "gfx.h"
#include "can.h"
#include "ui.h"
#include "i18n.h"
#include "hud.h"
#include "boot.h"
#include "lut3d.h"
#include "scale43.h"
#include "lut_bake.h"

void pages_init(void);
void g100d_menu_key(u32 pressed, u32 held);
void g100d_cfg_begin(void);
extern int cfg_load_result;
extern void lut_tramp(void), key_tramp(void), swap_tramp(void), vis_tramp(void), info_tramp(void), touch_tramp(void), taf_tramp(void), fx_tramp(void), lnd_tramp(void);
extern u32 __bss_start[], __bss_end[];

/*@MEMHELPERS@*/

#define MAGIC     0x31303147u           /* "G101" */
#define BAND_H    12
#define STRIDE    1280u
#define VIS_W     960u
#define VIS_H     640u
#define CHIP_W    260
#define CHIP_H    32
#define CHIP_TOP  4                     /* the pill uses rows 4..27 of the 32-row slot */
#define CHIP_ROWS 24
#define CHIP_X    ((960 - CHIP_W) / 2)
#define CHIP_Y    160
#define BEAT_MAX  500u                  /* swaps + live frames without a sign of life from our task */
#define NOLIVE_MS 1500u

/* readable over service USB: starts at __bss_start */
typedef struct {
    u32 magic, boots, stage, task_id;                   /* 0x00 */
    u32 hooks, lut_calls[2], lut_done[2];               /* 0x10 */
    u32 swaps, held_swaps, keys, kept;                  /* 0x24 */
    u32 open, opens, renders, closes, stood_down;       /* 0x34 */
    u32 serial, look_on, last_look;                     /* 0x48 */
    i32 last_file_rc;                                   /* 0x54 */
    u32 beat, beat_top, luts, cfg_result, no_live, ticks; /* 0x58 */
    u32 spare_bad[2], spare_at[2], spare_passes[2];     /* 0x74 */
    u32 rec_top, vis_masked;                            /* 0x8c */
    u32 loader_off, info_calls;                         /* 0x94: loader calls stopped while running */
    u32 pool, touches, touch_xy, touch_kept;            /* 0x9c */
    u32 guide_draws;                                    /* 0xac */
    u32 fx_calls, fx_grain, lnd_frames, was_open;                             /* JPEG effect requests seen, and given grain */
} state_t;
__attribute__((section(".bss.state"), aligned(64), used)) volatile state_t S;

static u32 band[SCR_W * BAND_H] __attribute__((aligned(64)));   /* also file and chip scratch */
/* The film-name picture is in spare memory too (blank in the firmware file, watched unused on the camera). */
#define CHIP_AREA 0x05800000u
#define CHIP_END  0x05807000u
static u32 *chip;
static g100d_phase_scratch phase_a;                     /* scaling row, or look table while baking */
static u32 scale_b[960];
static u8  stack[12 * 1024] __attribute__((aligned(8)));
static ctsk_t ctsk;
static u32 band_hash[VIS_H / BAND_H + 1];
static int hash_ok;
static u32 hash_fb[2];
static u16 packed[2][LUT3D_PACKED_U16] __attribute__((aligned(64)));
static volatile u32 packed_front;
static u8  lut_tmp[2187];

static volatile u32 ticks_ms, ui_dirty, open_req, close_req, wait_release, live, raw_keys, last_input;
static volatile u32 chip_ready, raw_half, chip_ofs;
static int is_running(void);
typedef struct { u32 edge, held; } key_ev;
#define QM 15u
static volatile key_ev kq[QM + 1];
static volatile u32 kq_head, kq_tail;
typedef struct { short x, y; u32 st; } touch_ev;
static volatile touch_ev tq[QM + 1];
static volatile u32 tq_head, tq_tail, touch_down;

/* ---- overlay ---- */
static int buffers(u32 *fb)
{
    fb[0] = OSD_REC[4] & ~0x10000000u; fb[1] = OSD_REC[5] & ~0x10000000u;
    return OSD_REC[2] == 0x03C00500u && (OSD_REC[3] & 0xFFFEFFFFu) == 0x1400u
        && fb[0] >= 0x08800000u && fb[0] <= 0x0F000000u && !(fb[0] & 0xFF)
        && fb[1] >= 0x08800000u && fb[1] <= 0x0F000000u && !(fb[1] & 0xFF)
        && (fb[0] > fb[1] ? fb[0] - fb[1] : fb[1] - fb[0]) >= 0x4B0000u;
}
static void flush_rows(u32 fb, u32 x, u32 y, u32 w, u32 h)
{
    u32 a = (fb + x * 4u) & ~63u;
    u32 n = ((fb + (x + w) * 4u + 63u) & ~63u) - a;
    for (u32 j = y; j < y + h; j++) dcache_clean_inv((void *)(a + j * STRIDE * 4u), n);
}
static void clear_rect(u32 x0, u32 y0, u32 w, u32 h)     /* the camera repaints its own icons at the next swap */
{
    u32 fb[2];
    if (!buffers(fb)) return;
    for (int k = 0; k < 2; k++) {
        flush_rows(fb[k], x0, y0, w, h);
        for (u32 y = y0; y < y0 + h; y++) {
            volatile u32 *p = (volatile u32 *)fb[k] + y * STRIDE;
            for (u32 x = x0; x < x0 + w; x++) p[x] = 0;
        }
        flush_rows(fb[k], x0, y0, w, h);
    }
}
static u32 menu_ofs;                                    /* the menu's x and y: 0 rear screen, 160 viewfinder (centred) */
static void clear_screen(void)
{
    if (menu_ofs || DISPLAY_EVF) clear_rect(0, 0, 1280, 960); else clear_rect(0, 0, VIS_W, VIS_H);
}
static volatile u32 *swap_reg(void)
{
    u32 r = OSD_MGR[0x2C / 4];
    return r >= 0x04A80000u && r <= 0x0FF00000u && !(r & 3) ? (volatile u32 *)r : 0;
}

/* ---- NOVA platform interface ---- */
u32 p_ticks(void) { return ticks_ms; }
/* The four extra canister textures live in spare memory. First use needs it completely blank; after that our tag
 * marks it as ours (RAM survives a power-switch restart). Refused: NOVA draws only the centre canister. */
void *p_lease(u32 size)
{
    volatile u32 *tag = (volatile u32 *)(POOL - 64u);
    if (size > POOL_SIZE) return 0;
    if (tag[0] != POOL_TAG || tag[1] != ~POOL_TAG) {
        for (u32 a = POOL - 64u; a < POOL + POOL_SIZE + 64u; a += 4)
            if (*(volatile u32 *)a != 0xFFFFFFFFu) { S.pool = 2; return 0; }
        tag[1] = ~POOL_TAG; tag[0] = POOL_TAG;
    }
    S.pool = 1;
    return (void *)POOL;
}
static u32 *chip_area(void)
{
    volatile u32 *tag = (volatile u32 *)(CHIP_END - 64u);
    if (tag[0] != POOL_TAG || tag[1] != ~POOL_TAG) {
        for (u32 a = CHIP_AREA; a < CHIP_END; a += 4) if (*(volatile u32 *)a != 0xFFFFFFFFu) return 0;
        tag[1] = ~POOL_TAG; tag[0] = POOL_TAG;
    }
    return (u32 *)CHIP_AREA;
}
_Static_assert(CHIP_W * CHIP_ROWS * 4 <= CHIP_END - CHIP_AREA - 64, "chip area");
void p_unlease(void *p) { (void)p; }
void *p_scratch(u32 *len) { *len = sizeof band; return band; }

/*@FILEIO@*/
/*@LISTING@*/
/*@STUBS@*/

/* Not confirmed on the camera yet, so it only ever postpones saving the settings file. */
int  p_recording(void) { u32 v = REC_STATE; if (v > S.rec_top) S.rec_top = v; return v != 0u; }
int  p_arena_free(void) { return !p_recording(); }
u32  p_ip_calls(void) { return S.lut_calls[0]; }
u32  g100d_power_count(void) { return 0; }
u32  g100d_shutter_count(void) { return 0; }
int  g100d_native_vlog(void) { return 0; }
int  g100d_battery_percent(void)                        /* -1 hides the icon */
{
    static const u8 pc[5] = { 100, 75, 50, 20, 5 }; u32 v = BATT_LEVEL;
    return v == 0u || v > 5u || BATT_SUPPLY > BATT_LIMIT ? -1 : pc[v - 1u];
}
int  p_battery_bars(void) { int p = g100d_battery_percent(); return p < 0 || p > 75 ? 3 : p > 50 ? 2 : p > 20 ? 1 : 0; }
void p_state_text(int what, char *d)
{
    d[0] = 0;
    if (what != 5) return;
    u8 h = RTC_HMS[0], m = RTC_HMS[1];
    if (h > 23 || m > 59) return;
    d[0] = (char)('0' + h / 10); d[1] = (char)('0' + h % 10); d[2] = ':';
    d[3] = (char)('0' + m / 10); d[4] = (char)('0' + m % 10); d[5] = 0;
}
int p_ip_hook(int on)
{
    (void)on;
    if (lut_bake_final(lut_tmp, phase_a.lut)) {
        u32 back = packed_front ^ 1u;
        lut3d_pack(packed[back], lut_tmp);
        __asm__ volatile("dmb sy" ::: "memory");
        packed_front = back; S.serial++; S.last_look = (u32)cfg.look; S.look_on = 1;
        return 1;
    }
    S.look_on = 0;
    if (cfg.look > 0 && feat_film_is_lut(cfg.look)) feat_note("Film needs NOVALUTS.BIN", 6000);
    return 0;
}
u32  nova_raw_keys(void) { return raw_keys; }
int  nova_running(void) { return 1; }
int  nova_fs_ok(void)
{
    u32 fb[2];
    return !S.open && !touch_down && live && !p_recording() && buffers(fb) && ticks_ms - last_input >= 4000u;
}
u32  nova_card_events = 0;
void ovl_tick(u32 now) { (void)now; }
int  p_screenshot(void) { return 0; }
/*@STUBS2@*/

/* ---- looks: picture pipeline ----
 * The G100 keeps our values in the section between frames, so the camera's own choice is stored
 * beside the table (+0xB70: id and flags, +0xB74: tag and serial) and put back when a look is off. */
#define LUT_TAG 0x4B4F0000u
__attribute__((used)) void lut_pre(volatile u32 *sec)
{
    if (S.magic != MAGIC || !is_running()) return;
    u32 a = (u32)sec;
    if (a < 0x06A00000u || a > 0x0FF00000u || (a & 3) || sec[0] > 1 || sec[2] > 77) return;
    S.beat++;
    S.lut_calls[sec[0]]++;
    u32 id = sec[2], fl = sec[1], mine = (sec[0xB74 / 4] & 0xFFFF0000u) == LUT_TAG && fl == 7 && id == 7;
    if (mine) { u32 o = sec[0xB70 / 4]; id = o & 127u; fl = (o >> 8 & 15u) | (o & 0xFFFF0000u); }
    if (!S.look_on) {
        if (mine) { sec[1] = fl; sec[2] = id; sec[0xB74 / 4] = 0; }
        return;
    }
    const u32 *t = (const u32 *)packed[packed_front];
    for (u32 k = 0; k < 729; k++) sec[3 + k] = t[k];
    sec[2] = 7; sec[1] = 7;
    sec[0xB70 / 4] = id | (fl & 15u) << 8 | (fl & 0xFFFF0000u);
    sec[0xB74 / 4] = LUT_TAG | (S.serial & 0xFFFFu);
    S.lut_done[sec[0]]++;
}

/* ---- buttons: camera's button task. Keep it short; the menu itself runs in our task ---- */
enum { G_LEFT = 1, G_RIGHT = 2, G_UP = 4, G_DOWN = 8, G_SET = 0x10, G_DISP = 0x40, G_FN2 = 0x80, G_FN1 = 0x80000 };
#define G_MENU (G_LEFT | G_RIGHT | G_UP | G_DOWN | G_SET | G_DISP | G_FN2 | G_FN1)
static u32 to_nova(u32 g)
{
    return (g & G_UP ? K_UP : 0) | (g & G_DOWN ? K_DOWN : 0) | (g & G_LEFT ? K_LEFT : 0) | (g & G_RIGHT ? K_RIGHT : 0)
         | (g & G_SET ? K_MENU : 0) | (g & G_DISP ? K_DISP : 0) | (g & G_FN2 ? K_FN2 : 0);
}
static u32 fn1_armed;
static int key_pre(volatile u32 *rec)
{
    if (S.magic != MAGIC || !is_running() || S.beat > BEAT_MAX) return 0;
    u32 a = (u32)rec;
    if (a < 0x04A80000u || a > 0x0FF00000u || (a & 3)) return 0;
    S.keys++;
    u32 held = rec[0], down = rec[1], rep = rec[2], up = rec[3], any = held | down | rep | up;
    if (!any) return 0;                                 /* dials, lens and mode messages */
    last_input = ticks_ms; raw_keys = to_nova(held); raw_half = held & 0x100u;
    if (any & ~(u32)G_MENU) {                           /* shutter, video, play...: the camera comes first */
        wait_release = 0; open_req = 0; fn1_armed = 0;
        if (S.open) close_req = 1;
        return 0;
    }
    if (wait_release) {                                 /* swallow the rest of the press that opened or closed NOVA */
        if (!held) wait_release = 0;
        if (!down) return 1;
        wait_release = 0;
    }
    if (!S.open) {
        /* Open when Fn1 is let go: a press with no release (switching off) must not open the menu. */
        if (down == G_FN1 && held == G_FN1 && live && (S.hooks & 7) == 7) { fn1_armed = 1; return 1; }
        if (!fn1_armed) return 0;
        if (held == G_FN1 && !down) return 1;
        fn1_armed = 0;
        if (held || up != G_FN1) return 0;
        open_req = live;
        return 1;
    }
    if (down & G_FN1) { close_req = 1; wait_release = 1; return 1; }
    u32 go = down | (rep & (G_UP | G_DOWN | G_LEFT | G_RIGHT)), h = kq_head, n = (h + 1u) & QM;
    if (go && n != kq_tail) {
        kq[h].edge = to_nova(go); kq[h].held = to_nova(held);
        __asm__ volatile("dmb sy" ::: "memory");
        kq_head = n;
    }
    return 1;
}
__attribute__((used)) int key_filter(volatile u32 *rec)
{
    if (!key_pre(rec)) return 0;
    key_release(6u, rec); S.kept++;                     /* or the camera runs out of key records */
    return 1;
}

/* ---- touch: camera's touch task. 640 x 480 in, 720 x 480 for NOVA ---- */
__attribute__((used)) int menu_owns_input(void) { return is_running() && S.open && S.beat <= BEAT_MAX; }
static void tq_push(int x, int y, u32 st)
{
    u32 h = tq_head, n = (h + 1u) & QM;
    if (n == tq_tail) {
        if (st == 3u) return;                           /* full: drop drags, never a press or release */
        h = (h - 1u) & QM; n = tq_head;
    }
    tq[h].x = (short)x; tq[h].y = (short)y; tq[h].st = st;
    __asm__ volatile("dmb sy" ::: "memory");
    tq_head = n;
}
__attribute__((used)) int touch_pre(const volatile u16 *p)
{
    if (S.magic != MAGIC || !is_running()) return 0;
    if ((u32)p < 0x04A80000u || (u32)p > 0x0FF00000u || ((u32)p & 1u)) return 0;
    u32 ev = p[4]; int x = p[0] + (p[0] >> 3), y = p[1];
    S.touches++; S.touch_xy = (u32)p[0] | (u32)p[1] << 16; last_input = ticks_ms;
    if (!menu_owns_input()) {
        if (!touch_down) return 0;                      /* finish swallowing a touch that began in the menu */
        if (ev != 3u) touch_down = 0;
        return ev != 1u;
    }
    S.touch_kept++;
    if (x >= SCR_W) x = SCR_W - 1;
    if (y >= SCR_H) y = SCR_H - 1;
    if (ev == 1u || (ev == 3u && !touch_down)) { touch_down = 1; tq_push(x, y, 1u); }
    if (ev == 3u) tq_push(x, y, 3u);
    else if (ev != 1u && touch_down) { touch_down = 0; tq_push(x, y, 2u); }
    return 1;
}
static const char *pair_text(u32 a, u32 c, const char *mid)
{
    static char b[2][28]; static int z; char *o = b[z ^= 1]; u32 v[2] = { a, c }; int i = 0;
    for (int k = 0; k < 2; k++) {
        char t[11]; int n = 0; u32 q = v[k];
        do { t[n++] = (char)('0' + q % 10u); q /= 10u; } while (q);
        while (n) o[i++] = t[--n];
        if (!k) for (const char *m = mid; *m; ) o[i++] = *m++;
    }
    o[i] = 0; return o;
}
const char *g100_touch_text(void)
{
    if ((S.hooks & 0x30u) != 0x30u) return "Not active";
    return S.touches ? pair_text(S.touch_xy & 0xFFFFu, S.touch_xy >> 16, ", ") : "None yet";
}
const char *g100_grain_text(void)                       /* JPEG requests that got grain, of all seen */
{
    return S.hooks & 0x40u ? pair_text(S.fx_grain, S.fx_calls, " of ") : "Not active";
}
const char *g100_before_text(void) { return S.was_open == 2u ? "Open" : S.was_open ? "Closed" : "First start"; }
const char *g100_display_text(void)
{
    u32 m = OSD_MODE, w = OSD_MGR[0x18 / 4];
    if (m == 0u && w == 960u) return "Rear (0)";
    if (m == 1u && w == 1280u) return "Viewfinder (1)";
    if (m == 12u) return "Viewfinder (12)";
    return "Unknown";
}

/* ---- overlay swap: camera's display task ---- */
/* Frame guides and safe area, inside the picture area for the chosen picture shape. The camera wipes and repaints a
 * whole buffer at a time, so sample points tell whether our last drawing is still there; if it is, nothing is
 * touched. Only transparent pixels are
 * written, so the camera's icons are never covered. */
int g100_shape;                                         /* 0 = 3:2, 1 = 16:9, 2 = 4:3, 3 = 1:1; saved as pic_shape */
#define HUD_N 24
static u32 hud_seen[2][HUD_N], hud_key[2];
static void hud_span(u32 *fb, int x0, int x1, int y, u32 c, int dash)
{
    if (x1 <= x0) return;
    u32 *p = fb + (u32)y * STRIDE; u32 a = (u32)(p + x0) & ~63u, n = (((u32)(p + x1) + 63u) & ~63u) - a;
    dcache_clean_inv((void *)a, n);
    for (int x = x0; x < x1; x++) if (!(p[x] & 0xFFu) && (!dash || (x & 7) < 5)) p[x] = c;
    dcache_clean_inv((void *)a, n);
}
static void draw_guides(const u32 *fbs)
{
    static const short RECT[8][4] = {
        { 0, 0, 960, 640 },   { 0, 50, 960, 590 },   { 53, 0, 907, 640 }, { 160, 0, 800, 640 },     /* rear screen */
        { 0, 53, 1280, 907 }, { 0, 120, 1280, 840 }, { 0, 0, 1280, 960 }, { 160, 0, 1120, 960 } };  /* viewfinder */
    u32 evf = DISPLAY_EVF;
    static const u8 DIM_A[6] = { 0, 51, 102, 153, 204, 255 };
    if (!live || OSD_MODE == 12u || (cfg.guides <= 0 && cfg.safe <= 0)) { hud_key[0] = hud_key[1] = 0; return; }
    const short *r = RECT[(g100_shape & 3) + evf * 4];
    int x0 = r[0], y0 = r[1], x1 = r[2], y1 = r[3], a = 0, b = 0, kind = feat_guide_lines(x0, y0, x1, y1, &a, &b);
    int m = cfg.safe == 1 ? 20 : 10, sx = (x1 - x0) / m, sy = (y1 - y0) / m;
    u32 dim = cfg.guide_dim > 0 && cfg.guide_dim < 6 ? DIM_A[cfg.guide_dim] : 0, gc = s43_to_osd(feat_guide_colour());
    u32 key = 1u | (u32)cfg.guides << 4 | (u32)cfg.guide_dim << 8 | (u32)cfg.guide_color << 12 | (u32)cfg.safe << 16 | (u32)g100_shape << 20 | evf << 24;
    for (int k = 0; k < 2; k++) {
        static u32 seen[HUD_N]; u32 *fb = (u32 *)fbs[k], any = 0; int same = hud_key[k] == key;
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < HUD_N; i++) {           /* half on the guide lines, half on the safe-area sides */
                int f = (i % 12) * (y1 - y0 - 80) / 12 + y0 + 40, x, y;
                if (i < 12) { x = kind == 2 ? (i & 1 ? b : a) : x0 + 30 + i * (x1 - x0 - 60) / 12; y = kind == 2 ? f : i & 1 ? b : a; }
                else { x = i & 1 ? x1 - 1 - sx : x0 + sx; y = f; }
                u32 *p = fb + (u32)y * STRIDE + x;
                dcache_clean_inv((void *)((u32)p & ~63u), 64);
                seen[i] = *(volatile u32 *)p;
                if (!pass && seen[i] != hud_seen[k][i]) same = 0;
            }
            if (same || pass) break;
            for (int y = y0; kind && y < y1; y++) {
                if (kind == 1) {
                    if (y >= a && y < b + 2) { if (y < a + 2 || y >= b) hud_span(fb, x0, x1, y, gc, 0); }
                    else if (dim) hud_span(fb, x0, x1, y, dim, 0);
                } else {
                    if (dim) { hud_span(fb, x0, a, y, dim, 0); hud_span(fb, b + 2, x1, y, dim, 0); }
                    hud_span(fb, a, a + 2, y, gc, 0); hud_span(fb, b, b + 2, y, gc, 0);
                }
            }
            if (cfg.safe > 0) for (int y = y0 + sy; y < y1 - sy; y++) {
                if (y == y0 + sy || y == y1 - 1 - sy) hud_span(fb, x0 + sx, x1 - sx, y, 0xFFFFFF8Cu, 1);
                else if ((y & 7) < 5) { hud_span(fb, x0 + sx, x0 + sx + 1, y, 0xFFFFFF8Cu, 0); hud_span(fb, x1 - 1 - sx, x1 - sx, y, 0xFFFFFF8Cu, 0); }
            }
            S.guide_draws++;
        }
        if (same) continue;
        for (int i = 0; i < HUD_N; i++) { hud_seen[k][i] = seen[i]; any |= seen[i]; }
        hud_key[k] = any ? key : 0;
    }
}
__attribute__((used)) int swap_hold(u32 *idx)
{
    if (S.magic != MAGIC) return 0;
    if (!is_running()) {                                        /* memory from before a power-switch restart */
        if (S.task_id >= 235u && S.task_id <= 237u) S.magic = 0;
        return 0;
    }
    S.swaps++;
    if (++S.beat > BEAT_MAX) {                          /* our task has stopped: let go of everything */
        if (S.open) { S.open = 0; S.stood_down++; }
        chip_ready = 0; return 0;
    }
    u32 fb[2];
    if (S.open) {
        volatile u32 *r = swap_reg();
        if (!r || !idx || ((u32)idx & 3u) || !buffers(fb)) { close_req = 1; return 0; }
        S.held_swaps++;
        *idx = r[3] >> 16;
        return 1;
    }
    if (!buffers(fb)) return 0;
    draw_guides(fb);
    if (chip_ready) {
        const u32 o = DISPLAY_EVF ? 160u : 0, y0 = CHIP_Y + CHIP_TOP + o, cx = CHIP_X + o;
        chip_ofs = o;
        for (int k = 0; k < 2; k++) {
            flush_rows(fb[k], cx, y0, CHIP_W, CHIP_ROWS);
            for (u32 j = 0; j < CHIP_ROWS; j++) {
                u32 *d = (u32 *)fb[k] + (y0 + j) * STRIDE + cx;
                const u32 *p = chip + j * CHIP_W;
                for (int i = 0; i < CHIP_W; i++) if (p[i]) d[i] = p[i];
            }
            flush_rows(fb[k], cx, y0, CHIP_W, CHIP_ROWS);
        }
    }
    return 0;
}

/* ---- overlay layers: called with interrupts off, so only a flag test and five stores ---- */
static volatile u32 mask_layers;
__attribute__((used)) void vis_pre(u32 *v)
{
    if (S.magic != MAGIC || !is_running() || !mask_layers || !S.open || S.beat > BEAT_MAX || v[0] > 1u || !v[1]) return;
    v[4] = v[5] = v[6] = 0;                             /* layers A, B, C */
    v[8] = v[9] = 0;
    S.vis_masked++;
}
static void layers(u32 hide)                            /* our task: have the camera apply its own settings again */
{
    u32 ctx = 0;
    if (!(S.hooks & 8u) || mask_layers == hide) return;
    mask_layers = hide;
    __asm__ volatile("dsb sy" ::: "memory");
    vis_lock(0x13u, &ctx);
    for (u32 out = 0; out < 2; out++) if (VIS_CACHE[out] & 0x80u) vis_reapply(out, 0, 1);
    vis_unlock(0x13u, &ctx);
}

/* ---- JPEG grain: ask the camera's own grain filter for it, only when no other effect is wanted ---- */
extern int g100d_active_grain(void);
static volatile u32 fx_level;                           /* 0 = off, 1 to 3 */
__attribute__((used)) void fx_pre(u32 *fx)
{
    if (S.magic != MAGIC || !is_running()) return;
    S.fx_calls++;
    u32 v = fx_level;
    if (!(S.hooks & 0x40u) || !v || v > 3u || S.open || S.beat > BEAT_MAX) return;
    if (fx[3] | fx[6] | fx[8] | fx[13] | fx[18] | fx[20] | fx[22] | fx[26]) return;
    fx[22] = 1; fx[23] = v; fx[24] = 0; fx[25] = 0;
    S.fx_grain++;
}

/* ---- LiveND: average the frames of a Live View Composite instead of keeping the brightest ---- */
#include "livend_g100d.h"
extern int g100d_active_livend(void);
static volatile u32 lnd_mode, lnd_max;                  /* fixed while a composite is running */
__attribute__((used)) int lnd_merge(const u32 *prev, const u32 *cur, u32 *out)      /* three worker tasks at once */
{
    if (S.magic != MAGIC || !is_running() || !lnd_mode || S.beat > BEAT_MAX) return 0;
    u32 f = LC_FRAME;
    u32 n = lnd_max && f - 1u > lnd_max ? lnd_max : f - 1u;
    if (S.lnd_frames != n) S.lnd_frames = n;
    livend_merge_80px(prev, cur, out, f, lnd_max);
    return 1;
}
static void lnd_step(void)
{
    if (LC_STAGE) return;
    lnd_max = livend_target_frames(g100d_active_livend());
    lnd_mode = S.hooks & 0x80u ? (u32)g100d_active_livend() : 0;
}
int g100d_livend_sync(void) { lnd_step(); return S.hooks >> 7 & 1; }
const char *g100_livend_text(void)
{
    if (!(S.hooks & 0x80u)) return "Not active";
    return S.lnd_frames ? pair_text(S.lnd_frames, lnd_max, " of ") : "None yet";
}

/* ---- hook patching (RAM only, one 8-byte store) ---- */
static void icache_all(void)
{
    __asm__ volatile("mcr p15,0,%0,c7,c1,0\n mcr p15,0,%0,c7,c1,6\n dsb sy\n isb" :: "r"(0) : "memory");
}
static u32 bl_bits(u32 from, u32 to)
{
    u32 d = to - (from + 4), s = d >> 24 & 1;
    u32 j1 = ~((d >> 23) ^ s) & 1, j2 = ~((d >> 22) ^ s) & 1;
    return (0xF000u | s << 10 | (d >> 12 & 0x3FF)) | (0xD000u | j1 << 13 | j2 << 11 | (d >> 1 & 0x7FF)) << 16;
}
static u32 patch4(u32 site, u32 old, u32 want)
{
    volatile u32 *q = (volatile u32 *)(site & ~7u);
    u32 k = site & 7, w0 = q[0], w1 = q[1];
    if (k & 1 || k > 4) return 0;
    u32 cur = k == 2 ? w0 >> 16 | w1 << 16 : k ? w1 : w0;
    if (cur == want) return 1;
    if (cur != old) return 0;
    register u32 r2 __asm__("r2") = k == 2 ? (w0 & 0xFFFF) | want << 16 : k ? w0 : want;
    register u32 r3 __asm__("r3") = k == 2 ? (w1 & 0xFFFF0000u) | want >> 16 : k ? want : w1;
    __asm__ volatile("strd r2, r3, [%0]\n dsb sy" :: "r"(q), "r"(r2), "r"(r3) : "memory");
    dcache_clean_inv((void *)((u32)q & ~63u), 64);
    icache_all();
    cur = k == 2 ? q[0] >> 16 | q[1] << 16 : q[k / 4];
    return cur == want;
}

static u32 hook(u32 site, u32 orig, u32 tramp) { return patch4(site, bl_bits(site, orig), bl_bits(site, tramp & ~1u)); }

/* one aligned word: b.w to our entry over the first instruction of a camera function */
static u32 hook_entry(u32 fn, u32 orig, u32 tramp)
{
    volatile u32 *p = (volatile u32 *)fn;
    u32 want = bl_bits(fn, tramp & ~1u) & ~0x40000000u;     /* bl -> b.w */
    if (*p == want) return 1;
    if (*p != orig) return 0;
    *p = want;
    __asm__ volatile("dsb sy" ::: "memory");
    dcache_clean_inv((void *)(fn & ~63u), 64);
    icache_all();
    return *p == want;
}

/* ---- our background task ---- */
static void nap(u32 ms)
{
    if (S.beat > S.beat_top) S.beat_top = S.beat;
    S.beat = 0; dly_tsk(ms); S.beat = 0;
    ticks_ms += ms; S.ticks = ticks_ms;
    static u32 seen, seen_t;
    u32 c = S.lut_calls[0];
    if (c != seen) { seen = c; seen_t = ticks_ms; live = 1; }
    else if (ticks_ms - seen_t > NOLIVE_MS) live = 0;
}
static int render(void)
{
    u32 fb[2]; int sent = 0;
    if (!buffers(fb)) { hash_ok = 0; close_req = 1; return 0; }
    if (fb[0] != hash_fb[0] || fb[1] != hash_fb[1]) hash_ok = 0;
    u32 o = DISPLAY_EVF ? 160u : 0;
    if (o != menu_ofs) { clear_screen(); menu_ofs = o; clear_screen(); hash_ok = 0; }   /* eye to or from the viewfinder */
    u32 org = o * STRIDE + o;
    for (int y0 = 0, i = 0; y0 < SCR_H; y0 += BAND_H, i++) {
        if (!S.open || close_req) { hash_ok = 0; return sent; }
        g_band(band, y0, BAND_H);
        menu_draw();
        u32 h = g_band_hash();
        if (hash_ok && band_hash[i] == h) continue;
        band_hash[i] = h;
        int dy = y0 * 4 / 3, dh = BAND_H * 4 / 3;
        for (int k = 0; k < 2; k++) {
            scale43_band(band, BAND_H, (u32 *)fb[k] + org, dy, (int)STRIDE, phase_a.scale_row, scale_b, 1);
            flush_rows(fb[k], o, (u32)dy + o, VIS_W, (u32)dh);
        }
        S.beat = 0; sent++;
    }
    hash_fb[0] = fb[0]; hash_fb[1] = fb[1]; hash_ok = 1; S.renders++;
    return sent;
}
#define CHIP_MS 4000u
static u32 chip_t0;
static void update_chip(void)
{
    static char was[80]; static int was_k;
    char t[80]; int k, same = 1;
    k = S.open || !chip ? 0 : feat_chip_text(t);
    if (k == 1 && (ticks_ms - chip_t0 > CHIP_MS || raw_half)) k = 0;   /* the film name: briefly, never while shooting */
    if (!k) {
        if (chip_ready) {
            chip_ready = 0; nap(20);
            if (!S.open) clear_rect(CHIP_X + chip_ofs, CHIP_Y + chip_ofs, CHIP_W, CHIP_H);
        }
        was_k = 0; return;
    }
    if (k != 1) chip_t0 = ticks_ms;                     /* "NOVA ready" and notes: the name follows */
    for (int i = 0; i < 80; i++) { if (was[i] != t[i]) same = 0; was[i] = t[i]; if (!t[i]) break; }
    if (same && k == was_k && chip_ready) return;
    was_k = k;
    g_target(band, 0, 0, CHIP_W, CHIP_H, CHIP_W);
    feat_draw_chip(CHIP_W, CHIP_H, t, k);
    g_noclip();
    for (int i = 0; i < CHIP_W * CHIP_ROWS; i++) { u32 c = band[CHIP_TOP * CHIP_W + i]; chip[i] = c >> 24 ? s43_to_osd(c) : 0; }
    chip_ready = 1;
}
/* ---- watch two areas that are blank in the firmware file; read only, nothing uses them yet ---- */
static const u32 SPARE[2][2] = { { CHIP_END, 0x0582F000u }, { 0x05EC4000u, 0x05F6F000u } };
static void spare_step(void)
{
    static u32 z, at, dirty;
    u32 a = SPARE[z][0] + at;
    dcache_clean_inv((void *)a, 0x1000u);
    for (u32 i = 0; i < 0x400u; i++) if (((volatile u32 *)a)[i] != 0xFFFFFFFFu) { dirty++; if (!S.spare_at[z]) S.spare_at[z] = a + i * 4u; }
    at += 0x1000u;
    if (SPARE[z][0] + at >= SPARE[z][1]) {
        if (dirty > S.spare_bad[z]) S.spare_bad[z] = dirty;
        S.spare_passes[z]++; dirty = 0; at = 0; z ^= 1u;
    }
}
const char *g100_spare_text(void)
{
    if (!S.spare_passes[1]) return "Checking";
    return S.spare_bad[0] ? (S.spare_bad[1] ? "Both used" : "Area 1 used") : (S.spare_bad[1] ? "Area 2 used" : "Both unused");
}
static const char RUN_PATH[] = "a:\\NOVA.RUN";          /* "starting" left behind = last start failed: skip one */
static int marker_starting(void)
{
    static char b[64] __attribute__((aligned(64))); const char *w = "starting";
    int n = p_file_read(RUN_PATH, b, 16);
    if (n < 8) return 0;
    for (int i = 0; i < 8; i++) if (b[i] != w[i]) return 0;
    return 1;
}
static void marker(const char *s)
{
    static char b[64] __attribute__((aligned(64))); u32 n = 0;
    while (s[n]) { b[n] = s[n]; n++; }
    (void)p_file_write(RUN_PATH, b, n);
}
static void idle_forever(u32 why) { S.stage = why; for (;;) nap(500); }

static void nova_task(u32 exinf)
{
    u32 fb[2]; int ok = 0;
    (void)exinf;
    S.stage = 1;
    for (int i = 0; i < 400 && !ok; i++) { ok = buffers(fb) && swap_reg(); nap(25); }
    if (!ok) idle_forever(0xE1);
    if (marker_starting()) { marker("skipped\n"); idle_forever(0xE2); }
    marker("starting\n");
    S.stage = 2;
    g_init(band);
    chip = chip_area();
    feat_init();
    if (cfg_load_result <= 0) { cfg.lang = 1; cfg.open_combo = 2; }
    cfg.rec_limit_off = 0; cfg.sscan = 0; cfg.open_gate = 0; cfg.vq = 0; cfg.br4k = 0;
    i18n_init(); pages_init();
    S.luts = (u32)n_luts; S.cfg_result = (u32)cfg_load_result;
    S.stage = 3;
    if (cfg_load_result > 0) feat_boot_apply();
    S.hooks = hook(LUT_SITE, LUT_ORIG, (u32)lut_tramp);
    S.hooks |= hook(KEY_SITE, KEY_ORIG, (u32)key_tramp) << 1;
    S.hooks |= hook(SWAP_SITE, SWAP_ORIG, (u32)swap_tramp) << 2;
    if (S.hooks == 7) S.hooks |= hook(VIS_SITE, VIS_ORIG, (u32)vis_tramp) << 3;   /* optional */
    if ((S.hooks & 7u) == 7u) {                         /* touch, optional: tap-to-focus first, so taps never do both */
        S.hooks |= hook(TAF_SITE, TAF_ORIG, (u32)taf_tramp) << 4;
        if (S.hooks & 0x10u) S.hooks |= hook_entry(TOUCH_FN, TOUCH_WORD, (u32)touch_tramp) << 5;
    }
    if ((S.hooks & 7u) == 7u && hook(FX_SITE_A, FX_ORIG, (u32)fx_tramp) && hook(FX_SITE_B, FX_ORIG, (u32)fx_tramp)) S.hooks |= 0x40u;   /* optional */
    if ((S.hooks & 7u) == 7u) S.hooks |= patch4(LND_FN, LND_WORD, bl_bits(LND_FN, (u32)lnd_tramp & ~1u) & ~0x40000000u) << 7;   /* optional */
    if ((S.hooks & 7u) != 7u) { marker("failed\n"); idle_forever(0xE3); }
    S.stage = 4;
    if (cfg.splash) {
        for (int i = 0; i < 200 && !live; i++) nap(50);
        boot_led(NB_INIT);
        for (int s = 0; s <= 3; s++) {
            if (s) boot_progress(s);
            for (int k = 0; k < 10; k++) { update_chip(); nap(30); }
        }
        boot_led(NB_RUNNING);
        update_chip();
    }
    g100d_cfg_begin();
    S.stage = 5;
    u32 up = ticks_ms, last_draw = 0, div = 0; int marked = 0;
    for (;;) {
        if (!marked && ticks_ms - up >= 2000u) { marker("ready\n"); marked = 1; S.stage = 6; }
        if (open_req && !S.open) {
            chip_ready = 0;
            __asm__ volatile("dmb sy" ::: "memory");
            nap(20);
            if (!open_req || !live || !buffers(fb) || !swap_reg()) { open_req = 0; continue; }
            open_req = 0; close_req = 0;
            can_lease(1);
            kq_tail = kq_head; tq_tail = tq_head; hash_ok = 0;
            menu_open();
            menu_ofs = 0;
            S.open = 1; S.opens++; ui_dirty = 1;
            nap(20);                                    /* let a swap already under way finish */
            layers(1);
        }
        if (S.open) {
            last_input = ticks_ms;
            feat_autosave_tick(ticks_ms, 1);
            while (kq_tail != kq_head) {
                u32 t = kq_tail, e = kq[t].edge, h = kq[t].held;
                kq_tail = (t + 1u) & QM;
                g100d_menu_key(e, h); ui_dirty = 1;
                if (!menu_is_open()) break;
            }
            while (menu_is_open() && tq_tail != tq_head) {
                u32 t = tq_tail; int x = tq[t].x, y = tq[t].y, st = (int)tq[t].st;
                tq_tail = (t + 1u) & QM;
                menu_touch(x, y, st); ui_dirty = 1;
            }
            if (!live) { close_req = 1; S.no_live++; }
            if (close_req && menu_is_open()) menu_close();
            if (!menu_is_open()) {
                if (raw_keys) wait_release = 1;
                S.open = 0; close_req = 0; S.closes++; chip_t0 = ticks_ms;
                clear_screen();
                layers(0);
                can_lease(0); hash_ok = 0;
                nap(16);
                continue;
            }
            layers(!menu_compact());                    /* live peek shows the camera's own marks */
            int anim = menu_animating(); u32 now = ticks_ms;
            if (ui_dirty || anim || now - last_draw >= 1000u) {
                menu_tick(now);
                ui_dirty = 0;
                u32 r = (u32)render() * 3u >> 1;
                ticks_ms += r > 45u ? 45u : r;
                last_draw = ticks_ms;
                anim = menu_animating();
            }
            nap(anim || ui_dirty || kq_tail != kq_head || tq_tail != tq_head ? 4 : 16);
        } else {
            if (menu_is_open()) { menu_close(); can_lease(0); hash_ok = 0; }
            layers(0);   /* the watchdog let go */
            fx_level = p_recording() ? 0 : (u32)g100d_active_grain();
            close_req = 0;
            update_chip();
            if (p_recording()) last_input = ticks_ms;
            else if (!LC_STAGE && !(div++ & 7u)) feat_tick(ticks_ms, 0);      /* no card use during a composite */
            if (!p_recording() && !LC_STAGE) spare_step();
            lnd_step();
            nap(25);
        }
    }
}

static int is_running(void)
{
    u32 id = S.task_id;
    return S.magic == MAGIC && id >= 235 && id <= 237 && TASK_TABLE[id - 1] == (u32)TCB(id)
        && TCB(id)[0] == 0x54485244u && (TCB(id)[0xD8 / 4] & ~1u) == ((u32)nova_task & ~1u);
}
__attribute__((used)) int nova_alive(void)
{
    if (!is_running()) return 0;
    S.info_calls++; return 1;
}
/* One aligned word: b.w info_tramp over the loader's first four bytes (they have already run). */
static void quiet_loader(void)
{
    S.loader_off = hook_entry(LOADER, LOADER_WORD, (u32)info_tramp);
}
__attribute__((used)) int g100_main(u32 calls)          /* runs in the card-mount task */
{
    (void)calls;
#if G100_FW != 131
    if (*(volatile u16 *)0x04B60000u != FW_VERSION) return 0;       /* another build: touch nothing */
#endif
    icache_all();
    if (is_running()) { S.boots++; quiet_loader(); return (int)S.task_id; }
    u32 was = S.task_id >= 235 && S.task_id <= 237 && S.open <= 1u ? S.open + 1u : 0;     /* last session, if any */
    S.magic = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (u32 *p = __bss_start; p < __bss_end; p++) *p = 0;
    S.serial = 1; S.boots = 1; S.was_open = was; S.magic = MAGIC;
    ctsk.tskatr = 2; ctsk.task = nova_task; ctsk.itskpri = 150; ctsk.stksz = sizeof stack; ctsk.stk = stack;
    for (u32 t = 237; t >= 235; t--)
        if (!TASK_TABLE[t - 1] && cre_tsk(t, &ctsk) == 0) { S.task_id = t; quiet_loader(); return (int)t; }
    return 0;                                           /* no spare ID: do nothing at all */
}
