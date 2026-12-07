#include "ui/Scene.hpp"
#include <cassert>
#include <iostream>

using namespace groove;
using namespace groove::ui;

int main() {
    Arrangement song;
    ViewData view;
    Scene seq, next;
    view.song = &song;
    compose(view, seq);
    compose(view, next);
    for (unsigned i = 0; i + 1 < bounds.size(); ++i) assert(seq.bandHash(i) == next.bandHash(i));
    song.lanes[0].steps[0] = 1;
    compose(view, next);
    for (unsigned i = 0; i + 1 < bounds.size(); ++i)
        assert((seq.bandHash(i) != next.bandHash(i)) == (i == 1));

    Scene capture, timer, level;
    Envelope wave;
    std::array<int16_t, 163> pcm;
    pcm.fill(10000);
    wave.build(pcm.data(), pcm.size());
    view.rawFrames = pcm.size();
    view.tab = Tab::Sampler;
    view.recording = true;
    view.durationMs = 100;
    view.waveform = &wave;
    compose(view, capture);
    view.durationMs = 200;
    compose(view, timer);
    for (unsigned i = 0; i + 1 < bounds.size(); ++i)
        assert((capture.bandHash(i) != timer.bandHash(i)) == (i == 1));
    view.rmsDb = -18;
    compose(view, level);
    for (unsigned i = 0; i + 1 < bounds.size(); ++i)
        assert((timer.bandHash(i) != level.bandHash(i)) == (i == 2));

    view.overlay = Overlay::Help;
    view.overlayTitle = "KEYBOARD HELP";
    compose(view, level);
    assert(timer.bandHash(0) == level.bandHash(0));
    assert(timer.bandHash(bounds.size() - 2) == level.bandHash(bounds.size() - 2));
    ViewData edit = view;
    edit.recording = false;
    edit.overlay = Overlay::Trim;
    edit.rawFrames = pcm.size();
    edit.inFrame = 20;
    edit.outFrame = 140;
    edit.inMs = 20;
    edit.outMs = 140;
    compose(edit, capture);
    edit.trimOut = true;
    edit.outFrame = 130;
    edit.outMs = 130;
    compose(edit, level);
    assert(capture.bandHash(0) == level.bandHash(0));
    assert(capture.bandHash(bounds.size() - 2) == level.bandHash(bounds.size() - 2));
    assert(capture.bandHash(5) != level.bandHash(5));
    std::cout << "Fixed view boundaries, idle stability, one-row step edit and independent timer/meter passed\n";
}
