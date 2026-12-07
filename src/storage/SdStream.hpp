#pragma once

#include "Storage.hpp"
#include "../audio/StreamBuffer.hpp"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace groove {

class SdStream {
public:
    bool begin();
    bool available() const { return task_ != nullptr; }
    StreamBuffer& buffer() { return buffer_; }

    // Use for every UI filesystem operation that can run while the reader owns
    // a file. Recursion allows configuration from an existing UI operation.
    class Lock {
    public:
        explicit Lock(SdStream& sd) : mutex_(sd.mutex_) {
            if (mutex_) xSemaphoreTakeRecursive(mutex_, portMAX_DELAY);
        }
        ~Lock() { if (mutex_) xSemaphoreGiveRecursive(mutex_); }
        Lock(const Lock&) = delete;
        Lock& operator=(const Lock&) = delete;
    private:
        SemaphoreHandle_t mutex_;
    };

    // Requires the mixer parked. An empty path closes the current file.
    void select(const char* path = "", WaveInfo info = {}, const int16_t* attack = nullptr);
    uint32_t errors() const { return errors_.load(); }
    uint32_t meanReadUs() const { return avgUs_.load(); }
    uint32_t maxReadUs() const { return maxUs_.load(); }

private:
    static void entry(void* arg);
    void run();

    StaticSemaphore_t storage_{};
    SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t task_ = nullptr;
    StreamBuffer buffer_;
    File file_;
    char path_[kPathSize]{};
    uint32_t nextCloseTick_ = 0;
    std::atomic<uint32_t> errors_{0}, avgUs_{0}, maxUs_{0};
};

} // namespace groove
