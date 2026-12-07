#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <vector>

namespace lgfx {
enum Depth { rgb565_2Byte };
using swap565_t = uint16_t;
namespace fonts { inline constexpr int Font0 = 0; }
}

class FakeLcd {
public:
    struct Transfer {
        int x, y, w, h;
        const uint16_t* pixels;
    };

    std::vector<uint16_t> pixels = std::vector<uint16_t>(240 * 135);
    std::vector<Transfer> submitted;
    unsigned transactions = 0;

    void startWrite() {
        assert(!open_);
        open_ = true;
        ++transactions;
    }
    void endWrite() {
        assert(open_);
        waitDMA();
        open_ = false;
    }
    void setClipRect(int x, int y, int w, int h) {
        assert(x == 0 && w == 240);
        top_ = y;
        bottom_ = y + h;
    }
    void clearClipRect() { setClipRect(0, 0, 240, 135); }
    void pushImageDMA(int x, int y, int w, int h, const uint16_t* source) {
        assert(open_ && x == 0 && w == 240 && y >= top_ && y < bottom_);
        // Like the SPI path, finish the prior DMA before programming a new window.
        // Delay reading the source until then, or until the caller waits explicitly.
        waitDMA();
        submitted.push_back({x, y, w, h, source});
        pending_ = {x, y, w, std::min(h, bottom_ - y), source};
    }
    void waitDMA() {
        if (!pending_.pixels) return;
        std::copy_n(pending_.pixels, pending_.w * pending_.h,
                    pixels.begin() + pending_.y * 240 + pending_.x);
        pending_ = {};
    }

private:
    Transfer pending_{};
    bool open_ = false;
    int top_ = 0, bottom_ = 135;
};

class M5Canvas {
public:
    explicit M5Canvas(FakeLcd*) {}
    void setPsram(bool) {}
    void setColorDepth(int) {}
    void setFont(const int*) {}
    void setTextWrap(bool, bool) {}
    void* createSprite(int w, int h) {
        width_ = w;
        height_ = h;
        pixels.resize(w * h);
        setClipRect(0, 0, w, h);
        return pixels.data();
    }
    void* getBuffer() { return pixels.data(); }
    void setClipRect(int x, int y, int w, int h) {
        assert(x == 0 && y == 0 && w <= width_ && h <= height_);
        clipWidth_ = w;
        clipHeight_ = h;
    }
    void fillSprite(uint16_t color) { fillRect(0, 0, width_, height_, color); }
    void fillRect(int x, int y, int w, int h, uint16_t color) {
        for (int row = std::max(0, y); row < std::min(clipHeight_, y + h); ++row)
            for (int col = std::max(0, x); col < std::min(clipWidth_, x + w); ++col)
                pixels[row * width_ + col] = color;
    }
    void drawRect(int x, int y, int w, int h, uint16_t color) {
        fillRect(x, y, w, 1, color);
        fillRect(x, y + h - 1, w, 1, color);
        fillRect(x, y, 1, h, color);
        fillRect(x + w - 1, y, 1, h, color);
    }
    void setTextColor(uint16_t color) { color_ = color; }
    void setCursor(int x, int y) { x_ = x; y_ = y; }
    void print(const char* str) {
        // Transparent 6x8 cells with distinguishable glyphs and blank spaces.
        // The fake is for clipping and frame comparisons, not font rendering.
        for (; *str; ++str, x_ += 6) {
            if (*str == ' ') continue;
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if ((static_cast<unsigned char>(*str) >> ((row + col) % 7)) & 1)
                        fillRect(x_ + col, y_ + row, 1, 1, color_);
        }
    }
    void pushSprite(FakeLcd* lcd, int x, int y) {
        lcd->pushImageDMA(x, y, width_, height_, pixels.data());
    }

    std::vector<uint16_t> pixels;

private:
    int width_ = 0, height_ = 0, clipWidth_ = 0, clipHeight_ = 0, x_ = 0, y_ = 0;
    uint16_t color_ = 0;
};

struct FakeCardputer { FakeLcd Display; };
inline FakeCardputer M5Cardputer;
