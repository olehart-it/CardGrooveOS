#include "StreamBuffer.hpp"

#include <algorithm>

namespace groove {

void StreamBuffer::configure(WaveInfo info, const int16_t* attack) {
    stop();
    info_ = info;
    attack_ = attack;
    producing_ = 0;
    fault_.store(false);
}

bool StreamBuffer::restart() {
    stop();
    if (!attack_ || !info_.frames || fault()) return false;
    if (++serial_ == 0) ++serial_;
    request_.store(serial_);
    buffered_.store(std::min(info_.frames, attackFrames));
    return true;
}

void StreamBuffer::stop() {
    request_.store(0);
    for (auto& block : blocks_) block.ready.store(false);
    buffered_.store(0);
    gap_ = false;
}

bool StreamBuffer::needsData() const {
    const auto generation = request_.load();
    if (!generation || fault() || info_.frames <= attackFrames) return false;
    if (generation == producing_ && next_ >= info_.frames) return false;
    return std::any_of(blocks_.begin(), blocks_.end(), [](const auto& b) { return !b.ready.load(); });
}

StreamBuffer::Fill StreamBuffer::fill(WaveSource* source) {
    const auto generation = request_.load();
    if (!generation || fault() || info_.frames <= attackFrames) return Fill::Idle;
    if (generation != producing_) {
        producing_ = generation;
        next_ = attackFrames;
    }
    if (next_ >= info_.frames) return Fill::Idle;
    for (auto& block : blocks_) {
        if (block.ready.load()) continue;
        const uint32_t count = std::min(blockFrames, info_.frames - next_);
        const bool ok = source && readWaveFrames(*source, info_, next_, count, block.pcm.data()) == WaveStatus::Ok;
        if (generation != request_.load()) return Fill::Discarded;
        if (!ok) {
            fault_.store(true);
            return Fill::Error;
        }
        block.generation = generation;
        block.first = next_;
        block.count = count;
        next_ += count;
        block.ready.store(true);
        return Fill::Ready;
    }
    return Fill::Idle;
}

bool StreamBuffer::point(uint32_t frame, int32_t& value) const {
    if (frame < attackFrames) {
        value = attack_[frame];
        return true;
    }
    for (const auto& block : blocks_) {
        if (block.ready.load() && block.generation == serial_ &&
            frame >= block.first && frame - block.first < block.count) {
            value = block.pcm[frame - block.first];
            return true;
        }
    }
    return false;
}

void StreamBuffer::releaseBefore(uint32_t frame) {
    for (auto& block : blocks_) {
        if (block.ready.load() &&
            (block.generation != serial_ || frame >= block.first + block.count)) {
            block.ready.store(false);
        }
    }
}

void StreamBuffer::updateFill(uint32_t frame) {
    uint32_t fill = frame < attackFrames ? std::min(info_.frames, attackFrames) - frame : 0;
    for (const auto& block : blocks_) {
        if (block.ready.load() && block.generation == serial_ && frame < block.first + block.count) {
            fill += block.first + block.count - std::max(frame, block.first);
        }
    }
    buffered_.store(fill);
}

bool StreamBuffer::sample(uint32_t frame, uint16_t fraction, int32_t& pcm) {
    releaseBefore(frame);
    if (!(frame % 128) || gap_) updateFill(frame);
    int32_t next = 0;
    if (!point(frame, pcm) ||
        (fraction && frame + 1 < info_.frames && !point(frame + 1, next))) {
        if (!gap_) ++underruns_;
        gap_ = true;
        return false;
    }
    if (fraction && frame + 1 < info_.frames) {
        pcm += (next - pcm) * static_cast<int32_t>(fraction >> 1) / 32768;
    }
    gap_ = false;
    return true;
}

} // namespace groove
