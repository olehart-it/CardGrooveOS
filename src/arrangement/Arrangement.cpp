#include "Arrangement.hpp"

#include <algorithm>

namespace groove {
Arrangement::Arrangement() {
    lanes[0].id = nextId_++;
}

int Arrangement::position(TrackId id) const {
    for (unsigned i = 0; i < count; ++i) if (lanes[i].id == id) return i;
    return -1;
}

bool Arrangement::insert(unsigned at, Kit& kit) {
    if (at > count || count >= kTracks) return false;
    for (unsigned i = count; i > at; --i) {
        lanes[i] = lanes[i - 1];
        kit.swapTracks(i, i - 1);
    }
    lanes[at] = Lane{};
    lanes[at].id = nextId_++;
    ++count;
    return true;
}

bool Arrangement::move(unsigned from, unsigned to, Kit& kit) {
    if (from >= count || to >= count || from == to) return false;
    while (from != to) {
        const unsigned neighbor = from < to ? from + 1 : from - 1;
        std::swap(lanes[from], lanes[neighbor]);
        kit.swapTracks(from, neighbor);
        from = neighbor;
    }
    return true;
}

bool Arrangement::remove(unsigned at, Kit& kit) {
    if (at >= count) return false;
    kit.drop(at);
    for (unsigned i = at; i + 1 < count; ++i) {
        lanes[i] = lanes[i + 1];
        kit.swapTracks(i, i + 1);
    }
    lanes[--count] = Lane{};
    if (!count) insert(0, kit);
    return true;
}

Pattern Arrangement::pattern(bool play) const {
    Pattern result;
    result.steps.fill(0);
    result.following = {};
    result.gain.fill(0);
    result.barCount = kReleaseBars;
    result.bpm = bpm;
    result.swing = swing;
    result.master = master;
    result.playing = play;
    for (unsigned t = 0; t < count; ++t) {
        for (unsigned b = 0; b < kReleaseBars; ++b) result.bar(b)[t] = lanes[t].steps[b];
        result.gain[t] = lanes[t].volume;
        if (lanes[t].binding.mode == SampleMode::Stream) result.streamed |= 1u << t;
    }
    return result;
}

} // namespace groove
