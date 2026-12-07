#pragma once

#include "Pcm.hpp"

#include <array>
#include <atomic>

namespace groove {

// Single producer (SD task), single consumer (mixer). Configuration requires
// the mixer parked and the SD task excluded by the storage lock.
class StreamBuffer {
public:
    static constexpr uint32_t blockFrames = 2048;
    static constexpr uint32_t attackFrames = 2048;
    static constexpr uint32_t bufferFrames = 2 * blockFrames;

    void configure(WaveInfo info, const int16_t* attack);
    bool restart();
    void stop();
    bool sample(uint32_t frame, uint16_t fraction, int32_t& pcm);
    const WaveInfo& info() const { return info_; }

    bool needsData() const;
    enum class Fill { Idle, Discarded, Ready, Error };
    Fill fill(WaveSource* source);

    bool active() const { return request_.load() != 0; }
    bool fault() const { return fault_.load(); }
    uint32_t bufferedFrames() const { return buffered_.load(); }
    uint32_t underruns() const { return underruns_.load(); }

private:
    struct Block {
        std::array<int16_t, blockFrames> pcm;
        uint32_t generation = 0;
        uint32_t first = 0;
        uint32_t count = 0;
        std::atomic<bool> ready{false};
    };

    bool point(uint32_t frame, int32_t& value) const;
    void releaseBefore(uint32_t frame);
    void updateFill(uint32_t frame);

    std::array<Block, 2> blocks_{};
    WaveInfo info_{};
    const int16_t* attack_ = nullptr;
    std::atomic<uint32_t> request_{0};
    std::atomic<bool> fault_{false};
    std::atomic<uint32_t> buffered_{0};
    std::atomic<uint32_t> underruns_{0};
    uint32_t serial_ = 0;       // consumer
    bool gap_ = false;         // consumer
    uint32_t producing_ = 0;   // producer
    uint32_t next_ = 0;        // producer
};

} // namespace groove
