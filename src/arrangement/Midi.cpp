#include "Midi.hpp"

#include <algorithm>
#include <cstring>

namespace groove {
namespace {

class Writer {
public:
    explicit Writer(uint8_t* out) : out_(out) {}

    void byte(uint8_t value) { out_[size_++] = value; }
    void literal(const char* ident) { for (unsigned i = 0; i < 4; ++i) byte(ident[i]); }
    void word(uint16_t value) { byte(value >> 8); byte(value); }
    void dword(uint32_t value) { word(value >> 16); word(value); }

    void delta(uint32_t value) {
        uint8_t groups[4];
        unsigned count = 0;
        groups[count++] = value & 0x7f;
        while ((value >>= 7) != 0) groups[count++] = 0x80 | (value & 0x7f);
        while (count) byte(groups[--count]);
    }

    size_t size() const { return size_; }

private:
    uint8_t* out_;
    size_t size_ = 0;
};

static_assert(kMidiCapacity >= 22 + 15 + kMaxBars * kSteps * 10 + 5);

} // namespace

size_t encodeMidi(const Pattern& pattern, unsigned track, uint8_t (&output)[kMidiCapacity]) {
    if (track >= kTracks) return 0;
    const auto occupied = pattern.occupiedBars();
    const uint32_t tempo = 60000000u / std::clamp<uint16_t>(pattern.bpm, 40, 240);
    const unsigned swing = std::clamp<unsigned>(pattern.swing, 50, 75);
    Writer writer(output);
    writer.literal("MThd");
    writer.dword(6);
    writer.word(0);
    writer.word(1);
    writer.word(kMidiPpq);
    writer.literal("MTrk");
    writer.dword(0);
    const auto start = writer.size();
    writer.delta(0);
    writer.byte(0xff); writer.byte(0x51); writer.byte(3);
    writer.byte(tempo >> 16); writer.word(tempo);
    writer.delta(0);
    writer.byte(0xff); writer.byte(0x58); writer.byte(4);
    writer.byte(4); writer.byte(2); writer.byte(24); writer.byte(8);

    uint32_t barStart = 0;
    uint32_t writtenAt = 0;
    for (unsigned bar = 0; bar < std::min<size_t>(pattern.barCount, kMaxBars); ++bar) {
        if (!(occupied & (1u << bar))) continue;
        const auto cells = pattern.bar(bar)[track];
        for (unsigned step = 0; step < kSteps; ++step) {
            if (!(cells & (1u << step))) continue;
            const uint32_t tick = barStart + (step / 2) * 240 + (step & 1 ? 240 * swing / 100 : 0);
            writer.delta(tick - writtenAt);
            writer.byte(0x90); writer.byte(60); writer.byte(100);
            writer.delta(60);
            writer.byte(0x80); writer.byte(60); writer.byte(0);
            writtenAt = tick + 60;
        }
        barStart += kMidiBarTicks;
    }
    writer.delta(barStart - writtenAt);
    writer.byte(0xff); writer.byte(0x2f); writer.byte(0);
    const uint32_t length = writer.size() - start;
    for (unsigned i = 0; i < 4; ++i) output[18 + i] = length >> (8 * (3 - i));
    return writer.size();
}

} // namespace groove
