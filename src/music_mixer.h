#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

inline void arcade_mix_pcm(int16_t *samples, size_t count, int volume,
                           const std::vector<int16_t>& music, size_t& cursor)
{
    if (!samples || music.empty()) return;
    volume = std::clamp(volume, 0, 100);
    for (size_t i = 0; i < count; ++i) {
        const int mixed = static_cast<int>(samples[i]) +
            static_cast<int>(music[cursor]) * volume / 100;
        samples[i] = static_cast<int16_t>(std::clamp(mixed, -32768, 32767));
        if (++cursor == music.size()) cursor = 0;
    }
}
