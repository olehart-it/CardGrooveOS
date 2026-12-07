#include "arrangement/Arrangement.hpp"
#include "arrangement/Midi.hpp"
#include "audio/SampleManager.hpp"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using namespace groove;

namespace {
class Memory final : public WaveSource {
public:
    explicit Memory(const char* path) {
        std::ifstream in(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), {});
    }

    Memory(uint32_t rate, uint32_t frames, int16_t amplitude) : bytes(44 + 2 * frames) {
        uint8_t header[44];
        writeWaveHeader(header, rate, frames);
        std::memcpy(bytes.data(), header, sizeof(header));
        for (size_t i = 44; i < bytes.size(); i += 2) {
            bytes[i] = amplitude;
            bytes[i + 1] = static_cast<uint16_t>(amplitude) >> 8;
        }
    }

    uint64_t size() const override { return bytes.size(); }

    bool readAt(uint64_t at, uint8_t* output, size_t count) override {
        if (at > bytes.size() || count > bytes.size() - at) return false;
        std::memcpy(output, bytes.data() + at, count);
        return true;
    }

    std::vector<uint8_t> bytes;
};
}

int main(int argc, char** argv) {
    assert(argc == 4);
    Memory kick(argv[1]);
    Memory recorded(16000, 38000, 10000);
    Memory tooLarge(32000, 41000, 9000);
    Memory overBudget(32000, 40000, 8000);
    Arrangement song;
    Kit kit;
    SampleManager manager;
    std::array<int16_t, kMaxClipFrames> scratch{};
    assert(song.count == 1 && song.lanes[0].volume == 50 && !song.pattern(true).occupiedBars());
    const auto a = song.lanes[0].id;
    const auto bind = [&](TrackId id, const char* name, WaveSource* wave) {
        return manager.assign(song, kit, id, name, wave, scratch.data(), scratch.size(), false).status;
    };
    assert(bind(a, "/CardGroove/Samples/KICK.WAV", &kick) == Assignment::Ok);
    song.lanes[0].steps[0] = (1 << 1) | (1 << 15);
    assert(song.insert(0, kit) && song.position(a) == 1);
    const auto b = song.lanes[0].id;
    assert(bind(b, "/CardGroove/Recordings/REC_0001.wav", &recorded) == Assignment::Ok);
    song.lanes[0].steps[2] = 1;
    assert(song.insert(2, kit));
    const auto c = song.lanes[2].id;
    assert(bind(c, "/CardGroove/Samples/KICK.WAV", &kick) == Assignment::Ok);
    assert(kit.usedFrames() == 43600 && kit.views()[1].data == kit.views()[2].data);
    assert(bind(a, "/CardGroove/Samples/long.wav", &tooLarge) == Assignment::StreamUnavailable);
    assert(bind(a, "/CardGroove/Samples/full.wav", &overBudget) == Assignment::PoolFull);
    Memory corrupt = kick;
    corrupt.bytes.resize(20);
    assert(bind(a, "/CardGroove/Samples/corrupt.wav", &corrupt) == Assignment::Invalid);
    assert(!std::strcmp(song.lanes[song.position(a)].source, "/CardGroove/Samples/KICK.WAV"));
    assert(song.move(1, 0, kit));
    assert(song.remove(2, kit) && song.position(a) == 0 && kit.views()[0].frames == 5600);
    assert(bind(c, "/CardGroove/Samples/KICK.WAV", &kick) == Assignment::MissingTrack);
    song.bpm = 120;
    song.swing = 60;
    const auto pattern = song.pattern(true);
    assert(pattern.occupiedBars() == 5);
    Groove renderer;
    std::vector<int16_t> pcm(128000);
    renderer.render(pattern, kit.views(), pcm.data(), pcm.size());
    assert(renderer.currentBar() == 2 && renderer.started(0) == 2 && renderer.started(1) == 1);
    assert(renderer.missing(0) == 0 && renderer.missing(1) == 0);
    assert(std::all_of(pcm.begin(), pcm.begin() + 4800, [](auto v) { return v == 0; }));
    assert(std::any_of(pcm.begin() + 4800, pcm.begin() + 6000, [](auto v) { return v != 0; }));
    assert(std::any_of(pcm.begin() + 64000, pcm.begin() + 66000, [](auto v) { return v != 0; }));

    uint8_t bytes[kMidiCapacity];
    for (unsigned track = 0; track < 2; ++track) {
        const auto count = encodeMidi(pattern, track, bytes);
        std::ofstream out(argv[2 + track], std::ios::binary);
        assert(out.write(reinterpret_cast<char*>(bytes), count));
    }

    for (unsigned i = 0; i < 1000; ++i) {
        assert(song.insert(1, kit));
        assert(bind(song.lanes[1].id, "/CardGroove/Samples/KICK.WAV", &kick) == Assignment::Ok);
        assert(song.remove(1, kit));
        assert(kit.usedFrames() == 43600);
    }
    std::cout << "WAV -> PCM -> stable track after move/delete -> triggered mix; failure/alias/bar tests passed\n";
}
