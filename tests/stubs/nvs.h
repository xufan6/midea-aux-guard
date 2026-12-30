#pragma once
#include <cassert>
#include <cstring>
#include <vector>

// Read-only stand-in for the ESP-IDF NVS calls in guard_storage.h.
using nvs_handle_t = int;
constexpr int ESP_OK = 0, NVS_READONLY = 1;
inline std::vector<uint8_t> record;
inline bool opened = false, fail_read = false;
inline int nvs_open(const char *name, int mode, nvs_handle_t *handle) {
    assert(!opened && mode == NVS_READONLY && std::strcmp(name, "midea_guard") == 0);
    *handle = 1;
    opened = true;
    return ESP_OK;
}
inline int nvs_get_blob(nvs_handle_t, const char *key, void *out, size_t *len) {
    assert(opened && std::strcmp(key, "devices") == 0);
    if (record.empty() || (out && fail_read)) return 1;
    if (out) {
        assert(*len == record.size());
        std::memcpy(out, record.data(), *len);
    }
    *len = record.size();
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t) { opened = false; }
