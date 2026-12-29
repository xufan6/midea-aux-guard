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

// Keep both halves of a new installation in one atomic NVS record.
struct Setup {
    Bytes devices;
    Bytes wifi;

    Bytes encode() const {
        Bytes data{1, uint8_t(devices.size()), uint8_t(devices.size() >> 8)};
        data.insert(data.end(), devices.begin(), devices.end());
        data.insert(data.end(), wifi.begin(), wifi.end());
        return data;
    }

    bool decode(const Bytes &data) {
        Reader input(data);
        uint16_t length = 0;
        return input.byte() == 1 && input.read(&length, 2) && length && length < input.left() &&
               input.read_bytes(devices, length) && input.read_bytes(wifi, input.left());
    }
};

inline Setup load_setup() {
    Setup setup;
    const auto data = get_blob("setup");
    if (!setup.decode(data)) return {};
    return setup;
}
