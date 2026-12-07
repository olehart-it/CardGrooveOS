#include "audio/SampleManager.hpp"
#include "audio/StreamBuffer.hpp"
#include "audio/Groove.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstring>
#include <functional>
#include <iostream>
#include <thread>

using namespace groove;

namespace {

class TestWave final : public WaveSource {
public:
    TestWave(uint32_t rate, uint32_t frames, uint8_t channels = 1)
        : length_(frames), channels_(channels) {
        writeWaveHeader(header_, rate, frames * channels);
        put(22, channels);
        put(24, rate);
        put(28, rate * channels * 2);
        put(32, (16u << 16) | (channels * 2));
    }

    uint64_t size() const override { return sizeof(header_) + uint64_t{length_} * channels_ * 2; }

    static int amplitude(uint32_t frame) {
        return 6000 + (frame % 641) * 12;
    }

    bool readAt(uint64_t offset, uint8_t* output, size_t count) override {
        if (offset > size() || count > size() - offset || offset >= failAt) return false;
        if (onRead && offset >= 44 + StreamBuffer::attackFrames * channels_ * 2) {
            auto callback = std::move(onRead);
            callback();
        }
        for (size_t i = 0; i < count; ++i) {
            const uint64_t at = offset + i;
            if (at < sizeof(header_)) {
                output[i] = header_[at];
            } else {
                const auto word = (at - sizeof(header_)) / 2;
                const int delta = channels_ == 2 ? (word % 2 ? 500 : -500) : 0;
                const auto pcm = amplitude(word / channels_) + delta;
                output[i] = pcm >> ((at & 1) * 8);
            }
        }
        return true;
    }

    std::function<void()> onRead;
    uint64_t failAt = UINT64_MAX;

private:
    void put(unsigned at, uint32_t v) {
        for (unsigned i = 0; i < 4; ++i) header_[at + i] = v >> (i * 8);
    }

    uint32_t length_;
    uint8_t channels_;
    uint8_t header_[44]{};
};

WaveInfo configure(StreamBuffer& buffer, TestWave& wave, int16_t* attack) {
    WaveInfo info;
    assert(inspectWave(wave, info) == WaveStatus::Ok);
    assert(readWaveFrames(wave, info, 0, std::min(info.frames, StreamBuffer::attackFrames), attack) == WaveStatus::Ok);
    buffer.configure(info, attack);
    return info;
}

void fill(StreamBuffer& buffer, WaveSource* source) {
    for (unsigned i = 0; i < 2 && buffer.needsData(); ++i)
        buffer.fill(source);
}

void fullPreview(uint32_t seconds, uint32_t rate, uint8_t channels) {
    TestWave wave(rate, seconds * rate, channels);
    StreamBuffer buffer;
    std::array<int16_t, StreamBuffer::attackFrames> attack;
    const auto info = configure(buffer, wave, attack.data());
    Groove mixer(&buffer);
    assert(mixer.previewStream());
    Pattern p;
    p.master = 100;
    std::array<int16_t, kBlockFrames> output;
    unsigned lastAudible = 0;
    const uint32_t duration = seconds * kSampleRate;
    const uint32_t increment = (uint64_t{rate} << 16) / kSampleRate;
    uint32_t rendered = 0;
    uint64_t totalUs = 0;
    uint64_t peakUs = 0;
    while (mixer.hasVoices() && rendered < duration + kBlockFrames) {
        fill(buffer, &wave);
        const auto begin = std::chrono::steady_clock::now();
        mixer.render(p, {}, output.data(), output.size());
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - begin).count();
        const auto elapsed = static_cast<uint64_t>(us);
        totalUs += elapsed;
        peakUs = std::max(peakUs, elapsed);
        for (unsigned i = 0; i < output.size(); ++i) {
            const auto n = rendered + i;
            const uint64_t pos = uint64_t{n} * increment;
            const uint32_t frame = pos >> 16;
            if (output[i]) lastAudible = n;
            if (frame >= 32 && frame < info.frames - 32) {
                const auto pcm = TestWave::amplitude(frame);
                const auto next = TestWave::amplitude(frame + 1);
                const auto shifted = pcm + (next - pcm) * static_cast<int>((pos & 65535) >> 1) / 32768;
                assert(output[i] == shifted);
            } else if (frame >= info.frames) assert(output[i] == 0);
        }
        rendered += kBlockFrames;
    }
    assert(!mixer.hasVoices() && !buffer.active() && !buffer.fault() && !buffer.underruns());
    assert(lastAudible < duration && lastAudible >= duration - 8);
    std::cout << seconds << " s preview to EOF, " << rate << " Hz / " << unsigned(channels)
              << " ch: no drops, render avg " << totalUs / double(rendered / kBlockFrames)
              << " us / max " << peakUs << " us on host\n";
}

void audioFailures() {
    TestWave wave(32000, 70000);
    StreamBuffer buffer;
    std::array<int16_t, StreamBuffer::attackFrames> attack;
    configure(buffer, wave, attack.data());
    assert(buffer.restart());
    wave.onRead = [&] { assert(buffer.restart()); };
    assert(buffer.fill(&wave) == StreamBuffer::Fill::Discarded);
    int32_t pcm = 0;
    assert(buffer.sample(63, 0, pcm) && pcm == TestWave::amplitude(63));
    assert(!buffer.sample(StreamBuffer::attackFrames, 0, pcm));
    assert(!buffer.sample(StreamBuffer::attackFrames, 0, pcm) && buffer.underruns() == 1);
    assert(buffer.fill(&wave) == StreamBuffer::Fill::Ready);
    assert(buffer.sample(StreamBuffer::attackFrames, 0, pcm) &&
           pcm == TestWave::amplitude(StreamBuffer::attackFrames));
    wave.failAt = 44 + StreamBuffer::attackFrames * 2 + StreamBuffer::blockFrames * 2;
    assert(buffer.fill(&wave) == StreamBuffer::Fill::Error);
    assert(buffer.fault() && !buffer.restart());
    wave.failAt = UINT64_MAX;
    configure(buffer, wave, attack.data());
    assert(buffer.restart());
    assert(buffer.fill(nullptr) == StreamBuffer::Fill::Error);
    assert(buffer.fault() && !buffer.restart());
}

void hybrid() {
    TestWave ram(32000, 5600);
    TestWave otherRam(16000, 38000);
    TestWave poolOverflow(32000, 20000);
    TestWave music(32000, 320000);
    TestWave otherLong(32000, 640000);
    TestWave broken(32000, 640000);
    broken.failAt = 44;
    Arrangement song;
    Kit kit;
    SampleManager manager;
    std::array<int16_t, kMaxClipFrames> scratch;
    const auto bind = [&](size_t track, const char* path, WaveSource* wave, bool streaming = true) {
        return manager.assign(song, kit, song.lanes[track].id, path, wave, scratch.data(), scratch.size(), streaming);
    };
    for (unsigned t = 1; t < kTracks; ++t) assert(song.insert(t, kit));
    assert(bind(0, "/Samples/long.wav", &music).binding.mode == SampleMode::Stream);
    assert(bind(1, "/Samples/long.wav", &music).binding.id == song.lanes[0].binding.id);
    assert(bind(2, "/Samples/kick.wav", &ram).binding.mode == SampleMode::Ram);
    for (unsigned i = 3; i < kTracks - 1; ++i) {
        assert(bind(i, "/Samples/kick.wav", &ram).binding.id == song.lanes[2].binding.id);
        assert(kit.views()[i].data == kit.views()[2].data);
    }
    assert(bind(7, "/Recordings/take.wav", &otherRam).binding.mode == SampleMode::Ram);
    assert(kit.usedFrames() == 43600);
    assert(bind(3, "/Samples/full.wav", &poolOverflow, false).status == Assignment::PoolFull);
    assert(bind(3, "/Samples/full.wav", &poolOverflow).status == Assignment::StreamBusy);
    assert(bind(4, "/Samples/other.wav", &otherLong).status == Assignment::StreamBusy);
    assert(bind(2, "/Samples/kick.wav", nullptr).status == Assignment::ReadError);
    const auto id = song.lanes[0].binding.id;
    assert(song.remove(1, kit));
    assert(bind(0, "/Samples/broken.wav", &broken).status == Assignment::ReadError);
    assert(song.lanes[0].binding.id == id && !std::strcmp(song.lanes[0].source, "/Samples/long.wav"));
    assert(bind(0, "/Samples/long.wav", &music).binding.id == id);
    assert(song.insert(1, kit));
    assert(bind(1, "/Samples/long.wav", &music).binding.id == id);
    assert(song.lanes[1].binding.durationMs() == 10000);
    assert(song.move(1, 0, kit));
    assert(song.lanes[0].binding.id == id && kit.usedFrames() == 43600);

    StreamBuffer buffer;
    buffer.configure(song.lanes[0].binding.wave, manager.streamAttack());
    auto pattern = song.pattern(true);
    pattern.steps.fill(0x1111);
    pattern.bpm = 120;
    pattern.swing = 61;
    auto views = kit.views();
    for (unsigned t = 0; t < kTracks; ++t) views[t].streamed = pattern.streamed & (1u << t);
    Groove mix(&buffer), onlyRam;
    auto ramPattern = pattern;
    ramPattern.steps[0] = ramPattern.steps[1] = 0;
    std::array<int16_t, kBlockFrames> actual, comparison;
    unsigned difference = 0;
    for (unsigned i = 0; i < 290; ++i) {
        fill(buffer, &music);
        if (i == 60) { pattern.bpm = ramPattern.bpm = 163; pattern.master = ramPattern.master = 40; }
        if (i == 100) { pattern.gain[2] = ramPattern.gain[2] = 10; }
        mix.render(pattern, views, actual.data(), actual.size());
        onlyRam.render(ramPattern, kit.views(), comparison.data(), comparison.size());
        difference += actual != comparison;
    }
    assert(difference > 100 && mix.started(0) >= 3 && !mix.started(1));
    assert(mix.started(2) >= 3 && mix.started(7) >= 3 && buffer.active());
    assert(buffer.underruns() == 0);
    music.failAt = 44 + StreamBuffer::attackFrames * 2;
    for (unsigned i = 0; i < 100 && !buffer.fault(); ++i) {
        fill(buffer, &music);
        mix.render(pattern, views, actual.data(), actual.size());
    }
    assert(buffer.fault());
    mix.render(pattern, views, actual.data(), actual.size());
    assert(!mix.streamPlaying() && mix.voiceCount());
    pattern.playing = false;
    mix.render(pattern, views, actual.data(), actual.size());
    assert(!mix.streamPlaying() && !mix.voiceCount());

    assert(song.remove(1, kit) && song.remove(0, kit));
    // A short valid file uses the stream when the resident pool cannot fit it.
    assert(bind(0, "/Samples/fallback.wav", &poolOverflow).binding.mode == SampleMode::Stream);
    for (unsigned i = 0; i < 1000; ++i) {
        assert(song.remove(0, kit) && song.insert(0, kit));
        assert(bind(0, "/Samples/fallback.wav", &poolOverflow).status == Assignment::Ok);
        assert(kit.usedFrames() == 43600);
    }
}

void threadedRestart() {
    TestWave wave(32000, 100000);
    StreamBuffer buffer;
    std::array<int16_t, StreamBuffer::attackFrames> attack;
    configure(buffer, wave, attack.data());
    std::atomic<bool> done{false};
    std::thread reader([&] {
        while (!done.load()) {
            fill(buffer, &wave);
            std::this_thread::yield();
        }
    });
    for (unsigned loop = 0; loop < 300; ++loop) {
        assert(buffer.restart());
        for (unsigned i = 0; i < 6000; ++i) {
            int32_t pcm = 0;
            unsigned delay = 0;
            while (!buffer.sample(i, 0, pcm)) {
                assert(!buffer.fault() && ++delay < 100000);
                std::this_thread::yield();
            }
            assert(pcm == TestWave::amplitude(i));
        }
    }
    buffer.stop();
    done.store(true);
    reader.join();
}

} // namespace

int main() {
    fullPreview(10, 8000, 1);
    fullPreview(30, 32000, 1);
    fullPreview(60, 48000, 2);
    audioFailures();
    hybrid();
    threadedRestart();
    std::cout << "8 tracks, RAM+STREAM, restart, starvation/recovery, read failures, shared IDs,"
                 " exhausted resources and 1000 housekeeping cycles passed\n";
}
