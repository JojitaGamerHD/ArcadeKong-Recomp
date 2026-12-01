#include "native_title_audio.h"
#include "native_menu.h"
#include "native_mode.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include "cyc_ring.h"
#include "cyc_run.h"
#include <SDL.h>

enum {
    AUDIO_RATE = 48000,
    AUDIO_BUFFER_SAMPLES = 1024,
    MAX_QUEUED_BYTES = AUDIO_RATE * sizeof(int16_t) / 12,
    TITLE_FADE_SAMPLES = AUDIO_RATE / 50,
    TITLE_END_SILENCE_SAMPLES = AUDIO_RATE / 3,
    MAX_CATCHUP_FRAMES = 4,
    TITLE_IDLE_TIMER = 0x0044,
    TITLE_IDLE_RELOAD = 0x1f
};

static SDL_AudioDeviceID device;
static SDL_AudioSpec device_spec;
static uint64_t next_frame, frame_ticks;
static bool attempted, running, device_failed;
static bool title_has_played;
static size_t silent_samples;
static int title_volume;
static bool previous_native;
static uint32_t previous_ring_frame;
static uint64_t previous_interp_cycles[4];

static void close_device(void)
{
    if (device) SDL_CloseAudioDevice(device);
    device = 0;
}

static bool fade_to_game(void)
{
    if (!device) return false;
    if (SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PAUSED) {
        SDL_ClearQueuedAudio(device);
        return true;
    }

    unsigned remaining = TITLE_FADE_SAMPLES;
    while (remaining) {
        cyc_run_frame();
        int16_t pcm[2048];
        size_t count = cyc_audio_read(pcm, SDL_arraysize(pcm));
        if (!count) break;
        if (count > remaining) count = remaining;
        for (size_t i = 0; i < count; ++i, --remaining) {
            const int gain = title_volume * ((int)remaining - 1);
            pcm[i] = (int16_t)((int64_t)pcm[i] * gain / (100 * TITLE_FADE_SAMPLES));
        }
        if (SDL_QueueAudio(device, pcm, (Uint32)(count * sizeof(*pcm)))) return false;
    }

    const uint64_t deadline = SDL_GetTicks64() + 150;
    while (SDL_GetQueuedAudioSize(device) && SDL_GetTicks64() < deadline)
        SDL_Delay(1);
    if (SDL_GetQueuedAudioSize(device)) return false;
    SDL_Delay(device_spec.samples * 1000 / device_spec.freq);
    SDL_PauseAudioDevice(device, 1);
    return true;
}

void arcade_title_audio_stop(void)
{
    if (!running || arcade_menu_mode() == ARCADE_MODE_NONE || !fade_to_game())
        close_device();
    if (!running) return;
    cyc_audio_enable(0);
    cyc_run_native = previous_native;
    cyc_ring_frame = previous_ring_frame;
    cyc_run_interp_rom_cycles = previous_interp_cycles[0];
    cyc_run_interp_ram_cycles = previous_interp_cycles[1];
    cyc_run_interp_prg_ram_cycles = previous_interp_cycles[2];
    cyc_run_interp_other_cycles = previous_interp_cycles[3];
    running = false;
}

SDL_AudioDeviceID arcade_title_audio_take_device(SDL_AudioSpec *spec)
{
    if (running || !device) return 0;
    *spec = device_spec;
    const SDL_AudioDeviceID handoff = device;
    device = 0;
    return handoff;
}

void arcade_title_audio_restart(void)
{
    arcade_title_audio_stop();
    attempted = device_failed = false;
}

static void power_on_title(void)
{
    cyc_power_on(0);
    cyc_run_power_on();
    cyc_audio_enable(AUDIO_RATE);
    title_has_played = false;
    silent_samples = 0;
}

static bool start_title(void)
{
    if (!arcade_menu_load_title_rom()) return false;
    previous_native = cyc_run_native;
    previous_ring_frame = cyc_ring_frame;
    previous_interp_cycles[0] = cyc_run_interp_rom_cycles;
    previous_interp_cycles[1] = cyc_run_interp_ram_cycles;
    previous_interp_cycles[2] = cyc_run_interp_prg_ram_cycles;
    previous_interp_cycles[3] = cyc_run_interp_other_cycles;
    cyc_run_native = false;
    cyc_set_console(CYC_CONSOLE_NES);
    cyc_set_region(CYC_REGION_NTSC);
    power_on_title();
    frame_ticks = (uint64_t)(SDL_GetPerformanceFrequency() * cyc_frame_seconds());
    if (frame_ticks == 0) frame_ticks = 1;
    next_frame = SDL_GetPerformanceCounter();
    return true;
}

static void update_device(bool enabled)
{
    if (!enabled) {
        close_device();
        device_failed = false;
        return;
    }
    if (device || device_failed) return;
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        device_failed = true;
        return;
    }
    const SDL_AudioSpec spec = {
        .freq = AUDIO_RATE, .format = AUDIO_S16SYS, .channels = 1,
        .samples = AUDIO_BUFFER_SAMPLES
    };
    device = SDL_OpenAudioDevice(NULL, 0, &spec, &device_spec, 0);
    device_failed = !device;
}

static void play_title_frame(int volume)
{
    int16_t pcm[2048];
    const size_t count = cyc_audio_read(pcm, SDL_arraysize(pcm));

    // The ROM plays its title tune once. Wait for its final silence in the
    // emulated audio before replaying, regardless of the host volume.
    size_t last_sound = count;
    while (last_sound && pcm[last_sound - 1] == 0) --last_sound;
    if (last_sound) {
        title_has_played = true;
        silent_samples = count - last_sound;
    } else if (title_has_played) {
        silent_samples += count;
        if (silent_samples >= TITLE_END_SILENCE_SAMPLES) {
            power_on_title();
            return;
        }
    }

    if (!device || !count || SDL_GetQueuedAudioSize(device) >= MAX_QUEUED_BYTES) return;
    if (volume < 100) {
        for (size_t i = 0; i < count; ++i)
            pcm[i] = (int16_t)(pcm[i] * volume / 100);
    }
    if (SDL_QueueAudio(device, pcm, (Uint32)(count * sizeof(*pcm)))) {
        close_device();
        device_failed = true;
    } else if (SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PAUSED &&
               SDL_GetQueuedAudioSize(device) >= AUDIO_BUFFER_SAMPLES * sizeof(*pcm)) {
        SDL_PauseAudioDevice(device, 0);
    }
}

const uint32_t *arcade_title_audio_update(int enabled, int volume, int show_demo)
{
    (void)show_demo;
    if (!arcade_menu_rom_ready()) return NULL;
    if (!attempted) {
        attempted = true;
        running = start_title();
    }
    if (!running) return NULL;

    title_volume = volume > 100 ? 100 : volume;
    update_device(enabled && volume > 0);
    const uint64_t now = SDL_GetPerformanceCounter();
    if (now > next_frame && now - next_frame > frame_ticks * MAX_CATCHUP_FRAMES)
        next_frame = now;
    for (unsigned step = 0; step < MAX_CATCHUP_FRAMES && now >= next_frame; ++step) {
        next_frame += frame_ticks;
        // Keep the launcher on the native title without resetting its music.
        // This idle timer belongs to the validated NES cartridge revision.
        if (cyc_cpu_ram()[TITLE_IDLE_TIMER] == 1 && kong_title_cursor() >= 0)
            cyc_mod_poke(TITLE_IDLE_TIMER, TITLE_IDLE_RELOAD);
        cyc_set_controller(0, 0);
        cyc_set_controller(1, 0);
        cyc_run_frame();
        if (kong_title_cursor() >= 0) {
            play_title_frame(title_volume);
        } else {
            int16_t boot_pcm[2048];
            cyc_audio_read(boot_pcm, SDL_arraysize(boot_pcm));
        }
    }
    return NULL;
}
