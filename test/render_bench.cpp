#include "audio/Groove.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
using namespace groove;

int main() {
    using Clock = std::chrono::steady_clock;
    static const auto pcm = [] {
        std::array<int16_t, 32000> data{};
        for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<int16_t>((i % 97) * 470 - 21000);
        return data;
    }();
    Samples samples;
    samples.fill({pcm.data(), pcm.size(), 32000});
    Pattern settings;
    settings.playing = true;
    settings.steps.fill(0xffff);
    settings.bpm = 240;
    settings.gain.fill(100);
    settings.master = 100;
    Groove engine;
    std::array<int16_t, kBlockFrames> out{};
    for (int i = 0; i < 24; ++i) engine.trigger(i % kTracks, samples[i % kTracks]);
    constexpr int blocks = 22500;
    double maxUs = 0;
    double totalUs = 0;
    unsigned full = 0;
    unsigned samplesUsed = 0;
    for (int i = 0; i < blocks; ++i) {
        const auto from = Clock::now();
        engine.render(settings, samples, out.data(), out.size());
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - from).count();
        maxUs = std::max(maxUs, us);
        totalUs += us;
        full += engine.voiceCount() == 24;
        samplesUsed += out[i % out.size()] != 0;
    }
    if (full < blocks * 9 / 10 || samplesUsed == 0 || !engine.limitedFrames()) return 1;
    std::cout << blocks << " blocks (180 s audio), full polyphony " << full
              << ", avg " << totalUs / blocks << " us, worst " << maxUs
              << " us, limited " << engine.limitedFrames() << " frames\n";
}
