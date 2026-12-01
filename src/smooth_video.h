#ifndef ARCADE_SMOOTH_VIDEO_H
#define ARCADE_SMOOTH_VIDEO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    ARCADE_SMOOTH_WIDTH = 256,
    ARCADE_SMOOTH_HEIGHT = 240,
    ARCADE_SMOOTH_GROUPS = 32,
    ARCADE_SMOOTH_PIXELS = 256 * 240
};

/* Presentation-only data. All coordinates use native NES pixels. OAM Y is
 * the hardware byte (the sprite starts at Y+1); group_y is a normal anchor.
 * group[slot] is a stable identity 1..32, or 0 for a static/untracked sprite.
 * group_active and group_x/y must describe the same displayed OAM as oam[].
 * Anchors may wrap modulo 256 horizontally. They must not be guessed from a
 * live game state one frame newer than the captured OAM.
 *
 * The source/target pair can be previous/current pictures or a verified
 * current/next OAM pair. This module neither reads nor changes machine state.
 * CHR is the mapped $0000..$1fff image; palette contains opaque ARGB colors.
 * bg_opaque contains the exact native background coverage, not its color.
 * Set eligible=0 or change scene to request a native renderer fallback.
 */
typedef struct ArcadeSmoothFrame {
    uint32_t background[ARCADE_SMOOTH_PIXELS];
    uint32_t native[ARCADE_SMOOTH_PIXELS];
    uint8_t bg_opaque[ARCADE_SMOOTH_PIXELS];
    uint8_t oam[256];
    uint8_t chr[8192];
    uint32_t palette[32];
    uint8_t mask[240];
    uint16_t sprite_table[240];
    uint8_t sprite16[240];
    uint8_t group[64];
    uint8_t group_active[ARCADE_SMOOTH_GROUPS + 1];
    int16_t group_x[ARCADE_SMOOTH_GROUPS + 1];
    int16_t group_y[ARCADE_SMOOTH_GROUPS + 1];
    uint32_t scene;
    int eligible;
    int native_valid;
    unsigned color_enabled; /* bits 0/1: Mario/Luigi, presentation only */
    uint32_t player_colors[2][3];
#ifdef ARCADE_STAGE_EFFECTS
    const uint32_t *backdrop; /* Optional 256x240 layer beneath NES pixels. */
    const uint32_t *shadow_backdrop; /* Background color with stationary terrain shadows. */
    uint32_t shadow_core;
    const uint8_t *backdrop_tiles; /* Additional terrain coverage for this layer only. */
    const uint8_t *backdrop_terrain; /* Terrain which a visible sprite may outline against. */
    const uint8_t *backdrop_hud; /* Foreground HUD coverage, including its outline. */
    const uint8_t *backdrop_sprite_holes; /* Entity group at an enclosed transparent pixel. */
#endif
} ArcadeSmoothFrame;

#ifdef ARCADE_STAGE_EFFECTS
enum { ARCADE_HUD_OUTLINE = 1, ARCADE_HUD_CONTENT = 2 };
enum { ARCADE_SPRITE_SHADOW_X = 3, ARCADE_SPRITE_SHADOW_Y = 4 };

/* Sprite provenance stores the entity in its upper six bits and the actual
 * foreground color index in its lower two bits. */
void arcade_sprite_backdrop_masks(const uint8_t *sprites, const uint8_t groups[64],
                                 const uint8_t *hud, uint8_t *holes, uint8_t *outline);
#endif

/* Returns opaque ARGB8888 pixels. Alpha zero uses the native 256x240 grid.
 * At 1/2 the grid is doubled, at 1/3 and 2/3 it is tripled. Each sample
 * covers exactly the same fraction of a NES pixel as its position.
 * The buffer belongs to the source frame or this single-threaded module
 * and should be consumed before either changes. NULL requests native fallback.
 */
const uint32_t *arcade_smooth_render_pair(const ArcadeSmoothFrame *from,
    const ArcadeSmoothFrame *to, unsigned numerator, unsigned denominator,
    int *width, int *height);

#ifdef __cplusplus
}
#endif
#endif
