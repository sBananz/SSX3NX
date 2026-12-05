/**
 * SSX 3 - hand-written replacements for generated functions.
 *
 * Every sub_XXXXXXXX defined here replaces the generated body: the pipeline is
 * run with --exclude-manual src/ssx3_overrides.c, which skips generating any
 * function this file defines, so direct calls link to these.
 *
 * This file includes recomp_types.h rather than declaring the registers itself
 * the way recomp_manual.c does: the registers are thread-local, and a plain
 * `extern uint32_t g_eax` names the TLS template, not the running thread's copy.
 */
#ifdef _WIN32
#include "log.h"
#include <windows.h>
#else
#include "platform/win32_compat.h"
#include "log.h"
#endif
#include "recomp/gen/recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 64-bit compare-and-swap on both hosts: true if *p was old and is now nu. */
#ifdef _WIN32
#define CAS64(p, old, nu) (InterlockedCompareExchange64((volatile LONG64 *)(p), (LONG64)(nu), \
                                                       (LONG64)(old)) == (LONG64)(old))
#else
#define CAS64(p, old, nu) __sync_bool_compare_and_swap((p), (old), (nu))
#endif

/*
 * sub_00183EBB - XAPI startup media check (XDK 5558 library code).
 *
 * When the certificate asks for it (cert+0x1D8 bit 0, which SSX 3 sets), this
 * reads the disc's security sector with READ DVD STRUCTURE and hands it to
 * sub_00183E04, which checks the title ID, SHA-1s it and verifies Microsoft's
 * RSA signature with XcVerifyPKCS1Signature against XePublicKeyData. Five
 * failures and the caller reboots through HalReturnToFirmware.
 *
 * That sector is pressed onto the physical disc and is not in a file-level
 * rip, and there is no drive here to read it from, so the check cannot pass.
 * Return what the function itself returns when the certificate does not ask
 * for the check (0x00183EFF: xor eax, eax): STATUS_SUCCESS.
 *
 * cdecl, no parameters: pop the return address the caller pushed, nothing else.
 */
void sub_00183EBB(void)
{
    g_eax = 0;
    g_esp += 4;
}

/*
 * CRT math through the x87 transcendental dispatcher, replaced natively.
 *
 * sub_00213850 is exp(double) and sub_00212C18 is fmod(double, double): cdecl,
 * arguments on the stack, result pushed on the x87 stack. Both reach the CRT's
 * hand-written dispatcher (ctrandisp1/ctrandisp2 -> trandisp*, a computed
 * `jmp [ebx]` into shared tails), and the lifted path returns with the
 * caller's ebx replaced by stale stack data (0x000D1284) -- most likely
 * ctrandisp1's `pop ebx` reads one slot off because a tail leaves the guest
 * esp 4 high (not yet verified). RECOMP_ABI_CHECK names it:
 * "[ABI] sub_00213850: ebx 00000000->000D1284". The caller that broke is the
 * state machine sub_001AD880, which keeps 0 in ebx across its loop: through
 * the loading screen's sub_001AD7B0 -> exp(), its render test
 * `cmp [esi+0x38], bl` stopped matching, the per-state update counter never
 * reset, and the "Loading..." fade never finished.
 *
 * These are the only two stubs that reach those dispatchers.
 */
static double arg_double(uint32_t va)
{
    union { uint32_t u[2]; double d; } v;
    v.u[0] = MEM32(va);
    v.u[1] = MEM32(va + 4);
    return v.d;
}

static void fp_push_result(double v)
{
    g_fp_top = (g_fp_top + 7) & 7;
    g_fp_stack[g_fp_top] = v;
}

/* double exp(double) */
void sub_00213850(void)
{
    fp_push_result(exp(arg_double(g_esp + 4)));
    g_esp += 4;
}

/* double fmod(double, double) */
void sub_00212C18(void)
{
    fp_push_result(fmod(arg_double(g_esp + 4), arg_double(g_esp + 12)));
    g_esp += 4;
}

/*
 * DirectSound effects-image download (sub_0025BD81, XDK DSOUND): after
 * copying the image it posts command 3 to the GP DSP at
 * *(*(*(this+8)+0x10)) + 0x810 and spins until the DSP clears it (guest
 * 0x0025BEE6). The DSP is a stub, so the toolkit's DSP ack clears it -- this
 * registers the word from the object itself instead of a fixed address
 * (RECOMP_DSP_ACK=0x83818810 depended on allocation order).
 */
extern void sub_0025BD81_gen(void);
extern int xbox_DspAckAdd(uint32_t va);

void sub_0025BD81(void)
{
    uint32_t p = g_ecx;
    if (p) p = MEM32(p + 8);
    if (p) p = MEM32(p + 0x10);
    if (p) p = MEM32(p);
    if (p)
        xbox_DspAckAdd(p + 0x810);
    sub_0025BD81_gen();
}

/*
 * Lens flare occlusion (sub_001F8760, called only by LensFX's sub_00152A70):
 * polls D3D's GetVisibilityTestResult up to 1M times until the GPU has
 * written the report, so the main thread waits every frame for the executor
 * to reach it -- title and GPU never overlap (measured: ~80% of the main
 * thread in this spin in a race). Its own no-wait path answers "not ready,
 * 0.0" = flare hidden. The Vulkan backend counts no visible pixels, so the
 * answer there is 0.0 either way; set by main.c when it is installed.
 * Args: (char *pending, index, total, char wait), stdcall.
 */
/*
 * Widescreen (RECOMP_WIDESCREEN): the main camera's projection is D3DX
 * PerspectiveFovLH (0x0024EA13, called only by the renderer's camera setup
 * sub_001EAB40 with aspect = viewport width / height = 640/480). Times
 * the target's shape / (4/3) it is that wide (16:9, 32:9, ...): the game
 * renders a wider view (its frustum, so its culling, follows the matrix)
 * squeezed into 640x480, which the Vulkan renderer then stretches to a
 * target of that shape. Args (stdcall): out, fovy, aspect, zn, zf.
 */
extern void sub_0024EA13_gen(void);

/* The target's shape (width / height; 4/3 = no widescreen). Starts as
 * RECOMP_ASPECT (main.c resolves RECOMP_WIDESCREEN into it); with
 * RECOMP_WIDESCREEN=auto the Vulkan backend changes it at a flip when the
 * window is resized (ssx3_SetAspect), so camera and target change together. */
static volatile float s_aspect = -1.0f;

float ssx3_Aspect(void)
{
    if (s_aspect < 0.0f) {
        const char *e = getenv("RECOMP_ASPECT");
        double a = e ? atof(e) : 0;
        s_aspect = a > 4.0 / 3.0 + 0.01 ? (float)a : 4.0f / 3.0f;
    }
    return s_aspect;
}

void ssx3_SetAspect(float a)
{
    s_aspect = a > 4.0f / 3.0f + 0.01f ? a : 4.0f / 3.0f;
}

/* Widescreen applies in game only (races, free-roam: app state vtable
 * 00299D7C). The frontend's art, loading screens and movies are designed
 * for 4:3: they keep the 4:3 camera and are shown pillarboxed. */
/* The app state is ingame (races, free-roam: vtable 00299D7C). */
int ssx3_InGame(void)
{
    uint32_t app = MEM32(0x003A930Cu), cur;
    if (app < 0x10000u)
        return 0;
    cur = MEM32(app + 4);
    return cur >= 0x10000u && MEM32(cur) == 0x00299D7Cu;
}

static int ssx3_FullScreenPanelUp(void);

/* ... and not while an MCOMM station prompt fills the screen: those panels
 * are 4:3 art like the menus (laid out for widescreen their background
 * stretched to the edges, white and grey, under a frame in the middle). */
/*
 * RECOMP_WIDESCREEN_MENUS (default 1 on Switch, 0 elsewhere): the frontend
 * wide too -- its 3D scene through the widened camera, its 2D in the 4:3
 * middle, whole-screen passes stretched to the edges. The executor runs a
 * frame or so behind the game, so switching between pillarbox and
 * widescreen as an event starts or ends gave those frames a mix of both
 * (menu and HUD pieces flickering between the two); with the frontend wide
 * nothing switches. The in-game full-screen 4:3 panels stay pillarboxed.
 */
/* RECOMP_WIDESCREEN_MENUS: 0 pillarbox, 1 stretch (Switch default), 2 the
 * widened-camera layout above. Stretch: 3D through the widened camera (true
 * 16:9, riders unstretched) and every 2D pass drawn across the full wide
 * frame -- one uniform horizontal scale, so backgrounds, gradients, borders
 * and transitions stay exactly as composed, just wider. The layout mode
 * (2) moved 2D pieces individually and left colour seams at the 4:3 line
 * and pieces jumping during transitions. */
static int widescreen_menus(void)
{
    static int mode = -1;
    if (mode < 0) {
        const char *e = getenv("RECOMP_WIDESCREEN_MENUS");
#if defined(__SWITCH__)
        mode = e && *e ? atoi(e) : 1;
#else
        mode = e && *e ? atoi(e) : 0;
#endif
        if (mode < 0 || mode > 2)
            mode = 1;
    }
    return mode;
}

/* Mode 1 also covers the in-game screens (app state 00299D7C): the lodge
 * and transport panels, Messages, Rewards opened from the lodge, the race
 * briefing, pause menu and dialogs. While any of them is up its 2D is
 * stretched the same way instead of being kept in the 4:3 middle (or
 * pillarboxed, for the full-screen panels). */
int ssx3_InGameMenuUp(void);

/* 2D is drawn stretched to the wide frame (vkr_backend.c): keep_edges 2.
 *
 * In game it is held for 1.2 s after the last in-game screen was seen up:
 * the station / transport prompts and the run result panels keep fading out
 * after their screen has closed, and 400 ms left their last frames drawn as
 * race HUD pieces (ghostly 4:3 copies).
 * Messages (00293A28) and the pause screens (00298108, 0028F548) re-activate
 * now and then, their state word dropping out of 4..6 for a frame, and the
 * executor that asks runs a frame or so behind the game: decided live, some
 * frames (and some draws within a frame) were laid out as race HUD pieces
 * and the rest stretched -- the menu flickered between the two. Opening is
 * immediate; only the switch back to the HUD layout waits. */
/* The race briefing is the exception: it goes at once, and held 1.2 s the
 * race HUD that appears under it was drawn stretched (bigger, nearer the
 * middle) and then jumped out to the edges. Its hold is
 * SSX3NX_BRIEFING_HOLD_MS (default 100: the frame or so the executor runs
 * behind). */
uint32_t ssx3_InGameMenuVt(void);
int ssx3_StretchMenus(void)
{
    static volatile uint32_t last_up, hold_ms = 1200u;
    static volatile int held;
    static int brief_ms = -1;
    uint32_t now, vt;
    if (ssx3_Aspect() <= 4.0f / 3.0f + 0.01f || widescreen_menus() != 1)
        return 0;
    if (!ssx3_InGame()) {
        held = 0;
        return 1;
    }
    if (brief_ms < 0) {
        const char *e = getenv("SSX3NX_BRIEFING_HOLD_MS");
        brief_ms = e && *e ? atoi(e) : 100;
        if (brief_ms < 0) brief_ms = 0;
    }
    now = GetTickCount();
    if ((vt = ssx3_InGameMenuVt()) != 0) {
        last_up = now;
        held = 1;
        hold_ms = (vt == 0x00297E30u || vt == 0x00297F68u || vt == 0x00297E98u)
                ? (uint32_t)brief_ms : 1200u;
        return 1;
    }
    if (held && now - last_up < hold_ms)
        return 1;
    held = 0;
    return 0;
}

/* The 3D camera is widened to the frame's real aspect (sub_0024EA13), so
 * 3D -- riders, the lodge, the mountain behind the menus -- keeps its
 * proportions in every mode but pillarbox; only 2D is stretched (mode 1). */
int ssx3_WidescreenNow(void)
{
    int mode;
    if (ssx3_Aspect() <= 4.0f / 3.0f + 0.01f)
        return 0;
    mode = widescreen_menus();
    if (!ssx3_InGame())
        return mode != 0;
    if (mode == 1)
        return 1;                        /* panels stretched, not pillarboxed */
    return !ssx3_FullScreenPanelUp();
}

/*
 * Fast boot (RECOMP_FAST_BOOT, default on; =N sets the speed, 0 = off). On
 * a PC the loads are short (a race loads in ~0.6 s); what keeps the player
 * waiting at boot are two fixed frontend pauses: the title's ~5 s intro
 * before it takes Start (frontend, no screen active yet) and the ~5 s
 * "Checking hard disk" screen (vtable 0028B428). Each timer tick the app
 * (sub_001AD720 -> sub_001AD5F0, this = app [0x3A930C]) takes
 * round(app+0x28 + carry) input samples, and the app loop runs one update
 * per sample (up to 12 per frame): app+0x28 is the game's own speed, 1.0.
 * Raised to 4 during those two pauses they pass four times as fast.
 */
extern void sub_001AD720_gen(void);
extern volatile uint32_t g_ssx3_ui_screen_vt, g_ssx3_ui_screen_ptr;
static int fps30_mode(void);              /* RECOMP_FPS30, below */
void ssx3_OptionsAutoloadTick(void);      /* options_autoload.c */

void sub_001AD720(void)
{
    static float fast = -1.0f, orig;
    static int boosted;
    uint32_t app = MEM32(0x003A930Cu), cur;
    if (fast < 0.0f) {
        const char *e = getenv("RECOMP_FAST_BOOT");
        fast = e && *e ? (float)atof(e) : 4.0f;
        if (fast > 12.0f) fast = 12.0f;
    }
    if (fast > 1.0f && app >= 0x10000u) {
        int want;
        cur = MEM32(app + 4);
        want = cur >= 0x10000u && MEM32(cur) == 0x00289618u      /* frontend */
            && (!g_ssx3_ui_screen_ptr || g_ssx3_ui_screen_vt == 0x0028B428u);
        if (want && !boosted) {
            uint32_t bits = MEM32(app + 0x28);
            memcpy(&orig, &bits, 4);
            memcpy(&bits, &fast, 4);
            ST32(app + 0x28, bits);
            boosted = 1;
        } else if (!want && boosted) {
            uint32_t bits;
            memcpy(&bits, &orig, 4);
            ST32(app + 0x28, bits);
            boosted = 0;
        }
    }
    /* RECOMP_FPS30=2/3 set the app's 30 Hz flag (app+0x38) in game only
     * (sub_000CC8F0); nothing else clears it, so once out of the in-game
     * state it is cleared here: menus and the frontend render at 60. */
    if (app >= 0x10000u && fps30_mode() >= 2 && MEM8(app + 0x38)) {
        cur = MEM32(app + 4);
        if (!(cur >= 0x10000u && MEM32(cur) == 0x00299D7Cu))
            ST8(app + 0x38, 0);
    }
    ssx3_OptionsAutoloadTick();          /* options_autoload.c */
    sub_001AD720_gen();
}

/*
 * Draw distance (RECOMP_DRAW_DIST, multiplier; default 1.5, 1 = original,
 * 2 = the most the render lists below hold at their peak). The renderer's
 * camera setup (vtable 0x2F7E50 slot 0x64, thiscall (fovy, zn, zf)) stores
 * zf in camera+0x7C, builds the projection (sub_0024EA13) and the frustum
 * (sub_001E8770) from it. Every camera class passes zf = 30000 (0x46EA6000
 * in their constructors), the hard cut at the end of the view in a race.
 * Scaled here while in game; menus keep theirs.
 */
extern void sub_001EAB40_gen(void);

/* The draw distance in use: RECOMP_DRAW_DIST, pulled in towards 1 where the
 * render lists below run full and let out again where they have room
 * (sub_000D3740). Fixed lists inside the render object cannot grow, and
 * skipping what does not fit dropped whole terrain cells, near ones too:
 * black holes in the ground in Conquer the Mountain's open world (Crow's
 * Nest at 1.5x). A shorter view in the densest places keeps the ground. */
static float s_dd_mul = -1.0f, s_dd_eff = 1.0f;
static volatile int s_dd_full;     /* a list ran full this frame */
static unsigned s_dd_full_frames;  /* frames with a list full (log) */

/* Dynamic draw distance (RECOMP_DYN_DRAW_DIST; on by default on Switch, =0
 * off; PC: =1 to turn it on). The densest races (Metro City, 6 riders,
 * 900-1,200 draws) dipped to 20-24 FPS, and profiling put the time in the
 * game's own code on the GAME core (culling, animating and building each
 * draw with its D3D code), not in the GPU or the pushbuffer executor. A
 * shorter view is fewer objects for all of that. Measured from the frame
 * time (the interval between in-game frames, smoothed): over 31 ms (under
 * ~32 FPS) the view pulls in ~2% a frame, down to RECOMP_DYN_DRAW_MIN
 * (default 0.6 of the original); under 28 ms (over ~35 FPS) it lets out
 * ~0.5% a frame back to the setting. A factor on top of the list-driven
 * view above. */
static float s_dd_perf = 1.0f;     /* the frame-time factor, s_dd_min..1 */
static volatile unsigned s_dd_cam_calls;   /* in-game camera setups (sub_001EAB40), for the log */
static float s_dd_min = -1.0f;     /* RECOMP_DYN_DRAW_MIN; 0 = dynamic view off */
/* The game thread's work for the in-game frame just rendered: the updates
 * since the previous render plus that render, in ms (sub_000CC8F0 /
 * sub_000D3880). Written and read on the game thread. */
static double s_frame_upd_ms, s_frame_busy_ms;
static int fps30_mode(void);
/* RECOMP_FPS30=3: the race is rendering at 60 right now (game thread
 * writes, the executor's flip hook reads). */
static volatile int s_fps_at60;

static void dd_perf_init(void)
{
    const char *e, *m;
    if (s_dd_min >= 0.0f)
        return;
    e = getenv("RECOMP_DYN_DRAW_DIST");
#if defined(__SWITCH__)
    if (e && e[0] == '0') { s_dd_min = 0.0f; return; }
#else
    if (!(e && e[0] && e[0] != '0')) { s_dd_min = 0.0f; return; }
#endif
    m = getenv("RECOMP_DYN_DRAW_MIN");
    s_dd_min = m && *m ? (float)atof(m) : 0.6f;
    if (s_dd_min < 0.3f) s_dd_min = 0.3f;    /* shorter: the ground ends at the rider */
    if (s_dd_min > 1.0f) s_dd_min = 1.0f;
    log_msg(LOG_INFO, "DRAWDIST", "dynamic view on: pulled in towards x%.2f of the original "
            "when frames take over 31 ms, back out under 28 ms", s_dd_min);
}

/* Once per in-game frame (sub_000D3740). */
static void dd_perf_frame(void)
{
    static LARGE_INTEGER freq, last;
    static double ema_ms, ema_busy;
    static DWORD said_at;
    LARGE_INTEGER now;
    double ms, floor_;
    float before = s_dd_perf;
    dd_perf_init();
    if (s_dd_min <= 0.0f)
        return;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    ms = last.QuadPart ? (double)(now.QuadPart - last.QuadPart) * 1000.0 / (double)freq.QuadPart : 0.0;
    last = now;
    if (ms <= 0.0 || ms > 250.0) {    /* a load, a pause, a replay starting: begin again */
        ema_ms = ema_busy = 0.0;
        return;
    }
    ema_ms = ema_ms > 0.0 ? ema_ms * 0.85 + ms * 0.15 : ms;   /* ~6 frames */
    if (s_frame_busy_ms > 0.0 && s_frame_busy_ms < 250.0)
        ema_busy = ema_busy > 0.0 ? ema_busy * 0.85 + s_frame_busy_ms * 0.15 : s_frame_busy_ms;
    /* as a fraction of the setting: the view never goes below s_dd_min of
     * the original */
    floor_ = s_dd_mul > 0.0f ? s_dd_min / s_dd_mul : s_dd_min;
    if (floor_ > 1.0) floor_ = 1.0;
    {
        /* The pre-roll (the course flyover before the briefing, while the
         * event finishes loading): Metro City's ran 17-28 FPS for ~8 s at
         * ~715 draws (render ~25 ms + two ~5 ms updates). Not playable, so
         * the view may go shorter there: SSX3NX_PREROLL_VIEW (of the
         * original, e.g. 0.35; default 0 = same as the race), pulled in 3x as
         * fast. Afterwards it comes back up to the race floor at once-ish. */
        extern int ssx3_EventPreroll(void);   /* game_state.c */
        static float pre_min = -1.0f;
        static int was_pre;
        int pre;
        if (pre_min < 0.0f) {
            const char *p = getenv("SSX3NX_PREROLL_VIEW");
            /* off by default: measured 2026-11-25, the flyover's ~550 draws
             * barely shrink with the view (it is all near: gate, crowd,
             * riders) -- 27-28 FPS either way, render waits on the executor */
            pre_min = p && *p ? (float)atof(p) : 0.0f;
            if (pre_min > 0.0f && pre_min < 0.3f) pre_min = 0.3f;
        }
        pre = pre_min > 0.0f && ssx3_EventPreroll();
        if (pre != was_pre) {
            was_pre = pre;
            fprintf(stderr, "[DYNDD] pre-roll %s (view x%.2f of the original)\n",
                    pre ? "begins: the view may go shorter" : "over: back to the race floor",
                    s_dd_eff * s_dd_perf);
        }
        if (pre) {
            double pf = s_dd_mul > 0.0f ? pre_min / s_dd_mul : pre_min;
            if (pf < floor_) floor_ = pf;
            if (ema_ms > 33.3 + 1.5 && s_dd_perf > (float)floor_) {
                s_dd_perf *= 0.94f;
                if (s_dd_perf < (float)floor_) s_dd_perf = (float)floor_;
            }
        } else if (s_dd_perf < (float)floor_) {
            s_dd_perf = s_dd_perf * 1.02f > (float)floor_ ? (float)floor_ : s_dd_perf * 1.02f;
        }
    }
    if (fps30_mode() >= 2 && s_fps_at60) {
        /* adaptive, at 60 just now: the view is not pulled in for 60 (a
         * frame that misses drops the race back to 30 instead) and it was
         * only allowed up at the full setting */
    } else if (fps30_mode() >= 2) {
        /* 30 Hz in game: frames are paced to 33.3 ms, so the interval only
         * says when the game falls behind (two 60 Hz updates + one render
         * no longer fit) -- then pull in. Let out only while that work
         * (ema_busy: updates + render on the game thread) leaves clear room
         * under the budget. RECOMP_DYN_DRAW_BUDGET (ms, default 33.3). */
        static double budget = -1.0;
        if (budget < 0.0) {
            const char *b = getenv("RECOMP_DYN_DRAW_BUDGET");
            budget = b && *b ? atof(b) : 1000.0 / 30.0;
            if (budget < 10.0 || budget > 100.0)
                budget = 1000.0 / 30.0;
        }
        if (ema_ms > budget + 1.5)
            s_dd_perf = s_dd_perf * 0.98f < (float)floor_ ? (float)floor_ : s_dd_perf * 0.98f;
        else if (ema_busy > 0.0 && ema_busy < budget - 6.0 && ema_ms < budget + 1.0 && s_dd_perf < 1.0f)
            s_dd_perf = s_dd_perf * 1.005f > 1.0f ? 1.0f : s_dd_perf * 1.005f;
    } else if (ema_ms > 31.0)
        s_dd_perf = s_dd_perf * 0.98f < (float)floor_ ? (float)floor_ : s_dd_perf * 0.98f;
    else if (ema_ms < 28.0 && s_dd_perf < 1.0f)
        s_dd_perf = s_dd_perf * 1.005f > 1.0f ? 1.0f : s_dd_perf * 1.005f;
    if (s_dd_perf != before && GetTickCount() - said_at >= 2000) {
        /* camera setups since the last line: the view only changes where
         * the game sets its camera up again (per frame, if this is > 0) */
        unsigned cams = s_dd_cam_calls;
        s_dd_cam_calls = 0;
        said_at = GetTickCount();
        fprintf(stderr, "[DYNDD] view x%.2f of the original (frame %.1f ms, work %.1f ms, setting x%.2f, %u camera setups since last)\n",
                s_dd_eff * s_dd_perf, ema_ms, ema_busy, s_dd_mul, cams);
    }
}

static void dd_init(void)
{
    if (s_dd_mul < 0.0f) {
        const char *e = getenv("RECOMP_DRAW_DIST");
#if defined(__SWITCH__)
        /* SSX3NX: the original view at stock clocks (1.5x put ~1,400 draws
         * a frame through vkr in races: 12-15 FPS at 1020/307 MHz) */
        s_dd_mul = e && *e ? (float)atof(e) : 0.85f;   /* 30+ FPS in the densest races */
#else
        s_dd_mul = e && *e ? (float)atof(e) : 1.5f;
#endif
        if (s_dd_mul < 0.1f)
            s_dd_mul = 1.0f;
        s_dd_eff = s_dd_mul;
    }
}

void ssx3_DrawDist(float *setting, float *in_use)
{
    dd_init();
    *setting = s_dd_mul;
    *in_use = s_dd_eff * s_dd_perf;
}

/* F5 (src/live.c): the draw distance setting, Normal 1x -> Far 1.5x ->
 * Maximum 2x -> Normal; the adaptive view starts again from the original. */
float ssx3_LiveDrawDistNext(void)
{
    static const float steps[3] = {1.0f, 1.5f, 2.0f};
    int i;
    dd_init();
    for (i = 0; i < 3 && steps[i] <= s_dd_mul + 0.01f; i++)
        ;
    s_dd_mul = i < 3 ? steps[i] : steps[0];
    s_dd_eff = s_dd_mul < 1.0f ? s_dd_mul : 1.0f;
    return s_dd_mul;
}

void sub_001EAB40(void)
{
    float mul;
    dd_init();
    mul = s_dd_eff * s_dd_perf;
    if (ssx3_InGame())
        s_dd_cam_calls++;
    if (mul != 1.0f && ssx3_InGame()) {
        uint32_t bits = MEM32(g_esp + 12);
        float zf;
        memcpy(&zf, &bits, 4);
        zf *= mul;
        memcpy(&bits, &zf, 4);
        ST32(g_esp + 12, bits);
    }
    sub_001EAB40_gen();
}

/*
 * The in-game renderer's visible-object lists (render object, e.g. via
 * sub_000D3740): sub_000D2540 appends patches/instances to [+0x5068] /
 * +0x506C (room for 2048), sub_000D25F0 type-7 objects to [+0x7874] /
 * +0x7878 (128) and type-8 objects to [+0x7B80] / +0x7B84 (256) -- with no
 * bounds check: enough for the original 30000 view, but a longer one
 * (RECOMP_DRAW_DIST) ran past them and crashed. The same code in C, with
 * the capacity checked: what does not fit is not drawn this frame.
 * sub_0001E2C0 (thiscall, 2 args) is the per-object visibility test.
 */
extern void sub_0001E2C0(void);

static int obj_hidden(uint32_t tester, uint32_t a, uint32_t b)
{
    PUSH32(g_esp, b);
    PUSH32(g_esp, a);
    g_ecx = tester;
    PUSH32(g_esp, 0x000D262Bu);       /* a return address inside the caller */
    sub_0001E2C0();                   /* ret 8: pops it and both arguments */
    return (g_eax & 0xFF) != 0;
}

static void list_add(uint32_t self, uint32_t count_off, uint32_t cap, uint32_t obj, const char *what)
{
    uint32_t n = MEM32(self + count_off);
    if (n < cap) {
        ST32(self + count_off + 4 + n * 4, obj);
        ST32(self + count_off, n + 1);
    } else {
        static unsigned said;
        if (said++ < 4)
            log_msg(LOG_WARN, "DRAWDIST", "%s list full (%u): further objects skipped this frame",
                    what, cap);
    }
}

void sub_000D2540(void)
{
    uint32_t self = g_ecx, list = MEM32(g_esp + 4);
    int32_t n = (int32_t)MEM32(g_esp + 8), i;
    for (i = 0; i < n; i++) {
        uint32_t entry = list + (uint32_t)i * 8, obj = MEM32(MEM32(entry) + 0x24);
        while (obj) {
            int16_t sect = (int16_t)MEM16(obj + 0x1AE);
            uint32_t tab = MEM32(MEM32(self + 0x50)), arg = MEM32(entry + 4);
            if (sect >= 0 && MEM32(tab + MEM8(obj + 0x1AD) * 8 + 0x24) == 6
                && MEM32(tab + (uint32_t)(int32_t)sect * 24 + 0x3EC) == 3
                && (!arg || !obj_hidden(MEM32(self), obj + 0x140, arg)))
                list_add(self, 0x5068, 2048, obj, "patch/instance");
            obj = MEM32(obj);
        }
    }
    g_esp += 12;                      /* ret 8 */
}

void sub_000D25F0(void)
{
    uint32_t self = g_ecx, list = MEM32(g_esp + 4);
    int32_t n = (int32_t)MEM32(g_esp + 8), i;
    for (i = 0; i < n; i++) {
        uint32_t entry = list + (uint32_t)i * 8, obj = MEM32(MEM32(entry) + 0x28);
        while (obj) {
            uint32_t type = MEM32(obj + 8), arg = MEM32(entry + 4);
            if (type == 7) {
                if (!arg || !obj_hidden(MEM32(self), obj + 0x50, arg))
                    list_add(self, 0x7874, 128, obj, "type-7");
            } else if (type == 8) {
                list_add(self, 0x7B80, 256, obj, "type-8");
            }
            obj = MEM32(obj);
        }
    }
    g_esp += 12;                      /* ret 8 */
}

/*
 * The other producers of those lists append at most one entry per call
 * (all thiscall, this = the render object, ret 8): skipped when their list
 * is full, so a longer view drops what does not fit instead of writing past
 * the arrays. The octree walk sub_000D3540 (this = a visitor whose [+0]
 * is the render object) adds one entry to +0x54 or +0x1058 (512 each)
 * before recursing through sub_000D3420: skipping it skips that subtree.
 * Capacities from the layout (4-byte entries unless noted).
 */
static int list_full(uint32_t obj, uint32_t count_off, uint32_t cap, const char *what)
{
    if (obj < 0x10000u || MEM32(obj + count_off) < cap)
        return 0;
    s_dd_full = 1;
    {
        static unsigned said;
        if (said++ < 8)
            log_msg(LOG_WARN, "DRAWDIST", "%s list full (%u): skipped", what, cap);
    }
    return 1;
}

extern void sub_000D1EA0_gen(void);

void sub_000D1EA0(void)
{
    uint32_t self = g_ecx;
    if (list_full(self, 0x205C, 2048, "205C") || list_full(self, 0x4060, 1024, "4060")) {
        g_esp += 12;                  /* ret 8 */
        return;
    }
    sub_000D1EA0_gen();
}

extern void sub_000D1FF0_gen(void);

void sub_000D1FF0(void)
{
    uint32_t self = g_ecx;
    if (list_full(self, 0x205C, 2048, "205C")) {
        g_esp += 12;                  /* ret 8 */
        return;
    }
    sub_000D1FF0_gen();
}

extern void sub_000D2490_gen(void);

void sub_000D2490(void)
{
    uint32_t self = g_ecx;
    if (list_full(self, 0x205C, 2048, "205C")) {
        g_esp += 12;                  /* ret 8 */
        return;
    }
    sub_000D2490_gen();
}

extern void sub_000D2060_gen(void);

void sub_000D2060(void)
{
    uint32_t self = g_ecx;
    if (list_full(self, 0x706C, 512, "706C")) {
        g_esp += 12;                  /* ret 8 */
        return;
    }
    sub_000D2060_gen();
}

extern void sub_000D2230_gen(void);

void sub_000D2230(void)
{
    uint32_t self = g_ecx;
    if (list_full(self, 0x7A7C, 64, "7A7C")) {
        g_esp += 12;                  /* ret 8 */
        return;
    }
    sub_000D2230_gen();
}

extern void sub_000D3540_gen(void);

void sub_000D3540(void)
{
    uint32_t self = g_ecx;
    if (self >= 0x10000u && (list_full(MEM32(self), 0x54, 512, "54 (cells)")
        || list_full(MEM32(self), 0x1058, 512, "1058 (cells)"))) {
        g_esp += 12;                  /* ret 8 */
        return;
    }
    sub_000D3540_gen();
}

/*
 * RECOMP_DRAWLIST_STATS=1: the peak fill of every visible-object list of the
 * in-game render object (sub_000D3740 clears them, then the octree walk and
 * the list builders fill them), once a second -- how much room the original
 * view leaves, i.e. how far RECOMP_DRAW_DIST can go. Count offsets and their
 * capacities (entries) from the layout: +0x54 (512 x 8 B), +0x1058 (512 x
 * 8 B), +0x205C, +0x4060, +0x5068 (2048), +0x706C (512), +0x7874 (128),
 * +0x7A7C (64), +0x7B80 (256), +0x7F84.
 */
extern void sub_000D3740_gen(void);

void sub_000D3740(void)
{
    static int on = -1;
    static uint32_t peak[10];
    static DWORD t0;
    static const uint32_t off[10] = {0x54, 0x1058, 0x205C, 0x4060, 0x5068, 0x706C,
                                     0x7874, 0x7A7C, 0x7B80, 0x7F84};
    uint32_t self = g_ecx;
    int k;
    if (on < 0)
        on = getenv("RECOMP_DRAWLIST_STATS") != NULL;
    sub_000D3740_gen();
    if (self < 0x10000u)
        return;
    {
        /* the fullest list against its room (+0x7F84: room unknown) */
        static const uint32_t cap[9] = {512, 512, 2048, 1024, 2048, 512, 128, 64, 256};
        static DWORD said_at;
        static DWORD last_frame;
        float fill = 0.0f, before = s_dd_eff;
        dd_init();
        dd_perf_frame();
        /* after a pause in the lists (a load, a replay starting) start from
         * the original view and grow: the first frame of a new place at the
         * full distance ran the cell list full */
        if (GetTickCount() - last_frame > 1000u && s_dd_eff > 1.0f)
            s_dd_eff = 1.0f;
        last_frame = GetTickCount();
        for (k = 0; k < 9; k++) {
            float f = (float)MEM32(self + off[k]) / (float)cap[k];
            if (f > fill) fill = f;
        }
        /* shrink early (80%) and hard on an overflow, grow back slowly
         * (~20%/s) only with clear room (60%): growing 1% a frame overshot
         * into full lists again */
        if (s_dd_full || fill > 0.80f) {
            float floor_ = s_dd_mul < 1.0f ? s_dd_mul : 1.0f;   /* never below the original */
            float k = s_dd_full ? 0.85f : 0.95f;
            s_dd_eff = s_dd_eff * k < floor_ ? floor_ : s_dd_eff * k;
        }
        else if (fill < 0.60f && s_dd_eff < s_dd_mul)
            s_dd_eff = s_dd_eff * 1.003f > s_dd_mul ? s_dd_mul : s_dd_eff * 1.003f;
        s_dd_full_frames += s_dd_full != 0;
        s_dd_full = 0;
        if (s_dd_eff != before && GetTickCount() - said_at >= 1000) {
            said_at = GetTickCount();
            fprintf(stderr, "[DRAWDIST] view now x%.2f of x%.2f (fullest render list %.0f%%, %u frames with a full list so far)\n",
                    s_dd_eff, s_dd_mul, fill * 100.0f, s_dd_full_frames);
        }
    }
    if (!on)
        return;
    for (k = 0; k < 10; k++)
        if (MEM32(self + off[k]) > peak[k])
            peak[k] = MEM32(self + off[k]);
    if (GetTickCount() - t0 >= 1000) {
        fprintf(stderr, "[DRAWLIST] peak 54:%u 1058:%u 205C:%u 4060:%u 5068:%u 706C:%u 7874:%u 7A7C:%u 7B80:%u 7F84:%u\n",
                peak[0], peak[1], peak[2], peak[3], peak[4], peak[5], peak[6], peak[7], peak[8], peak[9]);
        memset(peak, 0, sizeof peak);
        t0 = GetTickCount();
    }
}

extern float ssx3_CamFovScale(void);

void sub_0024EA13(void)
{
    {
        /* RECOMP_PROJ_TRACE=1: each new (fovy, aspect, zn, zf) the game asks
         * for -- the near/far planes the draw distance work starts from. */
        static int on = -1, n;
        static uint32_t last[4];
        uint32_t a[4];
        int k;
        if (on < 0)
            on = getenv("RECOMP_PROJ_TRACE") != NULL;
        for (k = 0; k < 4; k++)
            a[k] = MEM32(g_esp + 8 + 4 * k);
        if (on && n < 64 && memcmp(a, last, sizeof a)) {
            float f[4];
            memcpy(f, a, sizeof f);
            memcpy(last, a, sizeof a);
            n++;
            fprintf(stderr, "[PROJ] t=%lu fovy %.4f (%.1f deg) aspect %.4f zn %.3f zf %.1f in-game %d caller %08X\n",
                    GetTickCount(), f[0], f[0] * 57.29578f, f[1], f[2], f[3], ssx3_InGame(),
                    MEM32(g_esp));
        }
    }
    float fk = ssx3_CamFovScale();
    if (fk != 1.0f && ssx3_InGame()) {   /* the race camera's speed FOV (camera_mode.c) */
        uint32_t bits = MEM32(g_esp + 8);
        float fovy;
        memcpy(&fovy, &bits, 4);
        fovy = 2.0f * atanf(tanf(fovy * 0.5f) * fk);
        memcpy(&bits, &fovy, 4);
        ST32(g_esp + 8, bits);
    }
    if (ssx3_WidescreenNow()) {
        uint32_t bits = MEM32(g_esp + 12);
        float aspect;
        memcpy(&aspect, &bits, 4);
        aspect *= ssx3_Aspect() * 0.75f;
        memcpy(&bits, &aspect, 4);
        ST32(g_esp + 12, bits);
    }
    sub_0024EA13_gen();
}

/*
 * The RefPack (EA QFS) decoder every unpacking path calls: (dst, src, 0),
 * cdecl, from sub_0017C840 / sub_0017C800. After it, an unpacked UI layout
 * can be adjusted before the game reads it: button_icons.c relabels Options:
 * Controller for SSX3NX_PS2_CONTROLS (it checks the chunk itself).
 */
extern void sub_0017C9C0_gen(void);
extern void ssx3_ControllerLayoutPatch(uint32_t dst, uint32_t size);

void sub_0017C9C0(void)
{
    uint32_t dst = MEM32(g_esp + 4), src = MEM32(g_esp + 8), size;
    uint8_t f = MEM8(src);
    /* the unpacked size from the header: big-endian, 4 bytes with flag 0x80,
     * else 3, after a compressed size when flag 0x01 is set. Read BEFORE
     * unpacking: a chunk unpacked in place (its packed copy at the end of
     * the destination) has its header overwritten by the output -- read
     * after, the size was garbage and the patch never ran. */
    if (f & 0x80)
        size = MEM8(src + 2 + (f & 1) * 4) << 24 | MEM8(src + 3 + (f & 1) * 4) << 16
             | MEM8(src + 4 + (f & 1) * 4) << 8 | MEM8(src + 5 + (f & 1) * 4);
    else
        size = MEM8(src + 2 + (f & 1) * 3) << 16 | MEM8(src + 3 + (f & 1) * 3) << 8
             | MEM8(src + 4 + (f & 1) * 3);
    sub_0017C9C0_gen();
    ssx3_ControllerLayoutPatch(dst, size);
}

/*
 * Debug quick start menu (RECOMP_DEBUG_MENU=1). Every retail build keeps
 * EA's developer "quick start" menu (game path, mode, event, track,
 * character, AI riders, playlist, "Real Front End"). The known Xbox PAL code
 * 0009C7C2 = 01 patches the immediate of `mov dword ptr [esi+0x18], 0` in
 * this title-screen handler (taken when the message id [obj+0x38] matches
 * the "tReal" hash) to 1. Recompiled, that byte is C code, so the wrapper
 * does the same: a sentinel in obj+0x18, the original handler, and if it
 * stored its 0, a 1 instead. Nothing in the handler reads +0x18.
 */
extern void sub_0009C7A0_gen(void);

void sub_0009C7A0(void)
{
    static int on = -1;
    uint32_t obj = MEM32(g_esp + 4), old = 0;
    if (on < 0) {
        const char *e = getenv("RECOMP_DEBUG_MENU");
        on = e && *e && *e != '0';
        if (on) {
            fprintf(stderr, "[DEBUGMENU] quick start menu enabled (0009C7C2 = 01)\n");
            fflush(stderr);
        }
    }
    if (on && obj >= 0x10000u) {
        old = MEM32(obj + 0x18);
        ST32(obj + 0x18, 0x5EADBEEFu);
    }
    sub_0009C7A0_gen();
    if (on && obj >= 0x10000u) {
        if (MEM32(obj + 0x18) == 0) {
            ST32(obj + 0x18, 1);
            fprintf(stderr, "[DEBUGMENU] title handler: quick start selected (obj %08X)\n", obj);
            fflush(stderr);
        } else if (MEM32(obj + 0x18) == 0x5EADBEEFu) {
            ST32(obj + 0x18, old);
        }
    }
}

/* In-game screen opener sub_000C4C20(type), cdecl: RECOMP_STATION_TRACE=1
 * logs each call with the type and the guest return addresses on the stack
 * (who opened it: 0x1F = "enter the lodge?"). */
extern void sub_000C4C20_gen(void);

static uint32_t s_station_id = 0xFFFFFFFFu;   /* the station whose gate the rider is at */

static const char *station_name(uint32_t id)
{
    static char buf[32];
    switch (id) {
    case 0x17: return "Green Base Station";
    }
    snprintf(buf, sizeof buf, "station %u", id);
    return buf;
}

void sub_000C4C20(void)
{
    static int on = -1;
    uint32_t type = MEM32(g_esp + 4);
    if (on < 0) on = getenv("RECOMP_STATION_TRACE") != NULL;
    if (type == 0x1F)
        log_msg(LOG_INFO, "PLAY", "at the lodge of %s: enter? (prompt)", station_name(s_station_id));
    else if (type == 0x21)
        log_msg(LOG_INFO, "PLAY", "at the transport of %s (prompt)", station_name(s_station_id));
    else
        log_msg(LOG_DEBUG, "PLAY", "in-game screen type 0x%X opened", type);
    if (on) {
        int k;
        fprintf(stderr, "[INGAMESCREEN] open 0x%X from", MEM32(g_esp + 4));
        for (k = 0; k < 24; k++) {
            uint32_t w = MEM32(g_esp + k * 4);
            if (w >= 0x00011000u && w < 0x00280000u)
                fprintf(stderr, " %08X", w);
        }
        fprintf(stderr, "\n");
        fflush(stderr);
    }
    sub_000C4C20_gen();
}

/*
 * Station gate objects (lodge / transport): sub_000D5A60 is their per-frame
 * method; +0x10 state (0 = rider at the gate -> prompt), +0x14 kind (0 =
 * lodge -> in-game screen 0x1F "enter the lodge?", 2 = screen 0x21),
 * +0x0C/+0x1C flags, +0x18 a station id. RECOMP_STATION_TRACE=1 logs each
 * object's fields whenever they change.
 */
extern void sub_000D5A60_gen(void);

void sub_000D5A60(void)
{
    static int on = -1;
    static uint32_t objs[16], last[16][4];
    static int n;
    uint32_t o = g_ecx;
    uint32_t before = o >= 0x10000u ? MEM32(o + 0x10) : 0;
    if (on < 0) on = getenv("RECOMP_STATION_TRACE") != NULL;
    if (o >= 0x10000u)
        s_station_id = MEM32(o + 0x18);   /* its prompt opens from inside this call */
    sub_000D5A60_gen();
    if (o >= 0x10000u) {
        uint32_t after = MEM32(o + 0x10), kind = MEM32(o + 0x14);
        /* 0 rider at the gate, 1 prompt up, 2 answered, 3 said no */
        if (after != before && after == 3 && before == 2)
            log_msg(LOG_INFO, "PLAY", "said no to the %s of %s", kind == 0 ? "lodge" : "transport",
                    station_name(MEM32(o + 0x18)));
    }
    if (on && o >= 0x10000u) {
        int i;
        uint32_t v[4] = {MEM32(o + 0x0C), MEM32(o + 0x10), MEM32(o + 0x14), MEM32(o + 0x18)};
        for (i = 0; i < n && objs[i] != o; i++)
            ;
        if (i == n && n < 16) { objs[n] = o; memset(last[n], 0xFF, sizeof last[n]); n++; }
        if (i < n && memcmp(last[i], v, sizeof v)) {
            memcpy(last[i], v, sizeof v);
            fprintf(stderr, "[STATION] obj %08X +0C %08X state %u kind %u id %08X +1C %02X\n",
                    o, v[0], v[1], v[2], v[3], MEM8(o + 0x1C));
            fflush(stderr);
        }
    }
}

/*
 * "Go to the frontend" (sub_000E1B90, this = app): builds the real frontend
 * only if app+0x60 is set, else EA's DebugMenu. A debug quick start leaves it
 * 0, so the lodge prompt's Yes (sub_000B58C0: frontend start screen
 * [0x36843C] = 0x27, end the event) came back to the DebugMenu. With the
 * debug menu on and a lodge pending, take the real frontend: it opens on the
 * lodge (sub_00080A70) and stays the frontend from then on.
 */
extern void sub_000E1B90_gen(void);

void sub_000E1B90(void)
{
    static int on = -1;
    uint32_t app = g_ecx;
    if (on < 0) {
        const char *e = getenv("RECOMP_DEBUG_MENU");
        on = e && *e && *e != '0';
    }
    if (on && app >= 0x10000u && !MEM8(app + 0x60) && MEM32(0x0036843Cu) == 0x27) {
        ST8(app + 0x60, 1);
        fprintf(stderr, "[DEBUGMENU] lodge requested: real frontend from now on\n");
        fflush(stderr);
    }
    sub_000E1B90_gen();
}

/*
 * 30 Hz mode. The app loop (sub_001AD880) renders after every 60 Hz update
 * unless app+0x38 is set; then it renders only once two updates have run --
 * exactly 30 FPS, the game logic still at 60. The in-game update
 * (sub_000CC8F0, this = the in-game state) sets it on every update: always
 * with more than one player (split screen), else when slot 6 of the table at
 * 0x3992D0 (sub_00148CB0(6)) reads above 0.9 -- which happens in stretches of
 * a course, e.g. Metro-City's glowing tunnel. A choice made for the console's
 * GPU (xemu shows the same drop). Cleared after the update, so the game
 * renders every update; RECOMP_FPS30=1 keeps the game's own choice. Each
 * change of the game's choice is logged as [FPS30].
 */
extern void sub_000CC8F0_gen(void);
extern void ssx3_CamPreUpdate(void);
extern void ssx3_CamPostUpdate(uint32_t state);

/*
 * Update / render split (SSX3NX_SPLIT_STATS=1, or with SSX3NX_CPU_STATS=1).
 *
 * The app loop sub_001AD880 calls the current state's vtable slot 0x14 (the
 * 60 Hz update) as many times as are due, then slot 0x18 (render) once. For
 * the in-game state (vtable 0x299D7C) those are sub_000CC8F0 and sub_000D3880.
 * Once a second, while in game, a [SPLIT] line gives the time inside each,
 * the rest of the game thread's wall time ("other": the app loop, waits for
 * vblank / the GPU, other threads holding the guest CPU) and the D3D kickoffs
 * (sub_002348D0 / sub_00234A10 / sub_00234AC0, with the time spent in them:
 * the PFB flush spin when SSX3NX_KICK_SPIN=1). Plain fprintf, so the lines
 * are kept at any RECOMP_LOG_LEVEL.
 */
static struct {
    int on;                               /* -1 unread */
    LONGLONG freq, t0;                    /* QPC ticks; t0 = start of this second */
    LONGLONG upd, ren, kick;              /* ticks inside each this second */
    LONGLONG upd_max, ren_max;
    unsigned nupd, nren, nkick, nkick_inline;
} s_split = { -1 };

static LONGLONG split_now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static int split_on(void)
{
    if (s_split.on < 0) {
        const char *e = getenv("SSX3NX_SPLIT_STATS");
        const char *c = getenv("SSX3NX_CPU_STATS");
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        s_split.freq = f.QuadPart > 0 ? f.QuadPart : 1;
        s_split.on = e ? (*e && *e != '0') : (c && *c && *c != '0');
    }
    return s_split.on;
}

/* After an update: print the second just finished. Only the game thread
 * runs the in-game update and render, so no locking. */
static void split_report(LONGLONG now)
{
    double ms = 1000.0 / (double)s_split.freq, wall, u, r, k, o;
    if (now - s_split.t0 < s_split.freq)
        return;
    if (!s_split.t0 || now - s_split.t0 > 3 * s_split.freq) {
        /* first update, or back in game after a menu / load: start afresh */
        s_split.t0 = now;
        s_split.upd = s_split.ren = s_split.kick = 0;
        s_split.upd_max = s_split.ren_max = 0;
        s_split.nupd = s_split.nren = s_split.nkick = s_split.nkick_inline = 0;
        return;
    }
    wall = (double)(now - s_split.t0) * ms;
    u = (double)s_split.upd * ms;
    r = (double)s_split.ren * ms;
    k = (double)s_split.kick * ms;
    o = wall - u - r;
    fprintf(stderr, "[SPLIT] %.2f s: %u updates %.2f ms avg (max %.2f), %u renders %.2f ms avg (max %.2f); "
            "ms/s update %.0f render %.0f other %.0f; per frame U %.1f R %.1f O %.1f ms; "
            "kicks %u (%u inline) %.2f ms\n",
            wall / 1000.0, s_split.nupd, s_split.nupd ? u / s_split.nupd : 0.0, (double)s_split.upd_max * ms,
            s_split.nren, s_split.nren ? r / s_split.nren : 0.0, (double)s_split.ren_max * ms,
            u * 1000.0 / wall, r * 1000.0 / wall, o * 1000.0 / wall,
            s_split.nren ? u / s_split.nren : 0.0, s_split.nren ? r / s_split.nren : 0.0,
            s_split.nren ? o / s_split.nren : 0.0,
            s_split.nkick, s_split.nkick_inline, k);
    {
        extern void ssx3_LockWaitReport(double ms_per_tick);
        ssx3_LockWaitReport(ms);
    }
    fflush(stderr);
    s_split.t0 = now;
    s_split.upd = s_split.ren = s_split.kick = 0;
    s_split.upd_max = s_split.ren_max = 0;
    s_split.nupd = s_split.nren = s_split.nkick = s_split.nkick_inline = 0;
}

/* The in-game render (vtable 0x299D7C slot 0x18): thiscall, returns a bool
 * in al that the app loop tests -- left as the original sets it. */
extern void sub_000D3880_gen(void);
static void fps_adapt_frame(double ren_ms);   /* RECOMP_FPS30=3, below */

/* What the game thread is in, for the guest profiler (guest_prof.c,
 * SSX3NX_GUEST_PROF): 0 other, 1 the in-game update, 2 the in-game render. */
volatile int g_ssx3_prof_phase;
extern void ssx3_GuestProfGameThread(void);

void sub_000D3880(void)
{
    LONGLONG t, d;
    split_on();                           /* reads the frequency */
    t = split_now();
    g_ssx3_prof_phase = 2;
    sub_000D3880_gen();
    g_ssx3_prof_phase = 0;
    d = split_now() - t;
    s_frame_busy_ms = s_frame_upd_ms + (double)d * 1000.0 / (double)s_split.freq;
    s_frame_upd_ms = 0.0;
    fps_adapt_frame((double)d * 1000.0 / (double)s_split.freq);
    if (s_split.on > 0) {
        s_split.ren += d;
        s_split.nren++;
        if (d > s_split.ren_max)
            s_split.ren_max = d;
    }
}

/*
 * RECOMP_FPS30 -- the in-game render rate:
 *   2  30 FPS in game, always (Switch default): app+0x38 set after every
 *      update, so the app loop renders once per two 60 Hz updates. Physics,
 *      controls and the clock stay at 60 Hz, as in the game's own split
 *      screen. Menus and the frontend keep 60.
 *   3  adaptive (Switch default): 30 as with 2, and 60 while one update
 *      plus one render fit in a 60 Hz frame (see fps_adapt_frame)
 *   1  the game's own choice (30 only in split screen and a few spots)
 *   0  60 always (the PC default): the flag is cleared after every update
 * With 2 and 3, the executor's flips are also paced to SSX3NX_RACE_FLIP_HZ
 * (default 30) while in game and to 60 elsewhere (nv2a_set_flip_hz,
 * xboxrecomp flip_pace), so frames leave at even 33.3 ms intervals.
 * RECOMP_FLIP_HZ=0 leaves the pacing off entirely.
 */
extern void nv2a_set_flip_hz(double hz);
extern void (*nv2a_flip_hook)(double interval_s, double slept_s);

static int fps30_mode(void)
{
    static int m = -1;
    if (m < 0) {
        const char *e = getenv("RECOMP_FPS30");
#if defined(__SWITCH__)
        m = e && *e ? atoi(e) : 3;
#else
        m = e && *e ? atoi(e) : 0;
#endif
        if (m < 0 || m > 3)
            m = 0;
    }
    return m;
}

/*
 * Adaptive 30/60 (RECOMP_FPS30=3). The race renders at 30 (app+0x38 set,
 * flips paced to 30) and goes up to 60 when, for SSX3NX_FPS60_HOLD seconds
 * (default 2) in a row:
 *   - one 60 Hz update plus one render on the game thread (smoothed) come
 *     under SSX3NX_FPS60_WORK ms (default 14 of the 16.7 ms frame; the
 *     executor and the GPU need some of the rest),
 *   - the game itself is not asking for 30 (split screen, the stretches it
 *     drops on the console too), and
 *   - the dynamic view is at the full setting (not pulled in for 30).
 * At 60, a flip that leaves over 20.5 ms after the one before is a miss
 * (whatever was late: the game, the executor or a GPU wait); each scores 1
 * and the score fades 5% a frame, so two misses close together (score over
 * SSX3NX_FPS60_MISS, default 1.5) drop the race back to 30 at once. The
 * executor and the GPU can't be timed from the game thread at 30, so going
 * up is partly a trial: after a stint at 60 under 5 s the wait before the
 * next try doubles (2, 4, 8, 16, 30 s); a stint over 20 s resets it to 2 s.
 * Each change is logged as [FPS60].
 */
static volatile unsigned s_fps_late;     /* executor: late flips at 60 in game */
static volatile int s_fps_game30;        /* game thread: the game's own choice is 30 */
static double s_fps_upd_ema;             /* game thread: ms per in-game update */

/* After each paced flip (executor thread): the flip rate for where the game
 * is -- 30 in game (60 while adaptive says so), 60 elsewhere. Taken by
 * flip_pace at the next flip. */
static void flip_rate_hook(double interval_s, double slept_s)
{
    static double race_hz = -1.0, cur = -1.0;
    static int settle;
    double want;
    int in_game = ssx3_InGame();
    (void)slept_s;
    if (race_hz < 0.0) {
        const char *e = getenv("SSX3NX_RACE_FLIP_HZ");
        race_hz = e && *e ? atof(e) : 30.0;
        if (race_hz < 10.0 || race_hz > 240.0)
            race_hz = 30.0;
    }
    if (settle > 0)
        settle--;                         /* the flips after a rate change start a fresh grid */
    else if (in_game && cur == 60.0 && s_fps_at60 && interval_s > 0.0205)
        s_fps_late++;
    want = !in_game ? 60.0 : fps30_mode() == 3 && s_fps_at60 ? 60.0 : race_hz;
    if (want != cur) {
        int quiet = fps30_mode() == 3 && in_game && cur > 0.0;   /* logged as [FPS60] */
        cur = want;
        settle = 2;
        nv2a_set_flip_hz(want);
        if (!quiet) {
            fprintf(stderr, "[FPS30] flips paced to %.0f Hz (%s)\n", want, want == 60.0 ? "menus" : "in game");
            fflush(stderr);
        }
    }
}

static double fps_env(const char *name, double def, double lo, double hi)
{
    const char *e = getenv(name);
    double v = e && *e ? atof(e) : def;
    return v < lo || v > hi ? def : v;
}

/* After each in-game render (game thread); ren_ms = that render's time. */
static void fps_adapt_frame(double ren_ms)
{
    static double work_ms = -1.0, miss_max, hold_s, ren_ema, score, cooldown = 2.0;
    static LONGLONG last, ok_from, at60_from;
    static unsigned late_seen, tries, drops;
    LONGLONG now;
    double dt, work60, f;
    unsigned late;
    if (fps30_mode() != 3)
        return;
    if (work_ms < 0.0) {
        work_ms = fps_env("SSX3NX_FPS60_WORK", 14.0, 4.0, 16.6);
        miss_max = fps_env("SSX3NX_FPS60_MISS", 1.5, 0.5, 20.0);
        hold_s = fps_env("SSX3NX_FPS60_HOLD", 2.0, 0.2, 60.0);
        fprintf(stderr, "[FPS60] adaptive 30/60 in races (RECOMP_FPS30=3): up to 60 when update + render "
                "stay under %.1f ms for %.1f s, back to 30 on missed flips\n", work_ms, hold_s);
    }
    f = (double)s_split.freq;
    now = split_now();
    dt = last ? (double)(now - last) / f : 0.0;
    last = now;
    late = s_fps_late - late_seen;
    late_seen += late;
    if (dt <= 0.0 || dt > 0.25) {         /* a load, a pause, a replay starting: measure afresh */
        ren_ema = 0.0;
        score = 0.0;
        ok_from = 0;
        return;
    }
    ren_ema = ren_ema > 0.0 ? ren_ema * 0.9 + ren_ms * 0.1 : ren_ms;
    work60 = s_fps_upd_ema + ren_ema;
    if (s_fps_at60) {
        double stint = (double)(now - at60_from) / f;
        score = score * 0.95 + (double)late;
        if (!s_fps_game30 && score <= miss_max)
            return;
        if (!s_fps_game30)
            cooldown = stint < 5.0 ? (cooldown * 2.0 > 30.0 ? 30.0 : cooldown * 2.0)
                     : stint > 20.0 ? 2.0 : cooldown;
        s_fps_at60 = 0;
        drops++;
        score = 0.0;
        ok_from = 0;
        fprintf(stderr, "[FPS60] t=%lu back to 30 after %.1f s at 60 (%s; update %.1f + render %.1f ms); "
                "next try after %.0f s (%u tries, %u drops)\n",
                GetTickCount(), stint, s_fps_game30 ? "the game asks for 30" : "missed flips",
                s_fps_upd_ema, ren_ema, cooldown, tries, drops);
        fflush(stderr);
        return;
    }
    if (s_fps_game30 || work60 >= work_ms || (s_dd_min > 0.0f && s_dd_perf < 0.999f)) {
        ok_from = 0;
        return;
    }
    if (!ok_from)
        ok_from = now;
    if ((double)(now - ok_from) / f < (hold_s > cooldown ? hold_s : cooldown))
        return;
    s_fps_at60 = 1;
    tries++;
    at60_from = now;
    score = 0.0;
    fprintf(stderr, "[FPS60] t=%lu up to 60 (update %.1f + render %.1f = %.1f ms, view x%.2f)\n",
            GetTickCount(), s_fps_upd_ema, ren_ema, work60, s_dd_eff * s_dd_perf);
    fflush(stderr);
}

static void fps30_install_pacing(void)
{
    static int done;
    const char *e;
    if (done)
        return;
    done = 1;
    e = getenv("RECOMP_FLIP_HZ");
    if (fps30_mode() >= 2 && !(e && e[0] == '0' && !e[1]))
        nv2a_flip_hook = flip_rate_hook;
}

/* Split screen (co-op races): the player count the race update sees
 * (self+0x84 -> +0x10, as [FPS30] logs it), refreshed every race update.
 * In widescreen each viewport's 2D (HUD, the per-view colour overlays) is
 * half the screen wide, so vkr_backend.c took it for HUD pieces and squeezed
 * it into the 4:3 middle, anchored to an edge: a quarter-wide band of the
 * overlay straddled the split. With two or more players all 2D is stretched
 * whole instead (keep_edges 2), like the stretched menus. */
static volatile uint32_t s_race_players, s_race_players_t;
int ssx3_SplitScreen(void)
{
    return s_race_players > 1u && GetTickCount() - s_race_players_t < 500u && ssx3_InGame();
}

static void split_players_note(uint32_t self)
{
    static uint32_t last = 0xFFFFFFFFu;
    uint32_t players = 0;
    if (self >= 0x10000u && MEM32(self + 0x84) >= 0x10000u)
        players = MEM32(MEM32(self + 0x84) + 0x10);
    if (players > 8u)
        players = 0;                      /* not a count: ignore */
    s_race_players = players;
    s_race_players_t = GetTickCount();
    if (players != last) {
        fprintf(stderr, "[SPLIT] players %u%s\n", players,
                players > 1u ? " -- split screen: 2D stretched whole" : "");
        fflush(stderr);
        last = players;
    }
}

void sub_000CC8F0(void)
{
    static int last = -1;
    uint32_t self = g_ecx, app;
    int want, mode = fps30_mode();
    LONGLONG t0, t1;
    fps30_install_pacing();
    ssx3_GuestProfGameThread();           /* SSX3NX_GUEST_PROF: starts the sampler once */
    split_on();
    t0 = split_now();
    g_ssx3_prof_phase = 1;
    ssx3_CamPreUpdate();                  /* the modern race camera: camera_mode.c */
    sub_000CC8F0_gen();
    ssx3_CamPostUpdate(self);
    split_players_note(self);
    g_ssx3_prof_phase = 0;
    t1 = split_now();
    s_frame_upd_ms += (double)(t1 - t0) * 1000.0 / (double)s_split.freq;
    {
        double u = (double)(t1 - t0) * 1000.0 / (double)s_split.freq;
        if (u < 250.0)
            s_fps_upd_ema = s_fps_upd_ema > 0.0 ? s_fps_upd_ema * 0.9 + u * 0.1 : u;
    }
    if (s_split.on > 0) {
        LONGLONG d = t1 - t0;
        s_split.upd += d;
        s_split.nupd++;
        if (d > s_split.upd_max)
            s_split.upd_max = d;
        split_report(t1);
    }
    {
        extern void ssx3_BoostProbeTick(void);   /* SSX3NX_BOOST_PROBE (game_state.c) */
        ssx3_BoostProbeTick();
    }
    app = MEM32(0x003A930Cu);
    if (app < 0x10000u)
        return;
    want = MEM8(app + 0x38) != 0;
    s_fps_game30 = want;
    if (want != last) {
        uint32_t players = 0;
        if (self >= 0x10000u && MEM32(self + 0x84) >= 0x10000u)
            players = MEM32(MEM32(self + 0x84) + 0x10);
        fprintf(stderr, "[FPS30] t=%lu game wants %s (players %u)%s\n",
                GetTickCount(), want ? "30 Hz" : "60 Hz", players,
                mode == 2 ? " -- 30 Hz in game (RECOMP_FPS30=2)"
                : mode == 3 ? (want ? " -- 30 Hz (adaptive)" : " -- adaptive 30/60 (RECOMP_FPS30=3)")
                          : want && mode == 0 ? " -- overridden, rendering at 60" : "");
        fflush(stderr);
        last = want;
    }
    if (mode == 2)
        ST8(app + 0x38, 1);
    else if (mode == 3)
        ST8(app + 0x38, want || !s_fps_at60);
    else if (mode == 0)
        ST8(app + 0x38, 0);
}

/*
 * D3D's pushbuffer kick (XDK D3D section), as in NBA Street Vol. 2 (NBASV2NX
 * 42b5fcd) with SSX 3's device layout. The device is [0x24B0D8]; the NV2A's
 * registers are [dev+0x1C18], the DMA put register [[dev+0x1C10]+0x40].
 *   sub_002348D0  the bare flush (from MakeSpace sub_00234BE0 and others):
 *                 sfence; [regs+0x100410] |= 0x10000; spin until bit 16 clears
 *   sub_00234A10  KickOff (thiscall, ecx = dev): unless [dev+8] & 0x2000, the
 *                 flush, then PUT = ([dev+8] & 4 ? [dev+0x76C] : [dev])
 *                 & 0x0FFFFFFF; if [0x24AC30] != 0 also waits for idle
 *                 (sub_0022FE30 until 0) and sets [dev+8] |= 0x2000
 *   sub_00234AC0  the same kick, then always waits for idle
 *
 * The flush bit is the write-combine flush of the pushbuffer before PUT
 * moves, and nothing clears it but the toolkit's ACK thread
 * (xbox_memory_layout.c nv2a_reg_ack_thread): it polls every 20 us while
 * kickoffs keep coming and sleeps 1 ms at a time once they are more than 2 ms
 * apart, and the spin's loop-head yield can hand the guest CPU to another
 * thread meanwhile. In NBASV2NX that spin was half the GAME thread's [HOTPC]
 * samples; answering it inline took matches from 41-48 to 48.5-50.9 FPS.
 * The handshake carries no data, so it is answered here: a full barrier (what
 * sfence + the register round trip gave: the pushbuffer words are visible to
 * the executor before the PUT store) and no spin. The bit is never set, so
 * the ACK thread has nothing to race with. The [dev+8] & 0x2000 path and the
 * [0x24AC30] wait-for-idle path of KickOff run the original.
 * SSX3NX_KICK_SPIN=1 runs all three originals.
 * All three: no stack arguments, plain ret.
 */
extern void sub_002348D0_gen(void);
extern void sub_00234A10_gen(void);
extern void sub_00234AC0_gen(void);
extern void sub_0022FE30(void);

static int kick_spin(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("SSX3NX_KICK_SPIN");
        v = e && *e == '1';
        fprintf(stderr, "[KICK] D3D kickoff flush %s\n",
                v ? "spins on the PFB bit (SSX3NX_KICK_SPIN=1, original)" : "answered inline (no spin)");
        fflush(stderr);
    }
    return v;
}

/* An original kick, timed for [SPLIT]. */
static void kick_orig(void (*fn)(void))
{
    LONGLONG t;
    if (!split_on()) {
        fn();
        return;
    }
    t = split_now();
    fn();
    s_split.kick += split_now() - t;
    s_split.nkick++;
}

/* The flush, leaving eax / ecx as the original does. */
static void kick_flush(void)
{
#if defined(_MSC_VER)
    MemoryBarrier();
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
    g_eax = MEM32(MEM32(0x24B0D8) + 0x1C18);
    g_ecx = MEM32(g_eax + 0x100410) | 0x10000u;
    if (s_split.on > 0) {
        s_split.nkick++;
        s_split.nkick_inline++;
    }
}

void sub_002348D0(void)
{
    if (kick_spin()) { kick_orig(sub_002348D0_gen); return; }
    kick_flush();
    g_esp += 4;
}

void sub_00234A10(void)
{
    uint32_t dev = g_ecx, fl, put;
    if (kick_spin() || dev < 0x10000u || MEM32(0x24AC30) != 0) { kick_orig(sub_00234A10_gen); return; }
    fl = MEM32(dev + 8);
    if (fl & 0x2000u) { kick_orig(sub_00234A10_gen); return; }
    put = ((fl & 4u) ? MEM32(dev + 0x76C) : MEM32(dev)) & 0x0FFFFFFFu;
    kick_flush();
    g_ecx = MEM32(dev + 0x1C10);
    ST32(g_ecx + 0x40, put);
    g_eax = 0;                                              /* [0x24AC30] */
    g_edx = put;
    g_esp += 4;
}

void sub_00234AC0(void)
{
    uint32_t dev = g_ecx, fl, put;
    if (kick_spin() || dev < 0x10000u) { kick_orig(sub_00234AC0_gen); return; }
    fl = MEM32(dev + 8);
    if (fl & 0x2000u) { kick_orig(sub_00234AC0_gen); return; }
    put = ((fl & 4u) ? MEM32(dev + 0x76C) : MEM32(dev)) & 0x0FFFFFFFu;
    kick_flush();
    g_ecx = MEM32(dev + 0x1C10);
    ST32(g_ecx + 0x40, put);
    do {                                                    /* until idle, as the original */
        RECOMP_LOOP_YIELD();
        PUSH32(g_esp, 0x00234B25u);
        sub_0022FE30();
    } while (g_eax != 0);
    g_esp += 4;
}

/*
 * Money for testing (RECOMP_MONEY_CHEAT=1, a launcher option): each Home
 * press adds 200,000 to player 1's cash. Not F10: many keyboards send volume
 * up from it unless Fn is held, and the desktop takes that.
 *
 * Cash is per rider: records of 0xF88 bytes from 0x3474B4, indexed by
 * slot * 10 + rider, +0 the spendable cash (the lodge shows it, buying
 * attributes takes from it: sub_0004E570), +4 the career total earned. The
 * player's slot and rider come from its profile record, as in the game's
 * own add-cash path sub_0004E120 -> sub_0004E0D0: record = [0x346400 +
 * player * 4] * 32 + 0x345948, slot = +0x10 & 1 (+0x0C == -1: no profile),
 * rider = the signed byte at +0x14. Only the spendable cash is raised, so the
 * career total stays what was earned.
 *
 * Checked in the app's per-frame step sub_001AD870 (thiscall, ecx = the app,
 * left untouched), on the game's main thread, so the write never meets the
 * game's own buying or earning. It is called from inside the app loop
 * sub_001AD880 and the runner sub_001ADAC0; a check at sub_001AD880's own
 * entry ran only once, since that function is the loop.
 */
extern void sub_001AD870_gen(void);
extern int xbox_FramebufferKeyPresses(int vk);

#define MONEY_KEY    0x24                /* VK_HOME */
#define MONEY_AMOUNT 200000

/* Player 1's cash record (0 when there is no profile or rider yet). */
static uint32_t player_cash_va(int *rider_out)
{
    uint32_t rec = MEM32(0x00346400u) * 32u + 0x00345948u;
    int slot, rider;
    if (MEM32(rec + 0x0C) == 0xFFFFFFFFu)
        return 0;
    slot = (int)(MEM32(rec + 0x10) & 1u);
    rider = (int)(int8_t)MEM8(rec + 0x14);
    if (rider < 0 || rider > 9)
        return 0;
    if (rider_out)
        *rider_out = rider;
    return 0x003474B4u + (uint32_t)(slot * 10 + rider) * 0xF88u;
}

static int s_money_key_pending;          /* the next change is the money key's */

static void money_add(int amount)
{
    uint32_t cash_va = player_cash_va(NULL);
    int64_t cash;
    if (!cash_va) {
        log_msg(LOG_INFO, "PLAY", "money key: no player profile or rider yet, nothing added");
        return;
    }
    cash = (int64_t)(int32_t)MEM32(cash_va) + amount;
    if (cash > INT32_MAX)
        cash = INT32_MAX;
    ST32(cash_va, (uint32_t)(int32_t)cash);
    s_money_key_pending = 1;
}

/* B8: player 1's cash, once a frame -- every change with the screen it
 * happened on (a drop in the lodge is a purchase). A different rider or
 * profile only moves the baseline. */
static const char *screen_name_now(void);
static void money_watch(void)
{
    static uint32_t last_va;
    static int32_t last, run_gain;   /* cash picked up in game, said once out of it */
    int rider = -1;
    uint32_t va = player_cash_va(&rider), app = MEM32(0x003A930Cu),
             st = app >= 0x10000u ? MEM32(app + 4) : 0;
    int ingame = st >= 0x10000u && MEM32(st) == 0x00299D7Cu;
    int32_t now;
    if (run_gain && (!ingame || !va)) {
        log_msg(LOG_INFO, "PLAY", "picked up %d on the mountain (money now %d)", run_gain, last);
        run_gain = 0;
    }
    if (!va) {
        last_va = 0;
        return;
    }
    now = (int32_t)MEM32(va);
    if (va != last_va) {
        last_va = va;
        last = now;
        return;
    }
    if (now == last)
        return;
    if (s_money_key_pending)
        log_msg(LOG_INFO, "PLAY", "money key: %+d, now %d", now - last, now);
    else if (ingame) {
        run_gain += now - last;
        log_msg(LOG_DEBUG, "PLAY", "money %d -> %d (%+d) in game", last, now, now - last);
    } else
        log_msg(LOG_INFO, "PLAY", "%s %d (money %d -> %d, %s)", now < last ? "spent" : "got",
                now < last ? last - now : now - last, last, now, screen_name_now());
    s_money_key_pending = 0;
    last = now;
}

void sub_001AD870(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_MONEY_CHEAT");
        on = e && *e && *e != '0';
        if (on) {
            log_msg(LOG_INFO, "SETTINGS", "money key armed: Home adds %d to player 1's cash", MONEY_AMOUNT);
        }
    }
    if (on) {
        int presses = xbox_FramebufferKeyPresses(MONEY_KEY);
        while (presses-- > 0)
            money_add(MONEY_AMOUNT);
    }
    sub_001AD870_gen();
    money_watch();
}

/*
 * RECOMP_ACTION_TRACE=1: EA's action-map queries -- sub_001B1460 (bool:
 * is action N active) and sub_001B1410 (float: action N's value), both
 * thiscall (this = map definition) with (input state, action id). Once a
 * second each distinct action id queried, with how often and its last
 * non-zero result -- which inputs a screen reads and whether a press
 * reaches them.
 */
extern void sub_001B1460_gen(void);
extern void sub_001B1410_gen(void);
static int s_act_on = -1;
static struct { uint32_t act, state; unsigned n, hits; float last; int isf; } s_act[64];
static int s_nact;
static DWORD s_act_t;

static void act_note(uint32_t state, uint32_t act, float v, int isf)
{
    int i;
    DWORD now = GetTickCount();
    for (i = 0; i < s_nact && !(s_act[i].act == act && s_act[i].isf == isf && s_act[i].state == state); i++)
        ;
    if (i == s_nact && s_nact < 64) {
        s_act[i].act = act; s_act[i].isf = isf; s_act[i].state = state;
        s_act[i].n = s_act[i].hits = 0; s_act[i].last = 0; s_nact++;
    }
    if (i < s_nact) {
        s_act[i].n++;
        if (v != 0.0f) { s_act[i].hits++; s_act[i].last = v; }
    }
    if (now - s_act_t >= 1000) {
        s_act_t = now;
        fprintf(stderr, "[ACTION]");
        for (i = 0; i < s_nact; i++)
            fprintf(stderr, " %s%X@%08X x%u hit%u(%g)", s_act[i].isf ? "f" : "b", s_act[i].act,
                    s_act[i].state, s_act[i].n, s_act[i].hits, s_act[i].last);
        fprintf(stderr, "\n");
        fflush(stderr);
        s_nact = 0;
    }
}

void sub_001B1460(void)
{
    uint32_t state = MEM32(g_esp + 4), act = MEM32(g_esp + 8);
    if (s_act_on < 0) s_act_on = getenv("RECOMP_ACTION_TRACE") != NULL;
    sub_001B1460_gen();
    if (s_act_on) act_note(state, act, (float)g_eax, 0);
}

void sub_001B1410(void)
{
    uint32_t state = MEM32(g_esp + 4), act = MEM32(g_esp + 8);
    if (s_act_on < 0) s_act_on = getenv("RECOMP_ACTION_TRACE") != NULL;
    sub_001B1410_gen();
    if (s_act_on) {
        /* the float result is st(0) on the x87 stack (not popped) */
        act_note(state, act, (float)g_fp_stack[g_fp_top & 7], 1);
    }
}

extern void sub_001F8760_gen(void);
int ssx3_lensfx_nowait;

void sub_001F8760(void)
{
    if (ssx3_lensfx_nowait)
        ST8(g_esp + 16, 0);
    sub_001F8760_gen();
}

/*
 * EA job queues (RECOMP_JOB_TRACE=1): the 43% race-load stall leaves a
 * world-stream job unrun with every worker asleep. The queue is
 * {count +0, flags +4, head +8, tail +0xC, compare fn +0x10, ctx +0x14,
 * RTL_CRITICAL_SECTION +0x18}; sub_0017BE60(queue, job) inserts in priority
 * order, sub_0017BDA0(queue) pops the head. Each call goes into a ring that
 * every thread dump prints (ssx3_JobTraceDump), so a stall shows its last
 * few thousand queue operations.
 */
typedef struct { DWORD ms, tid; uint32_t op, queue, job, prio, count; } JobEv;
#define JOB_RING 4096
static JobEv s_jobs[JOB_RING];
static volatile LONG s_job_n;
static int s_job_on = -1;

static void job_note(uint32_t op, uint32_t queue, uint32_t job)
{
    LONG i;
    if (s_job_on < 0)
        s_job_on = getenv("RECOMP_JOB_TRACE") != NULL;
    if (!s_job_on)
        return;
    i = InterlockedIncrement(&s_job_n) - 1;
    s_jobs[i % JOB_RING].ms    = GetTickCount();
    s_jobs[i % JOB_RING].tid   = GetCurrentThreadId();
    s_jobs[i % JOB_RING].op    = op;
    s_jobs[i % JOB_RING].queue = queue;
    s_jobs[i % JOB_RING].job   = job;
    s_jobs[i % JOB_RING].prio  = job ? MEM8(job + 0x11) : 0xFFFFFFFFu;
    s_jobs[i % JOB_RING].count = queue ? MEM32(queue) : 0;
}

void ssx3_JobTraceDump(void)
{
    LONG n = s_job_n, i, first;
    if (s_job_on <= 0 || n == 0)
        return;
    first = n > JOB_RING ? n - JOB_RING : 0;
    fprintf(stderr, "[JOBS] last %ld of %ld queue operations (ms tid op queue job prio count):\n",
            n - first, n);
    for (i = first; i < n; i++) {
        const JobEv *e = &s_jobs[i % JOB_RING];
        fprintf(stderr, "[JOB] %lu %lu %s %08X %08X %u %u\n", e->ms, e->tid,
                e->op == 1 ? "ins" : e->op == 2 ? "pop" : "pop0",
                e->queue, e->job, e->prio, e->count);
    }
    fflush(stderr);
}

extern void sub_0017BE60_gen(void);
extern void sub_0017BDA0_gen(void);

void sub_0017BE60(void)
{
    uint32_t queue = MEM32(g_esp + 4), job = MEM32(g_esp + 8);
    sub_0017BE60_gen();
    job_note(1, queue, job);
}

void sub_0017BDA0(void)
{
    uint32_t queue = MEM32(g_esp + 4);
    sub_0017BDA0_gen();
    job_note(g_eax ? 2 : 3, queue, g_eax);
}

/*
 * World streamer slot check (sub_0020CAB0(i), thiscall: ecx = streamer,
 * [esp+4] = slot): returns [this + i*24 + 0x3EC] == 3. Crashes 3 runs in 6
 * (with RECOMP_BLOCK_TRACE on) with i = 0x171B2880 -- a garbage slot index
 * from the streamer's own lists; the 43% load stall is the same object.
 * RECOMP_STREAM_CHECK=1: an index past MAX_SLOTS is logged with the guest
 * call chain and the object, and answered "not ready" (0) instead of read.
 */
/* D3D's gamma-ramp upload (SetGammaRamp's hardware half, from the vblank
 * path and the display reset): 256 R, then G, then B bytes at [esp+4],
 * written through the NV2A's VGA palette port, which our MMIO does not keep.
 * Hand the ramp to the presenter (toolkit fb_gamma.c), then run the
 * original. SSX 3's ramp darkens the mid-tones; without it the picture is
 * washed out next to the console. */
extern void sub_00239B76_gen(void);
extern void xbox_FramebufferSetGammaRamp(const uint8_t *r, const uint8_t *g, const uint8_t *b);

void sub_00239B76(void)
{
    uint32_t ramp = MEM32(g_esp + 4);
    if (ramp) {
        const uint8_t *p = (const uint8_t *)XBOX_PTR(ramp);
        xbox_FramebufferSetGammaRamp(p, p + 256, p + 512);
    }
    sub_00239B76_gen();
}

/* Called by the guards tools/gen_guards.py puts into the lifted code: a
 * guest object was found torn down mid-function and the guard took the
 * function's own exit. Logged a few times per site, so a guard that fires
 * every frame cannot flood the log. */
/* The calling guest thread's call chain, best effort: words on its stack
 * that point just past a call instruction in the title's code. */
static void guest_stack_scan(const char *tag)
{
    char buf[512];
    size_t len = 0;
    uint32_t sp = g_esp, a;
    int found = 0;
    buf[0] = 0;
    for (a = sp; a < sp + 0x800 && found < 16; a += 4) {
        uint32_t v = MEM32(a);
        if (v < 0x00011006u || !RECOMP_ICALL_IS_CODE(v))
            continue;
        if (MEM8(v - 5) == 0xE8 || MEM8(v - 2) == 0xFF || MEM8(v - 3) == 0xFF || MEM8(v - 6) == 0xFF) {
            int w = snprintf(buf + len, sizeof buf - len, " %08X", v);
            if (w < 0 || (size_t)w >= sizeof buf - len)
                break;
            len += (size_t)w;
            found++;
        }
    }
    log_msg(LOG_WARN, tag, "  guest call chain (esp %08X):%s", sp, buf);
}

void ssx3_LogGuestChain(const char *tag)
{
    guest_stack_scan(tag);
}

/* Pointer checks for gen_guards: a live object is at a mapped guest address
 * (low RAM or the contiguous window), its vtable lies in the game image and
 * the slot called is code. A freed one reads back as 0 or wild values. */
static int ptr_ok(uint32_t p)
{
    /* The whole 64 MB contiguous window, not just the bump arena's high-water
     * mark: blocks placed at a fixed physical address (MmAllocateContiguous-
     * MemoryEx with a range) lie above it, and live widgets there (805F1F00,
     * 8132D900) were taken for freed ones. */
    if (p & 3)
        return 0;
    if (p >= 0x00010000u && p < 0x04000000u)
        return 1;
    return p >= 0x80000000u && p < 0x84000000u;
}

int ssx3_CodeOk(uint32_t va)
{
    return va >= 0x00011000u && RECOMP_ICALL_IS_CODE(va);
}

int ssx3_CallOk(uint32_t obj, uint32_t slot)
{
    uint32_t vt;
    if (!ptr_ok(obj))
        return 0;
    vt = MEM32(obj);
    if (vt < 0x00011000u || vt >= 0x00400000u || (vt & 3))
        return 0;
    return ssx3_CodeOk(MEM32(vt + slot));
}

/* sub_00205770's list: its owner (+0x5C) and the owner's handler (+0xD0),
 * called through vtable slot `slot`. */
int ssx3_ListOwnerOk(uint32_t list, uint32_t slot)
{
    uint32_t owner;
    if (!ptr_ok(list))
        return 0;
    owner = MEM32(list + 0x5C);
    return ptr_ok(owner) && ssx3_CallOk(MEM32(owner + 0xD0), slot);
}

/* sub_00097B30's screen manager (gen_guards): handler+0x10 = the manager,
 * [manager] = its screen table, table vtable +0xC opens a screen, +0x10 goes
 * back to one. Returns 0 to let the game use its own (good) manager, or a
 * manager recorded earlier when the handler's is stale (event 6 only). */
uint32_t ssx3_ScreenMgr(uint32_t handler, uint32_t item, int event)
{
    static uint32_t good;
    static int said, traced;
    uint32_t mgr = MEM32(handler + 0x10);
    uint32_t tab = ptr_ok(mgr) ? MEM32(mgr) : 0;
    int ok = tab && ssx3_CallOk(tab, 0xC) && ssx3_CallOk(tab, 0x10);
    if (traced < 12 || (!ok && traced < 24)) {
        traced++;
        log_msg(LOG_INFO, "UI", "item handler %08X (vt %08X) event %d, target screen %u: manager %08X, "
                "table %08X (vt %08X)%s", handler, MEM32(handler), event,
                ptr_ok(item) ? MEM32(item + 0x18) : 0, mgr, tab, tab && ptr_ok(tab) ? MEM32(tab) : 0,
                ok ? "" : " -- not a live screen table");
    }
    if (ok) {
        good = mgr;
        return 0;
    }
    if (event != 6 || !good || good == mgr)
        return 0;
    if (said++ < 4)
        log_msg(LOG_WARN, "UI", "Back from screen handler %08X: its manager %08X is stale; went back "
                "through manager %08X (the one that opened it)", handler, mgr, good);
    return good;
}

/* esp, esi, ebx, edi around the list's "item activated" call (gen_guards
 * _ESP_SAVE / _ESP_FIX). The frontend runs on the game thread only. */
static uint32_t s_list_regs[4];

void ssx3_ListRegsSave(uint32_t sp, uint32_t si, uint32_t bx, uint32_t di)
{
    s_list_regs[0] = sp; s_list_regs[1] = si; s_list_regs[2] = bx; s_list_regs[3] = di;
}

uint32_t ssx3_ListSaved(int k)
{
    return s_list_regs[k & 3];
}

/* 1: put the saved registers back (they differ from what the handler left). */
int ssx3_ListRegsFix(uint32_t sp, uint32_t si, uint32_t bx, uint32_t di)
{
    static int said;
    uint32_t want = s_list_regs[0];
    if (!want)
        return 0;
    if (want - sp > 0x100u && sp - want > 0x100u)
        return 0;                         /* not this call's: leave it */
    if (sp == want && si == s_list_regs[1] && bx == s_list_regs[2] && di == s_list_regs[3])
        return 0;
    if (said++ < 4)
        log_msg(LOG_WARN, "GUARD", "002059E7: the list's item handler came back unbalanced (esp %+d, "
                "esi %08X->%08X, ebx %08X->%08X, edi %08X->%08X; calls skipped inside it); "
                "registers put back", (int)(sp - want), s_list_regs[1], si, s_list_regs[2], bx,
                s_list_regs[3], di);
    return 1;
}

/* gen_guards' check in sub_00178BD0: a file name that starts with a control
 * character. Returns 1 to fail the open. */
int ssx3_BadFileName(uint32_t name)
{
    static volatile unsigned n;
    unsigned k = n++;
    if (k < 2) {
        log_msg(LOG_WARN, "FILE", "refused a file request for a name read out of cleared memory "
                "(first bytes %02X %02X %02X %02X), failed without opening it",
                MEM8(name), MEM8(name + 1), MEM8(name + 2), MEM8(name + 3));
        guest_stack_scan("FILE");
    } else if (k == 100 || k == 10000) {
        log_msg(LOG_WARN, "FILE", "%u such requests refused so far: something is retrying it", k);
        guest_stack_scan("FILE");
    }
    return 1;
}

void ssx3_GuardHit(uint32_t site, uint32_t obj)
{
    static uint32_t sites[8];
    static unsigned counts[8];
    unsigned i;
    for (i = 0; i < 8 && sites[i] && sites[i] != site; i++)
        ;
    if (i == 8)
        return;
    sites[i] = site;
    if (counts[i]++ < 4) {
        /* who cleared it? a GPU surface the executor drew or cleared into
         * that covers the object (it runs a frame or so behind the game) */
        extern int xbox_Nv2aSurfaceCovering(uint32_t va, uint32_t *base, uint32_t *bytes,
                                            char *kind, uint32_t *ago_ms);
        uint32_t sb, sn, ago;
        char kind;
        log_msg(LOG_WARN, "GUARD", "%08X: object %08X found cleared (its vtable / owner is 0); "
                "the call through it was skipped", site, obj);
        if (counts[i] == 1)
            guest_stack_scan("GUARD");
        if (obj && xbox_Nv2aSurfaceCovering(obj, &sb, &sn, &kind, &ago))
            log_msg(LOG_WARN, "GUARD", "  %08X lies in GPU surface %08X..%08X (%s, written %u ms ago): "
                    "the executor wrote over a live object", obj, sb, sb + sn,
                    kind == 'z' ? "depth" : kind == 'C' ? "cleared" : "drawn", ago);
        else if (obj)
            log_msg(LOG_WARN, "GUARD", "  %08X is in none of the last 64 GPU surfaces", obj);
    }
}

/* RECOMP_UI_TRACE=1: the frontend's list widgets (EA UI lib). sub_00205D40
 * selects logical item <index> of a list (this+0x96 items shown through
 * this+0x97 child rows, scrolled by this+0x98); sub_0008C540 is a screen's
 * "restore the remembered item" (index from the table at 0x368448 by screen
 * id this+0xC). The Options screen crashed there on an item lookup that
 * returned NULL. */
extern void sub_00205D40_gen(void);
extern void sub_0008C540_gen(void);
static int ui_trace_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_UI_TRACE");
        on = e && e[0] && e[0] != '0';   /* =0 (env.txt) is off */
    }
    return on;
}

/* Lists seen being set up (sub_00205D40, this = the list): the main menu's
 * is found among them when it closes (main_menu_left). */
static volatile uint32_t s_lists[16];
static volatile unsigned s_lists_n;

void sub_00205D40(void)
{
    {
        uint32_t self = g_ecx;
        unsigned i;
        for (i = 0; i < 16 && s_lists[i] != self; i++)
            ;
        if (i == 16)
            s_lists[s_lists_n++ % 16] = self;
    }
    if (ui_trace_on()) {
        uint32_t self = g_ecx;
        fprintf(stderr, "[UI] list %08X vt %08X select %u | flags14 %08X sel %u items %u rows %u scroll %u"
                " focus %08X saved %u parent %08X | ret %08X\n",
                self, MEM32(self), MEM8(g_esp + 4), MEM32(self + 0x14), MEM8(self + 0x95),
                MEM8(self + 0x96), MEM8(self + 0x97), MEM8(self + 0x98), MEM32(self + 0xA0),
                MEM8(self + 0xA4), MEM32(self + 0x5C), MEM32(g_esp));
        fflush(stderr);
    }
    sub_00205D40_gen();
}

/* Every frontend screen's state change ends in sub_00202460 (ecx = the
 * screen; it passes the change to the screen's children). The state is
 * bits 8-13 of the screen's word +0x1C; 5 = active. With RECOMP_UI_TRACE,
 * log each screen that becomes active: vtable and id (+0xC) name the page,
 * which the menu scripts navigate by. Also published as game_state.txt's
 * screen fields (game_state.c). (A wrapper on the screen manager's branch
 * sub_00204400 never ran: it is a jump target inside its parent.) */
extern void sub_00202460_gen(void);
volatile uint32_t g_ssx3_ui_screen_vt, g_ssx3_ui_screen_id, g_ssx3_ui_screen_ptr;
#define SSX3_HUD_SCREEN_VT 0x00293000u  /* in-game HUD: re-activates all the time */

/* The last screen other than the HUD activated during a race: the briefing
 * (00297E30), the pause menu (002981D8), the Quit dialog (00297B60) and the
 * like. Forgotten at the first screen change outside a race, so a screen
 * freed with the race is never read. */
/* A few at once: a second screen opened over the briefing (or inside it)
 * and then closed used to clear the only slot while the briefing was still
 * up, so for those frames its panel was laid out as HUD pieces and jumped
 * toward the screen edges -- the briefing box flickered over the scene. */
#define INGAME_MENUS 8
static volatile uint32_t s_menus[INGAME_MENUS], s_menus_vt[INGAME_MENUS];

/* Screen states: 4 opening, 5 up, 6 closing (the pause menu goes 4 -> 5 ->
 * 6 over a few dozen frames; 2 is inactive). */
static int ssx3_ScreenShown(uint32_t scr)
{
    unsigned st = (MEM16(scr + 0x1C) >> 8) & 0x3F;
    return st >= 4 && st <= 6;
}

/* An in-game menu or dialog is on screen, opening and closing included. The
 * renderer keeps 2D in the 4:3 middle then (vkr_backend.c hud_edges_on):
 * those screens are built from many small draws, and anchoring each by its
 * own centre tore their text and panels apart between the edges and the
 * middle. */
uint32_t ssx3_InGameMenuVt(void);

int ssx3_InGameMenuUp(void)
{
    /* The same screen still (its vtable): a closed one's memory is reused,
     * and its old state word then read 4..6 now and then -- every such frame
     * put the whole race HUD back in the middle (the HUD "jumped"). */
    return ssx3_InGameMenuVt() != 0;
}

/* The vtable of a remembered in-game screen still up (the first found), 0
 * when none is. */
uint32_t ssx3_InGameMenuVt(void)
{
    int i;
    if (!ssx3_InGame())
        return 0;
    for (i = 0; i < INGAME_MENUS; i++) {
        uint32_t scr = s_menus[i], vt = s_menus_vt[i];
        if (scr && MEM32(scr) == vt && ssx3_ScreenShown(scr))
            return vt;
    }
    return 0;
}

/* The in-game screens that cover the whole screen with 4:3 art: the MCOMM
 * station prompts, lodge (opened as in-game screen 0x1F) and transport
 * (0x21). Shown pillarboxed, like the menus (ssx3_WidescreenNow). */
static int ssx3_FullScreenPanelUp(void)
{
    int i;
    if (!ssx3_InGame())
        return 0;
    for (i = 0; i < INGAME_MENUS; i++) {
        uint32_t scr = s_menus[i], vt = s_menus_vt[i];
        if (scr && (vt == 0x00298650u || vt == 0x00298788u)
            && MEM32(scr) == vt && ssx3_ScreenShown(scr))
            return 1;
    }
    return 0;
}

/* Forget remembered menus that have closed (or are no longer that screen):
 * the briefing panel closed at the race start stayed remembered for the
 * whole race. Every slot is checked, not only scr's. */
static void ingame_menu_check(uint32_t scr)
{
    int i;
    (void)scr;
    for (i = 0; i < INGAME_MENUS; i++) {
        uint32_t s = s_menus[i];
        if (s && (MEM32(s) != s_menus_vt[i] || !ssx3_ScreenShown(s)))
            s_menus[i] = 0;
    }
}

/* Remember an in-game screen other than the HUD once it is shown, forget it
 * once it is not -- before and after each state change: noted only before,
 * the change that opened the briefing panel or a dialog went unseen until
 * the next one, and for those frames the panel was laid out as HUD (its
 * left half drawn at the screen edge). */
static void ingame_menu_note(uint32_t scr)
{
    int i, free_at = -1;
    if (!ssx3_InGame()) {
        for (i = 0; i < INGAME_MENUS; i++)
            s_menus[i] = 0;
        return;
    }
    ingame_menu_check(scr);
    if (!scr || MEM32(scr) == SSX3_HUD_SCREEN_VT || !ssx3_ScreenShown(scr))
        return;
    for (i = 0; i < INGAME_MENUS; i++) {
        if (s_menus[i] == scr) {
            s_menus_vt[i] = MEM32(scr);
            return;
        }
        if (!s_menus[i] && free_at < 0)
            free_at = i;
    }
    if (free_at < 0)
        free_at = 0;                    /* full: the oldest slot goes */
    s_menus_vt[free_at] = MEM32(scr);   /* vt first: a reader checks scr, then its vt */
    s_menus[free_at] = scr;
}

/* The active screen (state 5, not the in-game HUD), recorded for the scripts
 * (game_state.txt fields 7/8) and named in the session log (INFO [PLAY]).
 * Frontend screens by id, in-game ones by vtable; unknown ones are logged
 * as "screen <vt>:<id>" so a session collects them for this table. */
static const char *screen_name(uint32_t vt, uint32_t id, int in_menus)
{
    switch (vt) {
    case 0x0028EFC0u: return "title screen";
    case 0x00293AC0u: return "Buy Attributes";
    case 0x00289530u: return "dialog";
    case 0x002884C0u: return "name keyboard";
    case 0x00288F08u: return "message box";
    case 0x00297E30u: return "race briefing";
    case 0x00297F68u: return "one-on-one briefing";
    case 0x00297E98u: return "freestyle briefing";
    case 0x002981D8u: return "pause menu";
    case 0x00297B60u: return "quit dialog";
    case 0x00298650u: return "lodge / station prompt";
    case 0x00298788u: return "transport prompt";
    case 0x002938C0u: return "lodge";
    case 0x002984B0u: return "run result";
    case 0x00298378u: return "event results";
    case 0x00298448u: return "race end";
    case 0x0028B428u: return "checking hard disk";
    default: break;
    }
    if (!in_menus)
        return NULL;                    /* in game the id means nothing */
    switch (id) {
    case 1:  return "checking hard disk";
    case 2:  return "main menu";
    case 9:  return "Select Character";
    case 12: return "Setup Character";
    case 13: return "Rider Details";
    case 14: return "Equip Gear";
    case 16: return "Music";
    case 19: return "Select Peak / Mode / Event";
    case 20: return "My Rules";
    case 24: return "Options";
    case 28: return "Options: Game";
    case 29: return "Options: Sound";
    case 30: return "Options: HUD";
    case 31: return "Options: Controller";
    case 32: return "Options: Save / Load";
    case 35: return "save / load game";
    case 41: return "Buy Attributes";
    case 36: return "Credits";
    case 39: return "lodge";
    default: return NULL;
    }
}

/* The main menu's choice (B4): its list (vtable 002F8958, a child of the
 * screen: widget list head at +0x24+0xC, next at +8) keeps the selected row
 * at +0x95 -- 0 Single Event, 1 Conquer the Mountain, 2 Multi Play,
 * 3 Previews. Read when the main menu gives way to the next screen. */
#define SSX3_MAIN_MENU_VT 0x0028F060u
#define SSX3_LIST_VT      0x002F8958u
static void main_menu_left(uint32_t mm)
{
    static const char *const k_modes[4] = {"Single Event", "Conquer the Mountain", "Multi Play", "Previews"};
    unsigned i;
    for (i = 0; i < 16; i++) {
        uint32_t l = s_lists[i], parent, head, n;
        int k;
        if (l < 0x10000u || MEM32(l) != SSX3_LIST_VT || MEM8(l + 0x96) != 4)
            continue;
        parent = MEM32(l + 0x5C);       /* the container it sits in */
        head = MEM32(mm + 0x24 + 0xC);  /* the main menu's children */
        for (n = head, k = 0; n >= 0x10000u && k < 24; k++) {
            if (n == parent) {
                uint32_t sel = MEM8(l + 0x95);
                log_msg(LOG_INFO, "PLAY", "game mode: %s", sel < 4 ? k_modes[sel] : "unknown");
                return;
            }
            n = MEM32(n + 8);
            if (n == head)
                break;
        }
    }
    log_msg(LOG_DEBUG, "PLAY", "main menu closed: its list not found");
}

/* The active screen in words, for other log lines ("on the lodge"). */
static const char *screen_name_now(void)
{
    static char buf[48];
    uint32_t app = MEM32(0x003A930Cu), st = app >= 0x10000u ? MEM32(app + 4) : 0;
    int in_menus = st >= 0x10000u && MEM32(st) == 0x00289618u;
    const char *nm;
    if (!g_ssx3_ui_screen_vt)
        return "no screen yet";
    if (!in_menus && st >= 0x10000u && MEM32(st) == 0x00299D7Cu
        && !ssx3_InGameMenuUp())
        return "in game";
    nm = screen_name(g_ssx3_ui_screen_vt, g_ssx3_ui_screen_id, in_menus);
    if (nm) {
        snprintf(buf, sizeof buf, "on %s", nm);
        return buf;
    }
    snprintf(buf, sizeof buf, "on screen %08X", g_ssx3_ui_screen_vt);
    return buf;
}

/* The event results screen (00298378) is up: player 1's result, as its
 * setup sub_000A4620 reads it -- kind byte 0x367F90 (0 race; 5 and 6 two-
 * rider challenges), players 0x367F91, race round [[[0x369534]+0xC0]],
 * per rider slot: place 0x369458 (0 = first), score 0x369408 (races and
 * kind 5: time in 1/60 s), DNF 0x3693FC; platinum 0x36860B. Player 1's
 * slot is the first whose profile ([0x346400 + i*4]) has a controller
 * (0x367FDC + profile*32 > -1), as sub_00051B80(0) finds it. */
extern volatile int g_ssx3_event_result, g_ssx3_events_finished;   /* game_state.c */

static void event_result_note(void)
{
    int kind = (int8_t)MEM8(0x00367F90u), players = MEM8(0x00367F91u), slot = -1, i, n, place,
        score, round = 0;
    uint32_t mgr = MEM32(0x00369534u), p;
    char what[48], extra[48];
    for (i = 0; i < 6 && slot < 0; i++)
        if ((int32_t)MEM32(0x00367FDCu + (MEM32(0x00346400u + i * 4) & 0x1F) * 32) > -1)
            slot = i;
    if (slot < 0) {
        log_msg(LOG_DEBUG, "PLAY", "event results: player 1 not found");
        return;
    }
    if (mgr >= 0x10000u && (p = MEM32(mgr + 0xC0)) >= 0x10000u)
        round = (int)MEM32(p);
    if (kind == 5 || kind == 6)
        n = 2;
    else if (kind == 0 && mgr >= 0x10000u && (p = MEM32(mgr + 0x74)) >= 0x10000u
             && (p = MEM32(p + 0xC)) >= 0x10000u)
        n = (int)MEM32(p + 0x78);
    else
        n = players == 2 ? 2 : 6;
    if (!g_ssx3_event_result)
        g_ssx3_events_finished++;
    g_ssx3_event_result = 1;
    place = (int)MEM32(0x00369458u + slot * 4);
    score = (int)MEM32(0x00369408u + slot * 4);
    log_msg(LOG_DEBUG, "PLAY", "event results: kind %d players %d round %d slot %d place %d score %d "
            "riders %d dnf %d platinum %d", kind, players, round, slot, place, score, n,
            MEM8(0x003693FCu + slot), MEM8(0x0036860Bu));
    if (kind == 0 || kind == 5)
        snprintf(what, sizeof what, "time %d:%05.2f", score / 3600, (score % 3600) / 60.0);
    else
        snprintf(what, sizeof what, "score %d", score);
    extra[0] = 0;
    if (kind == 0 && round >= 1 && round < 3)
        snprintf(extra, sizeof extra, ", round %d of 3", round);
    else if (kind != 5 && kind != 6 && MEM8(0x0036860Bu))
        snprintf(extra, sizeof extra, ", platinum medal");
    else if (kind != 5 && kind != 6 && place >= 0 && place < 3)
        snprintf(extra, sizeof extra, ", %s medal", place == 0 ? "gold" : place == 1 ? "silver" : "bronze");
    if (MEM8(0x003693FCu + slot))
        log_msg(LOG_INFO, "PLAY", "event result: did not finish%s", extra);
    else if (kind == 5 || kind == 6)
        log_msg(LOG_INFO, "PLAY", "event result: %s, %s", place == 0 ? "won" : "lost", what);
    else
        log_msg(LOG_INFO, "PLAY", "event result: place %d of %d, %s%s", place + 1, n, what, extra);
}

const char *ssx3_ScreenNow(void)
{
    return screen_name_now();
}

static void screen_note(uint32_t scr)
{
    if (scr && ((MEM16(scr + 0x1C) >> 8) & 0x3F) == 5 && MEM32(scr) != SSX3_HUD_SCREEN_VT) {
        uint32_t vt = MEM32(scr), id = MEM32(scr + 0xC);
        g_ssx3_ui_screen_ptr = scr;
        if (vt != g_ssx3_ui_screen_vt || id != g_ssx3_ui_screen_id) {
            uint32_t app = MEM32(0x003A930Cu), st = app >= 0x10000u ? MEM32(app + 4) : 0;
            int in_menus = st >= 0x10000u && MEM32(st) == 0x00289618u;   /* frontend */
            const char *nm = screen_name(vt, id, in_menus);
            g_ssx3_ui_screen_vt = vt;
            g_ssx3_ui_screen_id = id;
            if (nm)
                log_msg(LOG_INFO, "PLAY", "screen: %s", nm);
            else if (in_menus)
                log_msg(LOG_INFO, "PLAY", "screen %08X:%d (not named yet)", vt, (int)id);
            else
                log_msg(LOG_INFO, "PLAY", "in-game screen %08X (not named yet)", vt);
            if (in_menus && (id == 24 || id == 31)) {
                /* Options / Options: Controller: the callouts' fallback patch
                 * (button_icons.c) if the unpacking hook never saw the layout */
                extern void ssx3_ControllerScreenSeen(int controller);
                ssx3_ControllerScreenSeen(id == 31);
            }
            if (vt == 0x00298378u)
                event_result_note();
            if (vt == 0x00297E30u || vt == 0x00297F68u || vt == 0x00297E98u) {
                extern void ssx3_EventReady(void);   /* game_state.c: the load time */
                ssx3_EventReady();
            }
            if (ui_trace_on()) {
                fprintf(stderr, "[UI] active screen %08X vt %08X id %d\n", scr, vt, (int)id);
                fflush(stderr);
            }
        }
    }
}

void sub_00202460(void)
{
    uint32_t scr = g_ecx;
    {
        /* RECOMP_UI_TRACE=2: every screen state change, with the screen's
         * first children (the widget list at +0x24: head [+0x24+0xC]). */
        static int verbose = -1;
        if (verbose < 0) {
            const char *e = getenv("RECOMP_UI_TRACE");
            verbose = e && atoi(e) >= 2;
        }
        if (verbose && scr) {
            uint32_t head = MEM32(scr + 0x24 + 0xC), n = head, k;
            fprintf(stderr, "[UI2] screen %08X vt %08X id %d state %u children:", scr, MEM32(scr),
                    (int)MEM32(scr + 0xC), (MEM16(scr + 0x1C) >> 8) & 0x3F);
            for (k = 0; k < 12 && n; k++) {
                uint32_t next = MEM32(n + 8);
                fprintf(stderr, " %08X(vt %08X)", n, MEM32(n));
                if (next == n || next == head)
                    break;
                n = next;
            }
            fprintf(stderr, "\n");
            fflush(stderr);
        }
    }
    {
        /* the main menu closing (state 6, set before this call): its
         * choice, read while the screen still exists -- the next screen
         * reuses its memory */
        static uint32_t mm_read;
        uint32_t st = scr ? (MEM16(scr + 0x1C) >> 8) & 0x3F : 0;
        if (scr && MEM32(scr) == SSX3_MAIN_MENU_VT) {
            if (st == 6 && mm_read != scr) {
                mm_read = scr;
                main_menu_left(scr);
            } else if (st == 5) {
                mm_read = 0;
            }
        }
        if (scr && (!ptr_ok(scr) || MEM32(scr) < 0x00011000u || MEM32(scr) >= 0x00400000u)) {
            /* a screen whose memory was cleared (leaving Rewards): passing
             * the change to its children walked garbage. Plain ret. */
            ssx3_GuardHit(0x00202460u, scr);
            g_esp += 4;
            return;
        }
        ingame_menu_note(scr);
        screen_note(scr);
        sub_00202460_gen();
        ingame_menu_note(scr);          /* the state as the change left it */
        screen_note(scr);
    }
}

void sub_0008C540(void)
{
    if (ui_trace_on()) {
        uint32_t self = g_ecx;
        fprintf(stderr, "[UI] screen %08X vt %08X id %d restore focus | ret %08X\n",
                self, MEM32(self), (int)(int8_t)MEM8(self + 0xC), MEM32(g_esp));
        fflush(stderr);
    }
    sub_0008C540_gen();
}

#define STREAM_MAX_SLOTS 4096u
extern void sub_0020CAB0_gen(void);

void sub_0020CAB0(void)
{
    static int on = -1;
    static volatile LONG reports;
    uint32_t i = MEM32(g_esp + 4), self = g_ecx;
    if (on < 0)
        on = getenv("RECOMP_STREAM_CHECK") != NULL;
    if (on && i >= STREAM_MAX_SLOTS) {
        if (InterlockedIncrement(&reports) <= 5) {
            int k;
            fprintf(stderr, "[STREAM] bad slot %08X (this %08X) t%lu | ret", i, self,
                    (unsigned long)GetCurrentThreadId());
            for (k = 0; k < 24; k++) {          /* return addresses into .text */
                uint32_t w = MEM32(g_esp + 4 * k);
                if (w >= 0x00011000u && w < 0x00280000u)
                    fprintf(stderr, " %08X", w);
            }
            fprintf(stderr, "\n[STREAM] regs eax %08X ebx %08X edx %08X esi %08X edi %08X ebp %08X\n",
                    g_eax, g_ebx, g_edx, g_esi, g_edi, g_ebp);
            for (k = 0; k < 0x400; k += 32)
                fprintf(stderr, "[STREAM] +%03X %08X %08X %08X %08X %08X %08X %08X %08X\n", k,
                        MEM32(self + k), MEM32(self + k + 4), MEM32(self + k + 8),
                        MEM32(self + k + 12), MEM32(self + k + 16), MEM32(self + k + 20),
                        MEM32(self + k + 24), MEM32(self + k + 28));
            fflush(stderr);
        }
        g_eax = 0;
        g_esp += 8;                             /* ret 4 */
        return;
    }
    sub_0020CAB0_gen();
}

/*
 * Who is inside the world streamer. Two guest threads drive it: the main
 * thread's update (sub_000CBB10 -> pump sub_0020AF20, and sub_0020D4C0) and
 * the loader thread's poll loop (sub_000CC0A0 -> the same pump, and the world
 * reload sub_0020B3F0). The reload frees the old world file first
 * (sub_0020D8F0 -> sub_0020D850) -- which holds the request list the pump
 * walks ([S+0x18] = file+0x50, count at [[S+0x14]+8]) -- and leaves those
 * two pointers dangling until sub_0020B8B0 re-points them after the new file
 * has been read, a slow kernel call. A pump on another thread in that window
 * reads freed memory: garbage slot indices (sub_0020CAB0 crash) and lost
 * requests (the 43% stall). Game code also enters via sub_0020C4A0/C520,
 * and the resource poller sub_000E0490 posts requests (sub_0020B700 /
 * sub_0020B7B0) by writing the per-entry state word the pass reads and later
 * overwrites -- a request posted mid-pass can be overwritten and lost.
 *
 * RECOMP_STREAM_CHECK=1 logs every entry made while another thread is inside
 * ([STREAM-OVERLAP] with both names); RECOMP_STREAM_SERIAL=1 makes the
 * second thread wait (yielding the guest CPU) until the first has left, at
 * most 5 s.
 */
static volatile DWORD s_strm_owner;
static const char    *s_strm_what;
static int            s_strm_depth;

static void strm_enter(const char *what)
{
    static int check = -1, serial = -1;
    static volatile LONG reports;
    DWORD me = GetCurrentThreadId();
    if (check < 0) {
        const char *s = getenv("RECOMP_STREAM_SERIAL");
        serial = s && s[0] == '1';
        check = serial || getenv("RECOMP_STREAM_CHECK") != NULL;
    }
    if (!check)
        return;
    if (s_strm_owner && s_strm_owner != me) {
        if (InterlockedIncrement(&reports) <= 40)
            fprintf(stderr, "[STREAM-OVERLAP] t=%lu %s on t%lu while %s on t%lu%s\n",
                    (unsigned long)GetTickCount(), what, (unsigned long)me, s_strm_what,
                    (unsigned long)s_strm_owner, serial ? " (waiting)" : "");
        if (serial) {
            DWORD t0 = GetTickCount();
            while (s_strm_owner && s_strm_owner != me && GetTickCount() - t0 < 5000)
                recomp_loop_yield();
            if (s_strm_owner && s_strm_owner != me)
                fprintf(stderr, "[STREAM-OVERLAP] %s gave up waiting for %s\n", what, s_strm_what);
        }
    }
    if (s_strm_owner != me) {
        s_strm_owner = me;
        s_strm_what = what;
        s_strm_depth = 0;
    }
    s_strm_depth++;
}

static void strm_leave(void)
{
    if (s_strm_owner == GetCurrentThreadId() && --s_strm_depth <= 0) {
        s_strm_depth = 0;
        s_strm_owner = 0;
    }
}

extern void sub_0020AF20_gen(void);
extern void sub_000E0490_gen(void);
extern void sub_0020B3F0_gen(void);
extern void sub_0020D4C0_gen(void);
extern void sub_0020C4A0_gen(void);
extern void sub_0020C520_gen(void);

static volatile uint32_t s_strm_obj;   /* the streamer the pump last ran */

void sub_0020AF20(void)
{
    s_strm_obj = MEM32(g_ecx);
    strm_enter("pump");
    sub_0020AF20_gen();
    strm_leave();
}
void sub_0020B3F0(void)
{
    strm_enter("reload");
    sub_0020B3F0_gen();
    strm_leave();
}
void sub_0020D4C0(void)
{
    strm_enter("D4C0");
    sub_0020D4C0_gen();
    strm_leave();
}
void sub_0020C4A0(void)
{
    strm_enter("C4A0");
    sub_0020C4A0_gen();
    strm_leave();
}
void sub_0020C520(void)
{
    strm_enter("C520");
    sub_0020C520_gen();
    strm_leave();
}

void sub_000E0490(void)
{
    strm_enter("E0490");
    sub_000E0490_gen();
    strm_leave();
}

/*
 * Streaming pool (sub_0020C740 builds it per world: three block lists of
 * count x size from 0x3432E0.. -- 0 x 16 KB, 2 x 32 KB, 53 x 128 KB in the
 * image -- record per block 0x18 bytes: +0 memory, +4 size, +8 used, +0x10
 * in-use byte, +0x14 next free; list: +0 block size, +4 count, +8 free count,
 * +0xC records, +0x10 free head). sub_0020C6A0 pops a block with no empty
 * check: on an empty list it reads the next pointer from guest 0x14, installs
 * that as the free head and returns 0 -- the allocation then fails (the
 * streamer retries forever: the 43% stall) and every later pop hands out
 * garbage (suspected source of the streamer crashes). On the Xbox page 0 is
 * unmapped, so the title must never run out there.
 *
 * The wrapper logs [POOL] exhausted (list, caller) and returns 0 without
 * touching the list. RECOMP_STREAM_POOL_EXTRA=N gives each non-empty list N
 * more blocks when the pool is built.
 */
extern void sub_0020C6A0_gen(void);
extern void sub_0020C740_gen(void);
static volatile uint32_t s_pool_obj;

void sub_0020C6A0(void)
{
    uint32_t list = g_ecx;
    if (MEM32(list + 0x10) == 0) {
        static volatile LONG n;
        if (InterlockedIncrement(&n) <= 20) {
            fprintf(stderr, "[POOL] exhausted: list %08X (%u x 0x%X, free %d) caller %08X t%lu\n",
                    list, MEM32(list + 4), MEM32(list), (int)MEM32(list + 8), MEM32(g_esp),
                    (unsigned long)GetCurrentThreadId());
            fflush(stderr);
        }
        g_eax = 0;
        g_esp += 4;
        return;
    }
    sub_0020C6A0_gen();
}

void sub_0020C740(void)
{
    static int extra = -1;
    if (extra < 0) {
        const char *e = getenv("RECOMP_STREAM_POOL_EXTRA");
        extra = e ? atoi(e) : 0;
    }
    if (extra > 0) {
        static const uint32_t counts[3] = { 0x003432E0u, 0x003432ECu, 0x003432F8u };
        static int done;
        int k;
        if (!done++)
            for (k = 0; k < 3; k++)
                if (MEM32(counts[k]))
                    ST32(counts[k], MEM32(counts[k]) + (uint32_t)extra);
    }
    s_pool_obj = g_ecx;
    sub_0020C740_gen();
    fprintf(stderr, "[POOL] streaming pool %08X: %u x 0x%X, %u x 0x%X, %u x 0x%X\n", s_pool_obj,
            MEM32(s_pool_obj + 4), MEM32(s_pool_obj), MEM32(s_pool_obj + 0x18), MEM32(s_pool_obj + 0x14),
            MEM32(s_pool_obj + 0x2C), MEM32(s_pool_obj + 0x28));
    fflush(stderr);
}

/*
 * Banks. Request entry i of the streamer owns bank i: sub_0020C9B0(i, kind)
 * creates its pool ([pool + 0x3C + i*4]) and bank object when the request
 * starts (entry state 1 -> 2), sub_0020D2A0(i) destroys both when the entry
 * is unloaded (3 -> 0). A streamed asset names its bank in the low byte of
 * its id; sub_0020D6B0(slot, type, id, size) places it and returns -1 when it
 * cannot -- which the reader retries forever (the 43% stall: the bank's pool
 * pointer was NULL). Logged: every failure ([BANK] place failed, with the
 * bank's entry state) and, with RECOMP_STREAM_CHECK=1, every create/destroy.
 */
extern void sub_0020D6B0_gen(void);
extern void sub_0020C9B0_gen(void);
extern void sub_0020D2A0_gen(void);

static int strm_check_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_STREAM_CHECK") != NULL || getenv("RECOMP_STREAM_SERIAL") != NULL;
    return on;
}

void sub_0020D6B0(void)
{
    uint32_t S = g_ecx, slot = MEM32(g_esp + 4), type = MEM32(g_esp + 8),
             id = MEM32(g_esp + 12), size = MEM32(g_esp + 16);
    sub_0020D6B0_gen();
    if (g_eax == 0xFFFFFFFFu) {
        static volatile LONG n;
        LONG k = InterlockedIncrement(&n);
        if (k <= 10 || k % 1000000 == 0) {
            uint32_t bank = id & 0xFF, mgr = S + 0x10;
            fprintf(stderr, "[BANK] place failed #%ld t=%lu: slot %u type %u id %06X bank %u size 0x%X"
                    " | bank entry state %u, pool %08X, bank obj %08X\n", (long)k,
                    (unsigned long)GetTickCount(), slot, type, id >> 8, bank, size,
                    bank < 89 ? MEM32(mgr + 0x14 + 8 * bank) : 0xFFFFFFFFu,
                    bank != 0xFF ? MEM32(MEM32(S + 0xC) + 0x3C + bank * 4) : 0,
                    bank != 0xFF ? MEM32(MEM32(S + 8) + bank * 4) : 0);
            fflush(stderr);
        }
    }
}

void sub_0020C9B0(void)
{
    if (strm_check_on())
        fprintf(stderr, "[BANK] create %u (kind %u) t=%lu\n", MEM32(g_esp + 4), MEM32(g_esp + 8),
                (unsigned long)GetTickCount());
    sub_0020C9B0_gen();
}

void sub_0020D2A0(void)
{
    if (strm_check_on())
        fprintf(stderr, "[BANK] destroy %u t=%lu ret %08X\n", MEM32(g_esp + 4),
                (unsigned long)GetTickCount(), MEM32(g_esp));
    sub_0020D2A0_gen();
}

/*
 * Chunk decompression (sub_0020DA80(dst, src, srclen) -> RefPack via
 * sub_0017C840, returns the decompressed size). The stall's first asset
 * header was garbage although the stream's first CBXS block decompresses to a
 * valid one (0x14000 bytes, type 24, bank 10): the reader returned 0xA16E.
 * With RECOMP_STREAM_CHECK=1 every call is logged ([CHUNK] src bytes, length,
 * result, first header) so the delivered block can be found in the file.
 */
extern void sub_0020DA80_gen(void);

void sub_0020DA80(void)
{
    uint32_t dst = MEM32(g_esp + 4), src = MEM32(g_esp + 8), len = MEM32(g_esp + 12);
    int log = strm_check_on();
    uint8_t head[16];
    int k;
    if (log)
        for (k = 0; k < 16; k++)
            head[k] = MEM8(src + k);
    sub_0020DA80_gen();
    if (log) {
        static volatile LONG n;
        if (InterlockedIncrement(&n) <= 4000) {
            fprintf(stderr, "[CHUNK] t=%lu src %08X len 0x%X -> 0x%X | src", (unsigned long)GetTickCount(),
                    src, len, g_eax);
            for (k = 0; k < 16; k++)
                fprintf(stderr, " %02X", head[k]);
            fprintf(stderr, " | hdr %08X %08X\n", MEM32(dst), MEM32(dst + 4));
            fflush(stderr);
        }
    }
}

/*
 * EA file layer and STRM request start, logged with RECOMP_STREAM_CHECK=1.
 * In a stall the world stream continued past the 'CEND' block that ends a
 * request (xsb +0x13B8000.. instead of the next request's +0x0): the next
 * request was read at the old file position. sub_0017A5A0(~fd, ?, buf, pos,
 * len) reads through EA's file table [0x39E884] (20-byte entries: +0 handle,
 * +4 cached position, +8 size, +0xC base in the archive) and seeks only when
 * it thinks it must; sub_00177990 (esi = manager) starts the next request.
 */
extern void sub_0017A5A0_gen(void);
extern void sub_00177990_gen(void);

void sub_0017A5A0(void)
{
    uint32_t fd = ~MEM32(g_esp + 4), pos = MEM32(g_esp + 12), len = MEM32(g_esp + 16);
    uint32_t tab = MEM32(0x0039E884u), ent = tab + fd * 20;
    uint32_t cached = tab ? MEM32(ent + 4) : 0, base = tab ? MEM32(ent + 12) : 0;
    int log = strm_check_on() && tab && fd < 64;
    int slot = -1;
    /* Always seek. EA caches each descriptor's file position and skips the
     * seek when it matches the wanted one, but several descriptors can share
     * one OS handle (BAM.big is fd 22 and the BAM.xsb inside it fd 23): a read
     * through one moves the handle's position under the other's cache, and the
     * next "sequential" read comes from the wrong place -- the world-stream
     * stall. Make the cached value never equal the wanted one so the seek is
     * always issued. RECOMP_EA_FORCE_SEEK=0 turns it off. */
    {
        static int force = -1;
        if (force < 0) {
            const char *e = getenv("RECOMP_EA_FORCE_SEEK");
            force = !(e && *e == '0');
        }
        if (force && tab && fd < MEM32(0x0039E880u) && MEM32(ent) != 0) {
            uint32_t want = MEM32(g_esp + 12);
            ST32(ent + 4, (base ? base - want : want) ^ 1);
        }
    }
    if (log) {
        /* Two threads inside the file layer on one OS handle: its seek and
         * read are separate kernel calls with no lock, so the second thread's
         * seek can land between the first's seek and read. */
        static volatile uint64_t inflight[16];   /* handle << 32 | tid, 0 = free */
        uint32_t handle = MEM32(ent), tid = (uint32_t)GetCurrentThreadId();
        uint64_t mine = ((uint64_t)handle << 32) | tid;
        int k;
        for (k = 0; k < 16; k++) {
            uint64_t o = inflight[k];
            if (o && (uint32_t)(o >> 32) == handle && (uint32_t)o != tid)
                fprintf(stderr, "[EAOVERLAP] t=%lu handle %08X: thread %u enters (fd %u pos 0x%X) while thread %u is inside\n",
                        (unsigned long)GetTickCount(), handle, tid, fd, pos, (uint32_t)o);
        }
        for (k = 0; k < 16; k++)
            if (!inflight[k] && CAS64(&inflight[k], 0, mine)) { slot = k; break; }
        sub_0017A5A0_gen();
        if (slot >= 0)
            inflight[slot] = 0;
    } else {
        sub_0017A5A0_gen();
    }

    if (log) {
        static volatile LONG n;
        if (InterlockedIncrement(&n) <= 20000) {
            fprintf(stderr, "[EAREAD] t=%lu t%lu fd %u pos 0x%X len 0x%X | cached 0x%X base 0x%X -> got 0x%X"
                    " cached now 0x%X\n", (unsigned long)GetTickCount(), (unsigned long)GetCurrentThreadId(),
                    fd, pos, len, cached, base, g_eax, MEM32(ent + 4));
            fflush(stderr);
        }
    }
}


/*
 * EA's STRM stream manager: hand-off between its I/O thread and the loader
 * thread. The console runs these without a thread switch in practice; here
 * every kernel call and loop head is a switch point, and in ~1 of 3 loads the
 * end of the world's first request (BAM.xsb, ASKY) is handed over with the
 * I/O side already reading on -- the load never completes. These entry points
 * keep the guest CPU (blocking waits still release it). OFF by default,
 * RECOMP_STRM_ATOMIC=1 enables: sub_00178280 calls the polling pull
 * (sub_00177F80), so wrapping it livelocks the load (stack seen in a stall).
 */
extern void xbox_NoPreemptEnter(void);
extern void xbox_NoPreemptLeave(void);
static void strm_note(char op, uint32_t m, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e);
static int strm_ok(uint32_t va);
static int strm_atomic(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_STRM_ATOMIC");
        on = e && *e && *e != '0';      /* opt-in: livelocks, see below */
    }
    return on;
}


/* [OVL] two guest threads inside the stream manager's entry points at once
 * (RECOMP_STREAM_CHECK=1). With the guest-CPU lock that only happens when a
 * switch lands inside one of them. */
static volatile uint64_t ovl_inflight[8];   /* func << 32 | tid, 0 = free */

static int ovl_enter(uint32_t func)
{
    uint32_t tid = (uint32_t)GetCurrentThreadId();
    int k, slot = -1;
    if (!strm_check_on())
        return -1;
    for (k = 0; k < 8; k++) {
        uint64_t o = ovl_inflight[k];
        if (o && (uint32_t)o != tid)
            fprintf(stderr, "[OVL] t=%lu thread %u enters %06X while thread %u is inside %06X\n",
                    (unsigned long)GetTickCount(), tid, func, (uint32_t)o, (uint32_t)(o >> 32));
    }
    for (k = 0; k < 8; k++)
        if (!ovl_inflight[k] && CAS64(&ovl_inflight[k], 0, ((uint64_t)func << 32) | tid)) { slot = k; break; }
    return slot;
}

static void ovl_leave(int slot)
{
    if (slot >= 0)
        ovl_inflight[slot] = 0;
}

extern void sub_001781B0_gen(void);

/* [SM] request state transitions (RECOMP_STREAM_CHECK=1): the I/O completion
 * callback (sub_001781B0) and the consumer's close/cancel (sub_001785D0). */
static void sm_name(uint32_t req, char *out)
{
    int c;
    for (c = 0; c < 23; c++) { uint8_t x = req ? MEM8(req + 0x14 + c) : 0; if (!x) break; out[c] = (char)x; }
    out[c] = 0;
}

void sub_001781B0(void)
{
    int a = strm_atomic();
    int log = strm_check_on();
    /* callback(op, 0, M): the scheduler pushes M, 0, 0 (0x0017848A). */
    uint32_t op = MEM32(g_esp + 4), M = MEM32(g_esp + 12), req = MEM32(M + 0x70);
    uint32_t before = req ? MEM32(req + 4) : 0xFF;
    uint32_t pos0 = MEM32(M + 0x180);
    int ov = ovl_enter(0x1781B0);
    strm_note('C', M, op, MEM32(M + 0x68), MEM32(M + 0x188), MEM32(M + 0x180), MEM32(M + 0x48));
    if (a) xbox_NoPreemptEnter();
    sub_001781B0_gen();
    if (a) xbox_NoPreemptLeave();
    strm_note('c', M, op, MEM32(M + 0x68), MEM32(M + 0x64), MEM32(M + 0x60), MEM32(M + 0x48));
    ovl_leave(ov);
    if (log && req) {
        uint32_t after = MEM32(req + 4);
        char nm[24];
        sm_name(req, nm);
        fprintf(stderr, "[SM] t=%lu t%lu cb   req %08X state %u->%u cur %08X pos 0x%X->0x%X '%s'\n",
                (unsigned long)GetTickCount(), (unsigned long)GetCurrentThreadId(), req, before, after,
                MEM32(M + 0x70), pos0, MEM32(M + 0x180), nm);
    }
}

extern void sub_001785D0_gen(void);

void sub_001785D0(void)
{
    uint32_t h = MEM32(g_esp + 4), id = MEM32(g_esp + 8), M = h ? MEM32(h) : 0;
    uint32_t req = M ? MEM32(M + 0x24) + (id & 0xFF) * 0x124 : 0;
    uint32_t before = req ? MEM32(req + 4) : 0xFF;
    char nm[24];
    int log = strm_check_on() && req;
    if (log) sm_name(req, nm);
    sub_001785D0_gen();
    if (log)
        fprintf(stderr, "[SM] t=%lu t%lu close req %08X state %u->%u cur %08X '%s'\n",
                (unsigned long)GetTickCount(), (unsigned long)GetCurrentThreadId(), req, before,
                MEM32(req + 4), MEM32(M + 0x70), nm);
}

extern void sub_00178280_gen(void);

void sub_00178280(void)                 /* schedule the next read (M, n) */
{
    int a = strm_atomic();
    uint32_t M = MEM32(g_esp + 4);
    int ov = ovl_enter(0x178280);
    strm_note('K', M, MEM32(M + 0x60), MEM32(M + 0x64), MEM32(M + 0x68), MEM32(M + 0x48), MEM32(M + 0x18C));
    if (a) xbox_NoPreemptEnter();
    sub_00178280_gen();
    if (a) xbox_NoPreemptLeave();
    strm_note('k', M, MEM32(M + 0x60), MEM32(M + 0x64), MEM32(M + 0x68), MEM32(M + 0x48), MEM32(M + 0x188));
    ovl_leave(ov);
}

extern void sub_00177760_gen(void);

/*
 * Chunk parser, on EA's file worker after each read. It publishes a chunk
 * under the lock, unlocks (0x001778A2), and only then re-reads the chunk's
 * tag from the ring (0x001778B2) to see whether it was the request's end
 * chunk ('CEND'). If the loader pulls and releases that chunk in between, the
 * release has overwritten the tag with -2 (0x00178575): the end is missed and
 * the worker keeps reading the bytes that follow on disk as if they belonged
 * to the request -- garbage assets, the 43% load stall. On the console the
 * worker keeps the CPU through an uncontended unlock; keep the guest CPU here
 * too. The parser does not poll, so this cannot livelock. Blocking lock waits
 * still release the CPU. RECOMP_STRM_PARSE_ATOMIC=0 turns it off.
 */
static int strm_parse_atomic(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_STRM_PARSE_ATOMIC");
        on = !(e && *e == '0');
    }
    return on;
}

void sub_00177760(void)                 /* scan new blocks; eax = manager */
{
    int a = strm_parse_atomic();
    uint32_t M = g_eax, scan = MEM32(M + 0x64), wr = MEM32(M + 0x68);
    uint32_t tag = strm_ok(scan) ? MEM32(scan) : 0, sz = strm_ok(scan) ? MEM32(scan + 4) : 0;
    int ov = ovl_enter(0x177760);
    if (a) xbox_NoPreemptEnter();
    sub_00177760_gen();
    if (a) xbox_NoPreemptLeave();
    ovl_leave(ov);
    strm_note('S', M, scan, wr, tag, sz, (g_eax << 28) | (MEM32(M + 0x64) & 0x0FFFFFFFu));
}

extern void sub_00177E10_gen(void);

void sub_00177E10(void)
{
    sub_00177E10_gen();   /* polls for the I/O thread: must stay preemptible */
}

extern void sub_00177F80_gen(void);
void ssx3_StrmTraceDump(void);

/* [CEND-RACE] (RECOMP_STREAM_CHECK=1): the loader pulls the current
 * request's end chunk while the parser (sub_00177760) is still inside on
 * another thread -- the window in which the end is missed. */
void sub_00177F80(void)                 /* next chunk of stream h */
{
    /* A consumer polls an empty stream every frame: an empty fetch is
     * recorded once per handle, not each time, so the ring keeps history. */
    static volatile uint32_t last_h[4], last_cur[4];
    uint32_t h = MEM32(g_esp + 4), M = h ? MEM32(h) : 0;
    uint32_t cur = strm_ok(h) ? MEM32(h + 12) : 0, avail = strm_ok(h) ? MEM32(h + 8) : 0;
    int k, slot = -1, quiet = 0;
    for (k = 0; k < 4; k++)
        if (last_h[k] == h) { slot = k; break; }
    if (slot < 0)
        for (k = 0; k < 4; k++)
            if (!last_h[k]) { slot = k; last_h[k] = h; break; }
    quiet = slot >= 0 && avail == 0 && last_cur[slot] == cur;
    if (!quiet)
        strm_note('g', M, h, strm_ok(h) ? MEM32(h + 4) : 0, avail, cur, strm_ok(cur) ? MEM32(cur + 4) : 0);
    /* The walk after the current chunk (to the next block of this stream)
     * has no bound: with a corrupt chain it left the ring and spun forever in
     * guest code (SSX3NX.log: main thread at 0x00173B36, ecx=E0220701, the
     * frontend frozen and no input). Walk it here first, exactly as the
     * title does; if it leaves the ring or does not end, report it once
     * and return "no chunk yet" without touching the stream, so the frame
     * loop keeps running. */
    if (strm_ok(h) && strm_ok(M) && MEM32(M) == 0x4D525453u && avail && strm_ok(cur)) {
        uint32_t size = MEM32(cur + 4) & 0xFFFFFFu;
        int32_t rem = (int32_t)(avail - size);
        if (rem > 0) {
            uint32_t id = MEM32(h + 4) << 24, p = cur + size, lo = MEM32(M + 0x3C), hi = MEM32(M + 0x44);
            uint32_t steps = 0;
            int bad = 0;
            /* Bounds only when they look like a ring around the wrap target
             * (+0x40); otherwise the step limit alone. */
            if (!(lo < hi && MEM32(M + 0x40) >= lo && MEM32(M + 0x40) < hi && cur >= lo && cur < hi))
                lo = hi = 0;
            for (;;) {
                uint32_t w;
                if (!strm_ok(p) || (lo && hi && (p < lo || p >= hi)) || ++steps > 100000u) { bad = 1; break; }
                w = MEM32(p + 4);
                if ((w & 0xFF000000u) == id) break;
                if (MEM32(p) == 0xFFFFFFFFu) p = MEM32(M + 0x40);
                else if ((w & 0xFFFFFFu) == 0) { bad = 1; break; }
                else p += w & 0xFFFFFFu;
            }
            if (bad) {
                static volatile LONG reported;
                if (InterlockedIncrement(&reported) == 1) {
                    fprintf(stderr, "[STRM-WALK] stream h %08X (id %u) avail 0x%X cur %08X: no next block"
                            " in ring %08X-%08X (stopped at %08X after %u steps) -- returning no chunk\n",
                            h, id >> 24, avail, cur, lo, hi, p, steps);
                    ssx3_StrmTraceDump();
                }
                g_eax = 0;
                g_esp += 4;
                return;
            }
        }
    }
    sub_00177F80_gen();   /* polls for the I/O thread: must stay preemptible */
    if (!quiet || g_eax)
        strm_note('G', M, h, g_eax, strm_ok(h) ? MEM32(h + 8) : 0, strm_ok(h) ? MEM32(h + 12) : 0,
                  strm_ok(M) ? MEM32(M + 0x60) : 0);
    if (slot >= 0)
        last_cur[slot] = strm_ok(h) ? MEM32(h + 12) : 0;
    if (strm_check_on() && g_eax && M) {
        uint32_t req = MEM32(M + 0x70), tid = (uint32_t)GetCurrentThreadId();
        int k;
        if (req && MEM32(g_eax) == MEM32(req + 0x11C))
            for (k = 0; k < 8; k++) {
                uint64_t o = ovl_inflight[k];
                if (o && (uint32_t)(o >> 32) == 0x177760 && (uint32_t)o != tid)
                    fprintf(stderr, "[CEND-RACE] t=%lu t%u pulled end chunk %08X of req %08X while t%u parses\n",
                            (unsigned long)GetTickCount(), tid, g_eax, req, (uint32_t)o);
            }
    }
}

void sub_00177990(void)
{
    uint32_t M = g_esi, req = MEM32(M + 0x70);
    if (strm_check_on()) {
        char a[40], b[40];
        int c;
        for (c = 0; c < 39; c++) { uint8_t x = req ? MEM8(req + 0x14 + c) : 0; if (!x) break; a[c] = (char)x; }
        a[c] = 0;
        for (c = 0; c < 39; c++) { uint8_t x = MEM8(M + 0x7C + c); if (!x) break; b[c] = (char)x; }
        b[c] = 0;
        fprintf(stderr, "[STRM] t=%lu t%lu ret %08X start: M %08X busy %u req %08X state %u pos 0x%X tag %08X '%s'"
                " | open fd %08X '%s' pos 0x%X\n", (unsigned long)GetTickCount(), (unsigned long)GetCurrentThreadId(), MEM32(g_esp), M, MEM32(M + 0x48),
                req, req ? MEM32(req + 4) : 0, req ? MEM32(req + 0x118) : 0, req ? MEM32(req + 0x11C) : 0,
                a, MEM32(M + 0x17C), b, MEM32(M + 0x180));
        fflush(stderr);
    }
    {
        int a = strm_atomic();
        if (a) xbox_NoPreemptEnter();
        sub_00177990_gen();
        if (a) xbox_NoPreemptLeave();
    }
}

/*
 * EA STRM ring trace (always on, cheap: a host ring of the last 512 events,
 * printed with every thread dump). The title screen's background movie
 * freezes the frontend in ~1 run in 6 under load: the main thread loops in
 * sub_00177F80 (next chunk of a stream: walk the ring from the current chunk
 * to the next block tagged with the stream's id) and its walk pointer ends up
 * outside the ring -- the block chain is corrupt (the main-thread crash at
 * 0x00173B36 is the same walk hitting unmapped memory). Recorded: block scans
 * (sub_00177760, eax = manager), chunk fetches (sub_00177F80(h)), releases
 * (sub_00178540(h, chunk)), flushes (sub_00178800(h)), the read scheduler
 * (sub_00178280, K/k) and read completions (sub_001781B0, C/c), with thread, time
 * and the manager's ring pointers (+0x60 read, +0x64 scan, +0x68 write).
 */
typedef struct { DWORD ms, tid; char op; uint32_t m, a, b, c, d, e; } StrmEv;
#define STRM_RING 2048
static StrmEv s_strm_ev[STRM_RING];
static volatile LONG s_strm_n;
static volatile uint32_t s_strm_mgrs[8];

static void strm_note(char op, uint32_t m, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    LONG i = InterlockedIncrement(&s_strm_n) - 1;
    StrmEv *v = &s_strm_ev[i % STRM_RING];
    int k;
    v->ms = GetTickCount(); v->tid = GetCurrentThreadId(); v->op = op;
    v->m = m; v->a = a; v->b = b; v->c = c; v->d = d; v->e = e;
    for (k = 0; k < 8; k++) {
        if (s_strm_mgrs[k] == m) break;
        if (!s_strm_mgrs[k]) { s_strm_mgrs[k] = m; break; }
    }
}

static int strm_ok(uint32_t va) { return va >= 0x80000000u && va < 0x84000000u; }

extern void sub_00177760_gen(void);
extern void sub_00177F80_gen(void);
extern void sub_00178540_gen(void);
extern void sub_00178800_gen(void);



extern void sub_00178280_gen(void);
extern void sub_001781B0_gen(void);



void sub_00178540(void)                 /* release chunk */
{
    uint32_t h = MEM32(g_esp + 4), ch = MEM32(g_esp + 8), M = strm_ok(h) ? MEM32(h) : 0;
    strm_note('r', M, h, ch, M ? MEM32(M + 0x60) : 0, M ? MEM32(M + 0x64) : 0, M ? MEM32(M + 0x68) : 0);
    sub_00178540_gen();
    strm_note('R', M, h, ch, M ? MEM32(M + 0x60) : 0, M ? MEM32(M + 0x64) : 0, M ? MEM32(M + 0x68) : 0);
}

void sub_00178800(void)                 /* flush stream h */
{
    uint32_t h = MEM32(g_esp + 4), M = strm_ok(h) ? MEM32(h) : 0;
    strm_note('F', M, h, M ? MEM32(M + 0x60) : 0, M ? MEM32(M + 0x64) : 0, M ? MEM32(M + 0x68) : 0, 0);
    sub_00178800_gen();
    strm_note('f', M, h, M ? MEM32(M + 0x60) : 0, M ? MEM32(M + 0x64) : 0, M ? MEM32(M + 0x68) : 0, 0);
}

void ssx3_StrmTraceDump(void)
{
    LONG n = s_strm_n, i, first = n > STRM_RING ? n - STRM_RING : 0;
    int k;
    fprintf(stderr, "[STRMTRACE] last %ld of %ld (ms tid op M a b c d e)\n", n - first, n);
    for (i = first; i < n; i++) {
        const StrmEv *v = &s_strm_ev[i % STRM_RING];
        fprintf(stderr, "[STRMEV] %lu %lu %c %08X %08X %08X %08X %08X %08X\n", v->ms, v->tid, v->op,
                v->m, v->a, v->b, v->c, v->d, v->e);
    }
    for (k = 0; k < 8 && s_strm_mgrs[k]; k++) {
        uint32_t M = s_strm_mgrs[k], p, j;
        if (!strm_ok(M) || MEM32(M) != 0x4D525453u)
            continue;
        fprintf(stderr, "[STRMRING] M %08X ring %08X-%08X rd %08X scan %08X wr %08X busy %u | blocks from rd:",
                M, MEM32(M + 0x3C), MEM32(M + 0x44), MEM32(M + 0x60), MEM32(M + 0x64), MEM32(M + 0x68),
                MEM32(M + 0x48));
        for (p = MEM32(M + 0x60), j = 0; j < 40 && strm_ok(p); j++) {
            uint32_t t = MEM32(p), w = MEM32(p + 4);
            fprintf(stderr, " %08X:%08X/%08X", p, t, w);
            if (p == MEM32(M + 0x68)) break;
            if (t == 0xFFFFFFFFu) p = MEM32(M + 0x40);
            else if ((w & 0xFFFFFFu) == 0) break;
            else p += w & 0xFFFFFFu;
        }
        fprintf(stderr, "\n");
    }
    fflush(stderr);
}

static volatile uint32_t s_block_t;     /* BlockOnTime: time being waited for */
static volatile DWORD    s_block_since; /* when that call began, 0 = none */

/* Printed with every thread dump (src/thread_dump.c): the streamer's request
 * list (manager at streamer+0x10: [+0] streamer, [+4] world header with the
 * entry count at +8, [+8] entries of 0x58 bytes -- name at +0, slot at
 * +0x18 -- and per entry a state/param pair at +0x14 + 8*i), each busy
 * entry's slot record (streamer + 0x3EC + slot*24), and D3D's fence wait if
 * the main thread is in one. States: 0 idle, 1 requested, 2 loading,
 * 3 unloading, 4 off, 5 ready, 6 ready+in use. */
void ssx3_StreamDump(void)
{
    uint32_t S = s_strm_obj, mgr, hdr, ents, n, i, shown = 0;
    if (s_block_since) {
        uint32_t dev = MEM32(0x0024B0D8u);
        fprintf(stderr, "[STREAMDUMP] BlockOnTime waiting %lu ms for time %08X | fence %08X cur %08X"
                " wr %08X put %08X get %08X\n",
                (unsigned long)(GetTickCount() - s_block_since), s_block_t,
                dev ? MEM32(MEM32(dev + 0x30)) : 0, dev ? MEM32(dev + 0x2C) : 0,
                dev ? MEM32(dev) : 0, MEM32(0xFD800040u), MEM32(0xFD800044u));
    }
    if (!S || S < 0x10000u) {
        fprintf(stderr, "[STREAMDUMP] no streamer seen yet\n");
        fflush(stderr);
        return;
    }
    mgr = S + 0x10;
    hdr = MEM32(mgr + 4);
    ents = MEM32(mgr + 8);
    n = hdr ? MEM32(hdr + 8) : 0;
    fprintf(stderr, "[STREAMDUMP] streamer %08X mgr[0] %08X header %08X entries %08X count %u"
            " | +2E0 %u +2E4 %u | owner t%lu %s\n", S, MEM32(mgr), hdr, ents, n,
            MEM32(mgr + 0x2E0), MEM32(mgr + 0x2E4), (unsigned long)s_strm_owner,
            s_strm_owner ? s_strm_what : "-");
    if (n > 89)
        n = 89;                                   /* state pairs end at +0x2E0 */
    for (i = 0; i < n; i++) {
        uint32_t st = MEM32(mgr + 0x14 + 8 * i), par = MEM32(mgr + 0x18 + 8 * i);
        uint32_t e = ents + i * 0x58, slot = MEM32(e + 0x18);
        uint32_t so = MEM32(mgr) + 0x3EC + slot * 24;
        char name[5];
        if (st == 0 || st == 4)
            continue;
        for (int k = 0; k < 4; k++) {
            uint8_t c = MEM8(e + k);
            name[k] = c >= 32 && c <= 126 ? (char)c : '.';
        }
        name[4] = 0;
        fprintf(stderr, "[STREAMDUMP] #%u %s state %u param %08X slot %u -> %08X %08X %08X %08X %08X %08X\n",
                i, name, st, par, slot,
                slot < 4096 ? MEM32(so) : 0, slot < 4096 ? MEM32(so + 4) : 0,
                slot < 4096 ? MEM32(so + 8) : 0, slot < 4096 ? MEM32(so + 12) : 0,
                slot < 4096 ? MEM32(so + 16) : 0, slot < 4096 ? MEM32(so + 20) : 0);
        shown++;
    }
    {
        /* The reader (streamer+0x300) and EA's 'STRM' stream manager behind
         * it: handle [R+0x88] -> [h] = manager M (lock M+4, busy M+0x48,
         * request list from M+0x6C linked by +0xC, current M+0x70; each
         * request: +4 state, +0x10 kind, +0x14 file name, +0x118/+0x11C
         * offset/size). */
        uint32_t R = S + 0x300, h = MEM32(R + 0x88), M = 0, q, k;
        fprintf(stderr, "[STREAMDUMP] reader busy %u slot %d +8C %08X +9C %08X +AC %u +B0 %08X +B4 %08X"
                " +D0 %u | handle %08X", MEM8(R + 0x90), (int)MEM32(R + 0x94), MEM32(R + 0x8C),
                MEM32(R + 0x9C), MEM8(R + 0xAC), MEM32(R + 0xB0), MEM32(R + 0xB4), MEM8(R + 0xD0), h);
        if (h >= 0x10000u && h < 0x84000000u) {
            M = MEM32(h);
            fprintf(stderr, " -> M %08X id %u avail %d cur %08X", M, MEM32(h + 4),
                    (int)MEM32(h + 8), MEM32(h + 12));
        }
        fprintf(stderr, "\n");
        if (M >= 0x10000u && M < 0x84000000u && MEM32(M) == 0x4D525453u) {
            for (k = 0x3C; k < 0x80; k += 0x20)
                fprintf(stderr, "[STREAMDUMP] M+%02X %08X %08X %08X %08X %08X %08X %08X %08X\n", k,
                        MEM32(M + k), MEM32(M + k + 4), MEM32(M + k + 8), MEM32(M + k + 12),
                        MEM32(M + k + 16), MEM32(M + k + 20), MEM32(M + k + 24), MEM32(M + k + 28));
            fprintf(stderr, "[STREAMDUMP] M+17C %08X %08X %08X lock %08X %08X %08X %08X\n",
                    MEM32(M + 0x17C), MEM32(M + 0x180), MEM32(M + 0x184), MEM32(M + 4),
                    MEM32(M + 8), MEM32(M + 12), MEM32(M + 16));
            for (q = MEM32(M + 0x6C), k = 0; q >= 0x10000u && q < 0x84000000u && k < 24;
                 q = MEM32(q + 0xC), k++) {
                char nm[33];
                int c;
                for (c = 0; c < 32; c++) {
                    uint8_t b = MEM8(q + 0x14 + c);
                    if (!b) break;
                    nm[c] = b >= 32 && b <= 126 ? (char)b : '.';
                }
                nm[c] = 0;
                fprintf(stderr, "[STREAMDUMP] req %08X%s state %u kind %u +0 %08X +8 %08X off %08X size %08X"
                        " +120 %08X %s\n", q, q == MEM32(M + 0x70) ? "*" : " ", MEM32(q + 4),
                        MEM32(q + 0x10), MEM32(q), MEM32(q + 8), MEM32(q + 0x118), MEM32(q + 0x11C),
                        MEM32(q + 0x120), nm);
            }
        }
    }
    if (s_pool_obj) {
        uint32_t P = s_pool_obj;
        fprintf(stderr, "[STREAMDUMP] pool %08X lists (count/free x size): %u/%d x %X, %u/%d x %X, %u/%d x %X\n",
                P, MEM32(P + 4), (int)MEM32(P + 8), MEM32(P), MEM32(P + 0x18), (int)MEM32(P + 0x1C),
                MEM32(P + 0x14), MEM32(P + 0x2C), (int)MEM32(P + 0x30), MEM32(P + 0x28));
    }
    fprintf(stderr, "[STREAMDUMP] %u busy entries; resource states 0x312AC8:", shown);
    for (i = 0; i < 64; i++)
        fprintf(stderr, " %u", MEM32(0x00312AC8u + i * 16));
    fprintf(stderr, "\n");
    fflush(stderr);
}

/*
 * D3D BlockOnTime (sub_00234BE0(time, flags), stdcall-ish: args at esp+4/+8),
 * wrapped for RECOMP_BLOCK_TRACE=1: logs the time waited for against the GPU
 * fence, the device's current time, its write pointer and PUT/GET when the
 * same time is waited for repeatedly, so a hang that waits for a time which
 * never comes shows it (and normal running logs nothing). Device at [0x0024B0D8]:
 * +0 write ptr, +0x2C current time, +0x30 -> fence; PUT/GET at 0xFD800040.
 */
extern void sub_00234BE0_gen(void);

/*
 * Rescue for a lost fence wake (default on; RECOMP_BLOCK_RESCUE=0 off).
 * BlockOnTime's far path sleeps on the event at dev+0x1DBC with no timeout
 * until the GPU's NO_OPERATION(5) software method sets it, and returns after
 * one wake. In ~1 run in 10 the wake never comes: the main thread waited
 * 417 s for time 0x1ECF while the fence stood at 0x1ED3 -- already past it --
 * with the executor idle, and the race never loaded ("43%" with draws
 * stopped). A watchdog thread checks every millisecond: a wait older than
 * 2 ms (was 200 ms: each rescue was a visible hitch, and input pressed
 * during it could be lost; D3D's own wake for a reached fence often took
 * 25-45 ms -- the executor's idle wake waits 30 ms on a 16 ms clock) whose
 * time the fence has reached (D3D's own test: cur - time >= cur -
 * fence) gets the wake it was owed, set from the host, and is logged as
 * [BLOCK-RESCUE] with the state of the software-method chain so the cause
 * can still be found. A wait whose time is NOT reached after 2 s is logged
 * once ([BLOCK-STUCK]) and left alone.
 */
extern void xbox_Nv2aSwmDiag(char *buf, size_t n);
extern uint32_t xbox_TickCountMs(void);
extern int  xbox_KeSetEventFromHost(uint32_t guest_va);

static DWORD WINAPI block_rescue_thread(LPVOID unused)
{
#if defined(__SWITCH__)
    { extern void xbox_nx_thread_name(const char *); xbox_nx_thread_name("RESCUE"); }   /* SSX3NX_CPU_STATS */
#endif
    DWORD rescued_call = 0, reported_call = 0;
    unsigned n = 0;
    char diag[512];
    (void)unused;
    for (;;) {
        DWORD since = s_block_since, now;
        uint32_t t = s_block_t, dev, fence, cur;
        Sleep(1);
        now = xbox_TickCountMs();
        {
            /* RECOMP_GUESTCPU_STATS=1: once a second, the longest the guest
             * CPU stayed with one thread (and which, host tid), the most
             * threads waiting for it, and how many holds passed 10 ms --
             * sampled from here, a host thread, every millisecond. */
            static int on = -1;
            static unsigned long hmax, htid, long_holds, last_tid, sec;
            static unsigned long share_tid[16], share_ms[16];
            static int nshare;
            static long wmax;
            extern void xbox_GuestCpuInfo(unsigned long *, unsigned long *, long *);
            if (on < 0)
            {
                const char *e = getenv("RECOMP_GUESTCPU_STATS");
                on = e && *e && *e != '0';      /* =0 is off, as unset */
            }
            if (on) {
                unsigned long tid, held;
                long w;
                xbox_GuestCpuInfo(&tid, &held, &w);
                {
                    /* A hold past 25 ms: that thread's stack, once per hold,
                     * at most 20 in a run. */
                    static unsigned long caught_tid, caught_since, caught;
                    extern void ssx3_StackOfThread(unsigned long tid, const char *why);
                    if (held > 25 && caught < 20 && (tid != caught_tid || now - held != caught_since)) {
                        char why[48];
                        caught_tid = tid; caught_since = now - held; caught++;
                        snprintf(why, sizeof why, "held%lums", held);
                        ssx3_StackOfThread(tid, why);
                    }
                }
                {
                    /* Share of the guest CPU per holder: one sample = 1 ms. */
                    int k;
                    for (k = 0; k < nshare && share_tid[k] != tid; k++)
                        ;
                    if (k == nshare && nshare < 16) { share_tid[k] = tid; share_ms[k] = 0; nshare++; }
                    if (k < nshare) share_ms[k]++;
                }
                if (held > hmax) { hmax = held; htid = tid; }
                if (w > wmax) wmax = w;
                if (held == 10 || (held > 10 && tid != last_tid)) long_holds++;
                last_tid = tid;
                if (now - sec >= 1000) {
                    if (sec)
                    {
                        extern DWORD g_ssx3_main_tid;
                        int k, r;
                        fprintf(stderr, "[GUESTCPU-STATS] longest hold %lu ms (thread %lu), holds over 10 ms %lu,"
                                " waiters <= %ld | share:", hmax, htid, long_holds, wmax);
                        for (r = 0; r < 4; r++) {
                            int b = -1;
                            for (k = 0; k < nshare; k++)
                                if (share_ms[k] && (b < 0 || share_ms[k] > share_ms[b])) b = k;
                            if (b < 0) break;
                            fprintf(stderr, " %s%lu %lu ms", !share_tid[b] ? "free" : share_tid[b] == g_ssx3_main_tid ? "main:" : "",
                                    share_tid[b] ? share_tid[b] : 0ul, share_ms[b]);
                            share_ms[b] = 0;
                        }
                        fprintf(stderr, "\n");
                    }
                    sec = now; hmax = htid = long_holds = 0; wmax = 0; nshare = 0;
                }
            }
        }
        {
            /* RECOMP_SLOW_STACKS=<ms>: in game, a frame still open after
             * <ms> (no flip yet): the native stacks of the main thread, the
             * GPU executor and the flip thread, right then ([HOLDSTACK]
             * slowNNNms-main / -exec / -flip; tools/slowstacks.py names
             * them), and again every
             * further <ms> while it lasts. At most 60 in a run. */
            static int thr = -1;
            static uint32_t sampled_flip, next_at;
            static unsigned caught;
            extern volatile uint32_t ssx3_last_flip_ms, ssx3_exec_tid, ssx3_flip_tid;
            extern DWORD g_ssx3_main_tid;
            extern void ssx3_StackOfThread(unsigned long tid, const char *why);
            if (thr < 0) {
                const char *e = getenv("RECOMP_SLOW_STACKS");
                thr = e ? atoi(e) : 0;
                if (thr && thr < 20) thr = 50;
            }
            if (thr && caught < 60) {
                uint32_t lf = ssx3_last_flip_ms;
                if (lf != sampled_flip) { sampled_flip = lf; next_at = (uint32_t)thr; }
                /* (a flip right after `now` was read makes now - lf negative) */
                if (lf && (int32_t)(now - lf) >= (int32_t)next_at && ssx3_InGame()) {
                    char why[48];
                    snprintf(why, sizeof why, "slow%lums-main", (unsigned long)(now - lf));
                    if (g_ssx3_main_tid) ssx3_StackOfThread(g_ssx3_main_tid, why);
                    snprintf(why, sizeof why, "slow%lums-exec", (unsigned long)(now - lf));
                    if (ssx3_exec_tid) ssx3_StackOfThread(ssx3_exec_tid, why);
                    snprintf(why, sizeof why, "slow%lums-flip", (unsigned long)(now - lf));
                    if (ssx3_flip_tid) ssx3_StackOfThread(ssx3_flip_tid, why);
                    next_at += (uint32_t)thr;
                    caught++;
                }
            }
        }
        if (!since || since != s_block_since || now - since < 2)
            continue;
        dev = MEM32(0x0024B0D8u);
        if (!dev)
            continue;
        fence = MEM32(MEM32(dev + 0x30));
        cur = MEM32(dev + 0x2C);
        if (cur - t >= cur - fence) {
            if (since == rescued_call)
                continue;               /* already woken; let it run */
            rescued_call = since;
            n++;
            if (n <= 5 || n % 1000 == 0) {
                xbox_Nv2aSwmDiag(diag, sizeof diag);
                fprintf(stderr, "[BLOCK-RESCUE] #%u waited %lu ms for time %08X, fence %08X cur %08X"
                        " put %08X get %08X | %s\n", n, (unsigned long)(now - since), t, fence, cur,
                        MEM32(0xFD800040u), MEM32(0xFD800044u), diag);
                fflush(stderr);
            }
            xbox_KeSetEventFromHost(dev + 0x1DBC);
        } else if (now - since >= 2000 && since != reported_call) {
            reported_call = since;
            xbox_Nv2aSwmDiag(diag, sizeof diag);
            fprintf(stderr, "[BLOCK-STUCK] waited %lu ms for time %08X, fence %08X cur %08X wr %08X"
                    " put %08X get %08X | %s\n", (unsigned long)(now - since), t, fence, cur,
                    MEM32(dev), MEM32(0xFD800040u), MEM32(0xFD800044u), diag);
            fflush(stderr);
        }
    }
}

void sub_00234BE0(void)
{
    static volatile LONG rescue_started;
    static int on = -1;
    static uint32_t last_t;
    static unsigned repeats;
    uint32_t t = MEM32(g_esp + 4), flags = MEM32(g_esp + 8);
    if (on < 0)
        on = getenv("RECOMP_BLOCK_TRACE") != NULL;
    if (on) {
        /* Quiet while waits complete: only a time waited for again and again
         * (1st, 2nd, 10th, 100th, ... repeat) is logged, with the fence
         * record D3D keeps for it (dev+0x60 + ((t >> 1) & 63) * 8: time,
         * pushbuffer position) and the words at that position, where the
         * wake-up NOP gets patched in (+0x10..+0x1C). */
        uint32_t dev = MEM32(0x0024B0D8u);
        if (t != last_t) {
            repeats = 0;
            last_t = t;
        } else if (dev && (++repeats <= 2 || repeats == 10 || repeats == 100
                           || repeats % 1000 == 0)) {
            uint32_t rec = dev + 0x60 + ((t >> 1) & 63u) * 8, pos = MEM32(rec + 4);
            int pos_ok = pos >= 0x80000000u && pos < 0x84000000u;
            fprintf(stderr, "[BLOCK] %lu time %08X flags %X rep %u | fence %08X cur %08X | wr %08X"
                    " put %08X get %08X pb %08X-%08X ring %X | rec %08X @%08X: %08X %08X %08X %08X\n",
                    (unsigned long)GetTickCount(), t, flags, repeats,
                    MEM32(MEM32(dev + 0x30)), MEM32(dev + 0x2C), MEM32(dev),
                    MEM32(0xFD800040u), MEM32(0xFD800044u), MEM32(dev + 0x24), MEM32(dev + 0x28),
                    MEM32(dev + 0x40), MEM32(rec), pos,
                    pos_ok ? MEM32(pos + 0x10) : 0, pos_ok ? MEM32(pos + 0x14) : 0,
                    pos_ok ? MEM32(pos + 0x18) : 0, pos_ok ? MEM32(pos + 0x1C) : 0);
            fflush(stderr);
        }
    }
    if (!rescue_started && InterlockedExchange(&rescue_started, 1) == 0) {
        const char *e = getenv("RECOMP_BLOCK_RESCUE");
        if (!(e && e[0] == '0'))
            CloseHandle(CreateThread(NULL, 0, block_rescue_thread, NULL, 0, NULL));
    }
    s_block_t = t;
    s_block_since = xbox_TickCountMs();
    sub_00234BE0_gen();
    s_block_since = 0;
}

/*
 * D3D resource Lock (sub_002342E0(res, flags), ret 8; returns the data
 * pointer | 0x80000000). Unless flags has 0x10 it pushes a vertex-cache
 * flush; unless it has 0x20 / 0x80 (no-overwrite / read-only) it calls
 * BlockUntilNotBusy (sub_00234F90): a resource still bound on the device
 * (internal refcount, Common & 0x780000) waits for ALL submitted GPU work
 * -- BlockOnTime(dev->cur) -- otherwise for its own last-use time (+8).
 *
 * The race frame locks one of three rotating buffers once a frame
 * (sub_001F1F20, return 0x001F261F), always by its last-use time
 * ([LOCKWAIT], 2026-11-24): near 0 in most seconds, 1-20 ms a frame in the
 * slow ones -- while the executor was itself partly idle (EXEC 79% busy).
 * D3D's wait for a time not yet reached is the far path: a wake-up NOP
 * patched into the pushbuffer, a kick, then the event at dev+0x1DBC, set by
 * the GPU interrupt's DPC -- executor -> software method -> TIMER thread ->
 * ISR and DPC (each taking the guest CPU) -> KeSetEvent -> the game thread
 * taking the guest CPU back. On three busy cores every hop can be late, and
 * the executor sits idle behind the fence meanwhile.
 *
 * So a lock whose time is not reached (and whose fence is already in the
 * pushbuffer: time != dev->cur) kicks what is queued, lets the guest CPU go
 * and watches the fence word itself (the executor's semaphore release
 * writes it), every 50 us, up to 250 ms; then the original runs and finds
 * the time reached -- same wait condition, same flush, only the wake-up is
 * direct. Measured, it did not help (the wait is the executor's real lag)
 * and hit its cap 5 times: off by default, SSX3NX_LOCK_FIX=1 turns it on.
 *
 * With SSX3NX_SPLIT_STATS / SSX3NX_CPU_STATS on, a [LOCKWAIT] line follows
 * each [SPLIT]: per call site (return address) the locks, how many took
 * each wait path and the time spent in the lock, then the direct waits:
 * how many, their total and longest, how many found the time already
 * reached, and timeouts.
 */
extern void sub_002342E0_gen(void);
extern DWORD g_ssx3_main_tid;
extern int  xbox_GuestCpuWaitBegin(void);
extern void xbox_GuestCpuWaitEnd(int held);
#if defined(__SWITCH__)
extern unsigned int svcSleepThread(long long nano);
#endif

#define LW_SITES 8
static struct {
    uint32_t site;
    unsigned n, nfull, ntime, nnone;
    LONGLONG full, time, none, max;
} s_lw[LW_SITES];
static unsigned s_lw_direct, s_lw_reached, s_lw_timeout, s_lw_pending;
static LONGLONG s_lw_dwait, s_lw_dmax;
static int s_lw_fix = -1;

void ssx3_LockWaitReport(double ms)
{
    int i, any = 0;
    for (i = 0; i < LW_SITES; i++) {
        if (!s_lw[i].n)
            continue;
        if (!any)
            fprintf(stderr, "[LOCKWAIT]");
        any = 1;
        fprintf(stderr, " %08X: %u locks, full %u %.2f ms, time %u %.2f ms, none %u %.2f ms, max %.2f;",
                s_lw[i].site, s_lw[i].n, s_lw[i].nfull, (double)s_lw[i].full * ms,
                s_lw[i].ntime, (double)s_lw[i].time * ms, s_lw[i].nnone, (double)s_lw[i].none * ms,
                (double)s_lw[i].max * ms);
        s_lw[i].n = s_lw[i].nfull = s_lw[i].ntime = s_lw[i].nnone = 0;
        s_lw[i].full = s_lw[i].time = s_lw[i].none = s_lw[i].max = 0;
    }
    if (any || s_lw_direct || s_lw_reached) {
        fprintf(stderr, "%s direct fence wait %s: %u waits %.2f ms (max %.2f), %u already reached,"
                " %u fence not yet queued, %u timeouts\n",
                any ? "" : "[LOCKWAIT]", s_lw_fix > 0 ? "on" : "off", s_lw_direct,
                (double)s_lw_dwait * ms, (double)s_lw_dmax * ms, s_lw_reached, s_lw_pending,
                s_lw_timeout);
    }
    s_lw_direct = s_lw_reached = s_lw_timeout = s_lw_pending = 0;
    s_lw_dwait = s_lw_dmax = 0;
}

/* D3D's test: time t is reached once cur - t >= cur - fence. */
static int lw_reached(uint32_t dev, uint32_t t)
{
    uint32_t cur = MEM32(dev + 0x2C), fence = MEM32(MEM32(dev + 0x30));
    return cur - t >= cur - fence;
}

static void lw_nap(void)
{
#if defined(__SWITCH__)
    svcSleepThread(50000);
#else
    SwitchToThread();
#endif
}

void sub_002342E0(void)
{
    uint32_t ret = MEM32(g_esp), res = MEM32(g_esp + 4), flags = MEM32(g_esp + 8);
    uint32_t dev = MEM32(0x0024B0D8u);
    int path = 0;                                   /* 0 no wait, 1 full drain, 2 own time */
    int game = GetCurrentThreadId() == g_ssx3_main_tid;
    int stats = split_on() && game;
    LONGLONG t0 = 0, d;

    if (s_lw_fix < 0) {
        /* Off by default: measured (2026-11-24) it only moved the wait
         * (svcWait 9.2% -> 1.9% + its own sleeps 6.5%) -- the executor really
         * is behind in the slow seconds -- and 5 waits ran into the 250 ms
         * cap. =1 turns it on. */
        const char *e = getenv("SSX3NX_LOCK_FIX");
        s_lw_fix = e && *e && *e != '0';
        fprintf(stderr, "[LOCKWAIT] D3D lock waits: %s (SSX3NX_LOCK_FIX)\n",
                s_lw_fix ? "direct on the fence word" : "the original event wake-up");
    }
    if (dev && !(flags & 0xA0u))
        path = (MEM32(res) & 0x00780000u) ? 1 : MEM32(res + 8) ? 2 : 0;

    if (path == 2 && s_lw_fix > 0 && game) {
        uint32_t t = MEM32(res + 8);
        if (lw_reached(dev, t)) {
            if (stats) s_lw_reached++;
        } else if (t == MEM32(dev + 0x2C)) {
            if (stats) s_lw_pending++;              /* its fence is not queued yet: D3D adds it */
        } else {
            LONGLONG w0 = split_now(), lim = s_split.freq / 4;    /* 250 ms */
            int held, ok = 0;
            PUSH32(g_esp, 0x00234FB4u);             /* a return address in BlockUntilNotBusy */
            g_ecx = dev;
            sub_00234A10();                         /* KickOff: plain ret */
            held = xbox_GuestCpuWaitBegin();
            for (;;) {
                if (lw_reached(dev, t)) { ok = 1; break; }
                if (split_now() - w0 > lim) break;
                lw_nap();
            }
            xbox_GuestCpuWaitEnd(held);
            if (stats) {
                d = split_now() - w0;
                s_lw_dwait += d;
                if (d > s_lw_dmax) s_lw_dmax = d;
                s_lw_direct++;
                if (!ok) s_lw_timeout++;
            }
        }
    }

    if (stats)
        t0 = split_now();
    sub_002342E0_gen();
    if (stats) {
        int i;
        d = split_now() - t0;
        for (i = 0; i < LW_SITES && s_lw[i].n && s_lw[i].site != ret; i++)
            ;
        if (i < LW_SITES) {
            s_lw[i].site = ret;
            s_lw[i].n++;
            if (path == 1)      { s_lw[i].nfull++; s_lw[i].full += d; }
            else if (path == 2) { s_lw[i].ntime++; s_lw[i].time += d; }
            else                { s_lw[i].nnone++; s_lw[i].none += d; }
            if (d > s_lw[i].max) s_lw[i].max = d;
        }
    }
}

/*
 * D3D's PGRAPH interrupt handler (sub_0023BA20, called from its interrupt DPC
 * 0x0023BC60), wrapped so a software-method trap is seen exactly once. The
 * handler acknowledges by writing PGRAPH_INTR back with the value it read --
 * write-1-to-clear on hardware, a no-op on our RAM-backed registers -- and the
 * DPC re-runs it for as long as PMC_INTR_0 bit 12 stays set. Every re-run
 * handled the same trapped NOP again: SSX 3 schedules flips with them, and
 * one trap became thousands of flips, each pushing the flip target a vblank
 * further out until display changes waited forever. The toolkit clears the
 * trap the moment the handler returns.
 */
extern void sub_0023BA20_gen(void);
extern void xbox_Nv2aSwmHandled(void);

void sub_0023BA20(void)
{
    sub_0023BA20_gen();
    xbox_Nv2aSwmHandled();
}

/*
 * EA's allocator (sub_001A9BD0, ~300 direct callers), wrapped to report
 * failures. The race load (Snow Jam) ends up using a NULL script register
 * array allocated in sub_0016B4F0; this says whether the heap -- a fixed
 * 0x2C80000-byte XPhysicalAlloc block at [0x3A9334], size [0x3A9338], heap
 * object 0x3A9368 -- is really exhausted or a single request is bad.
 * cdecl: [esp+4] size, [esp+8] name/tag, [esp+12] flags.
 */
extern void sub_001A9BD0_gen(void);

void sub_001A9BD0(void)
{
    static volatile LONG failures, calls;
    static volatile long long requested;
    uint32_t ret_va = MEM32(g_esp);
    uint32_t size = MEM32(g_esp + 4);
    uint32_t tag = MEM32(g_esp + 8);
    uint32_t flags = MEM32(g_esp + 12);

    InterlockedIncrement(&calls);
    #ifdef _WIN32
    InterlockedExchangeAdd64(&requested, size);
#else
    __sync_fetch_and_add(&requested, size);
#endif
    sub_001A9BD0_gen();
    if (g_eax == 0 && InterlockedIncrement(&failures) <= 24)
        fprintf(stderr, "  [ALLOC] FAILED size=0x%X (%u) tag=0x%08X flags=0x%08X "
                        "caller=0x%08X  (call #%ld, %lld bytes requested so far)\n",
                size, size, tag, flags, ret_va, calls, requested);
}

/*
 * Bring-up tracing for the frame-timer object (0x80592400 on a normal boot):
 * the main thread waits on its +0x10 event in sub_001ADF40, the worker thread
 * (sub_001AE0E0) waits on +0x34, and sub_001AE020 is its timeSetEvent
 * callback. All are reached through vtables or the timer thread's callback
 * pointer, so recomp_lookup_manual routes them here without regenerating.
 * Enabled by RECOMP_TRACE_FRAMETIMER=1.
 */
#include <stdio.h>
#include <stdlib.h>

extern void sub_001AE020(void);
extern void sub_001ADF40(void);
extern void sub_001ADF50(void);
extern void sub_001ADF60(void);
extern void sub_001ADF70(void);
extern void sub_001ADF90(void);
extern void sub_000E1AE0(void);   /* app vtbl[6]: sample input into the ring */
extern void sub_000E1A80(void);   /* app vtbl[5]: is an input frame (update) due */
extern void sub_000D7460(void);   /* loading state vtbl[6]: render */

static void trace_call(const char *name, void (*fn)(void), volatile LONG *n)
{
    long k = InterlockedIncrement(n);
    uint32_t ecx = g_ecx;

    if (k <= 8 || (k & 63) == 0)
        fprintf(stderr, "  [FRAMETIMER] %s #%ld tid=%lu ecx=%08X t=%lu\n",
                name, k, GetCurrentThreadId(), ecx, GetTickCount());
    fn();
}

/* Same, but logs the return value (al) whenever it changes, with the input
 * ring indices: guest 0x0036952C is the input manager, +0x2EE0 read and
 * +0x2EE4 write. */
static void trace_ret(const char *name, void (*fn)(void), volatile LONG *n,
                      volatile LONG *last)
{
    long k = InterlockedIncrement(n);
    long ret;
    uint32_t im, edi_in = g_edi, esi_in = g_esi, ebx_in = g_ebx;

    fn();
    ret = (long)(g_eax & 0xFF);
    if (ret != *last || (k & 63) == 0) {
        im = MEM32(0x0036952C);
        fprintf(stderr, "  [GATE] %s #%ld -> %ld  t=%lu  ring r=%u w=%u"
                "  edi_in=%08X esi_in=%08X ebx_in=%08X\n",
                name, k, ret, GetTickCount(),
                im ? MEM32(im + 0x2EE0) : 0, im ? MEM32(im + 0x2EE4) : 0,
                edi_in, esi_in, ebx_in);
        *last = ret;
    }
}

#define TRACED_RET(va)                                                 \
    static volatile LONG n_##va, last_##va = -1;                       \
    static void traced_##va(void) { trace_ret(#va, va, &n_##va, &last_##va); }

#define TRACED(va)                                                     \
    static volatile LONG n_##va;                                       \
    static void traced_##va(void) { trace_call(#va, va, &n_##va); }

TRACED(sub_001AE020)
TRACED(sub_001ADF40)
TRACED(sub_001ADF50)
TRACED(sub_001ADF60)
TRACED(sub_001ADF70)
TRACED(sub_001ADF90)
TRACED(sub_000E1AE0)
TRACED_RET(sub_000E1A80)
TRACED_RET(sub_000D7460)

/* RECOMP_FRAMETIMER_STATS=1: how regularly the frame timer's callback
 * (sub_001AE020, a one-shot XAPI timer the game re-arms every 1000/60 ms
 * from its own millisecond clock) actually runs -- per second: calls, mean,
 * min and max interval, and how many were over 20 ms. */
static void frametimer_stats(void)
{
    static LARGE_INTEGER f, last, sec;
    static double sum, mn = 1e9, mx, gap_max, fire_late_max;
    static unsigned long hold_max, hold_tid;
    static long wait_max;
    static int n, late;
    LARGE_INTEGER now;
    extern double xbox_TimerLastFire(double *late_ms, double *now_ms);
    extern void xbox_GuestCpuInfo(unsigned long *tid, unsigned long *held_ms, long *waiters);
    {
        /* Who holds the guest CPU right now, and for how long: the timer
         * work (DPCs) needs it, and late in a long session it waited for it. */
        unsigned long tid, held;
        long waiters;
        xbox_GuestCpuInfo(&tid, &held, &waiters);
        if (held > hold_max) { hold_max = held; hold_tid = tid; }
        if (waiters > wait_max) wait_max = waiters;
    }
    {
        /* The last kernel timer to fire is (nearly always) the XAPI timer
         * queue's: the gap to here is its thread getting going. */
        double fl, qn, fired = xbox_TimerLastFire(&fl, &qn);
        if (qn - fired > gap_max) gap_max = qn - fired;
        if (fl > fire_late_max) fire_late_max = fl;
    }
    QueryPerformanceCounter(&now);
    if (!f.QuadPart) {
        QueryPerformanceFrequency(&f);
        sec = now;
    }
    if (last.QuadPart) {
        double d = (double)(now.QuadPart - last.QuadPart) * 1e3 / (double)f.QuadPart;
        sum += d; n++;
        if (d < mn) mn = d;
        if (d > mx) mx = d;
        if (d > 20.0) late++;
    }
    last = now;
    if ((double)(now.QuadPart - sec.QuadPart) >= (double)f.QuadPart) {
        if (n)
            fprintf(stderr, "[FRAMETIMER] %d calls, interval mean %.2f min %.2f max %.2f ms, %d over 20 ms"
                    " | timer fired late <= %.2f ms, fire->callback <= %.2f ms"
                    " | guest CPU held <= %lu ms (thread %lu), waiters <= %ld\n",
                    n, sum / n, mn, mx, late, fire_late_max, gap_max, hold_max, hold_tid, wait_max);
        sec = now; sum = 0; n = late = 0; mn = 1e9; mx = 0; gap_max = fire_late_max = 0;
        hold_max = hold_tid = 0; wait_max = 0;
    }
    sub_001AE020();
}

void *ssx3_lookup_trace(uint32_t va)
{
    static int on = -1, stats = -1;

    if (stats < 0)
        stats = getenv("RECOMP_FRAMETIMER_STATS") != NULL;
    if (stats && va == 0x001AE020)
        return frametimer_stats;

    if (on < 0)
        on = getenv("RECOMP_TRACE_FRAMETIMER") != NULL;
    if (!on)
        return NULL;
    switch (va) {
    case 0x001AE020: return traced_sub_001AE020;
    case 0x001ADF40: return traced_sub_001ADF40;
    case 0x001ADF50: return traced_sub_001ADF50;
    case 0x001ADF60: return traced_sub_001ADF60;
    case 0x001ADF70: return traced_sub_001ADF70;
    case 0x001ADF90: return traced_sub_001ADF90;
    case 0x000E1AE0: return traced_sub_000E1AE0;
    case 0x000E1A80: return traced_sub_000E1A80;
    case 0x000D7460: return traced_sub_000D7460;
    }
    return NULL;
}

/*
 * The collision gather (2026-10-22, a crash in a Metro City race): a query
 * object holds three lists of nearby objects -- +0x08 count / +0x0C entries
 * (64), +0x10C / +0x110 (64), +0x210 / +0x214 (512). The gathers (e.g.
 * sub_001C0310) pass a descriptor of {entries, count pointer, capacity, arg}
 * per list; the appenders sub_001BD0C0 (list 0), sub_001BD170 (list 1, this =
 * descriptor + 0x10) and sub_001BD300 (list 2 itself, entries at
 * descriptor + 0x20) never check the capacity. A gather that leaves a list
 * out marks its count 0xFFFFFFFF. The query sub_001BDAE0 walks list 2 and
 * crashed on an entry 0xFFC00000 (a float NaN, not a pointer): either list 1
 * overflowed into list 2's count (+0x210 is right after list 1's 64
 * entries), or list 2 was never gathered. Logged here ([GATHER]) and list
 * 2's walk is bounded to its 512 entries (an ungathered list counts as 0).
 */
extern void sub_001BD0C0_gen(void);
extern void sub_001BD170_gen(void);
extern void sub_001BDAE0_gen(void);

static void gather_check(uint32_t desc, const char *which)
{
    uint32_t cnt_ptr = MEM32(desc + 4), cap = MEM32(desc + 8), n;
    static unsigned said;
    if (cnt_ptr < 0x10000u)
        return;
    n = MEM32(cnt_ptr);
    if (n > cap && n != 0xFFFFFFFFu && said < 20) {
        said++;
        fprintf(stderr, "[GATHER] %s list overflow: %u entries, room for %u (count at %08X, caller %08X)\n",
                which, n, cap, cnt_ptr, MEM32(g_esp));
    }
}

void sub_001BD0C0(void)
{
    uint32_t desc = g_ecx;
    sub_001BD0C0_gen();
    gather_check(desc, "0");
}

void sub_001BD170(void)
{
    uint32_t desc = g_ecx;
    sub_001BD170_gen();
    gather_check(desc, "1");
}

/* List 2 (sub_001BD300: this = the descriptor, arg = an octree node): lists
 * 0 and 1 through their appenders, then the node's objects ([node+0x28],
 * linked through +0) into list 2 -- in C, with list 2's capacity
 * (descriptor + 0x28, 512) checked: what does not fit is skipped instead of
 * written past the list. */
void sub_001BD300(void)
{
    uint32_t desc = g_ecx, node = MEM32(g_esp + 4), o;
    uint32_t cap = MEM32(desc + 0x28);
    PUSH32(g_esp, node);
    g_ecx = desc;
    PUSH32(g_esp, 0x001BD30Eu);       /* a return address inside the original */
    sub_001BD0C0();                   /* ret 4 */
    PUSH32(g_esp, node);
    g_ecx = desc + 0x10;
    PUSH32(g_esp, 0x001BD317u);
    sub_001BD170();                   /* ret 4 */
    for (o = MEM32(node + 0x28); o; o = MEM32(o)) {
        uint32_t cnt = MEM32(desc + 0x24), n = MEM32(cnt);
        if (cap && cap <= 0x10000u && n >= cap) {
            static unsigned said;
            if (said++ < 20)
                fprintf(stderr, "[GATHER] list 2 full (%u): further objects skipped (caller %08X)\n",
                        cap, MEM32(g_esp));
            break;
        }
        ST32(MEM32(desc + 0x20) + n * 4, o);
        ST32(cnt, n + 1);
    }
    g_esp += 8;                       /* ret 4 */
}

void sub_001BDAE0(void)
{
    uint32_t self = g_ecx, n = self >= 0x10000u ? MEM32(self + 0x210) : 0;
    if (n > 0x200u) {
        static unsigned said;
        if (said++ < 20)
            fprintf(stderr, "[GATHER] query on list 2 with count %08X (%s), caller %08X: bounded\n", n,
                    n == 0xFFFFFFFFu ? "never gathered" : "overflowed", MEM32(g_esp));
        ST32(self + 0x210, n == 0xFFFFFFFFu ? 0u : 0x200u);
        sub_001BDAE0_gen();
        ST32(self + 0x210, n);
        return;
    }
    sub_001BDAE0_gen();
}

/*
 * Draw queue safeguard. The renderer ([0x369528], vtable 0x2F7E50) queues
 * draw entries during the update and runs them at the flush
 * (sub_001F3020 -> sub_001F26A0 -> sub_001EE540, one sub_001EE440 per
 * entry): an entry is 36 bytes, +0 the object to draw (its vtable's first
 * method draws it), +4 its render state, +0x20 the index of the next entry
 * in the same chain (0xFFFF = end), entries at [renderer+0x81B0].
 * User's crash (2026-11-03, The Throne, 20 min in, crossing from Peak 2 to
 * Peak 1 at draw distance 2x): an entry's object had a null first method and
 * then a garbage vtable (0xC3B4F988) -- an object freed or overwritten
 * between queueing and the flush, most likely while the world streamed one
 * peak out. Every object in the chain is checked first (in guest RAM, vtable
 * in .rdata, first method in code); a bad chain is skipped for this frame
 * and logged ([DRAWQ]) instead of crashing.
 */
static int drawq_va_ok(uint32_t va)
{
    return (va >= 0x00010000u && va < 0x03FFFFF0u) || (va >= 0x80000000u && va < 0x83FFFFF0u);
}

static int drawq_entry_ok(uint32_t ren, uint32_t e, uint32_t *bad_obj, uint32_t *bad_vt)
{
    int k;
    for (k = 0; k < 4096; k++) {
        uint32_t obj, vt, m, next;
        if (!drawq_va_ok(e))
            return 0;
        obj = MEM32(e);
        vt = drawq_va_ok(obj) ? MEM32(obj) : 0;
        m = vt >= 0x00281C40u && vt < 0x002FB500u ? MEM32(vt) : 0;
        if (!drawq_va_ok(obj) || !(vt >= 0x00281C40u && vt < 0x002FB500u)
            || !(m >= 0x00011000u && m < 0x00281C40u)) {
            *bad_obj = obj;
            *bad_vt = vt;
            return 0;
        }
        next = MEM16(e + 0x20);
        if (next == 0xFFFFu)
            return 1;
        if (!drawq_va_ok(ren + 0x81B0u))
            return 0;
        e = MEM32(ren + 0x81B0u) + next * 36u;
    }
    return 0;
}

extern void sub_001EE440_gen(void);

void sub_001EE440(void)
{
    static unsigned skipped;
    uint32_t ren = g_ecx, e = MEM32(g_esp + 4), bad_obj = 0, bad_vt = 0;
    if (!drawq_entry_ok(ren, e, &bad_obj, &bad_vt)) {
        if (++skipped <= 5 || skipped % 100 == 0)
            log_msg(LOG_WARN, "DRAWQ", "draw entry %08X skipped: object %08X vtable %08X not valid "
                    "(%u so far; was a crash, see ssx3_overrides.c)", e, bad_obj, bad_vt, skipped);
        g_esp += 8;                      /* stdcall: return address + the entry */
        return;
    }
    sub_001EE440_gen();
}

/*
 * The game's boost cheat (2026-11-09). Every rider has a code detector at
 * object+0xDA0 (built by sub_0013FBE0); its first word is the class's
 * vbtable (0x00282B64 player, 0x0028257C computer) and the rider base --
 * what the rider manager's slots point to, det+0x100 -- is at det+[[det]+4].
 * The update runs for every rider; only player 1's is touched here. The rider code reports three button events into byte +7:
 * 0x10 boost pressed (sub_0002CC50), 0x20 jump pressed on the ground, i.e.
 * the prewind (sub_0002E4C0), 0x40 a handplant attempt (sub_000296F0), via
 * sub_0013FB80. Once per frame sub_0013FD20 (this wrapper) runs the matcher
 * sub_0013FC40 -- +4 state (0 counting, 1 on, 0xFF wrong), +5 step, +6 boost
 * presses since the last jump: each jump must come after exactly table
 * 0x00329070[step] boosts, (5,1,0,4,1,0,3,1,0), so the code is
 *   5x boost, jump, boost, jump, jump, 4x boost, jump, boost, jump, jump,
 *   3x boost, jump, boost, jump, jump
 * with every press a separate one. A wrong count sets 0xFF until the next
 * handplant attempt starts over. While on (+4 == 1), the update writes the
 * rider's uberLevel +0x360 = 11, boost meter +0x364 = 1, the uber/HUD timers
 * +0x354/+0x358/+0x35C = 60 s, boostMode +0x370 = 0 (meter pinned full) and,
 * while boosting (+0x368 > 0), pulls the speed toward boostMaxSpeed (+0x378)
 * by +0x380 and the velocity (+0x250) toward the board's ground-forward
 * direction (+0x400) by +0x37C -- endless top-speed boost that holds its
 * line. Handplant while on toggles the rider's +0x374; jump + handplant
 * together sets 0x398550 = 8, which switches every detector off for 8 frames.
 * A non-zero byte 0x367A98 keeps it off.
 *
 * For testing full rides: F7 (live.c) or RECOMP_BOOST_CHEAT=1 turns it on
 * for player 1 and keeps it on through every event until F7 again (or the
 * game's own off combo). The game's own code entry is logged too.
 */
extern void sub_0013FD20_gen(void);
extern uint32_t ssx3_RiderObj(int i);        /* game_state.c */
extern void ssx3_AutopilotStep(uint32_t rider);  /* autopilot.c */
extern void xbox_FramebufferOsd(const char *text);

static volatile LONG s_cheat_keep = -1;      /* -1 = not read yet, 0 off, 1 keep on */
static volatile LONG s_cheat_off_req;
static volatile LONG s_cheat_on_now;

static int cheat_keep(void)
{
    if (s_cheat_keep < 0) {
        const char *e = getenv("RECOMP_BOOST_CHEAT");
        InterlockedCompareExchange(&s_cheat_keep, e && e[0] && e[0] != '0' ? 1 : 0, -1);
        if (s_cheat_keep)
            log_msg(LOG_INFO, "SETTINGS", "boost cheat on for every event (RECOMP_BOOST_CHEAT)");
    }
    return (int)s_cheat_keep;
}

/* F7: returns the new setting (1 on). */
int ssx3_BoostCheatToggle(void)
{
    int on = !(cheat_keep() || s_cheat_on_now);
    InterlockedExchange(&s_cheat_keep, on);
    if (!on)
        InterlockedExchange(&s_cheat_off_req, 1);
    return on;
}

int ssx3_BoostCheatOn(void)
{
    return (int)s_cheat_on_now;
}

void sub_0013FD20(void)
{
    static const uint8_t code[9] = { 5, 1, 0, 4, 1, 0, 3, 1, 0 };
    uint32_t det = g_ecx;
    uint32_t vbt = MEM32(det), p1 = ssx3_RiderObj(0);
    int player = p1 && vbt >= 0x00281C40u && vbt < 0x002FB500u && det + MEM32(vbt + 4) == p1;
    uint8_t st0 = 0, step0 = 0, n0 = 0, st, step;
    int forced = 0;
    if (player) {
        cheat_keep();
        if (InterlockedExchange(&s_cheat_off_req, 0) && MEM8(det + 4) == 1) {
            ST32(det + 4, 0);                /* state, step, count, events */
            forced = 2;
        } else if (s_cheat_keep && MEM8(det + 4) != 1) {
            ST8(det + 4, 1);
            ST8(det + 5, 0);
            ST8(det + 6, 0);
            forced = 1;
        }
        st0 = MEM8(det + 4);
        step0 = MEM8(det + 5);
        n0 = MEM8(det + 6);
    }
    sub_0013FD20_gen();
    if (!player)
        return;
    ssx3_AutopilotStep(p1);
    st = MEM8(det + 4);
    step = MEM8(det + 5);
    if (forced == 1 && st != 1) {
        static int told;
        if (!told++)
            log_msg(LOG_WARN, "PLAY", "boost cheat: the game keeps it off here (0x367A98 = %u)",
                    MEM8(0x00367A98u));
    } else if (forced == 1 && !s_cheat_on_now) {
        uint32_t base = det + MEM32(vbt + 4);
        float meter;
        uint32_t m = MEM32(base + 0x364);
        memcpy(&meter, &m, 4);
        log_msg(LOG_INFO, "PLAY", "boost cheat on for player 1 (F7 / RECOMP_BOOST_CHEAT)");
        log_msg(LOG_DEBUG, "PLAY", "boost cheat: detector %08X, rider base %08X, uberLevel %u, "
                "meter %.2f, boostMode %u", det, base, MEM32(base + 0x360), meter, MEM32(base + 0x370));
    } else if (forced == 2) {
        log_msg(LOG_INFO, "PLAY", "boost cheat off (F7)");
    } else if (st0 == 0 && st == 1) {
        log_msg(LOG_INFO, "PLAY", "boost cheat code entered: endless boost on");
        xbox_FramebufferOsd("boost cheat on (code entered)");
    } else if (st0 == 1 && st != 1) {
        log_msg(LOG_INFO, "PLAY", "boost cheat off (jump + handplant)");
        xbox_FramebufferOsd("boost cheat off");
        InterlockedExchange(&s_cheat_keep, 0);
    } else if (st0 == 0 && st == 0 && step > step0) {
        log_msg(step >= 2 ? LOG_INFO : LOG_DEBUG, "PLAY", "boost cheat code: step %u of 9 right", step);
    } else if (st0 == 0 && st == 0xFF) {
        log_msg(step0 >= 2 ? LOG_INFO : LOG_DEBUG, "PLAY",
                "boost cheat code: jump after %u boosts at step %u, wanted %u; "
                "a handplant attempt starts it over", n0, step0 + 1, step0 < 9 ? code[step0] : 0);
    }
    InterlockedExchange(&s_cheat_on_now, st == 1);
}


/* ── Native render leaves ─────────────────────────────────────────────────
 * The hottest small leaf functions of SSX 3's race frame ([GPROF], Metro
 * City at 1020 MHz), CRT and math helpers the lifted code runs as literal
 * x87 / SSE register traffic through guest memory:
 *
 *   sub_00212388  MSVC _ftol2: st(0) -> edx:eax, truncated      (2.6%)
 *   sub_001E7BE0  box vs view frustum: 0 in, 1 out, 2 straddles (3.1%)
 *   sub_00149A80  4x4 matrix multiply, returns out              (2.2%)
 *   sub_0013B2E0  float RGBA -> packed 8-bit colour             (1.6%)
 *
 * The render tree above them (sub_001F3020 frame driver, sub_001F26A0 pass,
 * sub_001EE540 render-list walk, sub_001EE440 per-node virtual dispatch)
 * has almost no time of its own; its inclusive time is these leaves and the
 * node draws. SSX3NX_NATIVE_RENDER=0 runs the lifted versions (sub_X_gen).
 *
 * Each keeps what its caller can see: eax / edx, esp after the ret, the
 * guest memory it writes, the x87 stack, g_fp_cmp / g_fp_cc where it
 * compared, and g_ebp / g_seh_ebp left as the lifted prologues leave them
 * (frameless callers read those). Float results follow the original's
 * operation order with no fused multiply-add, so they round the same.
 * Only guest code calls these, so the x87 state is reached through x27 as
 * in the lifted code, not through a __thread lookup per access. */
#if defined(XBOX_GUEST_TS_IN_BLOCK) && !defined(XBOX_NO_GUEST_TS_REG)
#pragma push_macro("XBOX_GUEST_TS")
#undef XBOX_GUEST_TS
#define XBOX_GUEST_TS (*g_guest_tsr)
#define SSX3_NATIVE_TS_SWITCHED 1
#endif
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("fp-contract=off")
#elif defined(__clang__)
#pragma clang fp contract(off)
#elif defined(_MSC_VER)
#pragma fp_contract(off)
#endif
extern void sub_00212388_gen(void);
extern void sub_001E7BE0_gen(void);
extern void sub_00149A80_gen(void);
extern void sub_0013B2E0_gen(void);

static int s_native_render = -1;

static int native_render_on(void)
{
    if (s_native_render < 0) {
        const char *e = getenv("SSX3NX_NATIVE_RENDER");
        s_native_render = !(e && *e == '0');
        fprintf(stderr, "[NATIVE] _ftol2, frustum test, matrix multiply, colour pack: %s"
                " (SSX3NX_NATIVE_RENDER)\n", s_native_render ? "native C" : "lifted code");
    }
    return s_native_render;
}

/* fistp + the sign-of-remainder correction = truncation toward zero; NaN
 * and out of range give the x87 integer indefinite. */
static inline int64_t ftol2(double v)
{
    if (v >= -9223372036854775808.0 && v < 9223372036854775808.0)
        return (int64_t)v;
    return INT64_MIN;
}

/* _ftol2: pops st(0), edx:eax = it truncated. Plain ret. */
void sub_00212388(void)
{
    double v;
    int64_t r;
    if (!native_render_on()) {
        sub_00212388_gen();
        return;
    }
    v = g_fp_stack[g_fp_top & 7];
    g_fp_top = (g_fp_top + 1) & 7;
    r = ftol2(v);
    g_eax = (uint32_t)r;
    g_edx = (uint32_t)((uint64_t)r >> 32);
    g_ebp = g_seh_ebp = g_esp - 4;          /* its push ebp / mov ebp, esp */
    g_esp += 4;
}

/* Clip-space outcode of one corner: bits 0-2 x, y, z < -w (or unordered),
 * bits 3-5 x, y, z >= w where not already below. */
static inline uint32_t outcode(const float c[4])
{
    float w = c[3], nw = 0.0f - w;
    uint32_t lo = 0, hi = 0;
    int i;
    for (i = 0; i < 3; i++) {
        if (!(nw <= c[i])) lo |= 1u << i;
        if (w <= c[i])     hi |= 1u << i;
    }
    return (lo | ((hi & ~lo) << 3)) & 0x3F;
}

/* (const vec3 *min, const vec3 *max, const mat4 *m), ret 12: the box's
 * eight corners through m; 1 if all lie outside one plane, else 2 if any
 * is outside, else 0. The corner sums keep the original's order. */
void sub_001E7BE0(void)
{
    uint32_t esp0 = g_esp, all = 0x3F, any = 0;
    float a[3], b[3], m[16], X0[4], X1[4], Y0[4], Y1[4], Z0[4], Z1[4], c[4];
    uint32_t pa, pb, pm;
    int k;
    if (!native_render_on()) {
        sub_001E7BE0_gen();
        return;
    }
    pa = MEM32(esp0 + 4); pb = MEM32(esp0 + 8); pm = MEM32(esp0 + 12);
    for (k = 0; k < 3; k++) {
        a[k] = MEMF(pa + 4 * k);
        b[k] = MEMF(pb + 4 * k);
    }
    for (k = 0; k < 16; k++)
        m[k] = MEMF(pm + 4 * k);
    for (k = 0; k < 4; k++) {
        X0[k] = m[k] * a[0];      X1[k] = m[k] * b[0];
        Y0[k] = m[4 + k] * a[1];  Y1[k] = m[4 + k] * b[1];
        Z0[k] = m[8 + k] * a[2];  Z1[k] = m[8 + k] * b[2];
    }
#define CORNER(P, Q, R) do { uint32_t oc;                                  \
        for (k = 0; k < 4; k++) c[k] = ((P[k] + Q[k]) + R[k]) + m[12 + k]; \
        oc = outcode(c); all &= oc; any |= oc; } while (0)
    CORNER(X0, Y0, Z0);
    CORNER(X0, Y0, Z1);
    CORNER(X0, Z0, Y1);
    CORNER(Y0, Z0, X1);
    CORNER(X1, Y1, Z1);
    CORNER(X1, Y1, Z0);
    CORNER(X1, Z1, Y0);
    CORNER(Y1, Z1, X0);
#undef CORNER
    g_eax = all ? 1u : any ? 2u : 0u;
    g_ebp = g_seh_ebp = esp0 - 4;
    g_esp = esp0 + 16;
}

/* thiscall: ecx = A, (mat4 *out, const mat4 *B), ret 8: out = B * A, row i
 * = ((B[i][0] A0 + B[i][1] A1) + B[i][2] A2) + B[i][3] A3. Computed in
 * full before the store, as the original (out may alias either). */
void sub_00149A80(void)
{
    uint32_t esp0 = g_esp, pa = g_ecx, po, pb;
    float A[16], B[16], o[16];
    int i, k;
    if (!native_render_on()) {
        sub_00149A80_gen();
        return;
    }
    po = MEM32(esp0 + 4); pb = MEM32(esp0 + 8);
    for (k = 0; k < 16; k++) {
        A[k] = MEMF(pa + 4 * k);
        B[k] = MEMF(pb + 4 * k);
    }
    for (i = 0; i < 4; i++)
        for (k = 0; k < 4; k++)
            o[4 * i + k] = ((B[4 * i] * A[k] + B[4 * i + 1] * A[4 + k])
                            + B[4 * i + 2] * A[8 + k]) + B[4 * i + 3] * A[12 + k];
    for (k = 0; k < 16; k++)
        MEMF(po + 4 * k) = o[k];
    g_eax = po;                             /* returns out */
    g_ebp = g_seh_ebp = esp0 - 4;
    g_esp = esp0 + 12;
}

/* thiscall: ecx = float rgba[4] -> eax = c0 << 24 | c1 << 16 | c2 << 8 |
 * c3: each channel x K ([0x2E0FFC]), below Z ([0x2820B0]) -> 0, above K
 * -> 255.0, then _ftol2. ecx, ebx, esi, edi, ebp kept; edx from the last
 * _ftol2. Plain ret. */
void sub_0013B2E0(void)
{
    uint32_t esp0 = g_esp, p = g_ecx, out = 0;
    float K, Z;
    int64_t r = 0;
    int i;
    if (!native_render_on()) {
        sub_0013B2E0_gen();
        return;
    }
    K = MEMF(0x2E0FFC);
    Z = MEMF(0x2820B0);
    for (i = 0; i < 4; i++) {
        float x = (float)((double)MEMF(p + 4 * i) * (double)K);
        int cmp = RECOMP_FCMP((double)x, (double)Z);
        g_fp_cmp = cmp; g_fp_cc = RECOMP_FCMP_CC(cmp);
        if (cmp == -1)
            x = 0.0f;
        else {
            cmp = RECOMP_FCMP((double)x, (double)K);
            g_fp_cmp = cmp; g_fp_cc = RECOMP_FCMP_CC(cmp);
            if (cmp == 1)
                x = 255.0f;                 /* 0x437F0000 */
        }
        r = ftol2((double)x);
        out = i ? (out << 8) | (uint32_t)r : (uint32_t)r;
    }
    g_eax = out;
    g_edx = (uint32_t)((uint64_t)r >> 32);
    /* the last _ftol2's frame: 5 pushes, the call, its push ebp */
    g_ebp = g_seh_ebp = esp0 - 28;
    g_esp = esp0 + 4;
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#ifdef SSX3_NATIVE_TS_SWITCHED
#pragma pop_macro("XBOX_GUEST_TS")
#undef SSX3_NATIVE_TS_SWITCHED
#endif
