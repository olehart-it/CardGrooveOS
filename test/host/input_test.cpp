#include "M5Cardputer.h"
#include "ui/Input.hpp"
#include <cassert>
#include <iostream>

uint32_t clockMs = 0;
FakeCardputer M5Cardputer;
FakeM5 M5;
using namespace groove::ui;

int main() {
    Input input;
    auto& kb = M5Cardputer.Keyboard;
    auto& state = kb.state;
    const auto release = [&]() { kb.keys.clear(); state = {}; input.read(false); };
    const auto check = [&](char ch, Action action, bool fn = false) {
        release();
        kb.keys = ch;
        state.fn = fn;
        assert(input.read(false).action == action);
        assert(input.read(false).action == Action::None);
    };
    check('l', Action::TrackUp);
    check('l', Action::Launcher, true);
    check('t', Action::BarDown);
    check('t', Action::TestTone, true);
    check('n', Action::TabDown);
    check('m', Action::TabUp);
    check('u', Action::BpmDown);
    check('p', Action::SwingUp);
    check(',', Action::Left, true);
    check('/', Action::Right);
    check(';', Action::Up);
    check('.', Action::Down);
    release();
    state.opt = true;
    kb.keys = "l";
    assert(input.read(false).action == Action::Option);
    assert(input.read(false).action == Action::None);
    release();
    state.word = {'n'};
    kb.keys = "n";
    const auto text = input.read(true);
    assert(text.action == Action::Character && text.character == 'n');
    state.word = {'l'};
    kb.keys = "l";
    assert(input.read(true).action == Action::Character);
    state.fn = true;
    assert(input.read(true).action == Action::Launcher);
    assert(input.read(true).action == Action::None);
    state.fn = false;
    assert(input.read(false).action == Action::None);
    release();
    kb.keys = "l";
    assert(input.read(false).action == Action::TrackUp);
    state.fn = true;
    assert(input.read(false).action == Action::Launcher);
    release();
    state.del = true;
    assert(input.read(true).action == Action::Back);
    std::cout << "Option, arrow legends, Fn isolation and text priority passed\n";
}
