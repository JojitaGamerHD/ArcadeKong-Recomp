#include <SDL.h>
#include <SDL_system.h>
#include <jni.h>
#include <unistd.h>

#include "native_menu.h"
#include "native_mode.h"
#include "native_title_audio.h"
#include "android_display.h"
#include "arcade_language.h"
#include "cyc_settings.h"
#include "cyc_core.h"
#include "cyc_recomp.h"
#include "kong_records.h"

enum { ROM_BYTES = 16 + 16384 + 8192, IMPORT_PENDING = -4, IMPORT_ERROR = -1 };

static const char rom_file[] = "game.nes";
static SDL_Window *window;
static int mode = ARCADE_MODE_NONE;

int arcade_kong_host_main(int argc, char **argv);

int arcade_android_display_rate(int requested_rate)
{
    JNIEnv *env = SDL_AndroidGetJNIEnv();
    if (!env) return 60;
    jobject activity = SDL_AndroidGetActivity();
    if (!activity) return 60;

    jclass type = (*env)->GetObjectClass(env, activity);
    jmethodID method = type ? (*env)->GetMethodID(env, type, "configureDisplayRate", "(I)I") : NULL;
    const jint rate = method ? (*env)->CallIntMethod(env, activity, method, (jint)requested_rate) : 0;
    const bool error = (*env)->ExceptionCheck(env) != JNI_FALSE;
    if (error) (*env)->ExceptionClear(env);
    if (type) (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, activity);
    return !error && rate > 0 ? rate : 60;
}

bool arcade_menu_active(void) { return true; }
SDL_Window **arcade_menu_window(void) { return &window; }
bool arcade_menu_rom_ready(void) { return access(rom_file, R_OK) == 0; }
int arcade_menu_mode(void) { return mode; }
const char *arcade_menu_rom(void) { return mode == ARCADE_MODE_NONE ? NULL : rom_file; }
void arcade_menu_end_game(void) { mode = ARCADE_MODE_NONE; }

bool arcade_menu_load_title_rom(void)
{
    size_t length = 0;
    uint8_t *rom = SDL_LoadFile(rom_file, &length);
    const bool loaded = rom && length == ROM_BYTES && cyc_load_ines(rom, length);
    SDL_free(rom);
    return loaded;
}

static bool request_rom(void)
{
    JNIEnv *env = SDL_AndroidGetJNIEnv();
    if (!env) return false;
    jobject activity = SDL_AndroidGetActivity();
    if (!activity) return false;
    jclass type = (*env)->GetObjectClass(env, activity);
    jmethodID method = type ? (*env)->GetMethodID(env, type, "chooseRom", "(Z)V") : NULL;
    if (method) {
        CycSettings settings;
        cyc_settings_default(&settings);
        cyc_settings_load(&settings, "config.ini", NULL, NULL);
        const jboolean english = settings.arcade_language == ARCADE_LANGUAGE_ENGLISH ? JNI_TRUE : JNI_FALSE;
        (*env)->CallVoidMethod(env, activity, method, english);
    }
    const bool error = (*env)->ExceptionCheck(env) != JNI_FALSE;
    if (error) (*env)->ExceptionClear(env);
    if (type) (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, activity);
    return method && !error;
}

int arcade_menu_action(int action)
{
    if (action < 0) return request_rom() ? IMPORT_PENDING : IMPORT_ERROR;
    if (action > ARCADE_MODE_2_PLAYERS_B) return IMPORT_ERROR;
    if (!arcade_menu_rom_ready()) return 0;
    mode = action;
    return 1;
}

/* SDL's Java bootstrap finds this entry point with dlsym. */
__attribute__((visibility("default"))) int SDL_main(int argc, char **argv)
{
    const char *data = SDL_AndroidGetInternalStoragePath();
    if (!data || chdir(data) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "No se pudo abrir el almacenamiento de Arcade Kong.");
        return 2;
    }
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    char app_name[] = "ArcadeKongRecomp";
    char config_arg[] = "--config";
    char config[] = "config.ini";
    char *args[] = {argc > 0 ? argv[0] : app_name, config_arg, config, NULL};
    cyc_native_display_name = "Arcade Kong Recomp";
    kong_records_set_config(config);
    const int result = arcade_kong_host_main(3, args);
    arcade_title_audio_stop();
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
