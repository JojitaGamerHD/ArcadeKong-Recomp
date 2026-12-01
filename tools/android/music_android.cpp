#include "music.h"
#include "music_mixer.h"

#include <SDL.h>
#include <cstring>
#include <memory>

namespace {
constexpr int output_rate = 48000;
constexpr size_t max_bytes = 64u * 1024 * 1024;
std::vector<int16_t> music;
size_t cursor = 0;

bool load_wave(const char *path)
{
    auto *file = SDL_RWFromFile(path, "rb");
    if (!file) return false;
    const Sint64 size = SDL_RWsize(file);
    if (size < 0 || static_cast<uint64_t>(size) > max_bytes) {
        SDL_RWclose(file);
        return false;
    }
    SDL_AudioSpec format{};
    Uint8 *raw = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV_RW(file, 1, &format, &raw, &length)) return false;
    const std::unique_ptr<Uint8, decltype(&SDL_FreeWAV)> source(raw, SDL_FreeWAV);
    SDL_AudioCVT converter{};
    if (SDL_BuildAudioCVT(&converter, format.format, format.channels, format.freq,
                          AUDIO_S16SYS, 1, output_rate) < 0 ||
        !length || converter.len_mult < 1 || length > max_bytes / converter.len_mult)
        return false;
    std::vector<Uint8> buffer(static_cast<size_t>(length) * converter.len_mult);
    std::memcpy(buffer.data(), source.get(), length);
    converter.buf = buffer.data();
    converter.len = static_cast<int>(length);
    if (SDL_ConvertAudio(&converter) != 0 || converter.len_cvt <= 0 ||
        converter.len_cvt % sizeof(int16_t) != 0)
        return false;
    music.resize(static_cast<size_t>(converter.len_cvt) / sizeof(int16_t));
    std::memcpy(music.data(), buffer.data(), converter.len_cvt);
    SDL_Log("Arcade Kong: música cargada, %.2f s (%s).",
            static_cast<double>(music.size()) / output_rate, path);
    return true;
}
}

extern "C" int arcade_music_load_utf8(const char *path)
{
    music.clear();
    cursor = 0;
    try {
        return path && load_wave(path);
    } catch (...) {
        music.clear();
        return 0;
    }
}

extern "C" int arcade_music_load_default(void)
{
    if (arcade_music_load_utf8("Music/stage1.wav")) return 1;
    return arcade_music_load_utf8("assets/music/overworld-theme.wav");
}

extern "C" void arcade_music_reset(void) { cursor = 0; }
extern "C" size_t arcade_music_frame_count(void) { return music.size(); }
extern "C" size_t arcade_music_cursor(void) { return cursor; }
extern "C" void arcade_music_mix(int16_t *samples, size_t count, int enabled, int volume)
{
    if (enabled) arcade_mix_pcm(samples, count, volume, music, cursor);
}
