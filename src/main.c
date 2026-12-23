#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdio.h>
#include <string.h>
#include "common/sha256.h"
#include "cyc_core.h"
#include "cyc_recomp.h"
#include "cyc_settings.h"
#include "kong_records.h"
#include "native_menu.h"
#include "native_mode.h"
#include "native_title_audio.h"
#include "portable_data.h"

enum { PATH_CAPACITY = 1024, ROM_BYTES = 16 + 16384 + 8192 };
static SDL_Window *game_window;
static bool integrated_menu;
static int selected_mode = ARCADE_MODE_NONE;
static char rom_path[PATH_CAPACITY];
static char cache_path[PATH_CAPACITY];

int arcade_kong_host_main(int argc, char **argv);

bool arcade_menu_active(void) { return integrated_menu; }
SDL_Window **arcade_menu_window(void) { return &game_window; }
bool arcade_menu_rom_ready(void) { return rom_path[0] != '\0'; }
int arcade_menu_mode(void) { return selected_mode; }
const char *arcade_menu_rom(void) { return arcade_menu_rom_ready() ? rom_path : NULL; }

static bool read_supported_rom(const char *path, unsigned char image[ROM_BYTES])
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    const size_t count = fread(image, 1, ROM_BYTES, file);
    const bool complete = count == ROM_BYTES && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!complete || memcmp(image, "NES\x1a", 4) ||
        image[4] != 1 || image[5] != 1 || (image[6] & 0xF4) || (image[7] & 0xF0))
        return false;

    uint8_t digest[32];
    char actual[65];
    recompui_sha256_compute(image + 16, ROM_BYTES - 16, digest);
    for (unsigned i = 0; i < sizeof(digest); ++i)
        snprintf(actual + i * 2, 3, "%02x", (unsigned)digest[i]);
    return !strcmp(actual, KONG_PAYLOAD_SHA256);
}

static bool supported_rom(const char *path)
{
    unsigned char image[ROM_BYTES];
    return read_supported_rom(path, image);
}

static bool utf8_from_wide(const wchar_t *wide, char path[PATH_CAPACITY])
{
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1,
                               path, PATH_CAPACITY, NULL, NULL) != 0;
}

static bool save_rom_in_portable_folder(const wchar_t *selected)
{
    char source[PATH_CAPACITY], destination_utf8[PATH_CAPACITY];
    wchar_t destination[PATH_CAPACITY];
    if (!utf8_from_wide(selected, source) || !supported_rom(source)) return false;
    if (!kong_portable_rom_file(destination, PATH_CAPACITY)) {
        strcpy(rom_path, source);
        return true;
    }
    if (!utf8_from_wide(destination, destination_utf8)) return false;
    if (!supported_rom(destination_utf8) && _wcsicmp(selected, destination) != 0) {
        SetFileAttributesW(destination, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(destination);
        if (!CopyFileW(selected, destination, TRUE) || !supported_rom(destination_utf8)) return false;
    }
    if (!supported_rom(destination_utf8)) return false;
    strcpy(rom_path, destination_utf8);
    return true;
}

bool arcade_menu_load_title_rom(void)
{
    unsigned char image[ROM_BYTES];
    return arcade_menu_rom_ready() && read_supported_rom(rom_path, image) &&
           cyc_load_ines(image, sizeof(image));
}

static void load_cached_rom(void)
{
    FILE *cache = fopen(cache_path, "r");
    if (!cache) return;
    char path[PATH_CAPACITY];
    const bool read = fgets(path, sizeof(path), cache) != NULL;
    fclose(cache);
    if (!read) return;
    path[strcspn(path, "\r\n")] = '\0';
    if (supported_rom(path)) strcpy(rom_path, path);
}

static void remember_rom(void)
{
    char temporary[PATH_CAPACITY + 5];
    snprintf(temporary, sizeof(temporary), "%s.tmp", cache_path);
    FILE *file = fopen(temporary, "w");
    if (!file) return;
    const bool written = fprintf(file, "%s\n", rom_path) >= 0;
    const int closed = fclose(file);
    if (!written || closed || !MoveFileExA(temporary, cache_path, MOVEFILE_REPLACE_EXISTING))
        DeleteFileA(temporary);
}

static HWND dialog_owner(void)
{
    SDL_Window *window = game_window ? game_window : SDL_GetKeyboardFocus();
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (window && SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_WINDOWS)
        return info.info.win.window;
    return NULL;
}

int arcade_menu_action(int action)
{
    if (action >= 0) {
        if (action > ARCADE_MODE_2_PLAYERS_B) return -1;
        if (!arcade_menu_rom_ready()) return 0;
        if (!supported_rom(rom_path)) {
            rom_path[0] = '\0';
            arcade_title_audio_restart();
            return -2;
        }
        selected_mode = action;
        return 1;
    }

    wchar_t selection[PATH_CAPACITY] = {0};
    OPENFILENAMEW dialog = {0};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = dialog_owner();
    dialog.lpstrFilter = L"NES ROM (*.nes)\0*.nes\0";
    dialog.lpstrFile = selection;
    dialog.nMaxFile = SDL_arraysize(selection);
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    wchar_t initial_directory[PATH_CAPACITY];
    if (kong_portable_rom_file(initial_directory, PATH_CAPACITY)) {
        wchar_t *last_separator = wcsrchr(initial_directory, L'\\');
        if (last_separator) {
            *last_separator = L'\0';
            dialog.lpstrInitialDir = initial_directory;
        }
    }
    if (!GetOpenFileNameW(&dialog)) return CommDlgExtendedError() ? -1 : -3;

    char path[PATH_CAPACITY];
    if (!utf8_from_wide(selection, path) || !supported_rom(path)) return -2;
    if (!save_rom_in_portable_folder(selection)) return -1;
    remember_rom();
    arcade_title_audio_restart();
    return 1;
}

void arcade_menu_end_game(void) { selected_mode = ARCADE_MODE_NONE; }

int main(int argc, char **argv)
{
    cyc_native_display_name = "Arcade Kong Recomp";
    SDL_SetMainReady();
    integrated_menu = argc == 1 || !strcmp(argv[1], "--arcade-menu");
    int first = 2;
    if (integrated_menu && argc > first && argv[first][0] != '-') {
        const char *path = argv[first++];
        // Resolve a relative ROM before the normal launcher enters data.
        if (first == argc) {
            const DWORD length = GetFullPathNameA(path, sizeof(rom_path), rom_path, NULL);
            if (!length || length >= sizeof(rom_path)) return 2;
        } else {
            if (strlen(path) >= sizeof(rom_path)) return 2;
            strcpy(rom_path, path);
        }
        if (!supported_rom(rom_path)) return 2;
    }
    // CLI options can supply paths relative to the caller's working directory.
    if (integrated_menu && argc <= first && !kong_portable_data_enter())
        fprintf(stderr, "[arcade data] No se pudo preparar la carpeta de datos. Se usará la ubicación anterior.\n");
    const char *config = cyc_settings_default_path();
    for (int i = 1; i + 1 < argc; ++i)
        if (!strcmp(argv[i], "--config")) config = argv[i + 1];
    kong_records_set_config(config);
    if (!integrated_menu) return arcade_kong_host_main(argc, argv);

    const char *slash = strrchr(config, '/');
    const char *backslash = strrchr(config, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    const size_t prefix = slash ? (size_t)(slash + 1 - config) : 0;
    if (prefix + sizeof("rom.cfg") > sizeof(cache_path)) return 2;
    snprintf(cache_path, sizeof(cache_path), "%.*srom.cfg", (int)prefix, config);
    if (!arcade_menu_rom_ready()) load_cached_rom();

    int host_argc = 1;
    for (int i = first; i < argc; ++i) argv[host_argc++] = argv[i];
    argv[host_argc] = NULL;
    const int result = arcade_kong_host_main(host_argc, argv);
    if (game_window) SDL_DestroyWindow(game_window);
    SDL_Quit();
    return result;
}
