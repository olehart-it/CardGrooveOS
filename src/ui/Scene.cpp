#include "Scene.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace groove::ui {

void Scene::push(int x, int y, int w, int h, uint16_t color, Shape shape, unsigned offset) {
    if (count_ == commands_.size() || w <= 0 || h <= 0) return;
    commands_[count_++] = {static_cast<int16_t>(x), static_cast<int16_t>(y),
                           static_cast<int16_t>(w), static_cast<int16_t>(h),
                           color, static_cast<uint16_t>(offset), shape};
}

void Scene::fill(int x, int y, int w, int h, uint16_t color) {
    push(x, y, w, h, color, Shape::Fill);
}

void Scene::outline(int x, int y, int w, int h, uint16_t color) {
    push(x, y, w, h, color, Shape::Outline);
}

void Scene::text(int x, int y, const char* text, uint16_t color) {
    const size_t count = std::min<size_t>(39, std::strlen(text));
    if (!count || written_ + count + 1 > pool_.size()) return;
    std::memcpy(pool_.data() + written_, text, count);
    pool_[written_ + count] = 0;
    push(x, y, count * 6, 8, color, Shape::Text, written_);
    written_ += count + 1;
}

uint64_t Scene::bandHash(unsigned band) const {
    uint64_t hash = 14695981039346656037ull;
    const auto add = [&](uint32_t value) { hash ^= value; hash *= 1099511628211ull; };
    for (const auto& c : *this) {
        if (!c.intersectsRows(bounds[band], bounds[band + 1])) continue;
        add(c.x); add(c.y); add(c.w); add(c.h); add(c.color); add(static_cast<uint8_t>(c.shape));
        if (c.shape == Shape::Text) {
            for (const char* text = string(c); *text; ++text) add(static_cast<uint8_t>(*text));
        }
    }
    return hash;
}

namespace {

void header(const ViewData& m, Scene& s) {
    s.fill(0, 0, width, 18, panel);
    s.text(4, 5, "CARDGROOVE", accent);
    const auto& song = *m.song;
    char text[31];
    if (m.tab == Tab::Sequencer) {
        std::snprintf(text, sizeof(text), "%02u/%02u  %3u BPM SW%02u M%03u",
                      m.bar + 1, unsigned(kReleaseBars), unsigned(song.bpm),
                      unsigned(song.swing), unsigned(song.master));
        s.text(78, 5, text, white);
    } else if (m.overlay == Overlay::Trim) {
        s.text(176, 5, "TRIM EDIT", primary);
    } else {
        s.text(150, 5, m.playing ? "PLAY" : "");
        s.text(202, 5, m.mounted ? "SD OK" : "NO SD", m.mounted ? mint : amber);
    }
    if (m.playing) s.fill(69, 7, 4, 4, accent);
}

void footer(const ViewData& m, Scene& s) {
    constexpr const char* names[]{"SEQUENCER", "SAMPLER", "LIBRARY"};
    s.fill(0, 121, width, 14, panel);
    for (unsigned i = 0; i < 3; ++i) {
        const bool active = static_cast<unsigned>(m.tab) == i;
        if (active) s.fill(i * 80 + 1, 122, 78, 12, accent);
        s.text(i * 80 + (80 - std::strlen(names[i]) * 6) / 2, 124, names[i], active ? background : primary);
    }
}

void sequencer(const ViewData& m, Scene& s) {
    const auto& song = *m.song;
    const int playStep = m.position >= 0 && unsigned(m.position) / kSteps == m.bar
                       ? m.position % int(kSteps) : -1;
    for (unsigned t = 0; t < song.count; ++t) {
        const auto& lane = song.lanes[t];
        const int y = 18 + t * 12;
        char line[10];
        std::snprintf(line, sizeof(line), "%u %.3s", t + 1, lane.name);
        s.fill(3, y + 1, 33, 10, trackColors[t]);
        s.text(5, y + 3, line, background);
        const uint16_t steps = lane.steps[m.bar];
        for (unsigned step = 0; step < kSteps; ++step) {
            const int x = 43 + step * 10 + (step / 4) * 2;
            const bool enabled = steps & (1u << step);
            s.fill(x, y + 2, 8, 8, enabled ? trackColors[t] : step % 4 == 0 ? beat : panel);
            if (int(step) == playStep) s.fill(x, y + 9, 8, 1, white);
            if (!m.adding && t == m.track && step == m.step) s.outline(x - 1, y + 1, 10, 10, white);
        }
        std::snprintf(line, sizeof(line), "%3u", unsigned(lane.volume));
        s.text(218, y + 3, line, trackColors[t]);
    }
    if (song.count < kTracks) {
        const int y = 19 + song.count * 12;
        s.fill(111, y, 18, 10, panel);
        if (m.adding) s.outline(111, y, 18, 10, white);
        s.text(117, y + 1, "+", accent);
    }
}

void waveform(const ViewData& m, Scene& s, int y, int h, bool trimEditor) {
    constexpr int x0 = 6;
    constexpr int w = Envelope::columns;
    const int center = y + h / 2;
    const int range = h * 45 / 100;
    s.fill(x0, y, w, h, waveBackground);
    if (!m.waveform || !m.rawFrames) {
        s.fill(x0, center, w, 1, waveCenter);
        return;
    }
    const auto in = std::min<unsigned>(w - 1, uint64_t{m.inFrame} * w / m.rawFrames);
    const auto out = m.recording ? w : std::min<unsigned>(w, uint64_t{m.outFrame} * w / m.rawFrames);
    if (!m.recording) {
        s.fill(x0, y, in, h, waveExcluded);
        s.fill(x0 + out, y, w - out, h, waveExcluded);
    }
    s.fill(x0, center, w, 1, waveCenter);
    for (unsigned i = 0; i < m.waveform->bins.size(); ++i) {
        const auto v = m.waveform->bins[i];
        if (!v.low && !v.high) continue;
        const auto top = m.waveform->offset(v.high, range);
        const auto bottom = m.waveform->offset(v.low, range);
        s.fill(x0 + i, center - top, 1, 1 + top - bottom,
               i >= in && i < out ? accent : waveCenter);
    }
    if (!m.recording) {
        const int right = x0 + std::min<unsigned>(w - 1, out);
        s.fill(x0 + in, y, 1, h, amber);
        s.fill(right, y, 1, h, pink);
        if (trimEditor) {
            const int focus = m.trimOut ? right : x0 + int(in);
            s.fill(std::clamp(focus - 2, x0, x0 + w - 5), y, 5, 2, white);
        }
    }
}

void trim(const ViewData& m, Scene& s) {
    char text[38];
    std::snprintf(text, sizeof(text), "%.22s", m.fileName);
    s.text(6, 24, text);
    std::snprintf(text, sizeof(text), "%u.%03us", m.durationMs / 1000, m.durationMs % 1000);
    s.text(234 - std::strlen(text) * 6, 24, text, primary);
    waveform(m, s, 35, 58, true);
    std::snprintf(text, sizeof(text), "%sIN %u.%03u", m.trimOut ? " " : ">", m.inMs / 1000, m.inMs % 1000);
    s.text(6, 98, text, amber);
    std::snprintf(text, sizeof(text), "%sOUT %u.%03u", m.trimOut ? ">" : " ", m.outMs / 1000, m.outMs % 1000);
    s.text(123, 98, text, pink);
    const unsigned length = uint64_t{m.outFrame - m.inFrame} * 1000 / m.rate;
    std::snprintf(text, sizeof(text), "LENGTH %u.%03us", length / 1000, length % 1000);
    s.text(6, 111, text);
}

void sampler(const ViewData& m, Scene& s) {
    char text[42];
    std::snprintf(text, sizeof(text), "%.22s", m.fileName);
    s.text(5, 22, text, white);
    std::snprintf(text, sizeof(text), "%u.%03us", m.durationMs / 1000, m.durationMs % 1000);
    s.text(235 - std::strlen(text)*6, 22, text);
    std::snprintf(text, sizeof(text), "PGA +%02d  PK%+03d  RMS%+03d  %s",
                  m.pga, m.peakDb, m.rmsDb, m.clip ? "CLIP" : m.recording ? "REC" : "");
    s.text(5, 33, text, m.clip || m.recording ? red : primary);
    waveform(m, s, 45, 38, false);
    std::snprintf(text, sizeof(text), "IN %04u ms     OUT %04u ms", m.inMs, m.outMs);
    s.text(5, 87, text);
    const char* labels[]{m.recording ? "Stop" : "Record", m.previewing ? "Stop" : "Preview", "Edit", "Save"};
    for (unsigned i = 0; i < 4; ++i) {
        const int x = 4 + i * 59;
        s.fill(x, 101, 55, 11, panel);
        if (m.samplerCursor == i) s.outline(x, 101, 55, 11, white);
        s.text(x + (55 - std::strlen(labels[i]) * 6)/2, 103, labels[i],
               m.samplerCursor == i ? accent : primary);
    }
}

void library(const ViewData& m, Scene& s) {
    s.text(6, 22, m.folder, primary);
    for (unsigned i = 0; i < m.rows; ++i) {
        const int y = 35 + 17 * i;
        if (m.fileCursor == i) {
            s.fill(4, y, 232, 14, panel);
            s.outline(4, y, 232, 14, white);
        }
        char label[35];
        std::snprintf(label, sizeof(label), "%.34s", m.files[i].label);
        if (m.files[i].directory) {
            s.fill(10, y + 4, 8, 6, m.files[i].color);
            s.fill(10, y + 3, 4, 1, m.files[i].color);
        }
        s.text(23, y + 3, label, primary);
        if (m.files[i].directory) s.text(222, y + 3, ">", primary);
    }
    if (m.rows == 0) s.text(7, 40, "Empty folder");
    s.text(6, 105, m.metadata, primary);
}

void overlay(const ViewData& m, Scene& s) {
    if (m.overlay == Overlay::None || m.overlay == Overlay::Trim) return;
    const int x = 10, w = 220;
    const int y = m.overlay == Overlay::Text || m.overlay == Overlay::Confirm ? 43 : 23;
    const int h = y == 43 ? 50 : 93;
    s.fill(x, y, w, h, panel);
    s.outline(x, y, w, h, accent);
    s.text(x + 6, y + 5, m.overlayTitle, amber);
    if (m.overlay == Overlay::Text || m.overlay == Overlay::Confirm ||
        m.overlay == Overlay::Adjust) {
        s.text(x + 6, y + 20, m.input, white);
        s.text(x + 6, y + 34, m.overlay == Overlay::Adjust ? "Arrows adjust  Enter done" : "Enter confirm   Del cancel");
    } else {
        for (unsigned i = 0; i < m.optionCount; ++i) {
            const int line = y + 18 + 11 * i;
            const bool focus = m.optionCursor == i;
            if (focus) s.fill(x + 3, line - 1, w - 6, 10, accent);
            const bool warning = m.warningOptions & (1u << i);
            if (warning && focus) s.fill(x + 3, line - 1, 2, 10, red);
            s.text(x + 7, line, m.options[i], focus ? background : warning ? red : primary);
        }
    }
}

} // namespace

void compose(const ViewData& m, Scene& s) {
    s.clear();
    header(m, s);
    switch (m.tab) {
        case Tab::Sequencer: sequencer(m, s); break;
        case Tab::Sampler: if (m.overlay == Overlay::Trim) trim(m, s); else sampler(m, s); break;
        case Tab::Library: library(m, s); break;
    }
    if (m.message[0] && m.overlay != Overlay::Trim) s.text(5, 114, m.message, m.warning ? red : primary);
    footer(m, s);
    overlay(m, s);
}

} // namespace groove::ui
