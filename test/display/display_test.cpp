#include "ui/Display.hpp"

#include <cassert>
#include <cstdlib>
#include <string>
#include <iostream>
#include <string_view>
#include <vector>

using namespace groove;
using namespace groove::ui;

namespace {

std::vector<uint16_t> reference(const Scene& scene) {
    M5Canvas frame(nullptr);
    frame.createSprite(width, height);
    frame.fillSprite(background);
    for (const auto& c : scene) {
        switch (c.shape) {
            case Shape::Fill: frame.fillRect(c.x, c.y, c.w, c.h, c.color); break;
            case Shape::Outline: frame.drawRect(c.x, c.y, c.w, c.h, c.color); break;
            case Shape::Text:
                frame.setTextColor(c.color);
                frame.setCursor(c.x, c.y);
                frame.print(scene.string(c));
                break;
        }
    }
    return frame.pixels;
}

void assertTextOnce(const Scene& scene, std::string_view text, int top, int bottom) {
    unsigned count = 0;
    for (const auto& c : scene) {
        if (c.shape != Shape::Text || text != scene.string(c)) continue;
        assert(c.y >= top && c.y + c.h <= bottom);
        ++count;
    }
    assert(count == 1);
}

} // namespace

int main() {
    Arrangement song;
    Kit kit;
    ViewData model;
    model.song = &song;
    Scene scene;
    Display display;
    auto& lcd = M5Cardputer.Display;
    assert(display.begin());

    unsigned frame = 0;
    const auto show = [&](std::initializer_list<int> expected = {}) {
        ++frame;
        lcd.submitted.clear();
        compose(model, scene);
        display.show(scene);
        const auto pixels = reference(scene);
        const auto difference = std::mismatch(lcd.pixels.begin(), lcd.pixels.end(), pixels.begin());
        if (difference.first != lcd.pixels.end()) {
            const auto index = difference.first - lcd.pixels.begin();
            std::cerr << "Framebuffer mismatch in frame " << frame << " at ("
                      << index % width << ", " << index / width << "): expected "
                      << *difference.second << ", received " << *difference.first << '\n';
            std::exit(1);
        }
        assert(display.changedBands() == lcd.submitted.size());
        if (expected.size()) {
            assert(lcd.submitted.size() == expected.size());
            unsigned i = 0;
            for (const auto top : expected) assert(lcd.submitted[i++].y == top);
        }
        int end = 0;
        for (const auto& t : lcd.submitted) {
            const auto band = std::find(bounds.begin(), bounds.end(), t.y);
            assert(t.y >= end && band != bounds.end() - 1 && band != bounds.end());
            assert(t.x == 0 && t.w == width && t.h == band[1] - t.y);
            assert(t.pixels == lcd.submitted.front().pixels);
            end = t.y + t.h;
        }
    };

    show({0, 18, 30, 42, 54, 66, 78, 90, 102, 114, 121});
    assertTextOnce(scene, "CARDGROOVE", 0, 18);
    assertTextOnce(scene, "1 NON", 18, 30);
    assertTextOnce(scene, "+", 30, 42);
    assertTextOnce(scene, "SEQUENCER", 121, 135);
    assertTextOnce(scene, "SAMPLER", 121, 135);
    assertTextOnce(scene, "LIBRARY", 121, 135);
    const auto idleTransactions = lcd.transactions;
    show();
    assert(lcd.submitted.empty() && lcd.transactions == idleTransactions);

    model.step = 5;
    show({18});
    model.adding = true;
    show({18, 30});
    model.adding = false;
    song.lanes[0].steps[0] = 0x1111;
    model.message = "PCM assigned";
    show({18, 30, 114, 121});
    model.message = "";
    for (unsigned track = 1; track < kTracks; ++track) {
        assert(song.insert(track, kit));
        song.lanes[track].steps[0] = 1u << track;
        song.lanes[track].steps[2] = 1u << (track + 1);
    }
    show();
    for (unsigned track = 0; track < kTracks; ++track) {
        const auto name = std::to_string(track + 1) + " NON";
        assertTextOnce(scene, name, 18 + 12 * track, 30 + 12 * track);
    }
    for (const auto& c : scene) assert(c.shape != Shape::Text || std::string_view(scene.string(c)) != "+");

    model.playing = true;
    for (int position = 0; position < 16; ++position) {
        model.position = position;
        show();
    }
    model.bar = 2;
    model.position = 32;
    show();
    model.step = 12;
    model.track = 4;
    show({18, 66});
    model.overlay = Overlay::Menu;
    model.overlayTitle = "TRACK";
    model.options = {"Select sample", "Rename track", "Move up", "Move down", "Save MIDI", "Delete track"};
    model.optionCount = model.options.size();
    const auto beforeMenu = lcd.pixels;
    show();
    assert(lcd.submitted.front().y != 0 && lcd.submitted.back().y != 121);
    model.optionCursor = 5;
    show();
    model.overlay = Overlay::None;
    show();
    assert(lcd.pixels == beforeMenu);

    model.tab = Tab::Library;
    model.rows = 3;
    model.files = {{{"Recordings", true}, {"Samples", true}, {"Browse SD", true}}};
    show();
    model.fileCursor = 2;
    show();
    model.tab = Tab::Sampler;
    model.playing = false;
    model.recording = true;
    model.durationMs = 100;
    Envelope wave;
    std::array<int16_t, 228> pcm;
    pcm.fill(24000);
    wave.build(pcm.data(), pcm.size());
    model.rawFrames = pcm.size();
    model.waveform = &wave;
    show();
    for (unsigned i = 2; i < 25; ++i) {
        model.durationMs = i * 100;
        show({18});
        model.rmsDb = -30 + (i % 10);
        show({30});
    }
    model.recording = false;
    model.previewing = true;
    model.inMs = 120;
    model.outMs = 1200;
    model.inFrame = 25;
    model.outFrame = 192;
    show();
    show();
    assert(lcd.submitted.empty());
    const auto beforeTrim = lcd.pixels;
    model.overlay = Overlay::Trim;
    show();
    model.inFrame = 35;
    model.trimOut = true;
    show();
    model.overlay = Overlay::None;
    model.inFrame = 25;
    show();
    assert(lcd.pixels == beforeTrim);
    model.tab = Tab::Sequencer;
    show();
    std::cout << "Deferred DMA, exact band heights and complete framebuffer parity passed\n";
}
