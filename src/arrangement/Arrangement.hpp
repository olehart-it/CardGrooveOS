#pragma once

#include "../audio/Groove.hpp"
#include "../audio/Pcm.hpp"

namespace groove {

constexpr size_t kPathSize = 112;
using TrackId = uint32_t;

enum class SampleMode : uint8_t { Empty, Ram, Stream };

struct SampleBinding {
    uint32_t id = 0;
    WaveInfo wave{};
    SampleMode mode = SampleMode::Empty;
    uint64_t durationMs() const { return wave.rate ? uint64_t{wave.frames} * 1000 / wave.rate : 0; }
};

struct Lane {
    TrackId id = 0;
    char name[4] = "NON";
    char source[kPathSize]{};
    SampleBinding binding{};
    uint8_t volume = 50;
    std::array<uint16_t, kMaxBars> steps{};
};

struct Arrangement {
    Arrangement();
    std::array<Lane, kTracks> lanes{};
    uint16_t bpm = 120;
    uint8_t swing = 50;
    uint8_t master = 70;
    uint8_t count = 1;

    int position(TrackId id) const;
    void restoreNextId(TrackId next) { nextId_ = next; }
    bool insert(unsigned at, Kit& kit);
    bool move(unsigned from, unsigned to, Kit& kit);
    bool remove(unsigned at, Kit& kit);
    Pattern pattern(bool play) const;

private:
    TrackId nextId_ = 1;
};

} // namespace groove
