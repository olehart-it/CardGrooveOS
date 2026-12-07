#include "SampleManager.hpp"

#include <algorithm>
#include <cstring>
#include <strings.h>

namespace groove {
namespace {

bool sameWave(const WaveInfo& a, const WaveInfo& b) {
    return a.rate == b.rate && a.frames == b.frames && a.channels == b.channels && a.dataAt == b.dataAt;
}

Assignment inspectFailure(WaveStatus status) {
    if (status == WaveStatus::Unsupported) return Assignment::Unsupported;
    if (status == WaveStatus::ReadError) return Assignment::ReadError;
    return Assignment::Invalid;
}

} // namespace

bool SampleManager::prepareAttack(WaveSource& source, const WaveInfo& info, int16_t* staging) {
    const auto count = std::min(info.frames, StreamBuffer::attackFrames);
    if (readWaveFrames(source, info, 0, count, staging) != WaveStatus::Ok) return false;
    std::copy_n(staging, count, attack_.begin());
    return true;
}

bool SampleManager::reloadAttack(WaveSource& source, const WaveInfo& expected) {
    WaveInfo actual;
    return inspectWave(source, actual) == WaveStatus::Ok && sameWave(actual, expected) &&
           readWaveFrames(source, actual, 0, std::min(actual.frames, StreamBuffer::attackFrames),
                          attack_.data()) == WaveStatus::Ok;
}

AssignmentResult SampleManager::assign(Arrangement& song, Kit& kit, TrackId target, const char* path,
                                       WaveSource* file, int16_t* scratch, uint32_t capacity,
                                       bool streamReady) {
    const int index = song.position(target);
    if (index < 0) return {Assignment::MissingTrack, {}};
    if (*path != '/' || std::strlen(path) >= kPathSize) return {Assignment::Invalid, {}};
    if (!file) return {Assignment::ReadError, {}};
    WaveInfo info;
    const auto checked = inspectWave(*file, info);
    if (checked != WaveStatus::Ok) return {inspectFailure(checked), {}};

    auto& lane = song.lanes[index];
    int alias = -1;
    const Lane* otherStream = nullptr;
    for (unsigned i = 0; i < song.count; ++i) {
        const auto& other = song.lanes[i];
        if (other.binding.mode != SampleMode::Empty && !strcasecmp(path, other.source) &&
            sameWave(info, other.binding.wave)) alias = i;
        if (i != static_cast<unsigned>(index) && other.binding.mode == SampleMode::Stream) {
            otherStream = &other;
        }
    }
    const auto commit = [&](SampleMode mode, bool usedScratch) {
        const auto existing = alias < 0 ? 0 : song.lanes[alias].binding.id;
        lane.binding = {existing ? existing : nextId_++, info, mode};
        if (lane.source != path) std::strcpy(lane.source, path);
        return AssignmentResult{Assignment::Ok, lane.binding, usedScratch};
    };
    if (alias >= 0 && song.lanes[alias].binding.mode == SampleMode::Ram && kit.link(index, alias)) {
        return commit(SampleMode::Ram, false);
    }
    if ((!otherStream || strcasecmp(path, otherStream->source)) &&
        info.frames <= capacity && kit.canReplace(index, info.frames)) {
        if (readWave(*file, info, scratch, capacity) != WaveStatus::Ok)
            return {Assignment::ReadError, {}, true};
        if (!kit.replace(index, scratch, info.frames, info.rate))
            return {Assignment::PoolFull, {}, true};
        return commit(SampleMode::Ram, true);
    }

    if (!streamReady) {
        return {info.frames <= capacity ? Assignment::PoolFull : Assignment::StreamUnavailable, {}};
    }
    if (otherStream && (strcasecmp(path, otherStream->source) || !sameWave(info, otherStream->binding.wave))) {
        return {Assignment::StreamBusy, {}};
    }
    if (capacity < std::min(info.frames, StreamBuffer::attackFrames) ||
        !prepareAttack(*file, info, scratch)) {
        return {Assignment::ReadError, {}, true};
    }
    kit.drop(index);
    return commit(SampleMode::Stream, true);
}

} // namespace groove
