#include "smooth_host.h"
#include "cyc_settings.h"
#include "cyc_core.h"
#include "cyc_host_extras.h"
#include "cyc_render.h"
#include "music.h"
#include "kong_audio.h"
#include "kong_records.h"
#include "native_menu.h"
#include "native_mode.h"
#include "player_colors.h"
#include "smooth_video.h"
#include <string.h>

enum {
    WIDTH = 256, HEIGHT = 240, PIXELS = WIDTH * HEIGHT,
    MARIO_OWNER = 1, PAULINE_FIRST_SLOT = 58, PAULINE_OWNER = 17,
    MARIO_DEATH_FIRST_TILE = 0x6C,
    KONG_FALL_FIRST_SLOT = 20, KONG_FALL_SLOT_COUNT = 24, KONG_FALL_FIRST_TILE = 0x40,
    KONG_OWNER = 18,
    ELEVATOR_STAGE = 3, ELEVATOR_FIRST_SLOT = 12, ELEVATOR_FIRST_TILE = 0xA0,
    ELEVATOR_COUNT = 6, ELEVATOR_FIRST_OWNER = 19,
    STAGE_ADDRESS = 0x53, ACTIVE_PLAY_ADDRESS = 0x59, STAGE_CLEAR_ADDRESS = 0x9a,
    SPRITE_DMA_BUFFER = 0x200, OAM_ATTRIBUTE_MASK = 0xe3,
    BACKGROUND_REQUEST_ADDRESS = 0xfc, BACKGROUND_REQUEST_BITS = 0x12,
    SHADOW_X = ARCADE_SPRITE_SHADOW_X, SHADOW_Y = ARCADE_SPRITE_SHADOW_Y
};
static bool outlines, shadows, playfield;
static unsigned shadow_level = 60;
static uint32_t background_rgb = CYC_DEFAULT_GAME_BACKGROUND_RGB;
static uint32_t picture[PIXELS];
static uint8_t text_tiles[PIXELS];
static uint8_t hud_pixels[PIXELS];
static bool intro_pending;
static ArcadeVideoStats stats;
static int music_enabled, music_volume;
static unsigned music_course;
static bool music_ready;
static uint64_t rendered_generation;
static uint32_t rendered_colors[3];
static unsigned rendered_enabled, rendered_shadow;
static uint32_t rendered_background;
static bool rendered_outlines, rendered_picture;
static uint64_t text_generation;
static bool text_outlines, text_overlap;
static bool interpolation, prepared_valid, pattern_valid, motion_valid, layers_valid;
static unsigned video_part, video_parts, video_scale;
static uint8_t prepared_oam[256];
static uint32_t interpolation_bg[PIXELS];
static ArcadeSmoothFrame motion_source, motion_target;

static bool visible_sprite(const uint8_t *sprite)
{
    return sprite[0] < HEIGHT - 1;
}

static bool elevator_sprite(unsigned slot, const uint8_t entry[4])
{
    const unsigned offset = slot - ELEVATOR_FIRST_SLOT;
    if (offset >= ELEVATOR_COUNT * 2) return false;
    const unsigned half = offset % 2;
    const unsigned rail_x = offset < ELEVATOR_COUNT ? 0x30 : 0x70;
    return entry[1] == ELEVATOR_FIRST_TILE + half && entry[3] == rail_x + half * 8 &&
           (entry[2] & 0xc3) == 3;
}

static bool elevator_owner(unsigned owner)
{
    return owner - ELEVATOR_FIRST_OWNER < ELEVATOR_COUNT;
}

static bool matching_motion_sprite(unsigned group, unsigned slot,
                                   const uint8_t *current, const uint8_t *next)
{
    if (elevator_owner(group) && !elevator_sprite(slot, next)) return false;
    if (group != MARIO_OWNER)
        return current[1] == next[1] && current[2] == next[2];

    // Mario's four slots stay in the same positions within the sprite through
    // walk, jump and turn poses. Keep the current pose until the next NES frame.
    const unsigned palette_and_priority = 0x23;
    return kong_mario_sprite(slot, next) &&
           current[1] < MARIO_DEATH_FIRST_TILE && next[1] < MARIO_DEATH_FIRST_TILE &&
           !((current[2] ^ next[2]) & palette_and_priority);
}

static void capture_motion(void)
{
    motion_valid = layers_valid = false;
    const uint8_t *ram = cyc_cpu_ram();
    if (!interpolation || !playfield || !arcade_menu_active() || !arcade_menu_rom_ready() ||
        !ram[ACTIVE_PLAY_ADDRESS] || ram[STAGE_CLEAR_ADDRESS]) {
        prepared_valid = false;
        return;
    }

    const uint8_t *oam = cyc_render_oam();
    const uint8_t *next_oam = ram + SPRITE_DMA_BUFFER;
    // The ROM prepares page $02 for the next vblank. Verify that the last
    // prepared page is the one the PPU actually used before trusting it.
    const bool coherent = prepared_valid && !memcmp(prepared_oam, oam, sizeof(prepared_oam));
    for (unsigned i = 0; i < sizeof(prepared_oam); ++i)
        prepared_oam[i] = next_oam[i] & ((i & 3) == 2 ? OAM_ATTRIBUTE_MASK : 0xff);
    prepared_valid = true;
    if (!coherent) return;

    uint8_t owner[64];
    int dx[ARCADE_SMOOTH_GROUPS + 1] = {0}, dy[ARCADE_SMOOTH_GROUPS + 1] = {0};
    bool seen[ARCADE_SMOOTH_GROUPS + 1] = {0}, changed[ARCADE_SMOOTH_GROUPS + 1] = {0};
    // Mario and the elevators have dedicated OAM checks. Retain the
    // existing gate for the generic four-slot groups.
    const bool interpolate_other_sprites = !(ram[0x5e] & 0x80);
    for (unsigned slot = 0; slot < 64; ++slot) {
        const uint8_t *a = oam + slot * 4;
        const uint8_t *b = prepared_oam + slot * 4;
        const unsigned group = cyc_render_sprite_owner(slot);
        owner[slot] = group <= ARCADE_SMOOTH_GROUPS ? (uint8_t)group : 0;
        if (!owner[slot] || (!interpolate_other_sprites &&
            group != MARIO_OWNER && !elevator_owner(group))) continue;
        if (visible_sprite(a) != visible_sprite(b)) {
            changed[group] = true;
            continue;
        }
        if (!visible_sprite(b)) continue;
        const int x = (int)b[3] - a[3], y = (int)b[0] - a[0];
        if (!matching_motion_sprite(group, slot, a, b) || x < -4 || x > 4 || y < -6 || y > 6 ||
            (seen[group] && (dx[group] != x || dy[group] != y)))
            changed[group] = true;
        seen[group] = true;
        dx[group] = x;
        dy[group] = y;
    }
    bool moving = false;
    for (unsigned group = 1; group <= ARCADE_SMOOTH_GROUPS; ++group)
        moving |= seen[group] && !changed[group] && (dx[group] || dy[group]);
    if (!moving || !cyc_render_background(motion_source.background)) return;

    memcpy(motion_source.oam, oam, sizeof(motion_source.oam));
    memcpy(motion_target.oam, oam, sizeof(motion_target.oam));
    memcpy(motion_source.group, owner, sizeof(owner));
    memcpy(motion_target.group, owner, sizeof(owner));
    memset(motion_source.group_active, 1, sizeof(motion_source.group_active));
    memset(motion_target.group_active, 1, sizeof(motion_target.group_active));
    for (unsigned group = 1; group <= ARCADE_SMOOTH_GROUPS; ++group) {
        motion_target.group_x[group] = changed[group] ? 0 : (int16_t)dx[group];
        motion_target.group_y[group] = changed[group] ? 0 : (int16_t)dy[group];
    }
    memcpy(motion_source.native, cyc_frame_argb(), sizeof(motion_source.native));
    memcpy(motion_source.bg_opaque, cyc_frame_bg_opaque(), sizeof(motion_source.bg_opaque));
    // The verified cartridge is NROM with fixed CHR ROM.
    if (!pattern_valid) {
        for (unsigned i = 0; i < sizeof(motion_source.chr); ++i)
            motion_source.chr[i] = cyc_render_chr((uint16_t)i);
        pattern_valid = true;
    }
    for (int i = 0; i < 32; ++i) motion_source.palette[i] = cyc_render_color(i);
    for (int y = 0; y < HEIGHT; ++y) {
        motion_source.mask[y] = cyc_render_line_mask(y);
        motion_source.sprite_table[y] = cyc_render_line_sprite_table(y);
        motion_source.sprite16[y] = (uint8_t)cyc_render_line_sprite16(y);
    }
    motion_source.eligible = motion_target.eligible = 1;
    motion_source.native_valid = 0;
    motion_source.color_enabled = 0;
    motion_source.backdrop = motion_source.shadow_backdrop = NULL;
    motion_source.backdrop_hud = NULL;
    int w, h;
    const uint32_t *check = arcade_smooth_render_pair(&motion_source, &motion_target, 0, 1, &w, &h);
    motion_valid = check && !memcmp(check, motion_source.native, sizeof(motion_source.native));
    motion_source.native_valid = 1;
    if (motion_valid) ++stats.pairs;
    else if (check) ++stats.reconstruction_mismatch;
}

static unsigned sprite_owner(unsigned slot, const uint8_t entry[4], void *context)
{
    (void)context;
    if (kong_mario_sprite(slot, entry)) return MARIO_OWNER;
    // Each elevator is two tiles. Consecutive pairs can be on different rails.
    if (elevator_sprite(slot, entry) && cyc_cpu_ram()[STAGE_ADDRESS] == ELEVATOR_STAGE)
        return ELEVATOR_FIRST_OWNER + (slot - ELEVATOR_FIRST_SLOT) / 2;
    // Pauline's six OAM entries cross the usual four-slot groups.
    if (slot >= PAULINE_FIRST_SLOT) return PAULINE_OWNER;
    // The falling Kong is one 6-by-4 sprite, even though the OAM is
    // arranged by columns and the stage counter has already advanced.
    if (slot >= KONG_FALL_FIRST_SLOT && slot < KONG_FALL_FIRST_SLOT + KONG_FALL_SLOT_COUNT &&
        entry[1] == KONG_FALL_FIRST_TILE + slot - KONG_FALL_FIRST_SLOT &&
        (entry[2] & 0xe3) == 3 && cyc_cpu_ram()[STAGE_CLEAR_ADDRESS])
        return KONG_OWNER;
    return 2 + slot / 4;
}

static void capture_mario_preview(void)
{
    const uint8_t *oam = cyc_render_oam();
    const uint8_t *sprites = cyc_render_sprite_pixels();
    if (!sprites || !kong_mario_sprite(0, oam)) return;

    int left = WIDTH, top = HEIGHT, right = 0, bottom = 0;
    for (unsigned slot = 0; slot < 4; ++slot) {
        const uint8_t *sprite = oam + slot * 4;
        if (cyc_render_sprite_owner(slot) != MARIO_OWNER) continue;
        const int y = sprite[0] + 1;
        const int x = sprite[3];
        if (x < left) left = x;
        if (y < top) top = y;
        if (x + 8 > right) right = x + 8;
        if (y + 8 > bottom) bottom = y + 8;
    }
    if (right > WIDTH) right = WIDTH;
    if (bottom > HEIGHT) bottom = HEIGHT;
    const int width = right - left, height = bottom - top;
    if (width <= 0 || height <= 0 || width > 32 || height > 32) return;
    uint8_t indices[32 * 32] = {0};
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            const uint8_t pixel = sprites[(top + row) * WIDTH + left + col];
            if ((pixel >> 2) == MARIO_OWNER)
                indices[row * width + col] = pixel & 3;
        }
    }
    arcade_colors_capture_preview(indices, width, height);
}

void arcade_video_init(void)
{
    memset(&stats, 0, sizeof(stats));
    playfield = false;
    intro_pending = arcade_menu_mode() != ARCADE_MODE_NONE;
    prepared_valid = pattern_valid = motion_valid = layers_valid = false;
    video_part = 0;
    video_parts = video_scale = 1;
    cyc_render_capture_background(arcade_menu_active() && arcade_menu_rom_ready());
    rendered_generation = text_generation = UINT64_MAX;
    cyc_render_set_sprite_owners(sprite_owner, NULL);
}

static bool first_stage_visible(void)
{
    // Match the bottom girder and confirm it was rendered. The game loads
    // the nametable during its blackout, before enabling the background.
    enum { GIRDER_TILE_ADDRESS = 0x2363, GIRDER_TILE = 0x30, GIRDER_X = 24, GIRDER_Y = 221 };
    return cyc_render_nametable(GIRDER_TILE_ADDRESS) == GIRDER_TILE &&
           cyc_frame_bg_opaque()[GIRDER_Y * WIDTH + GIRDER_X];
}

void arcade_video_frame(void)
{
    ++stats.frames;
    if (kong_title_cursor() >= 0) {
        playfield = false;
    } else if ((intro_pending && first_stage_visible()) ||
               kong_mario_sprite(0, cyc_ppu_oam())) {
        playfield = true;
        intro_pending = false;
    }
    if (playfield) capture_mario_preview();
    capture_motion();
}

void arcade_video_set_outlines(bool enabled) { outlines = enabled; }
void arcade_video_set_shadows(bool enabled, unsigned level)
{
    shadows = enabled;
    shadow_level = level > 100 ? 100 : level;
}
void arcade_video_set_background_color(uint32_t rgb) { background_rgb = rgb & 0xFFFFFF; }
bool arcade_video_intro_visible(void) { return intro_pending; }
void arcade_video_set_interpolation(bool enabled)
{
    if (interpolation == enabled) return;
    interpolation = enabled;
    prepared_valid = motion_valid = false;
}

void arcade_video_phase(void *ctx, unsigned numerator, unsigned denominator)
{
    (void)ctx;
    video_part = numerator;
    video_parts = denominator;
}

unsigned arcade_video_scale(void *ctx)
{
    (void)ctx;
    return video_scale;
}
void arcade_video_stats(ArcadeVideoStats *out) { *out = stats; }

static uint32_t darken(uint32_t rgb, unsigned factor)
{
    const unsigned r = ((rgb >> 16) & 255) * factor / 100;
    const unsigned g = ((rgb >> 8) & 255) * factor / 100;
    const unsigned b = (rgb & 255) * factor / 100;
    return 0xFF000000 | (r << 16) | (g << 8) | b;
}

static bool opaque_at(const uint8_t *tiles, const uint8_t *sprites, int index)
{
    return tiles[index] || (sprites[index] & 3);
}

static bool is_outline(const uint8_t *tiles, const uint8_t *sprites, int x, int y)
{
    const int i = y * WIDTH + x;
    return (x > 0 && opaque_at(tiles, sprites, i - 1)) ||
           (x + 1 < WIDTH && opaque_at(tiles, sprites, i + 1)) ||
           (y > 0 && opaque_at(tiles, sprites, i - WIDTH)) ||
           (y + 1 < HEIGHT && opaque_at(tiles, sprites, i + WIDTH));
}

static unsigned sprite_priority(unsigned owner)
{
    // Split the three original elevator groups in OAM order for contact outlines.
    if (elevator_owner(owner))
        return 2 * (2 + ELEVATOR_FIRST_SLOT / 4) + owner - ELEVATOR_FIRST_OWNER;
    return 2 * owner;
}

static bool higher_sprite_at(const uint8_t *sprites, int index, unsigned priority)
{
    const unsigned other = sprites[index];
    return (other & 3) && sprite_priority(other >> 2) < priority;
}

static bool sprite_contact(const uint8_t *sprites, int x, int y, unsigned owner)
{
    const int i = y * WIDTH + x;
    const unsigned priority = sprite_priority(owner);
    return (x > 0 && higher_sprite_at(sprites, i - 1, priority)) ||
           (x + 1 < WIDTH && higher_sprite_at(sprites, i + 1, priority)) ||
           (y > 0 && higher_sprite_at(sprites, i - WIDTH, priority)) ||
           (y + 1 < HEIGHT && higher_sprite_at(sprites, i + WIDTH, priority));
}

static const uint32_t *intro_picture(int *width, int *height)
{
    for (int i = 0; i < PIXELS; ++i) picture[i] = 0xFF000000;
    *width = WIDTH;
    *height = HEIGHT;
    return picture;
}

static bool is_text_tile(uint16_t address, uint8_t tile)
{
    // Font and bonus/lives/level glyphs. The score headers use separate tiles
    // in the score row, including the player-I marker and TOP.
    if (tile <= 0x2F && tile != 0x24) return true;
    return (address & 0x03E0) == 0x60 &&
           (tile == 0xFF || (tile >= 0xD0 && tile <= 0xD2));
}

static bool capture_text_tiles(const uint8_t *tiles, const uint8_t *sprites)
{
    const uint64_t generation = cyc_render_generation();
    if (text_generation == generation && text_outlines == outlines) return text_overlap;

    const CycLine *lines = cyc_frame_lines();
    bool overlap = false;
    memset(text_tiles, 0, sizeof(text_tiles));
    memset(hud_pixels, 0, sizeof(hud_pixels));
    for (int y = 0; y < HEIGHT; ++y) {
        const unsigned row = lines[y].v & 0x03E0;
        const unsigned mask = lines[y].mask;
        if (!(mask & 8) || row >= 960) continue;
        const unsigned page = 0x2000 | (lines[y].v & 0x0800) | row;
        const unsigned scroll = (unsigned)cyc_render_line_scroll_x(y);
        for (unsigned x = (mask & 2) ? 0 : 8; x < WIDTH;) {
            const unsigned source_x = (x + scroll) & 511;
            const uint16_t address = (uint16_t)(page | ((source_x & 256) << 2) | ((source_x >> 3) & 31));
            unsigned length = 8 - (source_x & 7);
            if (length > WIDTH - x) length = WIDTH - x;
            if (is_text_tile(address, cyc_render_nametable(address))) {
                const unsigned begin = y * WIDTH + x;
                memset(text_tiles + begin, 1, length);
                for (unsigned i = begin; i < begin + length; ++i) {
                    if (!tiles[i]) continue;
                    hud_pixels[i] = ARCADE_HUD_CONTENT;
                    overlap |= (sprites[i] & 3) != 0;
                    if (!outlines) continue;
                    // Follow the glyph's visible pixels, including edges inside its tile.
                    if (i % WIDTH > 0 && !tiles[i - 1]) hud_pixels[i - 1] = ARCADE_HUD_OUTLINE;
                    if (i % WIDTH < WIDTH - 1 && !tiles[i + 1]) hud_pixels[i + 1] = ARCADE_HUD_OUTLINE;
                    if (y > 0 && !tiles[i - WIDTH]) hud_pixels[i - WIDTH] = ARCADE_HUD_OUTLINE;
                    if (y + 1 < HEIGHT && !tiles[i + WIDTH]) hud_pixels[i + WIDTH] = ARCADE_HUD_OUTLINE;
                }
            }
            x += length;
        }
    }
    text_generation = generation;
    text_outlines = outlines;
    text_overlap = overlap;
    return overlap;
}

static bool shadow_caster(const uint8_t *tiles, const uint8_t *sprites, int index)
{
    return (sprites[index] & 3) || (tiles[index] && !text_tiles[index]);
}

static const uint32_t *present_motion(unsigned colors, const uint32_t palette[3], unsigned shade,
                                      const uint8_t *sprites, int *width, int *height)
{
    if (!motion_valid || video_parts < 2 || video_parts > 3) return NULL;
    if (!video_part && !outlines && !shade && !colors) return NULL;
    motion_source.color_enabled = colors;
    if (colors) memcpy(motion_source.player_colors[0], palette, 3 * sizeof(*palette));
    const uint8_t *tiles = motion_source.bg_opaque;
    capture_text_tiles(tiles, sprites);
    if ((outlines || shade) && !layers_valid) {
        const uint32_t background = 0xFF000000 | background_rgb;
        const uint32_t shadow = darken(background, 100 - shade * 78 / 100);
        for (int y = 0; y < HEIGHT; ++y) {
            for (int x = 0; x < WIDTH; ++x) {
                const int i = y * WIDTH + x;
                const bool edge = (x > 0 && tiles[i-1]) || (x+1 < WIDTH && tiles[i+1]) ||
                    (y > 0 && tiles[i-WIDTH]) || (y+1 < HEIGHT && tiles[i+WIDTH]);
                const int caster = i - SHADOW_Y * WIDTH - SHADOW_X;
                if (outlines && edge) interpolation_bg[i] = 0xFF000000;
                else if (shade && x >= SHADOW_X && y >= SHADOW_Y && tiles[caster] && !text_tiles[caster])
                    interpolation_bg[i] = shadow;
                else interpolation_bg[i] = background;
            }
        }
        layers_valid = true;
    }
    motion_source.backdrop = outlines ? interpolation_bg : NULL;
    motion_source.shadow_backdrop = shade ? interpolation_bg : NULL;
    motion_source.backdrop_hud = hud_pixels;
    motion_source.backdrop_terrain = motion_source.bg_opaque;
    motion_source.shadow_core = darken(0xFF000000 | background_rgb, 100 - shade * 78 / 100);
    const uint32_t *out = arcade_smooth_render_pair(&motion_source, &motion_target,
        video_part, video_parts, width, height);
    if (out) {
        video_scale = (unsigned)*width / WIDTH;
        if (video_part) ++stats.rendered;
    } else ++stats.native_fallback;
    return out;
}

const uint32_t *arcade_video_present(void *ctx, int *width, int *height)
{
    (void)ctx;
    video_scale = 1;
    if (intro_pending) return intro_picture(width, height);
    if (!playfield) return NULL;
    const uint8_t *sprites = cyc_render_sprite_pixels();
    if (!sprites) return NULL;
    uint32_t palette[3];
    const unsigned use_palette = arcade_colors_current(palette);
    const unsigned shade = shadows ? shadow_level : 0;
    const uint32_t *motion = present_motion(use_palette, palette, shade, sprites, width, height);
    if (motion) return motion;

    *width = WIDTH;
    *height = HEIGHT;
    const uint64_t generation = cyc_render_generation();
    if (rendered_generation == generation && rendered_enabled == use_palette &&
        rendered_shadow == shade && rendered_outlines == outlines &&
        rendered_background == background_rgb &&
        !memcmp(rendered_colors, palette, sizeof(palette))) return rendered_picture ? picture : NULL;

    const uint8_t *tiles = cyc_frame_bg_opaque();
    const bool overlap = capture_text_tiles(tiles, sprites);
    rendered_generation = generation;
    rendered_enabled = use_palette;
    rendered_shadow = shade;
    rendered_outlines = outlines;
    rendered_background = background_rgb;
    memcpy(rendered_colors, palette, sizeof(palette));
    rendered_picture = outlines || shade || use_palette || overlap;
    if (!rendered_picture) return NULL;
    const uint32_t *native = cyc_frame_argb();
    const uint32_t background = 0xFF000000 | background_rgb;
    const uint32_t shadow = darken(background, 100 - shade * 78 / 100);
    for (int y = 0; y < HEIGHT; ++y) {
        const uint8_t mask = cyc_render_line_mask(y);
        for (int x = 0; x < WIDTH; ++x) {
            const int i = y * WIDTH + x;
            const unsigned pixel = sprites[i];
            const unsigned owner = pixel >> 2;
            if (hud_pixels[i] == ARCADE_HUD_CONTENT)
                picture[i] = (pixel & 3) ? cyc_render_background_pixel((unsigned)i, native[i]) : native[i];
            else if ((mask & 8) && hud_pixels[i] == ARCADE_HUD_OUTLINE)
                picture[i] = 0xFF000000;
            else if (use_palette && owner == MARIO_OWNER && (pixel & 3))
                picture[i] = palette[(pixel & 3) - 1];
            else if (outlines && !text_tiles[i] && (mask & 0x10) &&
                     (tiles[i] || (pixel & 3)) &&
                     sprite_contact(sprites, x, y, (pixel & 3) ? owner : 64))
                picture[i] = 0xFF000000;
            else if (!(mask & 8) || opaque_at(tiles, sprites, i) || (!outlines && !shade))
                picture[i] = native[i];
            else if (outlines && is_outline(tiles, sprites, x, y))
                picture[i] = 0xFF000000;
            else if (shade && !text_tiles[i] && x >= SHADOW_X && y >= SHADOW_Y &&
                     shadow_caster(tiles, sprites, i - SHADOW_Y * WIDTH - SHADOW_X))
                picture[i] = shadow;
            else
                picture[i] = background;
        }
    }
    return picture;
}

static void power_on(void *ctx)
{
    (void)ctx;
    arcade_video_init();
    kong_records_begin();
    arcade_music_reset();
    arcade_music_load_default();
    music_course = 0;
    music_ready = false;
}

static void update_level_music(bool frame_begin)
{
    const uint8_t *ram = cyc_cpu_ram();
    const unsigned stage = ram[STAGE_ADDRESS];
    const unsigned course = stage ? ((unsigned)ram[0x54] << 8) | stage : 0;
    if (course != music_course) {
        music_course = course;
        music_ready = false;
        arcade_music_reset();
    }
    // The native driver can override the normal background with its own
    // cues, including the hammer and the low-timer warning.
    const bool native_cue = (ram[BACKGROUND_REQUEST_ADDRESS] & ~BACKGROUND_REQUEST_BITS) != 0;
    const bool ready = stage && playfield && ram[ACTIVE_PLAY_ADDRESS] &&
                       !ram[0xf3] && !ram[0x58] && !(ram[0x5e] & 0x80) &&
                       !ram[STAGE_CLEAR_ADDRESS] && !native_cue &&
                       kong_title_cursor() < 0;
    if (frame_begin)
        music_ready = ready && music_enabled && music_volume > 0 &&
                      arcade_menu_active() && arcade_menu_rom_ready() && arcade_music_frame_count() != 0;
    else if (!ready)
        music_ready = false;
}

uint8_t kong_audio_background_request(uint8_t request)
{
    if (music_ready && arcade_menu_mode() != ARCADE_MODE_NONE && cyc_cpu_ram()[ACTIVE_PLAY_ADDRESS])
        return (uint8_t)(request & ~BACKGROUND_REQUEST_BITS);
    return request;
}

static void begin_frame(void *ctx)
{
    (void)ctx;
    update_level_music(true);
}

static void finish_frame(void *ctx)
{
    (void)ctx;
    arcade_video_frame();
    kong_records_frame();
    update_level_music(false);
}

static void music_options(void *ctx, int enabled, int volume)
{
    (void)ctx;
    music_enabled = enabled;
    music_volume = volume;
}

static void music_mix(void *ctx, int16_t *samples, size_t count)
{
    (void)ctx;
    if (music_ready) arcade_music_mix(samples, count, music_enabled, music_volume);
}

static const RecompRuntimeUiItem colors[] = {
    {.key="arcade.color.enabled", .section="Colores", .label="Personalizar Mario",
      .type=RECOMP_RUNTIME_UI_BOOL, .minimum=0, .maximum=1, .step=1},
    {.key="arcade.color.mario", .section="Colores", .label="Mario", .type=RECOMP_RUNTIME_UI_PALETTE},
    {.key="arcade.color.slot", .section="Colores", .label="Preset (1-8)",
      .type=RECOMP_RUNTIME_UI_INT, .minimum=1, .maximum=8, .step=1},
    {.key="arcade.color.store", .section="Colores", .label="Guardar preset", .type=RECOMP_RUNTIME_UI_ACTION},
    {.key="arcade.color.load", .section="Colores", .label="Cargar preset", .type=RECOMP_RUNTIME_UI_ACTION},
    {.key="arcade.color.reset", .section="Colores", .label="Restaurar colores", .type=RECOMP_RUNTIME_UI_ACTION},
};
static const RecompRuntimeUiCallbacks color_callbacks = {
    .run_action = arcade_colors_action,
    .get_value = arcade_colors_get,
    .set_value = arcade_colors_set,
    .get_text = arcade_colors_get_text,
    .set_text = arcade_colors_set_text,
    .get_color_preview = arcade_colors_preview,
    .get_palette = arcade_colors_get_palette,
    .set_palette = arcade_colors_set_palette,
};
static const CycHostExtras extras = {
    .present = arcade_video_present,
    .present_phase = arcade_video_phase,
    .present_scale = arcade_video_scale,
    .power_on = power_on,
    .frame_begin = begin_frame,
    .frame_end = finish_frame,
    .menu_items = colors,
    .menu_item_count = sizeof(colors) / sizeof(colors[0]),
    .menu_callbacks = &color_callbacks,
    .load_setting = arcade_colors_load,
    .save_settings = arcade_colors_save,
    .audio_rate = 48000,
    .audio_mix = music_mix,
    .audio_mix_options = music_options,
};
const CycHostExtras *cyc_host_extras(void) { return &extras; }
