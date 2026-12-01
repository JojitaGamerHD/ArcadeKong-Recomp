#include "player_colors.h"
#include <stdbool.h>
#include <string.h>

enum { SLOTS = 8, TONES = 3 };

static const uint32_t original[TONES] = {0x2403D0, 0xFFCCAB, 0xC63500};
static uint32_t active[TONES] = {0x2403D0, 0xFFCCAB, 0xC63500};
static uint32_t presets[SLOTS][TONES];
static unsigned enabled, recorded;
static int selection;
static RecompRuntimeUiColorPreview preview;

static int hex_color(const char *text, uint32_t *out)
{
    if (*text == '#') ++text;
    if (strlen(text) != 6) return 0;
    uint32_t value = 0;
    for (unsigned i = 0; i < 6; ++i) {
        const char ch = text[i];
        int digit = -1;
        if (ch >= '0' && ch <= '9') digit = ch - '0';
        else if (ch >= 'a' && ch <= 'f') digit = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10;
        if (digit < 0) return 0;
        value = (value << 4) | (unsigned)digit;
    }
    *out = value;
    return 1;
}

static int tone_index(const char *key)
{
    static const char *const keys[TONES] = {"arcade.color.m1", "arcade.color.m2", "arcade.color.m3"};
    for (int i = 0; i < TONES; ++i)
        if (!strcmp(key, keys[i])) return i;
    return -1;
}

int arcade_colors_get_palette(void *ctx, const RecompRuntimeUiItem *item, uint32_t rgb[TONES])
{
    (void)ctx;
    if (strcmp(item->key, "arcade.color.mario")) return 0;
    memcpy(rgb, active, sizeof(active));
    return 1;
}

int arcade_colors_set_palette(void *ctx, const RecompRuntimeUiItem *item, const uint32_t rgb[TONES])
{
    (void)ctx;
    if (strcmp(item->key, "arcade.color.mario")) return 0;
    for (int i = 0; i < TONES; ++i)
        if (rgb[i] > 0xFFFFFF) return 0;
    memcpy(active, rgb, sizeof(active));
    return 1;
}

unsigned arcade_colors_current(uint32_t out[TONES])
{
    for (int i = 0; i < TONES; ++i) out[i] = 0xFF000000 | active[i];
    return enabled;
}

int arcade_colors_get(void *ctx, const RecompRuntimeUiItem *item, int *value)
{
    (void)ctx;
    const int index = tone_index(item->key);
    if (index >= 0) *value = (int)active[index];
    else if (!strcmp(item->key, "arcade.color.enabled")) *value = (int)enabled;
    else if (!strcmp(item->key, "arcade.color.slot")) *value = selection + 1;
    else return 0;
    return 1;
}

int arcade_colors_set(void *ctx, const RecompRuntimeUiItem *item, int value)
{
    (void)ctx;
    const int index = tone_index(item->key);
    if (index >= 0 && value >= 0 && value <= 0xFFFFFF) active[index] = (uint32_t)value;
    else if (!strcmp(item->key, "arcade.color.enabled") && (value == 0 || value == 1)) enabled = value;
    else if (!strcmp(item->key, "arcade.color.slot") && value >= 1 && value <= SLOTS) selection = value - 1;
    else return 0;
    return 1;
}

void arcade_colors_capture_preview(const uint8_t *indices, int width, int height)
{
    if (width < 1 || width > RECOMP_RUNTIME_UI_PREVIEW_MAX ||
        height < 1 || height > RECOMP_RUNTIME_UI_PREVIEW_MAX) return;
    bool visible = false;
    for (int i = 0; i < width * height; ++i) visible |= indices[i] != 0;
    if (!visible) return;
    preview.width = width;
    preview.height = height;
    memcpy(preview.pixels, indices, (size_t)width * height);
}

int arcade_colors_preview(void *ctx, const RecompRuntimeUiItem *item, RecompRuntimeUiColorPreview *out)
{
    (void)ctx;
    const int index = tone_index(item->key);
    if ((index < 0 && strcmp(item->key, "arcade.color.mario")) || !preview.width) return 0;
    *out = preview;
    arcade_colors_current(out->palette);
    out->selected_index = index >= 0 ? index : 0;
    return 1;
}

int arcade_colors_get_text(void *ctx, const RecompRuntimeUiItem *item, char *out, size_t size)
{
    (void)ctx;
    const int index = tone_index(item->key);
    if (index < 0) return 0;
    return snprintf(out, size, "#%06X", (unsigned)active[index]) == 7 && size >= 8;
}

int arcade_colors_set_text(void *ctx, const RecompRuntimeUiItem *item, const char *value)
{
    (void)ctx;
    const int index = tone_index(item->key);
    return index >= 0 && hex_color(value, &active[index]);
}

int arcade_colors_action(void *ctx, const RecompRuntimeUiItem *item)
{
    (void)ctx;
    if (!strcmp(item->key, "arcade.color.store")) {
        memcpy(presets[selection], active, sizeof(active));
        recorded |= 1u << selection;
    } else if (!strcmp(item->key, "arcade.color.load")) {
        if (!(recorded & (1u << selection))) return 0;
        memcpy(active, presets[selection], sizeof(active));
        enabled = 1;
    } else if (!strcmp(item->key, "arcade.color.reset")) {
        memcpy(active, original, sizeof(active));
        enabled = 0;
    } else return 0;
    return 1;
}

static int read_palette(const char *value, uint32_t rgb[TONES])
{
    if (strlen(value) != 20 || value[6] != ',' || value[13] != ',') return 0;
    uint32_t parsed[TONES];
    for (int i = 0; i < TONES; ++i) {
        char tone[7];
        memcpy(tone, value + i * 7, 6);
        tone[6] = '\0';
        if (tone[0] == '#' || !hex_color(tone, &parsed[i])) return 0;
    }
    memcpy(rgb, parsed, sizeof(parsed));
    return 1;
}

void arcade_colors_load(void *ctx, const char *key, const char *value)
{
    (void)ctx;
    if (!strcmp(key, "ColorsEnabled")) {
        if (!strcmp(value, "0") || !strcmp(value, "1")) enabled = (unsigned)(value[0] - '0');
    } else if (!strcmp(key, "ColorsSlot")) {
        if (strlen(value) == 1 && value[0] >= '1' && value[0] <= '8') selection = value[0] - '1';
    } else if (!strcmp(key, "ColorsActive")) {
        read_palette(value, active);
    } else if (strlen(key) == 13 && !strncmp(key, "ColorsPreset", 12)) {
        const int slot = key[12] - '1';
        if (slot >= 0 && slot < SLOTS && read_palette(value, presets[slot]))
            recorded |= 1u << slot;
    }
}

static void write_palette(FILE *file, const uint32_t rgb[TONES])
{
    fprintf(file, "%06X,%06X,%06X\n", (unsigned)rgb[0], (unsigned)rgb[1], (unsigned)rgb[2]);
}

void arcade_colors_save(void *ctx, FILE *file)
{
    (void)ctx;
    fprintf(file, "ColorsEnabled = %u\nColorsSlot = %d\nColorsActive = ", enabled, selection + 1);
    write_palette(file, active);
    for (int i = 0; i < SLOTS; ++i) {
        if (!(recorded & (1u << i))) continue;
        fprintf(file, "ColorsPreset%d = ", i + 1);
        write_palette(file, presets[i]);
    }
}
