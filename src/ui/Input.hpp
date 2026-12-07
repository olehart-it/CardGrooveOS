#pragma once

#include <array>
#include <cstdint>

namespace groove::ui {

enum class Action {
    None, Up, Down, Left, Right, Enter, Back, Option, Help, Transport,
    MasterDown, MasterUp, SwingDown, SwingUp, BpmDown, BpmUp,
    BarDown, BarUp, TrackDown, TrackUp, TabDown, TabUp,
    Diagnostics, TestTone, TestWave, TestMic, Remount, Launcher, Character
};

struct KeyEvent {
    Action action = Action::None;
    char character = 0;
};

class Input {
public:
    KeyEvent read(bool text);
private:
    std::array<bool, 128> chars_{};
    uint16_t special_ = 0;
    bool launcherHeld_ = false;
};

struct Binding { char key; Action action; };
inline constexpr Binding regular[]{
    {';',Action::Up}, {'.',Action::Down}, {',',Action::Left}, {'/',Action::Right},
    {' ',Action::Transport}, {'[',Action::MasterDown}, {']',Action::MasterUp},
    {'o',Action::SwingDown}, {'p',Action::SwingUp}, {'u',Action::BpmDown}, {'i',Action::BpmUp},
    {'t',Action::BarDown}, {'y',Action::BarUp}, {'k',Action::TrackDown}, {'l',Action::TrackUp},
    {'n',Action::TabDown}, {'m',Action::TabUp},
};
inline constexpr Binding technical[]{
    {'d',Action::Diagnostics}, {'t',Action::TestTone}, {'w',Action::TestWave},
    {'r',Action::TestMic}, {'s',Action::Remount}, {'l',Action::Launcher},
};

struct HelpLine { const char* keys; const char* purpose; };
inline constexpr HelpLine helpLines[]{
    {"; . , /", "Navigation arrows"},
    {"Enter", "Action / Confirm"},
    {"Del", "Back / Close"},
    {"Option", "Context menu"},
    {"Tab", "Keyboard Help"},
    {"Space", "Play / Stop"},
    {"[ / ]", "Master volume - / +"},
    {"O / P", "Swing - / +"},
    {"U / I", "BPM - / +"},
    {"T / Y", "Bar - / +"},
    {"K / L", "Track volume - / +"},
    {"N / M", "Previous / Next tab"},
    {"Fn+L", "Return to M5Launcher"},
};

} // namespace groove::ui
