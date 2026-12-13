#define PS1_INLINE_MEM
#define PS1_FAST_R32
#include "pal_3ds.h"
#include "pal_config.h"
#include "ps1_game_hooks.h"
#include "ps1_mem.h"
#ifdef PS1_SPLIT_HOOKS
#include "ps1_abi.h"
#endif
#ifdef DEBUG_LOG
#include <3ds.h>
extern void pal_3ds_log(const char *fmt, ...);
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef PS1_SPLIT_HOOKS
extern Ps1RecompFunc ps1_active_recomp_lookup(u32 addr);
static Ps1RecompFunc sOrigRenderFrame = NULL;
static inline void call_spyro_render_frame(Ps1Cpu *cpu)
{
    if (sOrigRenderFrame) {
        sOrigRenderFrame(cpu);
    } else {
        Ps1RecompFunc fn = ps1_active_recomp_lookup(0x8001ED5Cu);
        if (fn) fn(cpu);
    }
}
#define SPYRO_SDMC_ROOT "sdmc:/psx2ctr/spyro"
#else
extern void sub_8001ED5C(Ps1Cpu *cpu); /* Spyro RenderFrame() */
static inline void call_spyro_render_frame(Ps1Cpu *cpu)
{
    sub_8001ED5C(cpu);
}
#define SPYRO_SDMC_ROOT "sdmc:/spyro"
#endif

static const PalConfig sSpyroConfig = {
    .game_id             = "spyro",
    .title_short         = "SPYRO THE DRAGON",
    .sdmc_dir            = SPYRO_SDMC_ROOT,
    .disc_path_fmt       = SPYRO_SDMC_ROOT "/disc%d.bin",
    .memcard_paths       = { SPYRO_SDMC_ROOT "/spyro_mc1.mcr", SPYRO_SDMC_ROOT "/spyro_mc2.mcr" },
    .disc_count          = 1,
    .forced_boot_disc    = 1,
    .disc_titles         = { "SPYRO THE DRAGON", NULL, NULL, NULL },
    .disc_subtitles      = { "SCUS-94228 (USA)", NULL, NULL, NULL },
    .target_fps          = 60,
    .enforce_fps_cap     = false,
    .audio_gain_q8       = 448, /* ~+4.9 dB boost */
    .widescreen_hor_plus = true,
    .default_aspect      = PAL_ASPECT_FULL,
    .enable_stereo_3d    = true,
    .stereo_depth_scale  = 14.0f,
    .stereo_convergence  = 1000.0f,
    .enable_800px_2d     = true,
    .fps_visible_default = false,
    .enable_port_toggle  = false,
    .enable_aspect_toggle = false,
    .ui_theme = {
        /* Spyro Memory Card menu palette: deep twilight indigo, metallic silver frame, gold-yellow font */
        .bg_r0 = 16,  .bg_g0 = 12,  .bg_b0 = 38,
        .bg_r1 = 24,  .bg_g1 = 18,  .bg_b1 = 54,
        .frame_r = 164, .frame_g = 172, .frame_b = 188,
        .accent_r = 255, .accent_g = 212, .accent_b = 44,
        .text_r = 255, .text_g = 228, .text_b = 64,
        .muted_r = 244, .muted_g = 200, .muted_b = 58,
    },
    .gfx = {
        .soften_fb_blur        = false,
        .widen_radial_vignette = false,
        .widen_scope_mask      = false,
        .extend_scanlines      = false,
        .vram_mirror_min_y     = 0,
    },
};

const PalConfig *pal_get_config(void)
{
    return &sSpyroConfig;
}

/* -------------------------------------------------------------------------
 * Spyro the Dragon (SCUS-94228) 60fps via 30Hz Simulation + 60Hz Render
 * Interpolation (t = 0.5 intermediate pass + t = 1.0 authoritative pass).
 *
 * Verified SCUS_942.28 RAM addresses:
 *   0x800757D8 : uint32_t g_gameState      (0 = active 3D gameplay)
 *   0x80075828 : uint32_t g_mobyArrayPtr   (stride 88 bytes, state@+72 == -1 ends)
 *   0x80075950 : uint32_t g_lastVSync      (compared against VSync(-1) < 2)
 *   0x80076DF8 : int32_t  g_camPos[3]      (x, y, z)
 *   0x80076E1C : int16_t  g_camAngles[3]   (12-bit 0..4095 Euler angles)
 *   0x80078A58 : int32_t  g_spyroPos[3]    (x, y, z)
 *   0x80078A64 : uint8_t  g_spyroBodyAng[3](8-bit 0..255 angles)
 *   0x80078A68 : uint8_t  g_spyroHeadAng[3](8-bit 0..255 angles)
 *   0x80078A70 : uint8_t  g_spyroAnimId[6] (body/tail/head curr+next anims)
 *   0x80078A76 : uint8_t  g_spyroAnimFr[6] (body/tail/head curr+next frames)
 *   0x80078A7C : uint8_t  g_spyroAnimT[3]  (body/tail/head vertex blend 0..15)
 * ------------------------------------------------------------------------- */

#define SPYRO_ADDR_GAMESTATE     0x800757D8u
#define SPYRO_ADDR_MOBY_PTR      0x80075828u
#define SPYRO_ADDR_LAST_VSYNC    0x80075950u
#define SPYRO_ADDR_CAM_POS       0x80076DF8u
#define SPYRO_ADDR_CAM_ANGLES    0x80076E1Cu
#define SPYRO_ADDR_PLAYER        0x80078A58u

#define SPYRO_MOBY_STRIDE        88u
#define SPYRO_MOBY_OFF_POS       12u
#define SPYRO_MOBY_OFF_CLASS     54u
#define SPYRO_MOBY_OFF_ANGLE     68u
#define SPYRO_MOBY_OFF_STATE     72u
#define SPYRO_MAX_MOBYS          512

#define SPYRO_CAM_POS_CUTOFF     2048
#define SPYRO_CAM_ANG_CUTOFF     1024
#define SPYRO_PLAYER_POS_CUTOFF  2048
#define SPYRO_MOBY_POS_CUTOFF    1536

typedef struct {
    int32_t pos[3];
    int16_t angles[3];
} SpyroCamSnap;

typedef struct {
    int32_t pos[3];
    uint8_t body_ang[3];
    uint8_t head_ang[3];
    uint8_t anim_id[6];
    uint8_t anim_fr[6];
    uint8_t anim_t[3];
} SpyroPlayerSnap;

typedef struct {
    uint8_t  active;
    uint16_t moby_class;
    int32_t  pos[3];
    uint8_t  ang[3];
} SpyroMobySnap;

typedef struct {
    SpyroCamSnap    cam;
    SpyroPlayerSnap player;
    uint32_t        moby_base;
    int             moby_count;
    SpyroMobySnap   mobys[SPYRO_MAX_MOBYS];
} SpyroFrameSnap;

static SpyroFrameSnap sPrevSnap;
static SpyroFrameSnap sCurrSnap;
static bool           sPrevValid = false;
static uint32_t       sLatestVblank = 0;
static uint32_t       sLastRenderVblank = 0;
static uint32_t       sCachedGameState = 0u;
static bool           sOptInterp60fps = true;
static bool           sOptShowTrackerAtlas = false;
static bool           sForceTrackerPoll = false;

static void spyro_tracker_poll(Ps1Cpu *cpu, u32 vblank_ticks);

void ps1_game_hook_on_vblank(Ps1Cpu *cpu, u32 vblank_ticks)
{
    sLatestVblank = vblank_ticks;
    sCachedGameState = ps1_r32(cpu, SPYRO_ADDR_GAMESTATE);
    spyro_tracker_poll(cpu, vblank_ticks);
}

/* Spyro's PsyQ VSync(0) (sub_8005DD0C) spin-waits on 0x800749E0, and its
 * synchronous CD loader (sub_80016500) spin-waits on 0x80076BB8.
 * Exported as data-ified vsync_poll_addrs[] for inline checking in ps1_r32. */
const u32 ps1_game_vsync_poll_addrs[] = { 0x000749E0u, 0x00076BB8u };
const u32 ps1_game_vsync_poll_count   = 2u;

int ps1_game_hook_is_vsync_poll_addr(u32 phys_addr)
{
    return (phys_addr == 0x000749E0u || phys_addr == 0x00076BB8u) ? 1 : 0;
}

static inline int32_t iabs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

static inline int32_t lerp_i32_half(int32_t a, int32_t b)
{
    return a + ((b - a) >> 1);
}

static inline int16_t lerp_angle12_half(int16_t prev, int16_t curr)
{
    int32_t diff = ((int32_t)curr - (int32_t)prev) & 4095;
    if (diff >= 2048) diff -= 4096;
    return (int16_t)(((int32_t)prev + (diff >> 1)) & 4095);
}

static inline int32_t angle12_abs_diff(int16_t prev, int16_t curr)
{
    int32_t diff = ((int32_t)curr - (int32_t)prev) & 4095;
    if (diff >= 2048) diff -= 4096;
    return iabs32(diff);
}

static inline uint8_t lerp_angle8_half(uint8_t prev, uint8_t curr)
{
    int32_t diff = (int8_t)(curr - prev);
    return (uint8_t)((int32_t)prev + (diff >> 1));
}

static void capture_snapshot(Ps1Cpu *cpu, SpyroFrameSnap *out)
{
    /* Camera */
    out->cam.pos[0]    = (int32_t)ps1_r32(cpu, SPYRO_ADDR_CAM_POS + 0u);
    out->cam.pos[1]    = (int32_t)ps1_r32(cpu, SPYRO_ADDR_CAM_POS + 4u);
    out->cam.pos[2]    = (int32_t)ps1_r32(cpu, SPYRO_ADDR_CAM_POS + 8u);
    out->cam.angles[0] = (int16_t)ps1_r16(cpu, SPYRO_ADDR_CAM_ANGLES + 0u);
    out->cam.angles[1] = (int16_t)ps1_r16(cpu, SPYRO_ADDR_CAM_ANGLES + 2u);
    out->cam.angles[2] = (int16_t)ps1_r16(cpu, SPYRO_ADDR_CAM_ANGLES + 4u);

    /* Spyro player */
    out->player.pos[0] = (int32_t)ps1_r32(cpu, SPYRO_ADDR_PLAYER + 0u);
    out->player.pos[1] = (int32_t)ps1_r32(cpu, SPYRO_ADDR_PLAYER + 4u);
    out->player.pos[2] = (int32_t)ps1_r32(cpu, SPYRO_ADDR_PLAYER + 8u);
    for (uint32_t i = 0; i < 3; i++) {
        out->player.body_ang[i] = ps1_r8(cpu, SPYRO_ADDR_PLAYER + 12u + i);
        out->player.head_ang[i] = ps1_r8(cpu, SPYRO_ADDR_PLAYER + 16u + i);
        out->player.anim_t[i]   = ps1_r8(cpu, SPYRO_ADDR_PLAYER + 36u + i);
    }
    for (uint32_t i = 0; i < 6; i++) {
        out->player.anim_id[i] = ps1_r8(cpu, SPYRO_ADDR_PLAYER + 24u + i);
        out->player.anim_fr[i] = ps1_r8(cpu, SPYRO_ADDR_PLAYER + 30u + i);
    }

    /* Active moby array */
    uint32_t base = ps1_r32(cpu, SPYRO_ADDR_MOBY_PTR);
    out->moby_base  = base;
    out->moby_count = 0;
    if (base < 0x80010000u || base >= 0x801F0000u || (base & 3u) != 0u) {
        return;
    }

    int count = 0;
    uint32_t addr = base;
    while (count < SPYRO_MAX_MOBYS && addr + SPYRO_MOBY_STRIDE <= 0x801FFFFCu) {
        int8_t state = (int8_t)ps1_r8(cpu, addr + SPYRO_MOBY_OFF_STATE);
        if (state == -1) {
            break; /* 0xFF end-of-array sentinel */
        }
        SpyroMobySnap *m = &out->mobys[count];
        if (state >= 0) {
            m->active     = 1;
            m->moby_class = ps1_r16(cpu, addr + SPYRO_MOBY_OFF_CLASS);
            m->pos[0]     = (int32_t)ps1_r32(cpu, addr + SPYRO_MOBY_OFF_POS + 0u);
            m->pos[1]     = (int32_t)ps1_r32(cpu, addr + SPYRO_MOBY_OFF_POS + 4u);
            m->pos[2]     = (int32_t)ps1_r32(cpu, addr + SPYRO_MOBY_OFF_POS + 8u);
            m->ang[0]     = ps1_r8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 0u);
            m->ang[1]     = ps1_r8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 1u);
            m->ang[2]     = ps1_r8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 2u);
        } else {
            m->active = 0;
        }
        count++;
        addr += SPYRO_MOBY_STRIDE;
    }
    out->moby_count = count;
}

static bool camera_teleported(const SpyroCamSnap *prev, const SpyroCamSnap *curr)
{
    for (int i = 0; i < 3; i++) {
        if (iabs32(curr->pos[i] - prev->pos[i]) > SPYRO_CAM_POS_CUTOFF) return true;
        if (angle12_abs_diff(prev->angles[i], curr->angles[i]) > SPYRO_CAM_ANG_CUTOFF) return true;
    }
    return false;
}

static void apply_interpolated_half(Ps1Cpu *cpu, const SpyroFrameSnap *prev, const SpyroFrameSnap *curr)
{
    /* Camera */
    for (uint32_t i = 0; i < 3; i++) {
        ps1_w32(cpu, SPYRO_ADDR_CAM_POS + i * 4u,
                (uint32_t)lerp_i32_half(prev->cam.pos[i], curr->cam.pos[i]));
        ps1_w16(cpu, SPYRO_ADDR_CAM_ANGLES + i * 2u,
                (uint16_t)lerp_angle12_half(prev->cam.angles[i], curr->cam.angles[i]));
    }

    /* Spyro player */
    bool player_tp = false;
    for (int i = 0; i < 3; i++) {
        if (iabs32(curr->player.pos[i] - prev->player.pos[i]) > SPYRO_PLAYER_POS_CUTOFF) {
            player_tp = true;
            break;
        }
    }
    if (!player_tp) {
        for (uint32_t i = 0; i < 3; i++) {
            ps1_w32(cpu, SPYRO_ADDR_PLAYER + i * 4u,
                    (uint32_t)lerp_i32_half(prev->player.pos[i], curr->player.pos[i]));
            ps1_w8(cpu, SPYRO_ADDR_PLAYER + 12u + i,
                   lerp_angle8_half(prev->player.body_ang[i], curr->player.body_ang[i]));
            ps1_w8(cpu, SPYRO_ADDR_PLAYER + 16u + i,
                   lerp_angle8_half(prev->player.head_ang[i], curr->player.head_ang[i]));
        }
        /* Smooth vertex animation blend weight when animation & keyframes match */
        for (uint32_t part = 0; part < 3; part++) {
            uint32_t p0 = part * 2u;
            uint32_t p1 = p0 + 1u;
            if (prev->player.anim_id[p0] == curr->player.anim_id[p0] &&
                prev->player.anim_id[p1] == curr->player.anim_id[p1] &&
                prev->player.anim_fr[p0] == curr->player.anim_fr[p0] &&
                prev->player.anim_fr[p1] == curr->player.anim_fr[p1] &&
                curr->player.anim_t[part] >= prev->player.anim_t[part]) {
                uint8_t mid_t = (uint8_t)(((int)prev->player.anim_t[part] + (int)curr->player.anim_t[part]) >> 1);
                ps1_w8(cpu, SPYRO_ADDR_PLAYER + 36u + part, mid_t);
            }
        }
    }

    /* Active mobys */
    if (prev->moby_base == curr->moby_base && curr->moby_base != 0u) {
        int n = (prev->moby_count < curr->moby_count) ? prev->moby_count : curr->moby_count;
        uint32_t addr = curr->moby_base;
        for (int i = 0; i < n; i++, addr += SPYRO_MOBY_STRIDE) {
            const SpyroMobySnap *pm = &prev->mobys[i];
            const SpyroMobySnap *cm = &curr->mobys[i];
            if (!pm->active || !cm->active || pm->moby_class != cm->moby_class) {
                continue;
            }
            if (iabs32(cm->pos[0] - pm->pos[0]) > SPYRO_MOBY_POS_CUTOFF ||
                iabs32(cm->pos[1] - pm->pos[1]) > SPYRO_MOBY_POS_CUTOFF ||
                iabs32(cm->pos[2] - pm->pos[2]) > SPYRO_MOBY_POS_CUTOFF) {
                continue;
            }
            ps1_w32(cpu, addr + SPYRO_MOBY_OFF_POS + 0u, (uint32_t)lerp_i32_half(pm->pos[0], cm->pos[0]));
            ps1_w32(cpu, addr + SPYRO_MOBY_OFF_POS + 4u, (uint32_t)lerp_i32_half(pm->pos[1], cm->pos[1]));
            ps1_w32(cpu, addr + SPYRO_MOBY_OFF_POS + 8u, (uint32_t)lerp_i32_half(pm->pos[2], cm->pos[2]));
            ps1_w8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 0u, lerp_angle8_half(pm->ang[0], cm->ang[0]));
            ps1_w8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 1u, lerp_angle8_half(pm->ang[1], cm->ang[1]));
            ps1_w8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 2u, lerp_angle8_half(pm->ang[2], cm->ang[2]));
        }
    }
}

static void restore_snapshot(Ps1Cpu *cpu, const SpyroFrameSnap *curr)
{
    /* Camera */
    for (uint32_t i = 0; i < 3; i++) {
        ps1_w32(cpu, SPYRO_ADDR_CAM_POS + i * 4u, (uint32_t)curr->cam.pos[i]);
        ps1_w16(cpu, SPYRO_ADDR_CAM_ANGLES + i * 2u, (uint16_t)curr->cam.angles[i]);
    }

    /* Spyro player */
    for (uint32_t i = 0; i < 3; i++) {
        ps1_w32(cpu, SPYRO_ADDR_PLAYER + i * 4u, (uint32_t)curr->player.pos[i]);
        ps1_w8(cpu, SPYRO_ADDR_PLAYER + 12u + i, curr->player.body_ang[i]);
        ps1_w8(cpu, SPYRO_ADDR_PLAYER + 16u + i, curr->player.head_ang[i]);
        ps1_w8(cpu, SPYRO_ADDR_PLAYER + 36u + i, curr->player.anim_t[i]);
    }

    /* Active mobys */
    if (curr->moby_base != 0u) {
        uint32_t addr = curr->moby_base;
        for (int i = 0; i < curr->moby_count; i++, addr += SPYRO_MOBY_STRIDE) {
            const SpyroMobySnap *cm = &curr->mobys[i];
            if (!cm->active) continue;
            ps1_w32(cpu, addr + SPYRO_MOBY_OFF_POS + 0u, (uint32_t)cm->pos[0]);
            ps1_w32(cpu, addr + SPYRO_MOBY_OFF_POS + 4u, (uint32_t)cm->pos[1]);
            ps1_w32(cpu, addr + SPYRO_MOBY_OFF_POS + 8u, (uint32_t)cm->pos[2]);
            ps1_w8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 0u, cm->ang[0]);
            ps1_w8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 1u, cm->ang[1]);
            ps1_w8(cpu, addr + SPYRO_MOBY_OFF_ANGLE + 2u, cm->ang[2]);
        }
    }
}

void ps1_game_hook_stereo_disparity(u32 cmd, int nverts, const float *px, const float *py,
                                    float *pz, int is_tex, u16 tpage, u16 clut)
{
    (void)cmd;
    (void)px;
    (void)tpage;
    (void)clut;

    /* Pause (2), inventory (3), and memory-card (11) menus: lock to screen plane.
     * Keep gameplay (0), portal flight (1), title screen (4), dragon rescue (5),
     * and other 3D cutscenes in full stereoscopic 3D. */
    if (sCachedGameState == 2u || sCachedGameState == 3u || sCachedGameState == 11u) {
        for (int k = 0; k < nverts; k++) pz[k] = 0.0f;
        return;
    }

    /* Exact axis-aligned untextured quads are 2D UI/dialogue boxes and menu borders
     * (e.g. Select Memory Card box on the title screen) -> lock cleanly to screen plane. */
    if (!is_tex && nverts == 4 &&
        fabsf(py[0] - py[1]) < 0.5f && fabsf(py[2] - py[3]) < 0.5f &&
        fabsf(px[0] - px[2]) < 0.5f && fabsf(px[1] - px[3]) < 0.5f) {
        for (int k = 0; k < nverts; k++) pz[k] = 0.0f;
        return;
    }

    float min_y = py[0], max_y = py[0], sum_z = 0.0f;
    for (int k = 0; k < nverts; k++) {
        if (py[k] < min_y) min_y = py[k];
        if (py[k] > max_y) max_y = py[k];
        sum_z += pz[k];
    }
    float avg_z = (nverts > 0) ? (sum_z / (float)nverts) : 0.0f;

    /* 3D HUD letters/icons (gems, dragons, lives) are untextured 3D models in the
     * top HUD band at very shallow GTE depth -> lock cleanly to screen plane without
     * ever touching textured close-up ground polygons at the bottom of the screen. */
    if (!is_tex && max_y <= 52.0f && avg_z > 3.5f) {
        for (int k = 0; k < nverts; k++) pz[k] = 0.0f;
        return;
    }
}

int ps1_game_hook_render_frame(Ps1Cpu *cpu)
{
    uint32_t game_state = ps1_r32(cpu, SPYRO_ADDR_GAMESTATE);
    sCachedGameState = game_state;

    if (!sOptInterp60fps || (pal_get_3d_slider() > 0.01f)) {
        sPrevValid = false;
        sLastRenderVblank = sLatestVblank;
        return 0; /* 60 FPS disabled or 3D slider ON: run unmodified 30Hz RenderFrame */
    }
    if (game_state != 0u) {
        sPrevValid = false;
        sLastRenderVblank = sLatestVblank;
        return 0; /* Non-gameplay state: run unmodified 30Hz RenderFrame */
    }

#ifdef DEBUG_LOG
    static u64 sProfLastEndTick = 0;
    static u64 sProfSimTicks    = 0;
    static u64 sProfSnapTicks   = 0;
    static u64 sProfP1Ticks     = 0;
    static u64 sProfP2Ticks     = 0;
    static u32 sProfTicks       = 0;
    static u32 sProfInterpCnt   = 0;
    static u32 sProfSkipBehind  = 0;
    static u32 sProfSkipCamTp   = 0;
    static u32 sProfVblSum      = 0;
    static u32 sProfStartVbl    = 0;
    u64 t_enter = svcGetSystemTick();
    if (sProfLastEndTick != 0) {
        sProfSimTicks += (t_enter - sProfLastEndTick);
    }
    if (sProfTicks == 0) {
        sProfStartVbl = sLatestVblank;
    }
#endif

    capture_snapshot(cpu, &sCurrSnap);
#ifdef DEBUG_LOG
    u64 t_after_cap = svcGetSystemTick();
    sProfSnapTicks += (t_after_cap - t_enter);
#endif

    bool cam_tp = sPrevValid && camera_teleported(&sPrevSnap.cam, &sCurrSnap.cam);
    bool behind = ((int32_t)(sLatestVblank - sLastRenderVblank) >= 2);
    bool can_interp = sPrevValid
                   && (sPrevSnap.moby_base == sCurrSnap.moby_base)
                   && !cam_tp
                   && !behind;

    if (can_interp) {
#ifdef DEBUG_LOG
        sProfInterpCnt++;
        u64 t_i0 = svcGetSystemTick();
#endif
        apply_interpolated_half(cpu, &sPrevSnap, &sCurrSnap);
#ifdef DEBUG_LOG
        u64 t_p1 = svcGetSystemTick();
        sProfSnapTicks += (t_p1 - t_i0);
#endif
        ps1_w32(cpu, SPYRO_ADDR_LAST_VSYNC, ps1_r32(cpu, SPYRO_ADDR_LAST_VSYNC) - 1u);
        call_spyro_render_frame(cpu);
#ifdef DEBUG_LOG
        u64 t_r0 = svcGetSystemTick();
        sProfP1Ticks += (t_r0 - t_p1);
#endif

        restore_snapshot(cpu, &sCurrSnap);
#ifdef DEBUG_LOG
        u64 t_p2 = svcGetSystemTick();
        sProfSnapTicks += (t_p2 - t_r0);
#endif

        ps1_w32(cpu, SPYRO_ADDR_LAST_VSYNC, ps1_r32(cpu, SPYRO_ADDR_LAST_VSYNC) - 1u);
        call_spyro_render_frame(cpu);
#ifdef DEBUG_LOG
        sProfP2Ticks += (svcGetSystemTick() - t_p2);
#endif
    } else {
#ifdef DEBUG_LOG
        if (sPrevValid) {
            if (behind) sProfSkipBehind++;
            else if (cam_tp) sProfSkipCamTp++;
        }
        u64 t_p2 = svcGetSystemTick();
#endif
        call_spyro_render_frame(cpu);
#ifdef DEBUG_LOG
        sProfP2Ticks += (svcGetSystemTick() - t_p2);
#endif
    }

    sPrevSnap = sCurrSnap;
    sPrevValid = true;
    sLastRenderVblank = sLatestVblank;

#ifdef DEBUG_LOG
    sProfLastEndTick = svcGetSystemTick();
    sProfTicks++;
    if (sProfTicks >= 60u) {
        double to_ms = 1000.0 / (double)SYSCLOCK_ARM11 / (double)sProfTicks;
        sProfVblSum = sLatestVblank - sProfStartVbl;
        pal_3ds_log("[PERF-SPYRO 60t] sim=%.2fms snap=%.2fms p1=%.2fms p2=%.2fms interp=%u/60 skip(behind=%u cam=%u) vbl/t=%.2f mobys=%d\n",
                    (double)sProfSimTicks  * to_ms,
                    (double)sProfSnapTicks * to_ms,
                    (double)sProfP1Ticks   * to_ms,
                    (double)sProfP2Ticks   * to_ms,
                    sProfInterpCnt, sProfSkipBehind, sProfSkipCamTp,
                    (double)sProfVblSum / (double)sProfTicks,
                    sCurrSnap.moby_count);
        sProfSimTicks   = 0;
        sProfSnapTicks  = 0;
        sProfP1Ticks    = 0;
        sProfP2Ticks    = 0;
        sProfTicks      = 0;
        sProfInterpCnt  = 0;
        sProfSkipBehind = 0;
        sProfSkipCamTp  = 0;
    }
#endif
    return 1;
}

#ifdef PS1_SPLIT_HOOKS
static void spyro_render_frame_detour(Ps1Cpu *cpu)
{
    if (!ps1_game_hook_render_frame(cpu)) {
        call_spyro_render_frame(cpu);
    }
}

const Ps1DetourDesc ps1_game_detours[] = {
    { 0x8001ED5Cu, spyro_render_frame_detour, &sOrigRenderFrame },
};
const u32 ps1_game_detour_count = 1u;
#endif

/* =========================================================================
 * Spyro Bottom-Screen Theme:
 *   1. Authentic Spyro 1 3D Memory-Card Menu Yellow Font extracted at runtime
 *      from WAD.WAD -> WAD[8] (PETE.WAD) inside disc1.bin (no embedded assets).
 *   2. Spyro 1 Memory-Card Selection Menu Metallic Silver Beveled Border.
 * ========================================================================= */

#define SPYRO_UI_FB_W       320
#define SPYRO_UI_FB_H       240
#define SPYRO_GLYPH_W       12
#define SPYRO_GLYPH_H       11
#define SPYRO_SS_W          (SPYRO_GLYPH_W * 2)
#define SPYRO_SS_H          (SPYRO_GLYPH_H * 2)
#define SPYRO_FONT_SLOTS    40 /* 0..25='A'..'Z', 26..35='0'..'9', 36='!', 37=',', 38='?', 39='.' */

typedef struct {
    bool loaded;
    u8   adv;
    u8   alpha[SPYRO_GLYPH_H][SPYRO_GLYPH_W];
    u8   shade[SPYRO_GLYPH_H][SPYRO_GLYPH_W];
} SpyroGlyph;

static SpyroGlyph sSpyroFont[SPYRO_FONT_SLOTS];
static bool       sSpyroFontReady = false;

static int spyro_char_to_slot(char ch)
{
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= '0' && ch <= '9') return 26 + (ch - '0');
    if (ch == '!') return 36;
    if (ch == ',') return 37;
    if (ch == '?') return 38;
    if (ch == '.') return 39;
    return -1;
}

static int spyro_slot_to_class_id(int slot)
{
    if (slot >= 0 && slot < 26)  return ('A' + slot) + 361; /* 426..451 */
    if (slot >= 26 && slot < 36) return ('0' + (slot - 26)) + 212; /* 260..269 */
    if (slot == 36) return 75;  /* '!' */
    if (slot == 37) return 76;  /* ',' */
    if (slot == 38) return 278; /* '?' */
    if (slot == 39) return 327; /* '.' */
    return -1;
}

static bool spyro_read_disc_bytes(FILE *fp, int sec_size, int data_off,
                                  u32 base_lba, u32 wad_off, u8 *dst, u32 len)
{
    u32 done = 0;
    while (done < len) {
        u32 cur = wad_off + done;
        u32 lba = base_lba + (cur / 2048u);
        u32 in_sec = cur % 2048u;
        u32 chunk = 2048u - in_sec;
        if (chunk > len - done) chunk = len - done;
        if (fseek(fp, (long)((uint64_t)lba * (uint64_t)sec_size + (uint64_t)data_off + (uint64_t)in_sec), SEEK_SET) != 0)
            return false;
        if (fread(dst + done, 1, chunk, fp) != chunk)
            return false;
        done += chunk;
    }
    return true;
}

static u32 spyro_find_wad_lba(FILE *fp, int sec_size, int data_off)
{
    /* Parse ISO9660 PVD at LBA 16 -> root dir -> find WAD.WAD (fallback LBA 37). */
    u8 sec[2048];
    if (!spyro_read_disc_bytes(fp, sec_size, data_off, 16u, 0u, sec, 2048u))
        return 37u;
    if (memcmp(sec + 1, "CD001", 5) != 0)
        return 37u;
    u32 root_lba = (u32)sec[158] | ((u32)sec[159] << 8) | ((u32)sec[160] << 16) | ((u32)sec[161] << 24);
    if (!spyro_read_disc_bytes(fp, sec_size, data_off, root_lba, 0u, sec, 2048u))
        return 37u;
    u32 pos = 0;
    while (pos + 33u < 2048u) {
        u8 rec_len = sec[pos];
        if (rec_len == 0u) break;
        u8 name_len = sec[pos + 32u];
        if (name_len >= 7u && pos + 33u + name_len <= 2048u &&
            memcmp(sec + pos + 33u, "WAD.WAD", 7) == 0) {
            return (u32)sec[pos + 2u] | ((u32)sec[pos + 3u] << 8) |
                   ((u32)sec[pos + 4u] << 16) | ((u32)sec[pos + 5u] << 24);
        }
        pos += rec_len;
    }
    return 37u;
}

static void spyro_raster_tri_ss(float zbuf[SPYRO_SS_H][SPYRO_SS_W],
                                u8 cov[SPYRO_SS_H][SPYRO_SS_W],
                                float shd[SPYRO_SS_H][SPYRO_SS_W],
                                float x0, float y0, float d0,
                                float x1, float y1, float d1,
                                float x2, float y2, float d2,
                                float shade)
{
    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (area > -1e-4f && area < 1e-4f) return;
    float inv_area = 1.0f / area;

    float fminx = x0; if (x1 < fminx) fminx = x1; if (x2 < fminx) fminx = x2;
    float fmaxx = x0; if (x1 > fmaxx) fmaxx = x1; if (x2 > fmaxx) fmaxx = x2;
    float fminy = y0; if (y1 < fminy) fminy = y1; if (y2 < fminy) fminy = y2;
    float fmaxy = y0; if (y1 > fmaxy) fmaxy = y1; if (y2 > fmaxy) fmaxy = y2;

    int minx = (int)floorf(fminx); if (minx < 0) minx = 0;
    int maxx = (int)ceilf(fmaxx);  if (maxx >= SPYRO_SS_W) maxx = SPYRO_SS_W - 1;
    int miny = (int)floorf(fminy); if (miny < 0) miny = 0;
    int maxy = (int)ceilf(fmaxy);  if (maxy >= SPYRO_SS_H) maxy = SPYRO_SS_H - 1;

    for (int py = miny; py <= maxy; py++) {
        float cy = (float)py + 0.5f;
        for (int px = minx; px <= maxx; px++) {
            float cx = (float)px + 0.5f;
            float w0 = (x1 - cx) * (y2 - cy) - (y1 - cy) * (x2 - cx);
            float w1 = (x2 - cx) * (y0 - cy) - (y2 - cy) * (x0 - cx);
            float w2 = (x0 - cx) * (y1 - cy) - (y0 - cy) * (x1 - cx);
            if ((area > 0.0f && w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) ||
                (area < 0.0f && w0 <= 0.0f && w1 <= 0.0f && w2 <= 0.0f)) {
                float dd = (w0 * d0 + w1 * d1 + w2 * d2) * inv_area;
                if (dd > zbuf[py][px]) {
                    zbuf[py][px] = dd;
                    cov[py][px] = 1;
                    shd[py][px] = shade;
                }
            }
        }
    }
}

static void spyro_rasterize_glyph(const u8 *model, u32 max_len, SpyroGlyph *out)
{
    memset(out, 0, sizeof(*out));
    if (max_len < 16u) return;

    u8 nv = model[0];
    u8 nf = model[1];
    u32 vo = (u32)model[4]  | ((u32)model[5]  << 8) | ((u32)model[6]  << 16) | ((u32)model[7]  << 24);
    u32 fo = (u32)model[12] | ((u32)model[13] << 8) | ((u32)model[14] << 16) | ((u32)model[15] << 24);
    if (nv == 0u || nf == 0u || vo + (u32)nv * 3u > max_len || fo + (u32)nf * 8u > max_len)
        return;

    const int8_t *verts = (const int8_t *)(model + vo);
    int min_y = 127, max_y = -128;
    for (int i = 0; i < (int)nv; i++) {
        int vy = verts[i * 3 + 1];
        if (vy < min_y) min_y = vy;
        if (vy > max_y) max_y = vy;
    }

    float zbuf[SPYRO_SS_H][SPYRO_SS_W];
    u8    cov[SPYRO_SS_H][SPYRO_SS_W];
    float shd[SPYRO_SS_H][SPYRO_SS_W];
    for (int y = 0; y < SPYRO_SS_H; y++) {
        for (int x = 0; x < SPYRO_SS_W; x++) {
            zbuf[y][x] = -1e9f;
            cov[y][x]  = 0;
            shd[y][x]  = 0.0f;
        }
    }

    const float scale = (float)(SPYRO_SS_H - 2) / 76.0f;
    for (int k = 0; k < (int)nf; k++) {
        const u8 *fp = model + fo + (u32)k * 8u;
        u32 w0 = (u32)fp[0] | ((u32)fp[1] << 8) | ((u32)fp[2] << 16) | ((u32)fp[3] << 24);
        u32 vi[4];
        vi[0] = (w0 >> 2)  & 0x7Fu;
        vi[1] = (w0 >> 9)  & 0x7Fu;
        vi[2] = (w0 >> 16) & 0x7Fu;
        vi[3] = (w0 >> 23) & 0x7Fu;
        if (vi[0] >= nv || vi[1] >= nv || vi[2] >= nv || vi[3] >= nv) continue;

        float sx[4], sy[4], sd[4];
        for (int j = 0; j < 4; j++) {
            float vx = (float)verts[vi[j] * 3 + 0];
            float vy = (float)verts[vi[j] * 3 + 1];
            float vz = (float)verts[vi[j] * 3 + 2];
            sx[j] = (vy - (float)min_y) * scale + 0.5f;
            sy[j] = (38.0f + vz) * scale + 0.5f;
            sd[j] = vx;
        }

        /* Compute front-bevel lighting from face normal */
        float ax = (float)(verts[vi[1] * 3 + 0] - verts[vi[0] * 3 + 0]);
        float ay = (float)(verts[vi[1] * 3 + 1] - verts[vi[0] * 3 + 1]);
        float az = (float)(verts[vi[1] * 3 + 2] - verts[vi[0] * 3 + 2]);
        float bx = (float)(verts[vi[2] * 3 + 0] - verts[vi[0] * 3 + 0]);
        float by = (float)(verts[vi[2] * 3 + 1] - verts[vi[0] * 3 + 1]);
        float bz = (float)(verts[vi[2] * 3 + 2] - verts[vi[0] * 3 + 2]);
        float nx = ay * bz - az * by;
        float ny = az * bx - ax * bz;
        float nz = ax * by - ay * bx;
        float len = sqrtf(nx * nx + ny * ny + nz * nz);
        float shade = 0.85f;
        if (len > 1e-4f) {
            float front = fabsf(nx) / len;
            float top   = (-nz) / len;
            shade = 0.62f + 0.30f * front + 0.14f * top;
            if (shade < 0.52f) shade = 0.52f;
            if (shade > 1.00f) shade = 1.00f;
        }

        spyro_raster_tri_ss(zbuf, cov, shd, sx[0], sy[0], sd[0], sx[1], sy[1], sd[1], sx[2], sy[2], sd[2], shade);
        if (vi[3] != vi[0] && vi[3] != vi[2]) {
            spyro_raster_tri_ss(zbuf, cov, shd, sx[0], sy[0], sd[0], sx[2], sy[2], sd[2], sx[3], sy[3], sd[3], shade);
        }
    }

    int gx_max = 0;
    for (int y = 0; y < SPYRO_GLYPH_H; y++) {
        for (int x = 0; x < SPYRO_GLYPH_W; x++) {
            int csum = 0;
            float ssum = 0.0f;
            for (int dy = 0; dy < 2; dy++) {
                for (int dx = 0; dx < 2; dx++) {
                    if (cov[y * 2 + dy][x * 2 + dx]) {
                        csum++;
                        ssum += shd[y * 2 + dy][x * 2 + dx];
                    }
                }
            }
            if (csum > 0) {
                /* Slightly boost coverage so thin 1px stems stay crisp & bold */
                static const u8 kCovAlpha[5] = { 0, 110, 192, 236, 255 };
                out->alpha[y][x] = kCovAlpha[csum];
                int sv = (int)((ssum / (float)csum) * 255.0f + 0.5f);
                if (sv < 0) sv = 0;
                if (sv > 255) sv = 255;
                out->shade[y][x] = (u8)sv;
                if (x > gx_max) gx_max = x;
            }
        }
    }

    int adv = gx_max + 2;
    if (adv < 5) adv = 5;
    if (adv > SPYRO_GLYPH_W) adv = SPYRO_GLYPH_W;
    out->adv = (u8)adv;
    out->loaded = true;
}

int ps1_game_hook_ui_load_font(const char *disc_path)
{
    if (sSpyroFontReady) return 1;
    if (!disc_path || !disc_path[0]) return 0;

    FILE *fp = fopen(disc_path, "rb");
    if (!fp) return 0;

    /* Detect 2352-byte Mode2/2352 vs 2048-byte ISO */
    u8 probe[16];
    int sec_size = 2048, data_off = 0;
    if (fread(probe, 1, 12, fp) == 12) {
        static const u8 kSync[12] = { 0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00 };
        if (memcmp(probe, kSync, 12) == 0) {
            sec_size = 2352;
            data_off = 24;
        }
    }

    u32 wad_lba = spyro_find_wad_lba(fp, sec_size, data_off);

    /* Read WAD.WAD directory (2048 bytes) -> WAD[8] is PETE.WAD (Spyro + HUD/Font models) */
    u8 wad_hdr[2048];
    if (!spyro_read_disc_bytes(fp, sec_size, data_off, wad_lba, 0u, wad_hdr, sizeof(wad_hdr))) {
        fclose(fp);
        return 0;
    }
    u32 pete_off = (u32)wad_hdr[64] | ((u32)wad_hdr[65] << 8) | ((u32)wad_hdr[66] << 16) | ((u32)wad_hdr[67] << 24);
    u32 pete_sz  = (u32)wad_hdr[68] | ((u32)wad_hdr[69] << 8) | ((u32)wad_hdr[70] << 16) | ((u32)wad_hdr[71] << 24);
    if (pete_sz < 0x10000u || pete_sz > 0x80000u) {
        fclose(fp);
        return 0;
    }

    /* Read PETE.WAD header (2048 bytes) containing (offset, classId) pairs at +4 */
    u8 pete_hdr[2048];
    if (!spyro_read_disc_bytes(fp, sec_size, data_off, wad_lba, pete_off, pete_hdr, sizeof(pete_hdr))) {
        fclose(fp);
        return 0;
    }

    /* Locate min/max byte range of the 40 font models so we read only ~22 KB from SD! */
    u32 slot_off[SPYRO_FONT_SLOTS];
    memset(slot_off, 0, sizeof(slot_off));
    u32 min_off = pete_sz, max_off = 0;

    for (u32 pos = 4u; pos + 8u <= 2048u; pos += 8u) {
        int32_t moff = (int32_t)((u32)pete_hdr[pos]     | ((u32)pete_hdr[pos + 1] << 8) |
                                 ((u32)pete_hdr[pos + 2] << 16) | ((u32)pete_hdr[pos + 3] << 24));
        int32_t cid  = (int32_t)((u32)pete_hdr[pos + 4] | ((u32)pete_hdr[pos + 5] << 8) |
                                 ((u32)pete_hdr[pos + 6] << 16) | ((u32)pete_hdr[pos + 7] << 24));
        if (moff <= 0 || cid < 0) break;
        for (int s = 0; s < SPYRO_FONT_SLOTS; s++) {
            if (spyro_slot_to_class_id(s) == cid) {
                slot_off[s] = (u32)moff;
                if ((u32)moff < min_off) min_off = (u32)moff;
                if ((u32)moff > max_off) max_off = (u32)moff;
                break;
            }
        }
    }

    if (min_off >= pete_sz || max_off < min_off) {
        fclose(fp);
        return 0;
    }

    u32 read_len = pete_sz - min_off;
    u8 *buf = (u8 *)malloc(read_len);
    if (!buf) {
        fclose(fp);
        return 0;
    }

    bool ok = spyro_read_disc_bytes(fp, sec_size, data_off, wad_lba, pete_off + min_off, buf, read_len);
    fclose(fp);
    if (!ok) {
        free(buf);
        return 0;
    }

    int loaded_cnt = 0;
    for (int s = 0; s < SPYRO_FONT_SLOTS; s++) {
        if (slot_off[s] >= min_off && slot_off[s] < pete_sz) {
            u32 rel = slot_off[s] - min_off;
            spyro_rasterize_glyph(buf + rel, read_len - rel, &sSpyroFont[s]);
            if (sSpyroFont[s].loaded) loaded_cnt++;
        }
    }
    free(buf);

    sSpyroFontReady = (loaded_cnt >= 36);
#ifdef DEBUG_LOG
    pal_3ds_log("[UI] Extracted Spyro 3D memory-card font from WAD[8]: %d/%d glyphs (lba=%u)\n",
                loaded_cnt, SPYRO_FONT_SLOTS, wad_lba);
#endif
    return sSpyroFontReady ? 1 : 0;
}

int ps1_game_hook_ui_measure_char(char ch)
{
    if (!sSpyroFontReady) return 6;
    if (ch == ' ') return 5;
    int slot = spyro_char_to_slot(ch);
    if (slot >= 0 && sSpyroFont[slot].loaded) {
        return (int)sSpyroFont[slot].adv;
    }
    return 6;
}

int ps1_game_hook_ui_draw_char(u8 *fb, int x, int y, char ch,
                               u8 r, u8 g, u8 b, int shadow)
{
    if (!sSpyroFontReady || !fb) return 0;
    if (ch == ' ') return 1;

    int slot = spyro_char_to_slot(ch);
    if (slot < 0 || !sSpyroFont[slot].loaded) return 0;

    const SpyroGlyph *gl = &sSpyroFont[slot];
    /* Vertical Spyro memory-card yellow-gold bevel gradient (top bright lemon -> mid gold -> bottom amber) */
    static const u8 kGoldR[SPYRO_GLYPH_H] = { 255, 255, 255, 255, 255, 252, 246, 236, 224, 210, 196 };
    static const u8 kGoldG[SPYRO_GLYPH_H] = { 250, 242, 230, 214, 198, 180, 162, 144, 126, 108,  92 };
    static const u8 kGoldB[SPYRO_GLYPH_H] = { 118,  84,  52,  32,  22,  16,  12,  10,   8,   6,   4 };

    /* Detect if caller requested a special status hue (e.g. green/red FPS) vs standard Spyro gold */
    bool is_gold_tint = (r >= 200 && g >= 160 && b <= 110);

    for (int gy = 0; gy < SPYRO_GLYPH_H; gy++) {
        int dy = y + gy;
        for (int gx = 0; gx < SPYRO_GLYPH_W; gx++) {
            u8 a = gl->alpha[gy][gx];
            if (!a) continue;
            if (shadow) {
                pal_ui_blend_px(fb, x + gx + 1, dy + 1, 10, 6, 22, (u8)((a * 210u) >> 8));
            }
            u32 sh = (u32)gl->shade[gy][gx];
            u32 pr, pg, pb;
            if (is_gold_tint) {
                pr = ((u32)kGoldR[gy] * (160u + ((sh * 95u) >> 8))) >> 8;
                pg = ((u32)kGoldG[gy] * (150u + ((sh * 105u) >> 8))) >> 8;
                pb = ((u32)kGoldB[gy] * (140u + ((sh * 115u) >> 8))) >> 8;
            } else {
                /* Preserve status tint (e.g. green/red FPS) with subtle 3D bevel shading */
                u32 grad = 255u - (u32)gy * 7u;
                u32 mul = (grad * (155u + ((sh * 100u) >> 8))) >> 8;
                pr = ((u32)r * mul) >> 8;
                pg = ((u32)g * mul) >> 8;
                pb = ((u32)b * mul) >> 8;
            }
            if (pr > 255u) pr = 255u;
            if (pg > 255u) pg = 255u;
            if (pb > 255u) pb = 255u;
            pal_ui_blend_px(fb, x + gx, dy, (u8)pr, (u8)pg, (u8)pb, a);
        }
    }
    return 1;
}

void ps1_game_hook_ui_free_font(void)
{
    memset(sSpyroFont, 0, sizeof(sSpyroFont));
    sSpyroFontReady = false;
}

/* Spyro 1 Memory Card Selection Menu Metallic Silver Beveled Border */
static void spyro_draw_hline(u8 *fb, int x0, int x1, int y, u8 r, u8 g, u8 b)
{
    for (int x = x0; x <= x1; x++) pal_ui_put_px(fb, x, y, r, g, b);
}

static void spyro_draw_vline(u8 *fb, int x, int y0, int y1, u8 r, u8 g, u8 b)
{
    for (int y = y0; y <= y1; y++) pal_ui_put_px(fb, x, y, r, g, b);
}

static void spyro_draw_silver_corner(u8 *fb, int cx, int cy)
{
    /* 11x11 embossed metallic silver corner plate with beveled rim & center stud */
    for (int dy = 0; dy < 11; dy++) {
        for (int dx = 0; dx < 11; dx++) {
            int px = cx + dx;
            int py = cy + dy;
            u8 r, g, b;
            if (dx == 0 || dy == 0 || dx == 10 || dy == 10) {
                r = 34; g = 38; b = 50; /* dark steel outer edge */
            } else if (dx == 1 || dy == 1) {
                r = 238; g = 244; b = 252; /* bright top-left specular bevel */
            } else if (dx == 9 || dy == 9) {
                r = 74; g = 80; b = 96; /* bottom-right shadow bevel */
            } else if (dx == 2 || dy == 2) {
                r = 196; g = 204; b = 218;
            } else if (dx == 8 || dy == 8) {
                r = 108; g = 116; b = 132;
            } else {
                /* Center diamond-rivet stud */
                int dist = abs(dx - 5) + abs(dy - 5);
                if (dist == 0) {
                    r = 250; g = 252; b = 255;
                } else if (dist == 1) {
                    r = (dx + dy <= 10) ? 222 : 138;
                    g = (dx + dy <= 10) ? 228 : 146;
                    b = (dx + dy <= 10) ? 240 : 162;
                } else if (dist == 2) {
                    r = 88; g = 96; b = 112;
                } else {
                    r = 156; g = 164; b = 180;
                }
            }
            pal_ui_put_px(fb, px, py, r, g, b);
        }
    }
}

int ps1_game_hook_ui_draw_frame(u8 *fb)
{
    if (!fb) return 0;

    /* 8px-thick metallic silver beveled border (coords 1..8 on all 4 edges),
     * leaving inner viewport 10..309 x 10..229 completely clear for UI elements. */
    const int x0 = 1, y0 = 1, x1 = SPYRO_UI_FB_W - 2, y1 = SPYRO_UI_FB_H - 2;

    /* Layer 0: Dark outer steel outline */
    spyro_draw_hline(fb, x0, x1, y0, 30, 34, 46);
    spyro_draw_hline(fb, x0, x1, y1, 22, 24, 34);
    spyro_draw_vline(fb, x0, y0, y1, 30, 34, 46);
    spyro_draw_vline(fb, x1, y0, y1, 22, 24, 34);

    /* Layer 1: Outer bright silver bevel (top/left bright, bottom/right mid-dark) */
    spyro_draw_hline(fb, x0 + 1, x1 - 1, y0 + 1, 236, 242, 252);
    spyro_draw_vline(fb, x0 + 1, y0 + 1, y1 - 1, 226, 234, 246);
    spyro_draw_hline(fb, x0 + 1, x1 - 1, y1 - 1, 68,  74,  90);
    spyro_draw_vline(fb, x1 - 1, y0 + 1, y1 - 1, 76,  82,  98);

    /* Layer 2: Upper metallic sheen highlight */
    spyro_draw_hline(fb, x0 + 2, x1 - 2, y0 + 2, 204, 212, 226);
    spyro_draw_vline(fb, x0 + 2, y0 + 2, y1 - 2, 194, 202, 216);
    spyro_draw_hline(fb, x0 + 2, x1 - 2, y1 - 2, 102, 110, 126);
    spyro_draw_vline(fb, x1 - 2, y0 + 2, y1 - 2, 108, 116, 132);

    /* Layers 3..4: Brushed silver core with subtle metallic sheen wave along length */
    for (int x = x0 + 3; x <= x1 - 3; x++) {
        int sheen = ((x * 5) & 63);
        if (sheen > 32) sheen = 64 - sheen;
        int d = (sheen - 16) / 2; /* -8..+8 brushed glint */
        u8 r3 = (u8)(168 + d), g3 = (u8)(176 + d), b3 = (u8)(192 + d);
        u8 r4 = (u8)(144 + d), g4 = (u8)(152 + d), b4 = (u8)(168 + d);
        pal_ui_put_px(fb, x, y0 + 3, r3, g3, b3);
        pal_ui_put_px(fb, x, y0 + 4, r4, g4, b4);
        pal_ui_put_px(fb, x, y1 - 4, r3, g3, b3);
        pal_ui_put_px(fb, x, y1 - 3, r4, g4, b4);
    }
    for (int y = y0 + 3; y <= y1 - 3; y++) {
        int sheen = ((y * 5) & 63);
        if (sheen > 32) sheen = 64 - sheen;
        int d = (sheen - 16) / 2;
        u8 r3 = (u8)(164 + d), g3 = (u8)(172 + d), b3 = (u8)(188 + d);
        u8 r4 = (u8)(140 + d), g4 = (u8)(148 + d), b4 = (u8)(164 + d);
        pal_ui_put_px(fb, x0 + 3, y, r3, g3, b3);
        pal_ui_put_px(fb, x0 + 4, y, r4, g4, b4);
        pal_ui_put_px(fb, x1 - 4, y, r3, g3, b3);
        pal_ui_put_px(fb, x1 - 3, y, r4, g4, b4);
    }

    /* Layer 5: Inner counter-bevel (dark on top/left, bright catch-light on bottom/right) */
    spyro_draw_hline(fb, x0 + 5, x1 - 5, y0 + 5, 76,  84,  100);
    spyro_draw_vline(fb, x0 + 5, y0 + 5, y1 - 5, 84,  92,  108);
    spyro_draw_hline(fb, x0 + 5, x1 - 5, y1 - 5, 212, 220, 234);
    spyro_draw_vline(fb, x1 - 5, y0 + 5, y1 - 5, 204, 212, 226);

    /* Layer 6: Inner crisp silver hairline + recessed dark groove */
    spyro_draw_hline(fb, x0 + 6, x1 - 6, y0 + 6, 132, 140, 158);
    spyro_draw_vline(fb, x0 + 6, y0 + 6, y1 - 6, 132, 140, 158);
    spyro_draw_hline(fb, x0 + 6, x1 - 6, y1 - 6, 150, 158, 174);
    spyro_draw_vline(fb, x1 - 6, y0 + 6, y1 - 6, 150, 158, 174);

    spyro_draw_hline(fb, x0 + 7, x1 - 7, y0 + 7, 36, 38, 56);
    spyro_draw_vline(fb, x0 + 7, y0 + 7, y1 - 7, 36, 38, 56);
    spyro_draw_hline(fb, x0 + 7, x1 - 7, y1 - 7, 36, 38, 56);
    spyro_draw_vline(fb, x1 - 7, y0 + 7, y1 - 7, 36, 38, 56);

    /* 4 embossed silver corner medallions */
    spyro_draw_silver_corner(fb, 0, 0);
    spyro_draw_silver_corner(fb, SPYRO_UI_FB_W - 11, 0);
    spyro_draw_silver_corner(fb, 0, SPYRO_UI_FB_H - 11);
    spyro_draw_silver_corner(fb, SPYRO_UI_FB_W - 11, SPYRO_UI_FB_H - 11);

    return 1;
}

/* =========================================================================
 * Spyro 1 (SCUS-94228) Bottom-Screen Live Level Tracker & Read-Only Atlas
 *
 * Verified SCUS_942.28 RAM addresses (from recomp_00.c / recomp_01.c / recomp_06.c):
 *   0x80075750 : uint32_t g_totalDragons       (max 80)
 *   0x800757D8 : uint32_t g_gameState          (0 = active 3D gameplay)
 *   0x80075810 : uint32_t g_totalEggs          (max 12)
 *   0x8007582C : uint32_t g_lives              (starts at 4)
 *   0x80075860 : uint32_t g_totalGems          (max 14000)
 *   0x800758B4 : uint32_t g_levelId            (10..64; 0 = title screen)
 *   0x80075964 : uint32_t g_levelIndex         (0..34; hw = idx/6, slot = idx%6)
 *   0x80076FE8 : uint32_t g_eggsPerLevel[18]   (first 3 homeworlds)
 *   0x800772D8 : uint32_t g_dragonsPerLevel[36]
 *   0x80077420 : uint32_t g_gemsPerLevel[36]
 *   0x80078BBC : uint32_t g_sparxHealth        (3=Gold, 2=Blue, 1=Green, 0=None)
 * ========================================================================= */

#define SPYRO_ADDR_TOTAL_DRAGONS    0x80075750u
#define SPYRO_ADDR_TOTAL_EGGS       0x80075810u
#define SPYRO_ADDR_LIVES            0x8007582Cu
#define SPYRO_ADDR_TOTAL_GEMS       0x80075860u
#define SPYRO_ADDR_LEVEL_ID         0x800758B4u
#define SPYRO_ADDR_LEVEL_INDEX      0x80075964u
#define SPYRO_ADDR_EGGS_PER_LVL     0x80076FE8u
#define SPYRO_ADDR_DRAGONS_PER_LVL  0x800772D8u
#define SPYRO_ADDR_GEMS_PER_LVL     0x80077420u
#define SPYRO_ADDR_SPARX_HEALTH     0x80078BBCu

#define SPYRO_NUM_HOMEWORLDS        6
#define SPYRO_NUM_LEVELS            35

typedef struct {
    const char *name;
    u16         gem_cap;
    u8          dragon_cap;
    u8          egg_cap;
} SpyroLevelMeta;

static const char *const kSpyroHomeworldNames[SPYRO_NUM_HOMEWORLDS] = {
    "ARTISANS",
    "PEACE KEEPERS",
    "MAGIC CRAFTERS",
    "BEAST MAKERS",
    "DREAM WEAVERS",
    "GNASTY'S WORLD",
};

static const char *const kSpyroHomeworldShort[SPYRO_NUM_HOMEWORLDS] = {
    "ART", "PK", "MC", "BM", "DW", "GW"
};

static const u8 kSpyroHomeworldCounts[SPYRO_NUM_HOMEWORLDS] = { 6, 6, 6, 6, 6, 5 };

static const SpyroLevelMeta kSpyroLevels[SPYRO_NUM_LEVELS] = {
    /* Artisans (0..5) */
    { "ARTISANS HOME",    100, 4, 0 },
    { "STONE HILL",       200, 4, 1 },
    { "DARK HOLLOW",      100, 3, 0 },
    { "TOWN SQUARE",      200, 4, 1 },
    { "TOASTY",           100, 1, 0 },
    { "SUNNY FLIGHT",     300, 0, 0 },
    /* Peace Keepers (6..11) */
    { "PEACE KEEPERS",    200, 3, 1 },
    { "DRY CANYON",       400, 4, 1 },
    { "CLIFF TOWN",       400, 3, 1 },
    { "ICE CAVERN",       400, 5, 0 },
    { "DOCTOR SHEMP",     300, 1, 0 },
    { "NIGHT FLIGHT",     300, 0, 0 },
    /* Magic Crafters (12..17) */
    { "MAGIC CRAFTERS",   300, 3, 2 },
    { "ALPINE RIDGE",     500, 4, 1 },
    { "HIGH CAVES",       500, 3, 2 },
    { "WIZARD PEAK",      500, 3, 2 },
    { "BLOWHARD",         400, 1, 0 },
    { "CRYSTAL FLIGHT",   300, 0, 0 },
    /* Beast Makers (18..23) */
    { "BEAST MAKERS",     300, 2, 0 },
    { "TERRACE VILLAGE",  400, 2, 0 },
    { "MISTY BOG",        500, 4, 0 },
    { "TREE TOPS",        500, 3, 0 },
    { "METALHEAD",        500, 1, 0 },
    { "WILD FLIGHT",      300, 0, 0 },
    /* Dream Weavers (24..29) */
    { "DREAM WEAVERS",    300, 3, 0 },
    { "DARK PASSAGE",     500, 5, 0 },
    { "LOFTY CASTLE",     400, 3, 0 },
    { "HAUNTED TOWERS",   500, 3, 0 },
    { "JACQUES",          500, 2, 0 },
    { "ICY FLIGHT",       300, 0, 0 },
    /* Gnasty's World (30..34) */
    { "GNORC GNEXUS",     200, 2, 0 },
    { "GNORC COVE",       400, 2, 0 },
    { "TWILIGHT HARBOR",  400, 2, 0 },
    { "GNASTY GNORC",     500, 0, 0 },
    { "GNASTY'S LOOT",   2000, 0, 0 },
};

typedef struct {
    bool valid;
    u32  level_id;
    u32  level_idx;
    u32  total_gems;
    u32  total_dragons;
    u32  total_eggs;
    u32  lives;
    u32  sparx_health;
    u16  lvl_gems[SPYRO_NUM_LEVELS];
    u8   lvl_dragons[SPYRO_NUM_LEVELS];
    u8   lvl_eggs[SPYRO_NUM_LEVELS];
} SpyroTrackerState;

static SpyroTrackerState sTracker;
static int               sUiActiveTab    = 0; /* 0 = Live Tracker, 1 = Atlas */
static int               sAtlasHomeworld = 0; /* 0..5 */
static int               sLastTrackedHw  = -1;
static bool              sTrackerWidgetRegistered = false;

/* Compact 5x7 pixel font for crisp Atlas tables, labels, and punctuation */
static void spyro_draw_char_5x7(u8 *fb, int x, int y, char ch, u8 r, u8 g, u8 b)
{
    static const u8 k5x7[][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
        {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
        {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, /* 3 */
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
        {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 9 */
        {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
        {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* B */
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
        {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* D */
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
        {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* G */
        {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* H */
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
        {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, /* J */
        {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* K */
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
        {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
        {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* N */
        {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
        {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* Q */
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
        {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* T */
        {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* U */
        {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* V */
        {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* W */
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
        {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* Y */
        {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
        {0x00,0x00,0x00,0x0E,0x00,0x00,0x00}, /* 36: - */
        {0x00,0x00,0x00,0x00,0x00,0x00,0x04}, /* 37: . */
        {0x00,0x04,0x00,0x00,0x00,0x04,0x00}, /* 38: : */
        {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, /* 39: / */
        {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, /* 40: % */
        {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, /* 41: ! */
        {0x04,0x04,0x00,0x00,0x00,0x00,0x00}, /* 42: ' */
        {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, /* 43: < */
        {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, /* 44: > */
    };
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    int gi = -1;
    if (ch >= '0' && ch <= '9') gi = ch - '0';
    else if (ch >= 'A' && ch <= 'Z') gi = 10 + (ch - 'A');
    else if (ch == '-') gi = 36;
    else if (ch == '.') gi = 37;
    else if (ch == ':') gi = 38;
    else if (ch == '/') gi = 39;
    else if (ch == '%') gi = 40;
    else if (ch == '!') gi = 41;
    else if (ch == '\'') gi = 42;
    else if (ch == '<') gi = 43;
    else if (ch == '>') gi = 44;
    if (gi < 0) return;

    for (int gy = 0; gy < 7; gy++) {
        u8 row = k5x7[gi][gy];
        for (int gx = 0; gx < 5; gx++) {
            if (row & (0x10 >> gx)) {
                pal_ui_put_px(fb, x + gx, y + gy, r, g, b);
            }
        }
    }
}

static void spyro_draw_str_small(u8 *fb, int x, int y, const char *s, u8 r, u8 g, u8 b, bool shadow)
{
    if (!s) return;
    while (*s) {
        char ch = *s++;
        if (ch != ' ') {
            if (shadow) spyro_draw_char_5x7(fb, x + 1, y + 1, ch, 8, 5, 18);
            spyro_draw_char_5x7(fb, x, y, ch, r, g, b);
        }
        x += 6;
    }
}

static int spyro_measure_str_gold(const char *s)
{
    int w = 0;
    if (!s) return 0;
    while (*s) {
        char ch = *s++;
        if (sSpyroFontReady && (ch == ' ' || spyro_char_to_slot(ch) >= 0)) {
            w += ps1_game_hook_ui_measure_char(ch);
        } else {
            w += 6;
        }
    }
    return w;
}

static void spyro_draw_str_gold(u8 *fb, int x, int y, const char *s, u8 r, u8 g, u8 b)
{
    if (!s) return;
    while (*s) {
        char ch = *s++;
        if (sSpyroFontReady && ps1_game_hook_ui_draw_char(fb, x, y, ch, r, g, b, 1)) {
            x += ps1_game_hook_ui_measure_char(ch);
        } else {
            if (ch != ' ') {
                spyro_draw_char_5x7(fb, x + 1, y + 3, ch, 10, 6, 22);
                spyro_draw_char_5x7(fb, x, y + 2, ch, r, g, b);
            }
            x += 6;
        }
    }
}

static void spyro_fill_rect(u8 *fb, int x, int y, int w, int h, u8 r, u8 g, u8 b)
{
    for (int py = y; py < y + h; py++) {
        for (int px = x; px < x + w; px++) {
            pal_ui_put_px(fb, px, py, r, g, b);
        }
    }
}

static void spyro_fill_rect_scan(u8 *fb, int x, int y, int w, int h,
                                 u8 r0, u8 g0, u8 b0, u8 r1, u8 g1, u8 b1)
{
    for (int py = y; py < y + h; py++) {
        bool odd = (py & 1) != 0;
        u8 r = odd ? r1 : r0;
        u8 g = odd ? g1 : g0;
        u8 b = odd ? b1 : b0;
        for (int px = x; px < x + w; px++) {
            pal_ui_put_px(fb, px, py, r, g, b);
        }
    }
}

static void spyro_draw_box(u8 *fb, int x, int y, int w, int h,
                           u8 fill_r, u8 fill_g, u8 fill_b,
                           u8 bd_r, u8 bd_g, u8 bd_b)
{
    spyro_fill_rect(fb, x + 1, y + 1, w - 2, h - 2, fill_r, fill_g, fill_b);
    spyro_draw_hline(fb, x, x + w - 1, y, bd_r, bd_g, bd_b);
    spyro_draw_hline(fb, x, x + w - 1, y + h - 1, bd_r, bd_g, bd_b);
    spyro_draw_vline(fb, x, y, y + h - 1, bd_r, bd_g, bd_b);
    spyro_draw_vline(fb, x + w - 1, y, y + h - 1, bd_r, bd_g, bd_b);
}

static void spyro_draw_progress_bar(u8 *fb, int x, int y, int w, int h,
                                    u32 cur, u32 max_v,
                                    u8 fr, u8 fg, u8 fb_c)
{
    spyro_draw_box(fb, x, y, w, h, 14, 10, 30, 128, 136, 156);
    int inner_w = w - 2;
    int inner_h = h - 2;
    if (inner_w <= 0 || inner_h <= 0 || max_v == 0u) return;
    u32 clamped = (cur > max_v) ? max_v : cur;
    int fill_w = (int)((clamped * (u32)inner_w) / max_v);
    if (cur > 0u && fill_w == 0) fill_w = 1;
    for (int py = 0; py < inner_h; py++) {
        /* Subtle vertical highlight gradient on bar */
        u32 mul = (py == 0) ? 255u : ((py == inner_h - 1) ? 165u : 225u);
        u8 rr = (u8)(((u32)fr * mul) >> 8);
        u8 gg = (u8)(((u32)fg * mul) >> 8);
        u8 bb = (u8)(((u32)fb_c * mul) >> 8);
        for (int px = 0; px < fill_w; px++) {
            pal_ui_put_px(fb, x + 1 + px, y + 1 + py, rr, gg, bb);
        }
    }
}

static void spyro_draw_sparx_icon(u8 *fb, int cx, int cy, u32 health)
{
    /* Glowing dragonfly / gem emblem colored by Sparx health (3=Gold, 2=Blue, 1=Green, 0=Gone) */
    u8 r, g, b, glow_r, glow_g, glow_b;
    if (health >= 3u) {
        r = 255; g = 224; b = 48;  glow_r = 255; glow_g = 248; glow_b = 160;
    } else if (health == 2u) {
        r = 56;  g = 176; b = 255; glow_r = 168; glow_g = 228; glow_b = 255;
    } else if (health == 1u) {
        r = 64;  g = 228; b = 96;  glow_r = 168; glow_g = 255; glow_b = 180;
    } else {
        r = 96;  g = 86;  b = 114; glow_r = 130; glow_g = 120; glow_b = 148;
    }

    /* Soft diamond wings */
    for (int dy = -4; dy <= 4; dy++) {
        int span = 4 - abs(dy);
        for (int dx = -span; dx <= span; dx++) {
            if (abs(dx) + abs(dy) <= 1) {
                pal_ui_put_px(fb, cx + dx, cy + dy, glow_r, glow_g, glow_b);
            } else {
                pal_ui_put_px(fb, cx + dx, cy + dy, r, g, b);
            }
        }
    }
    /* Subtle wing tips */
    if (health > 0u) {
        pal_ui_put_px(fb, cx - 5, cy - 2, glow_r, glow_g, glow_b);
        pal_ui_put_px(fb, cx - 5, cy - 1, r, g, b);
        pal_ui_put_px(fb, cx + 5, cy - 2, glow_r, glow_g, glow_b);
        pal_ui_put_px(fb, cx + 5, cy - 1, r, g, b);
    }
}

static u32 spyro_calc_completion_pct(u32 total_gems, u32 total_dragons, u32 total_eggs)
{
    u32 base_gems  = (total_gems > 12000u) ? 12000u : total_gems;
    u32 bonus_gems = (total_gems > 12000u) ? (total_gems - 12000u) : 0u;
    if (bonus_gems > 2000u) bonus_gems = 2000u;
    if (total_dragons > 80u) total_dragons = 80u;
    if (total_eggs > 12u) total_eggs = 12u;
    return (total_dragons * 50u) / 80u
         + (total_eggs * 10u) / 12u
         + (base_gems * 40u) / 12000u
         + (bonus_gems * 20u) / 2000u;
}

static void spyro_opts_path(char *out, size_t cap)
{
    const char *dir = (sSpyroConfig.sdmc_dir && sSpyroConfig.sdmc_dir[0])
                    ? sSpyroConfig.sdmc_dir : "sdmc:/spyro";
    snprintf(out, cap, "%s/spyro_opts.cfg", dir);
}

static void spyro_opts_load(void)
{
    char path[128];
    spyro_opts_path(path, sizeof(path));
    FILE *fp = fopen(path, "rb");
    if (!fp) return;
    char buf[64];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    for (size_t i = 0; i < n; i++) {
        if (buf[i] == 'I' && i + 2 < n && buf[i + 1] == '=') {
            sOptInterp60fps = (buf[i + 2] != '0');
        } else if (buf[i] == 'T' && i + 2 < n && buf[i + 1] == '=') {
            sOptShowTrackerAtlas = (buf[i + 2] != '0');
        }
    }
}

static void spyro_opts_save(void)
{
    char path[128];
    spyro_opts_path(path, sizeof(path));
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    char buf[32];
    int len = snprintf(buf, sizeof(buf), "I=%d\nT=%d\n",
                       sOptInterp60fps ? 1 : 0,
                       sOptShowTrackerAtlas ? 1 : 0);
    if (len > 0) fwrite(buf, 1, (size_t)len, fp);
    fclose(fp);
}

static void spyro_draw_tab_bar(u8 *fb)
{
    /* 3 Tabs across x=12..307 (w=296): TRACKER | ATLAS | OPTIONS */
    static const int kTabX[3] = { 12, 112, 210 };
    static const int kTabW[3] = { 98,  96,  98 };
    static const char *const kTabLbl[3] = { "TRACKER", "ATLAS", "OPTIONS" };

    for (int t = 0; t < 3; t++) {
        int tx = kTabX[t];
        int tw = kTabW[t];
        int ty = 38;
        int th = 20;
        bool active = (sUiActiveTab == t);
        bool dimmed = (!sOptShowTrackerAtlas && t < 2);
        if (active) {
            spyro_draw_box(fb, tx, ty, tw, th, 44, 28, 86, 212, 220, 234);
            spyro_draw_hline(fb, tx + 2, tx + tw - 3, ty + 1, 255, 212, 48);
            spyro_draw_hline(fb, tx + 2, tx + tw - 3, ty + th - 2, 120, 128, 148);
        } else {
            spyro_draw_box(fb, tx, ty, tw, th,
                           dimmed ? 16 : 22, dimmed ? 11 : 15, dimmed ? 38 : 48,
                           dimmed ? 64 : 96, dimmed ? 68 : 102, dimmed ? 88 : 126);
        }
        int lw = spyro_measure_str_gold(kTabLbl[t]);
        u8 tr = active ? 255 : (dimmed ? 104 : 168);
        u8 tg = active ? 228 : (dimmed ?  96 : 148);
        u8 tb = active ?  64 : (dimmed ? 120 : 112);
        spyro_draw_str_gold(fb, tx + (tw - lw) / 2, ty + 5, kTabLbl[t], tr, tg, tb);
    }
}

static void spyro_draw_options(u8 *fb)
{
    /* Option 1: 60 FPS Interpolation (x=12..307, y=64..108) */
    spyro_draw_box(fb, 12, 64, 296, 44, 26, 18, 58, 156, 164, 184);
    spyro_draw_str_gold(fb, 20, 70, "60FPS INTERP", 255, 228, 64);
    spyro_draw_str_small(fb, 20, 86,
                         sOptInterp60fps ? "30HZ SIM + 60HZ RENDER" : "ORIGINAL 30 FPS MODE",
                         188, 178, 220, false);
    spyro_draw_box(fb, 232, 72, 66, 28,
                   sOptInterp60fps ? 28 : 44, sOptInterp60fps ? 76 : 22, sOptInterp60fps ? 44 : 36,
                   sOptInterp60fps ? 88 : 210, sOptInterp60fps ? 240 : 96, sOptInterp60fps ? 136 : 96);
    {
        const char *st = sOptInterp60fps ? "ON" : "OFF";
        int sw = spyro_measure_str_gold(st);
        spyro_draw_str_gold(fb, 232 + (66 - sw) / 2, 80, st,
                            sOptInterp60fps ? 112 : 255,
                            sOptInterp60fps ? 255 : 132,
                            sOptInterp60fps ? 148 : 132);
    }

    /* Option 2: Tracker & Atlas (x=12..307, y=114..158) */
    spyro_draw_box(fb, 12, 114, 296, 44, 26, 18, 58, 156, 164, 184);
    spyro_draw_str_gold(fb, 20, 120, "TRACKER/ATLAS", 255, 228, 64);
    spyro_draw_str_small(fb, 20, 136,
                         sOptShowTrackerAtlas ? "LIVE STATS & 6-WORLD ATLAS" : "DISABLED (ZERO POLLING)",
                         188, 178, 220, false);
    spyro_draw_box(fb, 232, 122, 66, 28,
                   sOptShowTrackerAtlas ? 28 : 44, sOptShowTrackerAtlas ? 76 : 22, sOptShowTrackerAtlas ? 44 : 36,
                   sOptShowTrackerAtlas ? 88 : 210, sOptShowTrackerAtlas ? 240 : 96, sOptShowTrackerAtlas ? 136 : 96);
    {
        const char *st = sOptShowTrackerAtlas ? "ON" : "OFF";
        int sw = spyro_measure_str_gold(st);
        spyro_draw_str_gold(fb, 232 + (66 - sw) / 2, 130, st,
                            sOptShowTrackerAtlas ? 112 : 255,
                            sOptShowTrackerAtlas ? 255 : 132,
                            sOptShowTrackerAtlas ? 148 : 132);
    }

    /* Info / Controls Box (x=12..307, y=166..225) */
    spyro_draw_box(fb, 12, 166, 296, 59, 20, 14, 46, 112, 120, 144);
    spyro_draw_str_small(fb, 22, 175, "TAP EITHER ROW TO TOGGLE ON OR OFF.", 224, 214, 152, false);
    spyro_draw_str_small(fb, 22, 189, "PRESS L+R TO TOGGLE FPS COUNTER.", 188, 180, 218, false);
    spyro_draw_str_small(fb, 22, 203, "SETTINGS ARE SAVED AUTOMATICALLY.", 156, 198, 168, false);
}

static void spyro_draw_disabled_notice(u8 *fb)
{
    spyro_draw_box(fb, 24, 100, 272, 66, 24, 16, 54, 136, 144, 164);
    const char *m1 = "TRACKER/ATLAS OFF";
    int w1 = spyro_measure_str_gold(m1);
    spyro_draw_str_gold(fb, 24 + (272 - w1) / 2, 114, m1, 255, 228, 64);
    const char *m2 = "TAP OPTIONS TAB TO RE-ENABLE";
    int w2 = (int)strlen(m2) * 6;
    spyro_draw_str_small(fb, 24 + (272 - w2) / 2, 138, m2, 188, 180, 218, false);
}

static void spyro_draw_live_tracker(u8 *fb)
{
    char buf[48];
    bool in_level = sTracker.valid && sTracker.level_id >= 10u && sTracker.level_idx < SPYRO_NUM_LEVELS;
    u32 idx = in_level ? sTracker.level_idx : 0u;
    int hw  = (int)(idx / 6u);
    if (hw < 0 || hw >= SPYRO_NUM_HOMEWORLDS) hw = 0;

    /* --- Banner: Current Level + Homeworld + Sparx Health (y=61..88) --- */
    spyro_draw_box(fb, 12, 61, 296, 28, 28, 19, 62, 148, 156, 176);
    if (in_level) {
        spyro_draw_str_gold(fb, 18, 64, kSpyroLevels[idx].name, 255, 228, 64);
        spyro_draw_str_small(fb, 18, 78, kSpyroHomeworldNames[hw], 188, 178, 220, true);
    } else {
        spyro_draw_str_gold(fb, 18, 64, "TITLE SCREEN", 255, 228, 64);
        spyro_draw_str_small(fb, 18, 78, "START OR LOAD A GAME", 188, 178, 220, true);
    }

    /* Sparx Health Pill (x=222..303, y=64..86) */
    u32 spx = in_level ? sTracker.sparx_health : 3u;
    u8 sp_r, sp_g, sp_b;
    const char *sp_lbl;
    if (spx >= 3u) {
        sp_r = 255; sp_g = 224; sp_b = 56;  sp_lbl = "GOLD";
    } else if (spx == 2u) {
        sp_r = 72;  sp_g = 188; sp_b = 255; sp_lbl = "BLUE";
    } else if (spx == 1u) {
        sp_r = 76;  sp_g = 236; sp_b = 108; sp_lbl = "GREEN";
    } else {
        sp_r = 148; sp_g = 136; sp_b = 168; sp_lbl = "NONE";
    }
    spyro_draw_box(fb, 222, 64, 82, 22, 18, 13, 42, sp_r, sp_g, sp_b);
    spyro_draw_sparx_icon(fb, 234, 75, spx);
    spyro_draw_str_small(fb, 245, 67, "SPARX", 180, 174, 206, false);
    spyro_draw_str_small(fb, 245, 76, sp_lbl, sp_r, sp_g, sp_b, true);

    /* Current level stats */
    u32 lg    = in_level ? sTracker.lvl_gems[idx]    : 0u;
    u32 lg_c  = in_level ? kSpyroLevels[idx].gem_cap : 0u;
    u32 lrem  = (lg_c > lg) ? (lg_c - lg) : 0u;
    u32 ld    = in_level ? sTracker.lvl_dragons[idx]    : 0u;
    u32 ld_c  = in_level ? kSpyroLevels[idx].dragon_cap : 0u;
    u32 le    = in_level ? sTracker.lvl_eggs[idx]       : 0u;
    u32 le_c  = in_level ? kSpyroLevels[idx].egg_cap    : 0u;

    /* --- Card 1: GEMS (x=12..157, y=93..135) --- */
    spyro_draw_box(fb, 12, 93, 146, 42, 24, 16, 54, 136, 144, 164);
    spyro_draw_str_small(fb, 18, 97, "GEMS", 196, 186, 226, false);
    if (in_level && lg_c > 0u) {
        if (lrem == 0u) {
            spyro_draw_str_small(fb, 94, 97, "COMPLETE!", 88, 245, 136, true);
        } else {
            snprintf(buf, sizeof(buf), "%u LEFT", (unsigned)lrem);
            int rw = (int)strlen(buf) * 6;
            spyro_draw_str_small(fb, 152 - rw, 97, buf, 255, 192, 92, true);
        }
        snprintf(buf, sizeof(buf), "%u/%u", (unsigned)lg, (unsigned)lg_c);
        spyro_draw_str_gold(fb, 18, 108, buf, 255, 228, 64);
        spyro_draw_progress_bar(fb, 18, 124, 134, 7, lg, lg_c,
                                (lrem == 0u) ? 72 : 255, (lrem == 0u) ? 236 : 204, (lrem == 0u) ? 128 : 40);
    } else {
        spyro_draw_str_gold(fb, 18, 108, "--", 180, 170, 200);
        spyro_draw_progress_bar(fb, 18, 124, 134, 7, 0, 1, 255, 204, 40);
    }

    /* --- Card 2: DRAGONS (x=162..307, y=93..135) --- */
    spyro_draw_box(fb, 162, 93, 146, 42, 24, 16, 54, 136, 144, 164);
    spyro_draw_str_small(fb, 168, 97, "DRAGONS", 196, 186, 226, false);
    if (in_level && ld_c > 0u) {
        bool ddone = (ld >= ld_c);
        if (ddone) spyro_draw_str_small(fb, 254, 97, "ALL DONE", 88, 245, 136, true);
        snprintf(buf, sizeof(buf), "%u/%u", (unsigned)ld, (unsigned)ld_c);
        spyro_draw_str_gold(fb, 168, 108, buf, 255, 228, 64);
        spyro_draw_progress_bar(fb, 168, 124, 134, 7, ld, ld_c,
                                ddone ? 72 : 120, ddone ? 236 : 210, ddone ? 128 : 255);
    } else {
        spyro_draw_str_small(fb, 168, 111, "NONE IN LEVEL", 148, 140, 178, false);
        spyro_draw_progress_bar(fb, 168, 124, 134, 7, 0, 1, 120, 210, 255);
    }

    /* --- Card 3: DRAGON EGGS (x=12..157, y=139..179) --- */
    spyro_draw_box(fb, 12, 139, 146, 40, 24, 16, 54, 136, 144, 164);
    spyro_draw_str_small(fb, 18, 143, "DRAGON EGGS", 196, 186, 226, false);
    if (in_level && le_c > 0u) {
        bool edone = (le >= le_c);
        snprintf(buf, sizeof(buf), "%u/%u", (unsigned)le, (unsigned)le_c);
        spyro_draw_str_gold(fb, 18, 154, buf, 255, 228, 64);
        spyro_draw_progress_bar(fb, 18, 168, 134, 7, le, le_c,
                                edone ? 72 : 255, edone ? 236 : 168, edone ? 128 : 230);
    } else {
        spyro_draw_str_small(fb, 18, 156, "NONE IN LEVEL", 148, 140, 178, false);
        snprintf(buf, sizeof(buf), "TOTAL: %u/12", (unsigned)sTracker.total_eggs);
        spyro_draw_str_small(fb, 18, 167, buf, 224, 206, 130, false);
    }

    /* --- Card 4: LIVES (x=162..307, y=139..179) --- */
    spyro_draw_box(fb, 162, 139, 146, 40, 24, 16, 54, 136, 144, 164);
    spyro_draw_str_small(fb, 168, 143, "LIVES", 196, 186, 226, false);
    snprintf(buf, sizeof(buf), "%u", (unsigned)(sTracker.valid ? sTracker.lives : 4u));
    spyro_draw_str_gold(fb, 168, 155, buf, 255, 228, 64);
    snprintf(buf, sizeof(buf), "DRG %u/80", (unsigned)sTracker.total_dragons);
    spyro_draw_str_small(fb, 228, 154, buf, 198, 224, 255, false);
    snprintf(buf, sizeof(buf), "EGG %u/12", (unsigned)sTracker.total_eggs);
    spyro_draw_str_small(fb, 228, 165, buf, 245, 196, 238, false);

    /* --- Bottom: Total Completion % Bar (x=12..307, y=183..226) --- */
    u32 pct = spyro_calc_completion_pct(sTracker.total_gems, sTracker.total_dragons, sTracker.total_eggs);
    spyro_draw_box(fb, 12, 183, 296, 43, 26, 18, 58, 164, 172, 192);
    spyro_draw_str_small(fb, 18, 188, "TOTAL COMPLETION", 216, 206, 242, true);
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)pct);
    int pw = spyro_measure_str_gold(buf);
    spyro_draw_str_gold(fb, 302 - pw, 186, buf, 255, 228, 64);

    spyro_draw_progress_bar(fb, 18, 201, 284, 10, pct, 120u,
                            (pct >= 100u) ? 84 : 255,
                            (pct >= 100u) ? 242 : 206,
                            (pct >= 100u) ? 140 : 42);

    snprintf(buf, sizeof(buf), "GEMS %u/14000   DRAGONS %u/80   EGGS %u/12",
             (unsigned)sTracker.total_gems,
             (unsigned)sTracker.total_dragons,
             (unsigned)sTracker.total_eggs);
    int sw = (int)strlen(buf) * 6;
    spyro_draw_str_small(fb, 12 + (296 - sw) / 2, 215, buf, 224, 212, 152, false);
}

static void spyro_draw_atlas(u8 *fb)
{
    char buf[48];
    int hw = sAtlasHomeworld;
    if (hw < 0 || hw >= SPYRO_NUM_HOMEWORLDS) hw = 0;

    /* --- Homeworld Header & Prev/Next Touch Arrows (y=61..83) --- */
    spyro_draw_box(fb, 12, 61, 26, 22, 36, 24, 74, 180, 188, 208);
    spyro_draw_str_small(fb, 22, 68, "<", 255, 228, 64, true);

    spyro_draw_box(fb, 41, 61, 238, 22, 28, 19, 62, 164, 172, 192);
    snprintf(buf, sizeof(buf), "%d/6 %s", hw + 1, kSpyroHomeworldNames[hw]);
    int hw_w = spyro_measure_str_gold(buf);
    spyro_draw_str_gold(fb, 41 + (238 - hw_w) / 2, 66, buf, 255, 228, 64);

    spyro_draw_box(fb, 282, 61, 26, 22, 36, 24, 74, 180, 188, 208);
    spyro_draw_str_small(fb, 292, 68, ">", 255, 228, 64, true);

    /* --- Column Headers (y=86..96) --- */
    spyro_fill_rect(fb, 12, 86, 296, 11, 20, 14, 46);
    spyro_draw_hline(fb, 12, 307, 96, 112, 120, 144);
    spyro_draw_str_small(fb, 18,  88, "LEVEL", 180, 174, 210, false);
    spyro_draw_str_small(fb, 148, 88, "GEMS",  245, 212, 88,  false);
    spyro_draw_str_small(fb, 222, 88, "DRG",   148, 216, 255, false);
    spyro_draw_str_small(fb, 268, 88, "EGG",   248, 188, 236, false);

    /* --- 6 Level Rows (y=98..204, 17px per row) --- */
    int count = (int)kSpyroHomeworldCounts[hw];
    bool in_level = sTracker.valid && sTracker.level_id >= 10u && sTracker.level_idx < SPYRO_NUM_LEVELS;

    for (int r = 0; r < 6; r++) {
        int ry = 98 + r * 17;
        if (r >= count) {
            spyro_fill_rect(fb, 12, ry, 296, 16, 18, 12, 42);
            continue;
        }
        int idx = hw * 6 + r;
        bool is_cur = in_level && ((int)sTracker.level_idx == idx);
        if (is_cur) {
            spyro_draw_box(fb, 12, ry, 296, 16, 48, 30, 96, 255, 212, 56);
            spyro_fill_rect(fb, 13, ry + 1, 3, 14, 255, 212, 56);
        } else {
            u8 bg_r = (r & 1) ? 24 : 20;
            u8 bg_g = (r & 1) ? 16 : 14;
            u8 bg_b = (r & 1) ? 54 : 46;
            spyro_fill_rect(fb, 12, ry, 296, 16, bg_r, bg_g, bg_b);
        }

        const SpyroLevelMeta *m = &kSpyroLevels[idx];
        u32 g_cur = sTracker.lvl_gems[idx];
        u32 d_cur = sTracker.lvl_dragons[idx];
        u32 e_cur = sTracker.lvl_eggs[idx];

        spyro_draw_str_small(fb, 19, ry + 4, m->name,
                             is_cur ? 255 : 232, is_cur ? 236 : 226, is_cur ? 96 : 246, is_cur);

        /* Gems X/Y */
        bool g_done = (m->gem_cap > 0u && g_cur >= m->gem_cap);
        snprintf(buf, sizeof(buf), "%u/%u", (unsigned)g_cur, (unsigned)m->gem_cap);
        spyro_draw_str_small(fb, 148, ry + 4, buf,
                             g_done ? 88 : 255, g_done ? 245 : 216, g_done ? 136 : 76, false);

        /* Dragons X/Y */
        if (m->dragon_cap > 0u) {
            bool d_done = (d_cur >= m->dragon_cap);
            snprintf(buf, sizeof(buf), "%u/%u", (unsigned)d_cur, (unsigned)m->dragon_cap);
            spyro_draw_str_small(fb, 222, ry + 4, buf,
                                 d_done ? 88 : 168, d_done ? 245 : 220, d_done ? 136 : 255, false);
        } else {
            spyro_draw_str_small(fb, 228, ry + 4, "-", 112, 108, 138, false);
        }

        /* Eggs X/Y */
        if (m->egg_cap > 0u) {
            bool e_done = (e_cur >= m->egg_cap);
            snprintf(buf, sizeof(buf), "%u/%u", (unsigned)e_cur, (unsigned)m->egg_cap);
            spyro_draw_str_small(fb, 268, ry + 4, buf,
                                 e_done ? 88 : 248, e_done ? 245 : 196, e_done ? 136 : 238, false);
        } else {
            spyro_draw_str_small(fb, 274, ry + 4, "-", 112, 108, 138, false);
        }
    }

    /* --- Quick-Tap 6-Homeworld Bar (y=204..226) --- */
    int cur_hw = in_level ? (int)(sTracker.level_idx / 6u) : -1;
    for (int i = 0; i < SPYRO_NUM_HOMEWORLDS; i++) {
        int bx = 12 + i * 50;
        int bw = (i == 5) ? 46 : 47;
        bool sel = (i == hw);
        bool here = (i == cur_hw);
        spyro_draw_box(fb, bx, 205, bw, 20,
                       sel ? 46 : 22, sel ? 30 : 15, sel ? 90 : 48,
                       sel ? 255 : (here ? 168 : 96),
                       sel ? 212 : (here ? 196 : 102),
                       sel ? 56  : (here ? 236 : 126));
        int sw = (int)strlen(kSpyroHomeworldShort[i]) * 6;
        spyro_draw_str_small(fb, bx + (bw - sw) / 2, 212, kSpyroHomeworldShort[i],
                             sel ? 255 : 196, sel ? 232 : 188, sel ? 84 : 216, sel);
    }
}

static void spyro_ui_panel_draw(u8 *fb, int x, int y, int w, int h, void *user_data)
{
    (void)user_data;
    if (!fb) return;

    /* Clear inner panel region cleanly to Spyro twilight indigo scanline background */
    spyro_fill_rect_scan(fb, x, y, w, h, 16, 12, 38, 24, 18, 54);
    spyro_draw_tab_bar(fb);

    if (sUiActiveTab == 2) {
        spyro_draw_options(fb);
    } else if (!sOptShowTrackerAtlas) {
        spyro_draw_disabled_notice(fb);
    } else if (sUiActiveTab == 0) {
        spyro_draw_live_tracker(fb);
    } else {
        spyro_draw_atlas(fb);
    }
}

static void spyro_ui_panel_tap(int tx, int ty, void *user_data)
{
    (void)user_data;
    bool changed = false;

    /* Top 3-Tab Bar (y=38..58): TRACKER (12..110) | ATLAS (111..208) | OPTIONS (209..308) */
    if (ty >= 36 && ty <= 60) {
        int next_tab = sUiActiveTab;
        if (tx >= 12 && tx <= 110) next_tab = 0;
        else if (tx >= 111 && tx <= 208) next_tab = 1;
        else if (tx >= 209 && tx <= 308) next_tab = 2;
        if (next_tab != sUiActiveTab) {
            sUiActiveTab = next_tab;
            changed = true;
        }
    } else if (sUiActiveTab == 2) {
        /* Options Tab Toggles */
        if (tx >= 12 && tx <= 308 && ty >= 64 && ty <= 108) {
            sOptInterp60fps = !sOptInterp60fps;
            if (!sOptInterp60fps) sPrevValid = false;
            spyro_opts_save();
            changed = true;
        } else if (tx >= 12 && tx <= 308 && ty >= 114 && ty <= 158) {
            sOptShowTrackerAtlas = !sOptShowTrackerAtlas;
            if (sOptShowTrackerAtlas) sForceTrackerPoll = true;
            spyro_opts_save();
            changed = true;
        }
    } else if (sUiActiveTab == 1 && sOptShowTrackerAtlas) {
        /* Atlas Homeworld Prev/Next arrows (y=61..84) */
        if (ty >= 60 && ty <= 86) {
            if (tx >= 10 && tx <= 42) {
                sAtlasHomeworld = (sAtlasHomeworld + SPYRO_NUM_HOMEWORLDS - 1) % SPYRO_NUM_HOMEWORLDS;
                changed = true;
            } else if (tx >= 278 && tx <= 310) {
                sAtlasHomeworld = (sAtlasHomeworld + 1) % SPYRO_NUM_HOMEWORLDS;
                changed = true;
            }
        }
        /* Atlas 6-Homeworld quick-tap bar (y=203..228) */
        if (ty >= 203 && ty <= 228 && tx >= 12 && tx <= 308) {
            int hw = (tx - 12) / 50;
            if (hw >= 0 && hw < SPYRO_NUM_HOMEWORLDS && hw != sAtlasHomeworld) {
                sAtlasHomeworld = hw;
                changed = true;
            }
        }
    }

    if (changed) {
        pal_ui_redraw_widgets();
    }
}

static void spyro_tracker_poll(Ps1Cpu *cpu, u32 vblank_ticks)
{
    if (!cpu || !sTrackerWidgetRegistered || !sOptShowTrackerAtlas) return;
    /* Poll at 4Hz (every 15 VBlanks) for zero measurable overhead on 60fps gameplay */
    if (!sForceTrackerPoll && (vblank_ticks % 15u) != 0u) return;
    sForceTrackerPoll = false;

    SpyroTrackerState next;
    memset(&next, 0, sizeof(next));
    next.valid         = true;
    next.level_id      = ps1_r32(cpu, SPYRO_ADDR_LEVEL_ID);
    next.level_idx     = ps1_r32(cpu, SPYRO_ADDR_LEVEL_INDEX);
    next.total_gems    = ps1_r32(cpu, SPYRO_ADDR_TOTAL_GEMS);
    next.total_dragons = ps1_r32(cpu, SPYRO_ADDR_TOTAL_DRAGONS);
    next.total_eggs    = ps1_r32(cpu, SPYRO_ADDR_TOTAL_EGGS);
    next.lives         = ps1_r32(cpu, SPYRO_ADDR_LIVES);
    next.sparx_health  = ps1_r32(cpu, SPYRO_ADDR_SPARX_HEALTH);

    if (next.level_idx >= SPYRO_NUM_LEVELS) {
        next.level_idx = 0u;
    }

    for (u32 i = 0; i < SPYRO_NUM_LEVELS; i++) {
        u32 g = ps1_r32(cpu, SPYRO_ADDR_GEMS_PER_LVL + i * 4u);
        u32 d = ps1_r32(cpu, SPYRO_ADDR_DRAGONS_PER_LVL + i * 4u);
        u32 e = (i < 18u) ? ps1_r32(cpu, SPYRO_ADDR_EGGS_PER_LVL + i * 4u) : 0u;
        next.lvl_gems[i]    = (g > 2000u) ? 2000u : (u16)g;
        next.lvl_dragons[i] = (d > 10u)   ? 10u   : (u8)d;
        next.lvl_eggs[i]    = (e > 5u)    ? 5u    : (u8)e;
    }

    /* Auto-follow current Homeworld when entering a new Homeworld */
    if (next.level_id >= 10u) {
        int cur_hw = (int)(next.level_idx / 6u);
        if (cur_hw >= 0 && cur_hw < SPYRO_NUM_HOMEWORLDS && cur_hw != sLastTrackedHw) {
            sLastTrackedHw = cur_hw;
            sAtlasHomeworld = cur_hw;
        }
    }

    /* Redraw bottom-screen widget ONLY when tracked values change */
    if (memcmp(&next, &sTracker, sizeof(SpyroTrackerState)) != 0) {
        sTracker = next;
        pal_ui_redraw_widgets();
    }
}

void ps1_game_hook_on_boot(Ps1Cpu *cpu, int boot_disc)
{
    (void)cpu;
    (void)boot_disc;
    if (!sTrackerWidgetRegistered) {
        memset(&sTracker, 0, sizeof(sTracker));
        spyro_opts_load();
        sUiActiveTab = sOptShowTrackerAtlas ? 0 : 2;
        sAtlasHomeworld = 0;
        sLastTrackedHw = -1;
        pal_ui_register_widget(12, 38, 296, 190, spyro_ui_panel_draw, spyro_ui_panel_tap, NULL);
        sTrackerWidgetRegistered = true;
        pal_ui_redraw_widgets();
    }
}
