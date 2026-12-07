#pragma once

#include <esp_err.h>

namespace groove::launcher {

bool available();
esp_err_t prepareWakeup();
[[noreturn]] void reboot();

} // namespace groove::launcher
