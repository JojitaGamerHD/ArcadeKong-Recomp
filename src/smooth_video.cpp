#include "smooth_video.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

namespace {
constexpr int W = ARCADE_SMOOTH_WIDTH;
constexpr int H = ARCADE_SMOOTH_HEIGHT;
constexpr unsigned G = ARCADE_SMOOTH_GROUPS;
constexpr int MaxSamples = W * H * 9;
std::array<uint32_t, MaxSamples> canvas;
std::array<uint8_t, MaxSamples> occupied;
constexpr uint8_t hidden_sprite = 255;

unsigned group_of(const ArcadeSmoothFrame &f, unsigned slot) {
    const unsigned group = f.group[slot];
    return group <= G ? group : 0;
}

bool visible_slot(const ArcadeSmoothFrame &f, unsigned slot) {
    return unsigned(f.oam[slot * 4]) + 1u < unsigned(H);
}

int wrap_delta(int delta) {
    delta %= W;
    if (delta > W / 2) delta -= W;
    if (delta < -W / 2) delta += W;
    return delta;
}

template<int Scale>
int wrap_origin(int x) {
    constexpr int width = W * Scale;
    x %= width;
    return x < 0 ? x + width : x;
}

#ifdef ARCADE_STAGE_EFFECTS
using SpriteOrder = std::array<unsigned, 64>;
std::array<uint8_t, MaxSamples> sprite_outline;
/* An OAM entry covers at most 8 by 16 pixels, with nine samples per pixel. */
std::array<unsigned, 64 * 8 * 16 * 9> shadow_casters;

SpriteOrder sprite_order(const uint8_t groups[64]) {
    SpriteOrder order;
    order.fill(64);
    /* Each actor has a contiguous OAM range. Its first slot sets its
     * priority. Untracked details can receive an outline from an actor. */
    for (int slot = 63; slot >= 0; --slot) {
        const unsigned group = groups[slot];
        if (group && group < order.size()) order[group] = unsigned(slot);
    }
    return order;
}

bool outline_in_front(unsigned source, unsigned target, const SpriteOrder &order) {
    return source != target && order[source] < order[target];
}

struct SpriteBounds {
    int anchor = 0;
    int left = 0, right = -1, top = H, bottom = -1;
};

uint8_t hud_coverage(const ArcadeSmoothFrame &frame, int at) {
    return frame.backdrop_hud && (frame.mask[at / W] & 8)
        ? frame.backdrop_hud[at] : 0;
}

/* Four-connected exterior fill. Each silhouette is visited on its native
 * pixel grid so diagonal edges stay intact and open gaps stay transparent. */
void protect_sprite_interior(const uint8_t *sprites, uint8_t *holes,
                             const SpriteBounds &bounds, unsigned group) {
    constexpr int max_size = 32;
    const int width = bounds.right - bounds.left + 1;
    const int height = bounds.bottom - bounds.top + 1;
    if (width < 3 || height < 3 || width > max_size || height > max_size) return;

    const int pitch = width + 2;
    const int rows = height + 2;
    const int first_x = bounds.anchor + bounds.left;
    std::array<uint8_t, (max_size + 2) * (max_size + 2)> cells{};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int native = (bounds.top + y) * W + ((first_x + x + W) % W);
            if ((unsigned(sprites[native]) >> 2) == group) cells[(y + 1) * pitch + x + 1] = 1;
        }
    }

    std::array<int, (max_size + 2) * (max_size + 2)> pending;
    unsigned end = 0;
    const auto visit = [&](int pos) {
        if (cells[pos]) return;
        cells[pos] = 2;
        pending[end++] = pos;
    };
    visit(0);
    for (unsigned i = 0; i < end; ++i) {
        const int pos = pending[i];
        if (pos >= pitch) visit(pos - pitch);
        if (pos < (rows - 1) * pitch) visit(pos + pitch);
        if (pos % pitch) visit(pos - 1);
        if (pos % pitch != pitch - 1) visit(pos + 1);
    }

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (!cells[(y + 1) * pitch + x + 1]) {
                const int native = (bounds.top + y) * W + ((first_x + x + W) % W);
                holes[native] = uint8_t(group);
            }
        }
    }
}

template<int S>
void draw_backdrop_holes(const ArcadeSmoothFrame &frame, const int dx[G + 1],
                         const int dy[G + 1], int subframe) {
    constexpr int SW = W * S;
    constexpr int SH = H * S;
    if ((!frame.backdrop && !frame.shadow_backdrop) || !frame.backdrop_sprite_holes) return;
    for (int at = 0; at < W * H; ++at) {
        const unsigned group = frame.backdrop_sprite_holes[at];
        if (!group) continue;
        const int left = wrap_origin<S>((at % W) * S + dx[group] * subframe);
        const int top = (at / W) * S + dy[group] * subframe;
        for (int sy = 0; sy < S; ++sy) {
            const int y = top + sy;
            if (y < 0 || y >= SH || !(frame.mask[y / S] & 8)) continue;
            for (int sx = 0; sx < S; ++sx) {
                const int x = left + sx;
                if (x >= SW || (x < 8 * S && !(frame.mask[y / S] & 4))) continue;
                const int bg = (y / S) * W + x / S;
                if (!hud_coverage(frame, bg)) canvas[y * SW + x] = frame.background[bg];
            }
        }
    }
}

template<int S>
void paint_sprite_shadow(const ArcadeSmoothFrame &frame, int x, int y, uint32_t shade) {
    const int pixel = y * W * S + x;
    if (occupied[pixel] || canvas[pixel] <= shade) return;
    const int native_y = y / S;
    const int bg = native_y * W + x / S;
    if (!(frame.mask[native_y] & 8) || frame.bg_opaque[bg] ||
        (frame.backdrop_tiles && frame.backdrop_tiles[bg]) ||
        (frame.backdrop_hud && frame.backdrop_hud[bg])) return;
    canvas[pixel] = shade;
}

template<int S>
void draw_sprite_shadows(const ArcadeSmoothFrame &frame, unsigned count) {
    constexpr int SW = W * S, SH = H * S;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned at = shadow_casters[i];
        const int x = int(at % SW) + ARCADE_SPRITE_SHADOW_X * S;
        const int y = int(at / SW) + ARCADE_SPRITE_SHADOW_Y * S;
        if (x >= SW || y >= SH) continue;
        paint_sprite_shadow<S>(frame, x, y, frame.shadow_core);
    }
}

template<int S>
void paint_outline_sample(const ArcadeSmoothFrame &frame, int x, int y, unsigned group,
                          const SpriteOrder &order) {
    const int bg = (y / S) * W + x / S;
    if (hud_coverage(frame, bg)) return;
    const int pixel = y * W * S + x;
    uint8_t &outline = sprite_outline[pixel];
    if (outline && !outline_in_front(group, outline - 1, order)) return;
    const uint8_t sprite = occupied[pixel];
    const bool visible = sprite && sprite != hidden_sprite;
    if (visible && !outline_in_front(group, sprite - 1, order)) return;

    outline = uint8_t(group + 1);
    if (visible || !frame.bg_opaque[bg] || (frame.backdrop_terrain && frame.backdrop_terrain[bg]))
        canvas[pixel] = 0xff000000u;
}

template<int S>
void draw_sprite_outline(const ArcadeSmoothFrame &frame, int x, int y,
                         unsigned group, const SpriteOrder &order) {
    const uint8_t mask = frame.mask[y / S];
    if ((mask & 0x18) == 0x18) {
        const int left = std::max((mask & 4) ? 0 : 8 * S, x - S);
        const int right = std::min(x + S, W * S - 1);
        for (int xx = left; xx <= right; ++xx)
            paint_outline_sample<S>(frame, xx, y, group, order);
    }
    const int bottom = std::min(y + S, H * S - 1);
    for (int yy = std::max(0, y - S); yy <= bottom; ++yy) {
        if (yy == y) continue;
        const uint8_t line = frame.mask[yy / S];
        if ((line & 0x18) == 0x18 && (x >= 8 * S || (line & 4)))
            paint_outline_sample<S>(frame, x, yy, group, order);
    }
}
#endif

/* The first eight OAM entries on the original hardware line remain the
 * visible eight. Interpolation does not alter evaluation, sprite-zero hits,
 * sprite overflow or any CPU/PPU timing. */
void row_visibility(const ArcadeSmoothFrame &f, uint16_t rows[64]) {
    std::memset(rows, 0, sizeof(uint16_t) * 64);
    uint8_t selected[H] = {};
    for (unsigned slot = 0; slot < 64; ++slot) {
        const int top = int(f.oam[slot * 4]) + 1;
        const int limit = std::min(top + 16, H);
        for (int y = top; y < limit; ++y) {
            const int row = y - top;
            if (selected[y] == 8 || (row >= 8 && !f.sprite16[y])) continue;
            rows[slot] |= uint16_t(1u << row);
            ++selected[y];
        }
    }
}

template<int S>
void enlarge(const uint32_t *native, const ArcadeSmoothFrame &frame) {
    constexpr int SW = W * S;
    for (int y = 0; y < H; ++y) {
        uint32_t *first = canvas.data() + (y * S) * SW;
#ifdef ARCADE_STAGE_EFFECTS
        const uint32_t *backdrop = nullptr;
        if (frame.mask[y] & 8) backdrop = frame.shadow_backdrop ? frame.shadow_backdrop : frame.backdrop;
#else
        (void)frame;
#endif
        for (int x = 0; x < W; ++x) {
            const int at = y * W + x;
            uint32_t color = native[at];
#ifdef ARCADE_STAGE_EFFECTS
            if (backdrop) {
                const uint8_t hud = hud_coverage(frame, at);
                if (frame.backdrop && hud && !(hud & ARCADE_HUD_CONTENT)) color = 0xff000000u;
                else if (!hud && !frame.bg_opaque[at] &&
                         (!frame.backdrop_tiles || !frame.backdrop_tiles[at])) color = backdrop[at];
            }
#endif
            for (int sub = 0; sub < S; ++sub) first[x * S + sub] = color;
        }
        for (int sub = 1; sub < S; ++sub)
            std::memcpy(first + sub * SW, first, SW * sizeof(uint32_t));
    }
}

bool displacement(const ArcadeSmoothFrame &from, const ArcadeSmoothFrame &to,
    int dx[G + 1], int dy[G + 1]) {
    bool seen_from[G + 1] = {};
    bool seen_to[G + 1] = {};
    for (unsigned slot = 0; slot < 64; ++slot) {
        if (visible_slot(from, slot)) seen_from[group_of(from, slot)] = true;
        if (visible_slot(to, slot)) seen_to[group_of(to, slot)] = true;
    }
    for (unsigned group = 1; group <= G; ++group) {
        if (seen_from[group] != seen_to[group]) return false;
        if (!seen_from[group]) continue;
        if (!from.group_active[group] || !to.group_active[group]) return false;
        dx[group] = wrap_delta(int(to.group_x[group]) - int(from.group_x[group]));
        dy[group] = int(to.group_y[group]) - int(from.group_y[group]);
        if (std::abs(dx[group]) > 12 || std::abs(dy[group]) > 12) return false;
    }
    return true;
}

template<int S>
void draw_sprites(const ArcadeSmoothFrame &f, const int dx[G + 1],
    const int dy[G + 1], unsigned numerator) {
    constexpr int SW = W * S;
    constexpr int SH = H * S;
    constexpr int samples = SW * SH;
    uint16_t rows[64];
    row_visibility(f, rows);
    std::fill_n(occupied.data(), samples, uint8_t(0));
#ifdef ARCADE_STAGE_EFFECTS
    SpriteOrder order{};
    unsigned shadow_count = 0;
    if (f.backdrop) {
        order = sprite_order(f.group);
        std::fill_n(sprite_outline.data(), samples, uint8_t(0));
    }
#endif
    for (unsigned slot = 0; slot < 64; ++slot) {
        const uint8_t *sprite = f.oam + slot * 4;
        const int top = int(sprite[0]) + 1;
        if (top >= H) continue;
        const unsigned group = group_of(f, slot);
        const int shift_x = dx[group] * int(numerator);
        const int shift_y = dy[group] * int(numerator);
        const int left = wrap_origin<S>(int(sprite[3]) * S + shift_x);
        const int shifted_top = top * S + shift_y;
        const uint8_t attr = sprite[2];
        for (int row = 0; row < 16; ++row) {
            const int source_y = top + row;
            if (source_y >= H || !(rows[slot] & uint16_t(1u << row))) continue;
            const uint8_t mask = f.mask[source_y];
            if (!(mask & 0x10)) continue;
            const bool tall = f.sprite16[source_y] != 0;
            if (!tall && row >= 8) continue;
            int pattern_row = (attr & 0x80) ? ((tall ? 16 : 8) - 1 - row) : row;
            unsigned pattern;
            if (tall) {
                pattern = unsigned(sprite[1] & 1u) * 0x1000u +
                    unsigned(sprite[1] & 0xfeu) * 16u + unsigned(pattern_row / 8) * 16u;
                pattern_row %= 8;
            } else {
                pattern = unsigned(f.sprite_table[source_y] & 0x1000u) + unsigned(sprite[1]) * 16u;
            }
            const uint8_t lo = f.chr[(pattern + unsigned(pattern_row)) & 0x1fffu];
            const uint8_t hi = f.chr[(pattern + unsigned(pattern_row) + 8u) & 0x1fffu];
            for (int column = 0; column < 8; ++column) {
                const int bit = (attr & 0x40) ? column : 7 - column;
                const unsigned color = ((lo >> bit) & 1u) | (((hi >> bit) & 1u) << 1u);
                if (!color) continue;
                const bool custom = group >= 1 && group <= 2 &&
                    (f.color_enabled & (1u << (group - 1)));
                const uint32_t argb = custom ? f.player_colors[group - 1][color - 1] :
                    f.palette[16u + unsigned(attr & 3u) * 4u + color];
                const int sprite_x = left + column * S;
                const int sprite_y = shifted_top + row * S;
                for (int sy = 0; sy < S; ++sy) {
                    const int y = sprite_y + sy;
                    if (y < 0 || y >= SH) continue;
                    for (int sx = 0; sx < S; ++sx) {
                        const int x = sprite_x + sx;
                        if (x < 0 || x >= SW || (x < 8 * S && !(mask & 0x04))) continue;
                        const int pixel = y * SW + x;
                        uint8_t &sample = occupied[pixel];
                        if (sample) continue;
                        /* A front OAM sprite wins sprite arbitration even
                         * when an opaque background subsequently hides it. */
                        const unsigned background_pixel = unsigned((y / S) * W + x / S);
#ifdef ARCADE_STAGE_EFFECTS
                        if (hud_coverage(f, int(background_pixel))) {
                            sample = hidden_sprite;
                            continue;
                        }
#endif
                        if ((attr & 0x20) && f.bg_opaque[background_pixel]) {
                            sample = hidden_sprite;
                            continue;
                        }
                        sample = uint8_t(group + 1);
                        uint32_t painted = argb;
#ifdef ARCADE_STAGE_EFFECTS
                        if (f.shadow_backdrop && f.shadow_core && group)
                            shadow_casters[shadow_count++] = unsigned(pixel);
                        if (f.backdrop && sprite_outline[pixel] &&
                            outline_in_front(sprite_outline[pixel] - 1, group, order))
                            painted = 0xff000000u;
#endif
                        canvas[pixel] = painted;
#ifdef ARCADE_STAGE_EFFECTS
                        if (f.backdrop) draw_sprite_outline<S>(f, x, y, group, order);
#endif
                    }
                }
            }
        }
    }
#ifdef ARCADE_STAGE_EFFECTS
    draw_sprite_shadows<S>(f, shadow_count);
#endif
}

template<int S>
const uint32_t *render_pair(const ArcadeSmoothFrame &from, const int dx[G + 1],
                            const int dy[G + 1], unsigned numerator, int *width, int *height) {
    *width = W * S;
    *height = H * S;
    if (!numerator && from.native_valid && !from.color_enabled
#ifdef ARCADE_STAGE_EFFECTS
        && !from.backdrop && !from.shadow_backdrop && !from.backdrop_hud
#endif
    ) return from.native;

    enlarge<S>(from.background, from);
#ifdef ARCADE_STAGE_EFFECTS
    draw_backdrop_holes<S>(from, dx, dy, int(numerator));
#endif
    draw_sprites<S>(from, dx, dy, numerator);
    return canvas.data();
}
} // namespace

#ifdef ARCADE_STAGE_EFFECTS
extern "C" void arcade_sprite_backdrop_masks(const uint8_t *sprites, const uint8_t groups[64],
                                             const uint8_t *hud, uint8_t *holes, uint8_t *outline) {
    std::memset(holes, 0, W * H);
    std::memset(outline, 0, W * H);
    if (!sprites) return;
    const SpriteOrder order = sprite_order(groups);
    std::array<SpriteBounds, G + 1> bounds{};
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const uint8_t visible = sprites[y * W + x];
            if (!visible) continue;
            const unsigned group = visible >> 2;
            if (!hud || !hud[y * W + x]) {
                const int left = std::max(0, x - 1);
                const int right = std::min(W - 1, x + 1);
                for (int row = std::max(0, y - 1); row <= std::min(H - 1, y + 1); ++row) {
                    for (int col = left; col <= right; ++col) {
                        const int at = row * W + col;
                        const uint8_t neighbor = sprites[at];
                        if (!neighbor || outline_in_front(group, neighbor >> 2, order)) outline[at] = 1;
                    }
                }
            }
            if (!group || group > G) continue;
            auto &b = bounds[group];
            if (b.right < b.left) {
                b = {x, 0, 0, y, y};
                continue;
            }
            const int offset = wrap_delta(x - b.anchor);
            if (offset < b.left) b.left = offset;
            if (offset > b.right) b.right = offset;
            b.bottom = y;
        }
    }
    for (unsigned group = 1; group <= G; ++group)
        protect_sprite_interior(sprites, holes, bounds[group], group);
}
#endif

extern "C" const uint32_t *arcade_smooth_render_pair(const ArcadeSmoothFrame *from,
    const ArcadeSmoothFrame *to, unsigned numerator, unsigned denominator,
    int *width, int *height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!from || !to || !width || !height || !from->eligible || !to->eligible ||
        from->scene != to->scene || !denominator || numerator > denominator ||
        denominator > 3) return nullptr;
    int dx[G + 1] = {};
    int dy[G + 1] = {};
    if (!displacement(*from, *to, dx, dy)) return nullptr;
    if (!numerator || denominator == 1)
        return render_pair<1>(*from, dx, dy, numerator, width, height);
    if (denominator == 2)
        return render_pair<2>(*from, dx, dy, numerator, width, height);
    return render_pair<3>(*from, dx, dy, numerator, width, height);
}
