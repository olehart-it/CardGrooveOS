#include "LauncherExit.hpp"

#include <esp_ota_ops.h>
#include <esp_sleep.h>

#include <cstring>

namespace groove::launcher {

bool available() {
    const auto* running = esp_ota_get_running_partition();
    if (!running || running->type != ESP_PARTITION_TYPE_APP ||
        running->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
        running->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_MAX) {
        return false;
    }

    // Both reviewed Launcher releases keep their menu in this TEST slot.
    // Stock CardGroove installs use OTA slots for app0 and app1.
    const auto* menu = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                ESP_PARTITION_SUBTYPE_APP_TEST, "app0");
    if (!menu || menu->address != 0x10000 || running->address <= menu->address ||
        menu->size > running->address - menu->address) {
        return false;
    }

    esp_app_desc_t description{};
    return esp_ota_get_partition_description(menu, &description) == ESP_OK &&
           std::strncmp(description.project_name, "arduino-lib-builder",
                        sizeof(description.project_name)) == 0;
}

esp_err_t prepareWakeup() {
    if (!available()) return ESP_ERR_NOT_SUPPORTED;
    // M5Launcher's custom bootloader routes a deep-sleep reset to the menu.
    // This uses the RTC timer and does not change flash boot metadata.
    return esp_sleep_enable_timer_wakeup(10000);
}

[[noreturn]] void reboot() {
    esp_deep_sleep_start();
}

} // namespace groove::launcher
