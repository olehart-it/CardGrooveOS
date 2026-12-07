#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace groove {

struct Envelope {
    struct Range { int16_t low = 0, high = 0; };
    static constexpr unsigned columns = 228;
    static constexpr int32_t noiseFloor = 512;
    std::array<Range, columns> bins{};
    int32_t scale = noiseFloor;

    void build(const int16_t* pcm, uint32_t frames) {
        if (!frames) { *this = {}; return; }
        scale = noiseFloor;
        for (unsigned x = 0; x < columns; ++x) {
            const auto first = x * frames / columns;
            const auto end = std::max(first + 1, (x + 1) * frames / columns);
            Range point{pcm[first], pcm[first]};
            for (auto i = first + 1; i < end; ++i) {
                point.low = std::min(point.low, pcm[i]);
                point.high = std::max(point.high, pcm[i]);
            }
            bins[x] = point;
            scale = std::max({scale, -int32_t{point.low}, int32_t{point.high}});
        }
    }

    int offset(int16_t value, int halfHeight) const {
        return int32_t{value} * halfHeight / scale;
    }
};

} // namespace groove
