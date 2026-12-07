#pragma once
#include "Arduino.h"
#include <cassert>
#include <deque>
#include <string>
#include <vector>

struct FakeMic {
    struct Request { int16_t* output; unsigned count; uint32_t until; };
    std::deque<Request> queue;
    unsigned primes=0;
    bool stopped=false;
    bool fastTimeout=false;
    bool record(int16_t* output,unsigned count,uint32_t rate) {
        assert(rate==16000);
        if (!count) {++primes; stopped=false; return true;}
        assert(primes>=2 && queue.size()<2);
        const uint32_t start=queue.empty()?clockMs:queue.back().until;
        queue.push_back({output,count,start+(count+15)/16});
        return true;
    }
    unsigned isRecording() {
        while (!queue.empty() && clockMs>=queue.front().until && !fastTimeout) {
            const auto request=queue.front();
            for(unsigned i=0;i<request.count;++i) request.output[i]=(i%2)?900:-900;
            queue.pop_front();
        }
        return queue.empty()?0:queue.size();
    }
    void end() { assert(queue.empty());stopped=true; }
};
struct FakeSpeaker {
    std::deque<uint32_t> finished;
    unsigned chunks=0;
    unsigned isPlaying(uint8_t){while(!finished.empty()&&clockMs>=finished.front())finished.pop_front();return finished.size();}
    bool playRaw(const int16_t*,unsigned n,unsigned rate,bool,int,int) {
        assert(n && rate && finished.size()<2);
        finished.push_back((finished.empty()?clockMs:finished.back())+(n*1000+rate-1)/rate);
        ++chunks;
        return true;
    }
    void stop(uint8_t){finished.clear();}
};
struct FakeI2C {
    uint8_t reg=0x10;
    bool readRegister(int,int addr,uint8_t* value,int,int){assert(addr==0x14);*value=reg;return true;}
    bool writeRegister8(int,int addr,uint8_t value,int){assert(addr==0x14);reg=value;return true;}
};
struct FakeM5 {FakeI2C In_I2C;};
struct FakeKeyboard {
    struct State {
        bool tab = false, enter = false, del = false, opt = false, fn = false;
        std::vector<char> word;
    } state;
    std::string keys;
    void updateKeyList() {}
    void updateKeysState() {}
    const State& keysState() const { return state; }
    bool isKeyPressed(char key) const { return keys.find(key) != std::string::npos; }
};
struct FakeCardputer { FakeMic Mic; FakeSpeaker Speaker; FakeKeyboard Keyboard; };
extern FakeCardputer M5Cardputer;
extern FakeM5 M5;
