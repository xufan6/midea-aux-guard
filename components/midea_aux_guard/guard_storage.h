#pragma once

#include "profiles.h"
#include "nvs.h"

inline Bytes get_blob(const char *name) {
    nvs_handle_t handle;
    if (nvs_open("midea_guard", NVS_READONLY, &handle) != ESP_OK) return {};
    size_t size = 0;
    Bytes data;
    if (nvs_get_blob(handle, name, nullptr, &size) == ESP_OK && size && size < 10000) {
        data.resize(size);
        if (nvs_get_blob(handle, name, data.data(), &size) != ESP_OK) data.clear();
    }
    nvs_close(handle);
    return data;
}
