#include "audio/Groove.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <iostream>

using namespace groove;

namespace {

void checkKit() {
    Kit kit;
    std::array<int16_t, kMaxClipFrames> a, b;
    a.fill(1100);
    b.fill(2200);
    assert(kit.replace(0, a.data(), 320));
    assert(kit.replace(7, b.data(), 700));
    assert(kit.replace(3, a.data(), 500));
    assert(kit.replace(0, b.data(), 420));
    assert(kit.usedFrames() == 1620);
    auto samples = kit.views();
    assert(samples[0].frames == 420 && samples[0].data[419] == 2200);
    assert(samples[1].frames == 0);
    assert(samples[3].frames == 500 && samples[3].data[499] == 1100);
    assert(samples[7].frames == 700 && samples[7].data[699] == 2200);

    for (size_t t = 0; t < 7; ++t) assert(kit.replace(t, a.data(), 8090));
    assert(kit.usedFrames() == 57330);
    assert(!kit.replace(7, b.data(), 1000));
    assert(!kit.replace(8, b.data(), 500));
    assert(!kit.replace(0, a.data(), kMaxClipFrames + 1));
    samples = kit.views();
    assert(samples[7].frames == 700 && samples[7].data[699] == 2200);
}

void checkSequencer() {
    Pattern pattern;
    pattern.steps.fill(0);
    pattern.gain.fill(100);
    pattern.master = 100;
    pattern.playing = true;
    pattern.swing = 60;
    pattern.steps[0] = 1;
    pattern.steps[1] = 1;
    pattern.steps[7] = 1;

    std::array<int16_t, 9000> pcm{};
    std::array<int16_t, 64> clip;
    clip.fill(1000);
    Samples samples{};
    samples.fill(Sample{clip.data(), clip.size()});

    Groove engine;
    engine.render(pattern, samples, pcm.data(), 4800);
    assert(engine.currentStep() == 0 && pcm[32] == 2904);
    assert(pcm[200] == 0);
    pattern.steps[0] |= 1u << 1;
    engine.render(pattern, samples, pcm.data(), 3200);
    assert(engine.currentStep() == 1 && pcm[32] == 968);
    pattern.steps[0] |= 1u << 2;
    engine.render(pattern, samples, pcm.data(), 33);
    assert(engine.currentStep() == 2 && pcm[32] == 968);

    pattern.playing = false;
    engine.render(pattern, samples, pcm.data(), 256);
    assert(engine.currentStep() == -1 && !engine.hasVoices());
    assert(std::all_of(pcm.begin() + 32, pcm.begin() + 256, [](auto v) { return v == 0; }));

    pattern.playing = true;
    engine.render(pattern, samples, pcm.data(), 1);
    assert(engine.currentStep() == 0);
}

void checkFractionalTempo() {
    Pattern pattern;
    pattern.steps.fill(0);
    pattern.steps[0] = 1;
    pattern.playing = true;
    pattern.bpm = 137;
    pattern.swing = 63;
    Groove engine;
    Samples samples;
    std::array<int16_t, kBlockFrames> output;

    uint64_t cursor = 0;
    for (unsigned pair = 1; pair < 100; ++pair) {
        const uint64_t target = (960000ull * pair + pattern.bpm - 1) / pattern.bpm;
        while (cursor < target) {
            const size_t count = std::min<uint64_t>(target - cursor, output.size());
            engine.render(pattern, samples, output.data(), count);
            cursor += count;
        }
        assert(engine.currentStep() == static_cast<int>((2 * pair - 1) % kSteps));
    }
}

void checkLimiter() {
    Pattern pattern;
    pattern.gain.fill(100);
    pattern.master = 100;
    Groove engine;
    std::array<int16_t, 256> pcm{};
    std::array<int16_t, 128> clip;
    clip.fill(-32768);
    for (size_t i = 0; i < 24; ++i) engine.trigger(i % kTracks, {clip.data(), clip.size()});
    engine.render(pattern, {}, pcm.data(), pcm.size());
    assert(engine.limitedFrames() > 0);
    assert(pcm[32] < -32500 && pcm[32] > -32601);
    assert(pcm[0] == 0 && pcm[127] == 0 && pcm[128] == 0);
}

} // namespace

int main() {
    checkKit();
    checkSequencer();
    checkFractionalTempo();
    checkLimiter();
    std::cout << "Kit, step timing, live edits, stop and limiter tests passed\n";
}
