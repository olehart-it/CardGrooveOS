#include "SdStream.hpp"

#include <esp_timer.h>
#include <algorithm>
#include <cstring>

namespace groove {

bool SdStream::begin() {
    mutex_ = xSemaphoreCreateRecursiveMutexStatic(&storage_);
    return mutex_ && xTaskCreatePinnedToCore(entry, "wav-sd", 4096, this, 2, &task_, 0) == pdPASS;
}

void SdStream::select(const char* path, WaveInfo info, const int16_t* attack) {
    Lock guard(*this);
    file_.close();
    std::strcpy(path_, path);
    buffer_.configure(info, attack);
}

void SdStream::entry(void* arg) { static_cast<SdStream*>(arg)->run(); }

void SdStream::run() {
    for (;;) {
        bool filled = false;
        if (xSemaphoreTakeRecursive(mutex_, 0) == pdTRUE) {
            if (buffer_.needsData()) {
                const auto before = esp_timer_get_time();
                if (!file_ && path_[0]) {
                    file_ = SD.open(path_, FILE_READ);
                    if (file_ && file_.isDirectory()) file_.close();
                }
                FileSource reader(file_);
                const auto outcome = buffer_.fill(file_ ? &reader : nullptr);
                const auto elapsed = static_cast<uint32_t>(esp_timer_get_time() - before);
                if (outcome == StreamBuffer::Fill::Ready) {
                    const auto avg = avgUs_.load();
                    avgUs_.store(avg ? (7 * avg + elapsed) / 8 : elapsed);
                    maxUs_.store(std::max(maxUs_.load(), elapsed));
                    filled = true;
                } else if (outcome == StreamBuffer::Fill::Error) {
                    ++errors_;
                    file_.close();
                }
            }
            // Retain the handle during transport/retriggers, but release it
            // after playback goes idle so file mutations never see a stale handle.
            if (file_) {
                const auto tick = xTaskGetTickCount();
                if (buffer_.active()) nextCloseTick_ = tick;
                else if (tick - nextCloseTick_ >= pdMS_TO_TICKS(100)) file_.close();
            }
            xSemaphoreGiveRecursive(mutex_);
        }
        if (!filled) vTaskDelay(std::max<TickType_t>(1, pdMS_TO_TICKS(2)));
    }
}

} // namespace groove
