#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "../arrangement/Arrangement.hpp"
#include "../audio/Envelope.hpp"
#include "Theme.hpp"

namespace groove::ui {

constexpr int width = 240;
constexpr int height = 135;
constexpr std::array<int, 12> bounds{0, 18, 30, 42, 54, 66, 78, 90, 102, 114, 121, 135};
constexpr int maxBandHeight() {
    int tallest = 0;
    for (size_t i = 1; i < bounds.size(); ++i) {
        const int span = bounds[i] - bounds[i - 1];
        if (span > tallest) tallest = span;
    }
    return tallest;
}
static_assert(bounds.front() == 0 && bounds.back() == height);

enum class Shape : uint8_t { Fill, Outline, Text };
enum class Tab : uint8_t { Sequencer, Sampler, Library };
enum class Overlay : uint8_t { None, Menu, Text, Confirm, Help, Diagnostics, Adjust, Trim };

struct Command {
    int16_t x, y, w, h;
    uint16_t color, stringAt;
    Shape shape;

    bool intersectsRows(int top, int bottom) const {
        return y < bottom && y + h > top;
    }
};

class Scene {
public:
    void clear() { count_ = written_ = 0; }
    void fill(int x, int y, int w, int h, uint16_t color);
    void outline(int x, int y, int w, int h, uint16_t color);
    void text(int x, int y, const char* text, uint16_t color = primary);
    const char* string(const Command& command) const { return pool_.data() + command.stringAt; }
    const Command* begin() const { return commands_.data(); }
    const Command* end() const { return commands_.data() + count_; }
    uint64_t bandHash(unsigned band) const;

private:
    void push(int x, int y, int w, int h, uint16_t color, Shape shape, unsigned offset = 0);
    std::array<Command, 290> commands_{};
    std::array<char, 1900> pool_{};
    size_t count_ = 0, written_ = 0;
};

struct Row {
    const char* label = "";
    bool directory = false;
    uint16_t color = accent;
};

struct ViewData {
    const Arrangement* song = nullptr;
    Tab tab = Tab::Sequencer;
    Overlay overlay = Overlay::None;
    bool playing = false, mounted = false, adding = false;
    unsigned track = 0, step = 0, bar = 0;
    int position = -1;
    const char* message = "";
    bool warning = false;
    const char* fileName = "NO TAKE";
    const Envelope* waveform = nullptr;
    uint32_t rawFrames = 0, inFrame = 0, outFrame = 0, rate = 32000;
    bool trimOut = false;
    uint32_t durationMs = 0, inMs = 0, outMs = 0;
    int peakDb = -90, rmsDb = -90, pga = 12;
    bool recording = false, previewing = false, clip = false;
    unsigned samplerCursor = 0;
    const char* folder = "/CardGroove/";
    std::array<Row, 4> files{};
    unsigned rows = 0, fileCursor = 0;
    const char* metadata = "";
    const char* overlayTitle = "";
    std::array<const char*, 6> options{};
    unsigned optionCount = 0, optionCursor = 0;
    uint8_t warningOptions = 0;
    const char* input = "";
};

void compose(const ViewData& model, Scene& scene);

} // namespace groove::ui
