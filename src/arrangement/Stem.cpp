#include "Stem.hpp"

#include <algorithm>

namespace groove {

uint32_t stemFrames(const Pattern& pattern) {
    const unsigned bars = __builtin_popcount(pattern.occupiedBars());
    const uint32_t bpm = std::clamp<uint16_t>(pattern.bpm, 40, 240);
    return (bars * 240u * kSampleRate + bpm - 1) / bpm;
}

StemResult renderStem(Pattern pattern, unsigned track, Sample sample, StreamBuffer* stream,
                      WaveSource* file, StemSink output, void* context) {
    const auto count = stemFrames(pattern);
    if (!count || track >= kTracks) return StemResult::Empty;
    bool hasNotes = false;
    for (unsigned b = 0; b < std::min<size_t>(pattern.barCount, kMaxBars); ++b) {
        hasNotes |= pattern.bar(b)[track] != 0;
    }
    if (hasNotes && (sample.streamed ? !stream || !file : !sample.data || !sample.frames))
        return StemResult::Missing;
    pattern.audible = 1u << track;
    pattern.playing = true;
    Samples views{};
    views[track] = sample;
    Groove mixer(stream);
    int16_t block[kBlockFrames];
    const auto initialUnderruns = stream ? stream->underruns() : 0;
    for (uint32_t at = 0; at < count;) {
        if (stream) {
            for (unsigned i = 0; i < 2 && stream->needsData(); ++i) {
                if (stream->fill(file) == StreamBuffer::Fill::Error) return StemResult::Source;
            }
        }
        const unsigned n = std::min<unsigned>(kBlockFrames, count - at);
        mixer.render(pattern, views, block, n);
        if (stream && (stream->fault() || stream->underruns() != initialUnderruns)) return StemResult::Source;
        for (unsigned i = 0; i < n; ++i) {
            const unsigned left = count - 1 - (at + i);
            if (left < 32) block[i] = static_cast<int32_t>(block[i]) * left / 32;
        }
        if (!output(context, block, n)) return StemResult::Write;
        at += n;
    }
    return StemResult::Ok;
}

} // namespace groove
