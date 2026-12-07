#include "ui/Scene.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#define PROGMEM
#include "glcdfont.h"

using namespace groove;
using namespace groove::ui;

namespace {

using Pixels = std::array<uint16_t, width * height>;

void pixel(Pixels& pixels, int x, int y, uint16_t color) {
    if (x >= 0 && x < width && y >= 0 && y < height) pixels[y * width + x] = color;
}

void raster(const ViewData& model, const std::string& path) {
    Scene scene;
    compose(model, scene);
    Pixels pixels;
    pixels.fill(background);
    for (const auto& command : scene) {
        const auto color = command.color;
        if (command.shape == Shape::Text) {
            unsigned x = command.x;
            const auto* c = reinterpret_cast<const unsigned char*>(scene.string(command));
            for (; *c; ++c, x += 6)
                for (unsigned column = 0; column < 5; ++column)
                    for (int row = 0; row < 8; ++row)
                        if (font[5 * *c + column] & (1u << row))
                            pixel(pixels, x + column, command.y + row, color);
        } else {
            for (int y = 0; y < command.h; ++y)
                for (int x = 0; x < command.w; ++x)
                    if (command.shape == Shape::Fill || x == 0 || y == 0 ||
                        x == command.w - 1 || y == command.h - 1)
                        pixel(pixels, command.x + x, command.y + y, color);
        }
    }

    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << width << " " << height << "\n255\n";
    for (const uint16_t value : pixels) {
        const auto r = (value >> 11) & 31;
        const auto g = (value >> 5) & 63;
        const auto b = value & 31;
        const char rgb[]{static_cast<char>((r << 3) | (r >> 2)),
                         static_cast<char>((g << 2) | (g >> 4)),
                         static_cast<char>((b << 3) | (b >> 2))};
        out.write(rgb, 3);
    }
    assert(out);
}

} // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::string dir = std::string(argv[1]) + "/";
    Arrangement song;
    ViewData view;
    view.song = &song;
    view.mounted = true;
    raster(view, dir + "seq-start.ppm");

    Kit kit;
    constexpr const char* names[]{"KIK", "SNR", "CLP", "CHH", "OHH", "PRC", "TOM", "BAS"};
    constexpr uint16_t masks[]{0x1111,0x1010,0x1000,0x5555,0x4040,0x0828,0x8000,0x0105};
    for (unsigned i = 0; i < kTracks; ++i) {
        if (i) song.insert(i, kit);
        std::strcpy(song.lanes[i].name, names[i]);
        song.lanes[i].steps[0] = masks[i];
        song.lanes[i].volume = 60 + (i * 3);
    }
    view.track = 2;
    view.step = 4;
    view.playing = true;
    view.position = 10;
    raster(view, dir + "seq-eight.ppm");

    view.tab = Tab::Sampler;
    view.playing = false;
    view.fileName = "REC_0001.WAV";
    view.durationMs = 2500;
    view.inMs = 180;
    view.outMs = 2040;
    view.pga = 12;
    view.peakDb = -8;
    view.rmsDb = -23;
    view.samplerCursor = 2;
    Envelope wave;
    wave.scale = 24000;
    for (unsigned i = 0; i < wave.bins.size(); ++i) {
        const double bin = i * 0.51;
        const auto impulse = [&](double center, double width) {
            const double x = (bin - center) / width;
            return std::exp(-x * x);
        };
        const auto top = static_cast<int16_t>(900 + (0.25 + 0.75 * std::abs(std::sin(i * 2.1))) *
            (21600 * impulse(31, 11) + 18800 * impulse(56, 9) + 15200 * impulse(80, 8)));
        wave.bins[i] = {static_cast<int16_t>(-top * (65 + i % 36) / 100), top};
    }
    view.waveform = &wave;
    view.rawFrames = 40000;
    view.rate = 16000;
    view.inFrame = 2880;
    view.outFrame = 32640;
    raster(view, dir + "sampler.ppm");

    view.overlay = Overlay::Trim;
    view.trimOut = true;
    raster(view, dir + "trim.ppm");
    view.overlay = Overlay::None;
    view.tab = Tab::Library;
    view.folder = "/CardGroove/";
    view.rows = 4;
    view.files = {{{"Projects", true, amber}, {"Recordings", true, red}, {"Samples", true, mint}, {"Browse SD", true, accent}}};
    view.fileCursor = 1;
    raster(view, dir + "library.ppm");
    view.folder = "/CardGroove/Projects/";
    view.fileCursor = 1;
    view.files = {{{"+ New Project", false}, {"Beat_001", false}, {"Beat_002", false}, {"Bus Session", false}}};
    raster(view, dir + "projects.ppm");

    view.folder = "/CardGroove/Projects/";
    view.files = {{{"+ New Project", false}, {"Beat_001", false}, {"Beat_002", false}, {"Bus Session", false}}};
    raster(view, dir + "projects.ppm");

    view.tab = Tab::Sequencer;
    view.overlay = Overlay::Menu;
    view.overlayTitle = "TRACK 03 / CLP";
    view.options = {"Move up", "Move down", "Save MIDI", "Save WAV", "Save Project As", "Delete track"};
    view.optionCount = 6;
    view.optionCursor = 3;
    view.warningOptions = 1u << 5;
    raster(view, dir + "track-menu.ppm");

    view.overlay = Overlay::Text;
    view.overlayTitle = "SAVE PROJECT AS";
    view.input = "Bus Session";
    raster(view, dir + "save-project.ppm");

    view.overlay = Overlay::Help;
    view.overlayTitle = "KEYBOARD HELP";
    view.options = {"Space    Play / Stop", "K / L    Track volume - / +", "N / M    Previous / Next tab",
                    "Tab      Keyboard Help", "Del      Back / Close", "Fn+L     Return to M5Launcher"};
    view.optionCount = 6;
    view.optionCursor = 5;
    view.warningOptions = 0;
    raster(view, dir + "help.ppm");
}
