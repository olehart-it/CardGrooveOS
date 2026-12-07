#include "Display.hpp"

namespace groove::ui {

bool Display::begin() {
    strip_.setPsram(false);
    strip_.setColorDepth(lgfx::rgb565_2Byte);
    if (!strip_.createSprite(width, maxBandHeight())) return false;
    strip_.setFont(&lgfx::fonts::Font0);
    strip_.setTextWrap(false, false);
    return true;
}

void Display::show(const Scene& scene) {
    auto& lcd = M5Cardputer.Display;
    changed_ = 0;
    for (unsigned band = 0; band < hashes_.size(); ++band) {
        const auto hash = scene.bandHash(band);
        if (!first_ && hashes_[band] == hash) continue;
        if (!changed_) lcd.startWrite();
        const int top = bounds[band], bottom = bounds[band + 1];
        const int rows = bottom - top;
        strip_.setClipRect(0, 0, width, rows);
        strip_.fillRect(0, 0, width, rows, background);
        for (const auto& c : scene) {
            if (!c.intersectsRows(top, bottom)) continue;
            switch (c.shape) {
                case Shape::Fill: strip_.fillRect(c.x, c.y - top, c.w, c.h, c.color); break;
                case Shape::Outline: strip_.drawRect(c.x, c.y - top, c.w, c.h, c.color); break;
                case Shape::Text:
                    strip_.setTextColor(c.color);
                    strip_.setCursor(c.x, c.y - top);
                    strip_.print(scene.string(c));
                    break;
            }
        }
        const auto* pixels = static_cast<const lgfx::swap565_t*>(strip_.getBuffer());
        lcd.pushImageDMA(0, top, width, rows, pixels);
        // The outer transaction keeps the transfer in flight after pushImageDMA.
        // Reuse the strip only after the destination bus has consumed it.
        lcd.waitDMA();
        hashes_[band] = hash;
        ++changed_;
    }
    if (changed_) lcd.endWrite();
    first_ = false;
}

} // namespace groove::ui
