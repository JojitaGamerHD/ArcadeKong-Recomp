#include "native_mode.h"
#include "cyc_core.h"
#include <string.h>

enum {
    SELECT = 0x20,
    START = 0x10,
    START_TIMEOUT_FRAMES = 720,
    MUSIC_NOTE_LENGTH = 0x0691,
    INTRO_FIRST_NOTE_LENGTH = 0x3C,
    INTRO_AUDIO_LEAD_SAMPLES = 96,
    INTRO_AUDIO_FADE_SAMPLES = 240
};

int kong_title_cursor(void)
{
    const uint8_t *oam = cyc_ppu_oam();
    if (oam[1] != 0xA2 || oam[3] != 56 || oam[0] < 127 || oam[0] > 175)
        return -1;
    const int delta = oam[0] - 127;
    return delta % 16 == 0 ? delta / 16 : -1;
}

bool kong_mario_sprite(unsigned slot, const uint8_t entry[4])
{
    // The cursor and the flying objects use different tiles or sprite palettes.
    return slot < 4 && entry[0] >= 8 && entry[0] < 239 && entry[3] >= 8 && entry[1] < 0x80 && (entry[2] & 3) == 0;
}

void arcade_mode_begin(ArcadeModeLaunch *launch, int mode)
{
    memset(launch, 0, sizeof(*launch));
    launch->mode = mode;
    launch->status = mode == ARCADE_MODE_NONE ? ARCADE_MODE_IDLE : ARCADE_MODE_PENDING;
}

ArcadeModeStatus arcade_mode_input(ArcadeModeLaunch *launch,
    uint8_t (*peek)(uint16_t address), uint8_t buttons[2])
{
    (void)peek;
    if (launch->status != ARCADE_MODE_PENDING) return launch->status;
    ++launch->frames;
    const int selection = kong_title_cursor();
    if (launch->start_sent && selection < 0) {
        launch->status = ARCADE_MODE_STARTED;
        return launch->status;
    }
    if (launch->frames >= START_TIMEOUT_FRAMES) {
        launch->status = ARCADE_MODE_TIMED_OUT;
        return launch->status;
    }

    buttons[0] = buttons[1] = 0;
    if (selection == launch->mode && launch->frames % 8 < 3) {
        launch->start_sent = true;
        buttons[0] = START;
    } else if (selection >= 0 && selection != launch->mode && launch->frames % 8 < 3) {
        buttons[0] = SELECT;
    }
    return launch->status;
}

void arcade_mode_frame_audio(ArcadeModeLaunch *launch)
{
    if (launch->status != ARCADE_MODE_PENDING || launch->intro_audio_started) return;

    int16_t discarded[1024];
    if (launch->start_sent && cyc_cpu_ram()[MUSIC_NOTE_LENGTH] == INTRO_FIRST_NOTE_LENGTH) {
        // At 48 kHz the cue frame begins with up to 2 ms of the title mixer
        // output before the ROM updates the APU on this cartridge revision.
        cyc_audio_read(discarded, INTRO_AUDIO_LEAD_SAMPLES);
        launch->intro_audio_started = true;
        launch->intro_fade_left = INTRO_AUDIO_FADE_SAMPLES;
        return;
    }

    while (cyc_audio_read(discarded, sizeof(discarded) / sizeof(discarded[0]))) {}
}

void arcade_mode_fade_intro_audio(ArcadeModeLaunch *launch, int16_t *samples, size_t count)
{
    for (size_t i = 0; i < count && launch->intro_fade_left; ++i) {
        const int gain = INTRO_AUDIO_FADE_SAMPLES - (int)launch->intro_fade_left;
        samples[i] = (int16_t)(samples[i] * gain / INTRO_AUDIO_FADE_SAMPLES);
        --launch->intro_fade_left;
    }
}

bool arcade_mode_game_over_complete(ArcadeModeLaunch *launch,
    uint8_t (*peek)(uint16_t address))
{
    (void)peek;
    if (launch->status != ARCADE_MODE_STARTED) return false;
    const uint8_t *oam = cyc_ppu_oam();
    if (kong_mario_sprite(0, oam)) launch->game_over_seen = true;
    return launch->game_over_seen && kong_title_cursor() >= 0;
}
