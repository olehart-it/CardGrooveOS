#include "M5Cardputer.h"
#include "audio/Sampler.hpp"
#include <cassert>
#include <iostream>

uint32_t clockMs=0;
FakeCardputer M5Cardputer;
FakeM5 M5;
using namespace groove;

int main() {
    Sampler s;
    assert(s.beginCapture(4,6) && M5.In_I2C.reg==0x14);
    while (s.recording && clockMs<3200) {
        s.tick();clockMs+=4;
    }
    assert(s.frames==40000 && M5Cardputer.Mic.stopped && s.gaps==0);
    assert(s.input.peak==900 && s.input.rms==900 && s.dirty && s.gain()>4096);
    s.trim(true,8000);s.trim(false,-7000);s.normalize();
    assert(s.length()==25000 && s.gain()==32768);
    assert(s.beginPreview());
    while (s.previewing && clockMs<6000) {s.tick();clockMs+=4;}
    assert(!s.previewing && M5Cardputer.Speaker.chunks>20);

    const uint32_t earlyStart=clockMs;
    assert(s.beginCapture(6,0));
    while (s.recording && clockMs-earlyStart<900) {
        if (clockMs-earlyStart>200) s.stopCapture();
        s.tick();clockMs+=4;
    }
    assert(s.frames>=3000 && s.frames<8000 && !s.recording && s.dirty);
    assert(s.beginCapture(0,0));
    s.stopCapture(true);
    while(s.recording) {s.tick();clockMs+=4;}
    assert(s.frames==0 && !s.dirty);
    std::cout << "Mock capture: 2-buffer full take, gain, trim, preview, early stop and cancel passed\n";
}
