#pragma once

#include "StreamBuffer.hpp"
#include "../arrangement/Arrangement.hpp"

namespace groove {

enum class Assignment { Ok, MissingTrack, Invalid, Unsupported, ReadError, PoolFull, StreamBusy, StreamUnavailable };

struct AssignmentResult {
    Assignment status = Assignment::Invalid;
    SampleBinding binding{};
    bool usedScratch = false;
};

class SampleManager {
public:
    // Caller parks the mixer. A successful STREAM assignment replaces the
    // prepared attack, so the SD runtime must be reconfigured before resuming.
    AssignmentResult assign(Arrangement& song, Kit& kit, TrackId target, const char* path,
                            WaveSource* file, int16_t* scratch, uint32_t capacity, bool streamReady);
    const int16_t* streamAttack() const { return attack_.data(); }
    bool reloadAttack(WaveSource& source, const WaveInfo& expected);

private:
    bool prepareAttack(WaveSource& source, const WaveInfo& info, int16_t* staging);
    std::array<int16_t, StreamBuffer::attackFrames> attack_{};
    uint32_t nextId_ = 1;
};

} // namespace groove
