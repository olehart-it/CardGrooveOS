#include "Groove.hpp"
#include "Pcm.hpp"
#include "StreamBuffer.hpp"

#include <algorithm>
#include <cstring>

namespace groove {

void Kit::drop(size_t track) {
    if (track >= kTracks || !slots_[track]) return;
    const auto index = indexFor(track);
    const auto slot = slots_[track];
    slots_[track] = 0;
    if (std::find(slots_.begin(), slots_.end(), slot) != slots_.end()) return;
    auto& removed = entries_[index];
    const uint32_t end = removed.offset + removed.frames;
    std::memmove(pool_ + removed.offset, pool_ + end, (used_ - end) * sizeof(int16_t));
    for (auto& entry : entries_) {
        if (entry.frames && entry.offset > removed.offset) entry.offset -= removed.frames;
    }
    used_ -= removed.frames;
    removed = {};
}

bool Kit::canReplace(size_t track, uint32_t frames) const {
    if (track >= kTracks || !frames || frames > kMaxClipFrames) return false;
    const auto slot = slots_[track];
    const uint32_t reclaim = slot && std::count(slots_.begin(), slots_.end(), slot) == 1
                           ? entries_[slot - 1].frames : 0;
    return frames <= kKitCapacity - (used_ - reclaim);
}

bool Kit::replace(size_t track, const int16_t* source, uint32_t frames, uint32_t rate) {
    if (!source || rate < 8000 || rate > 48000 || !canReplace(track, frames)) return false;
    drop(track);
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].frames) continue;
        entries_[i] = {used_, frames, rate};
        slots_[track] = i + 1;
        std::memcpy(pool_ + used_, source, frames * sizeof(int16_t));
        used_ += frames;
        return true;
    }
    return false;
}

bool Kit::link(size_t track, size_t sourceTrack) {
    if (track >= kTracks || sourceTrack >= kTracks || !slots_[sourceTrack]) return false;
    const auto slot = slots_[sourceTrack];
    if (slots_[track] == slot) return true;
    drop(track);
    slots_[track] = slot;
    return true;
}

void Kit::swapTracks(size_t from, size_t to) {
    if (from < kTracks && to < kTracks) std::swap(slots_[from], slots_[to]);
}

void Kit::clear() {
    slots_ = {};
    entries_ = {};
    used_ = 0;
}

Samples Kit::views() const {
    Samples result{};
    for (size_t i = 0; i < kTracks; ++i) {
        if (!slots_[i]) continue;
        const auto& entry = entries_[indexFor(i)];
        result[i] = {pool_ + entry.offset, entry.frames, entry.rate};
    }
    return result;
}

uint8_t Pattern::occupiedBars() const {
    uint8_t mask = 0;
    for (unsigned index = 0; index < std::min<size_t>(barCount, kMaxBars); ++index) {
        for (const auto lane : bar(index)) {
            if (lane) { mask |= 1u << index; break; }
        }
    }
    return mask;
}

void Groove::reset() {
    if (streamPlaying_) { stream_->stop(); streamPlaying_ = false; }
    voices_ = {};
    remaining_ = 0;
    stolenTail_ = 0;
    stolenFade_ = 0;
    step_ = kSteps - 1;
    bar_ = 0;
    playing_ = false;
    gainReady_ = false;
}

unsigned Groove::voiceCount() const {
    return std::count_if(voices_.begin(), voices_.end(),
                         [](const Voice& voice) { return voice.sample.frames != 0; });
}

void Groove::trigger(size_t track, Sample sample) {
    if (track >= kTracks) return;
    if (sample.streamed) {
        if (triggerStream(track)) ++started_[track];
        else ++missing_[track];
        return;
    }
    if (!sample.data || !sample.frames) { ++missing_[track]; return; }
    ++started_[track];
    auto* shortest = &voices_.front();
    for (auto& voice : voices_) {
        if (!voice.sample.frames) {
            shortest = &voice;
            break;
        }
        if (voice.sample.frames - (voice.position >> 16) < shortest->sample.frames - (shortest->position >> 16)) {
            shortest = &voice;
        }
    }
    if (shortest->sample.frames) {
        stolenTail_ = stolenTail_ * stolenFade_ / 32 + shortest->lastOutput;
        stolenFade_ = 32;
    }
    const uint32_t increment = (uint64_t{sample.rate} << 16) / kSampleRate;
    *shortest = {sample, 0, increment, 0, static_cast<uint8_t>(track), 0};
}

bool Groove::triggerStream(size_t track) {
    if (!stream_ || !stream_->restart()) return false;
    if (streamPlaying_) {
        stolenTail_ = stolenTail_ * stolenFade_ / 32 + streamLast_;
        stolenFade_ = 32;
    }
    streamTrack_ = track;
    streamPosition_ = 0;
    streamIncrement_ = (uint64_t{stream_->info().rate} << 16) / kSampleRate;
    streamRelease_ = 0;
    streamLevel_ = 32;
    streamLast_ = 0;
    streamPlaying_ = true;
    return true;
}

bool Groove::previewStream() { return triggerStream(kTracks); }

void Groove::stopStream() {
    if (streamPlaying_) streamRelease_ = 32;
}

int32_t Groove::mixStream(uint8_t master) {
    if (!streamPlaying_) return 0;
    const auto stop = [&] {
        stream_->stop();
        streamPlaying_ = false;
    };
    if (stream_->fault()) {
        stop();
        stolenTail_ = stolenTail_ * stolenFade_ / 32 + streamLast_;
        stolenFade_ = 32;
        return 0;
    }
    const uint32_t frame = streamPosition_ >> 16;
    const uint32_t length = stream_->info().frames;
    const uint32_t edge = std::min({frame, length - 1 - frame,
                                  streamRelease_ ? uint32_t{streamRelease_ - 1u} : 32u});
    int32_t pcm = 0;
    if (stream_->sample(frame, static_cast<uint16_t>(streamPosition_), pcm)) {
        streamPosition_ += streamIncrement_;
        if (streamLevel_ < 32) ++streamLevel_;
        const auto gain = streamTrack_ < kTracks ? gain_[streamTrack_] : master * 4096 / 100;
        streamLast_ = ((pcm * static_cast<int32_t>(edge) / 32) * gain / 4096) * streamLevel_ / 32;
    } else {
        // Retain the timeline position on starvation and fade to silence.
        if (streamLevel_) {
            const int previous = streamLevel_--;
            streamLast_ = streamLast_ * streamLevel_ / previous;
        }
    }
    const bool released = streamRelease_ && --streamRelease_ == 0;
    if ((streamPosition_ >> 16) >= length || released) stop();
    return streamLast_;
}

void Groove::render(const Pattern& pattern, const Samples& samples, int16_t* output, size_t frames) {
    const uint8_t bars = std::clamp<uint8_t>(pattern.barCount, 1, kMaxBars);
    const uint8_t occupied = pattern.occupiedBars();
    const bool running = pattern.playing && occupied;
    if (running && !playing_) {
        step_ = kSteps - 1;
        bar_ = bars - 1;
        remaining_ = 0;
    }
    if (!running && playing_) {
        stopStream();
        for (auto& voice : voices_) {
            if (voice.sample.frames) voice.release = 32;
        }
    }
    playing_ = running;
    const uint32_t bpm = std::clamp<uint16_t>(pattern.bpm, 40, 240);
    const uint32_t swing = std::clamp<uint8_t>(pattern.swing, 50, 75);
    // Keep the fractional frame so repeated 16-step loops keep their tempo.
    const std::array<int32_t, 2> duration{
        static_cast<int32_t>((uint64_t{kSampleRate} * 15 * 65536 * swing) / (bpm * 50)),
        static_cast<int32_t>((uint64_t{kSampleRate} * 15 * 65536 * (100 - swing)) / (bpm * 50)),
    };
    std::array<int32_t, kTracks> target{};
    for (size_t t = 0; t < kTracks; ++t) {
        if (pattern.audible & (1u << t)) {
            target[t] = static_cast<int32_t>(pattern.gain[t]) * pattern.master * 4096 / 10000;
        }
    }
    if (!gainReady_) { gain_ = target; gainReady_ = true; }

    for (size_t i = 0; i < frames; ++i) {
        if (playing_ && remaining_ <= 0) {
            step_ = (step_ + 1) % kSteps;
            if (step_ == 0) {
                do { bar_ = (bar_ + 1) % bars; } while (!(occupied & (1u << bar_)));
            }
            remaining_ += duration[step_ & 1];
            bool streamTriggered = false;
            for (size_t t = 0; t < kTracks; ++t) {
                if (!(pattern.audible & (1u << t)) || !(pattern.bar(bar_)[t] & (uint16_t{1} << step_))) continue;
                if (samples[t].streamed) {
                    if (streamTriggered) continue;
                    streamTriggered = true;
                }
                trigger(t, samples[t]);
            }
        }
        if (playing_) remaining_ -= 65536;

        if (gain_ != target) {
            for (size_t t = 0; t < kTracks; ++t) {
                gain_[t] += std::clamp(target[t] - gain_[t], -64, 64);
            }
        }

        int32_t mixed = stolenTail_ * stolenFade_ / 32;
        if (stolenFade_) --stolenFade_;
        for (auto& voice : voices_) {
            if (!voice.sample.frames) continue;
            const auto frame = voice.position >> 16;
            const uint32_t release = voice.release ? voice.release - 1 : 32;
            const int32_t edge = std::min({frame, voice.sample.frames - 1 - frame, release});
            int32_t pcm = voice.sample.data[frame];
            if (voice.increment != 65536 && frame + 1 < voice.sample.frames) {
                const int32_t delta = voice.sample.data[frame + 1] - pcm;
                pcm += delta * static_cast<int32_t>((voice.position & 0xffff) >> 1) / 32768;
            }
            voice.lastOutput = (pcm * edge / 32) * gain_[voice.track] / 4096;
            mixed += voice.lastOutput;
            const bool released = voice.release && --voice.release == 0;
            voice.position += voice.increment;
            if ((voice.position >> 16) >= voice.sample.frames || released) voice.sample = {};
        }

        mixed += mixStream(pattern.master);

        constexpr int32_t knee = 25000;
        constexpr int32_t room = 7600;
        const int32_t level = mixed < 0 ? -mixed : mixed;
        if (level > knee) {
            const int32_t denominator = level - knee + room;
            const int32_t limited = knee + room - (room * room + denominator - 1) / denominator;
            mixed = mixed < 0 ? -limited : limited;
            ++limitedFrames_;
        }
        output[i] = static_cast<int16_t>(mixed);
    }
}

} // namespace groove
