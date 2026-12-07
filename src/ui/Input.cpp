#include "Input.hpp"

#include <M5Cardputer.h>

namespace groove::ui {

KeyEvent Input::read(bool text) {
    auto& keyboard = M5Cardputer.Keyboard;
    keyboard.updateKeyList();
    keyboard.updateKeysState();
    const auto& state = keyboard.keysState();
    const uint16_t current = (state.enter ? 1 : 0) | (state.del ? 2 : 0) |
                             (state.opt ? 4 : 0) | (state.tab ? 8 : 0);
    const auto edge = current & ~special_;
    special_ = current;

    std::array<bool, 128> pressed{};
    if (text) {
        for (const char c : state.word) {
            const auto code = static_cast<unsigned char>(c);
            if (code >= 32 && code < 127) pressed[code] = true;
        }
    } else {
        for (const auto& entry : regular) pressed[entry.key] = keyboard.isKeyPressed(entry.key);
        for (const auto& entry : technical) pressed[entry.key] = keyboard.isKeyPressed(entry.key);
    }
    const bool launcher = state.fn && keyboard.isKeyPressed('l');
    const bool launchEdge = launcher && !launcherHeld_;
    launcherHeld_ = launcher;
    const auto previous = chars_;
    chars_ = pressed;
    if (launchEdge) return {Action::Launcher};
    if (launcher) return {};
    if (edge & 2) return {Action::Back};
    if (edge & 1) return {Action::Enter};
    if (text) {
        for (const auto c : state.word) {
            const auto code = static_cast<unsigned char>(c);
            if (code >= 32 && code < 127 && pressed[code] && !previous[code])
                return c == ',' ? KeyEvent{Action::Left} : KeyEvent{Action::Character, c};
        }
        return {};
    }
    if (edge & 4) return {Action::Option};
    if (edge & 8) return {Action::Help};
    if (state.fn) {
        for (const auto& entry : technical) {
            if (pressed[entry.key] && !previous[entry.key]) return {entry.action};
        }
    }
    for (const auto& entry : regular) {
        if (state.fn && entry.action != Action::Up && entry.action != Action::Down &&
            entry.action != Action::Left && entry.action != Action::Right) continue;
        if (pressed[entry.key] && !previous[entry.key]) return {entry.action};
    }
    return {};
}

} // namespace groove::ui
