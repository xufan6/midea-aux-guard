// USB, HTTP and HTTPS share this writer under setup_lock. A failed transfer
// never selects its slot. USB sends one acknowledged base64 block at a time.
std::atomic<bool> update_ready{false};

struct AppUpdate {
    const esp_partition_t *slot = nullptr;
    esp_ota_handle_t handle{};
    size_t expected = 0, written = 0;
    int64_t deadline = 0;

    bool start(size_t length) {
        if (!update_ready || slot) return false;
        auto next = esp_ota_get_next_update_partition(nullptr);
        if (!next || next == esp_ota_get_running_partition() ||
            length < 320 || length > next->size) return false;
        slot = next;
        expected = length;
        written = 0;
        deadline = esp_timer_get_time() + 20000000;
        return true;
    }

    void cancel() {
        if (slot && written) esp_ota_abort(handle);
        slot = nullptr;
    }

    bool append(const uint8_t *data, size_t size) {
        if (!slot || !size || size > expected - written) return false;
        if (!written) {
            // Check the first segment before erasing anything.
            esp_image_header_t header{};
            esp_app_desc_t app{};
            constexpr size_t offset = sizeof(header) + sizeof(esp_image_segment_header_t);
            if (size < offset + sizeof(app)) return false;
            memcpy(&header, data, sizeof(header));
            memcpy(&app, data + offset, sizeof(app));
            if (header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID ||
                header.hash_appended != 1 || app.magic_word != ESP_APP_DESC_MAGIC_WORD ||
                strncmp(app.project_name, esp_app_get_description()->project_name, sizeof(app.project_name)) ||
                esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) return false;
        }
        if (esp_ota_write(handle, data, size) != ESP_OK) {
            esp_ota_abort(handle);
            slot = nullptr;
            return false;
        }
        written += size;
        deadline = esp_timer_get_time() + 20000000;
        return true;
    }

    bool finish() {
        if (!slot || written != expected) return false;
        auto next = slot;
        slot = nullptr;  // esp_ota_end frees the handle even on validation failure.
        if (esp_ota_end(handle) != ESP_OK) return false;
        // A valid prefix with extra bytes is not the requested application.
        const esp_partition_pos_t part{next->address, next->size};
        esp_image_metadata_t meta{};
        esp_app_desc_t app{};
        return esp_image_verify(ESP_IMAGE_VERIFY, &part, &meta) == ESP_OK &&
               meta.image_len == written && esp_ota_get_partition_description(next, &app) == ESP_OK &&
               !strncmp(app.project_name, esp_app_get_description()->project_name, sizeof(app.project_name)) &&
               esp_ota_set_boot_partition(next) == ESP_OK;
    }
};

AppUpdate update;

void usb_update(const std::string &line) {
    if (line.rfind("FW_BEGIN ", 0) == 0 && !update.slot) {
        const auto size = line.substr(9);
        if (!size.empty() && size.size() <= 7 && size.find_first_not_of("0123456789") == std::string::npos &&
            update.start(strtoul(size.c_str(), nullptr, 10))) {
            puts("MIDEA_OK next 0");
            return;
        }
    } else if (line.rfind("FW_DATA ", 0) == 0 && update.slot && line.size() <= 4104) {
        Bytes data(3072);
        size_t length = 0;
        if (!mbedtls_base64_decode(data.data(), data.size(), &length,
                                   reinterpret_cast<const uint8_t *>(line.data()) + 8, line.size() - 8) &&
            update.append(data.data(), length)) {
            if (update.written < update.expected) {
                printf("MIDEA_OK next %u\n", unsigned(update.written));
                return;
            }
            if (update.finish()) {
                puts("MIDEA_OK reboot");
                fflush(stdout);
                vTaskDelay(pdMS_TO_TICKS(400));
                esp_restart();
            }
        }
    }
    update.cancel();
    puts("MIDEA_ERROR firmware");
}
