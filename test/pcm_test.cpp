#include "audio/Pcm.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace {

using groove::WaveStatus;

class MemorySource final : public groove::WaveSource {
public:
    uint64_t size() const override { return bytes.size(); }

    bool readAt(uint64_t offset, uint8_t* output, size_t count) override {
        if (offset >= failAt || offset > bytes.size() || count > bytes.size() - offset) {
            return false;
        }
        std::memcpy(output, bytes.data() + offset, count);
        return true;
    }

    std::vector<uint8_t> bytes;
    uint64_t failAt = UINT64_MAX;
};

void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[offset + i] = (value >> (i * 8)) & 0xFF;
}

MemorySource source() {
    // Includes an odd-sized, padded metadata chunk before fmt.
    MemorySource result;
    result.bytes = {
        'R','I','F','F', 0,0,0,0, 'W','A','V','E',
        'J','U','N','K', 1,0,0,0, 7,0,
        'f','m','t',' ', 16,0,0,0, 1,0, 1,0, 0x00,0x7d,0,0, 0x00,0xfa,0,0, 2,0, 16,0,
        'd','a','t','a', 8,0,0,0, 0x00,0x80, 0xff,0xff, 0x00,0x00, 0xff,0x7f
    };
    put32(result.bytes, 4, result.bytes.size() - 8);
    return result;
}

void expect(MemorySource input, WaveStatus expected, uint32_t capacity = 4) {
    std::array<int16_t, 4> output{};
    uint32_t frames = 99;
    assert(groove::loadWave(input, output.data(), capacity, frames) == expected);
    if (expected == WaveStatus::Ok) {
        assert(frames == 4);
        assert((output == std::array<int16_t, 4>{-32768, -1, 0, 32767}));
    } else {
        assert(frames == 0);
    }
}

} // namespace

int main(int argc, char** argv) {
    expect(source(), WaveStatus::Ok);
    expect(source(), WaveStatus::TooLong, 3);

    auto input = source();
    input.bytes[31] = 2;
    expect(input, WaveStatus::Unsupported);
    input = source();
    input.bytes[33] = 1;
    expect(input, WaveStatus::Unsupported);
    input = source();
    input.bytes.pop_back();
    expect(input, WaveStatus::Invalid);
    input = source();
    put32(input.bytes, 16, 0xffffffff);
    expect(input, WaveStatus::Invalid);
    input = source();
    put32(input.bytes, 50, 7);
    expect(input, WaveStatus::Invalid);
    input = source();
    std::rotate(input.bytes.begin() + 22, input.bytes.begin() + 46, input.bytes.end());
    expect(input, WaveStatus::Ok);
    input = source();
    input.failAt = 54;
    expect(input, WaveStatus::ReadError);

    std::array<int16_t, groove::kToneFrames> tone{};
    assert(groove::mixTestTone(tone.data(), tone.size()) == 0);
    assert(tone.front() == 0 && tone.back() == 0);
    const auto peak = *std::max_element(tone.begin(), tone.end());
    assert(peak > 4000 && peak <= 4800);

    if (argc == 2) {
        std::ifstream file(argv[1], std::ios::binary);
        assert(file);
        MemorySource fixture;
        fixture.bytes.assign(std::istreambuf_iterator<char>(file), {});
        std::vector<int16_t> pcm(groove::kWavCapacity);
        uint32_t frames = 0;
        assert(groove::loadWave(fixture, pcm.data(), pcm.size(), frames) == WaveStatus::Ok);
        assert(frames == 24000);
        assert(pcm[0] == 0 && pcm[frames - 1] == 0);
    }
    std::cout << "PCM tests passed\n";
}
