#include "firmware.h"
#ifdef USE_AUX_GUARD_DASHBOARD
#if defined(USE_WEBSERVER_OTA) || defined(USE_OTA_PLATFORM_ESPHOME)
#error "The dashboard must be the only local firmware upload handler."
#endif
#include "update_policy.h"
#include "esphome/components/http_request/update/http_request_update.h"
#include "esphome/components/ota/ota_backend_factory.h"
#include "esp_app_format.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include <algorithm>
#include <sys/socket.h>
#include "esp_wifi.h"
#include <cstring>
#include <mutex>
#include <sys/time.h>

namespace esphome::midea_aux_guard {
namespace firmware {
namespace {
using namespace aux_update;
Guard *controller;
http_request::HttpRequestUpdate *updater;
// Serialize enrollment, downloads and manual uploads, including the network tasks.
std::atomic<bool> *pending;
std::mutex lock;
UploadWindow window;
std::string state = "idle", latest;
int64_t deadline{};
unsigned progress{};
bool boot_ready{}, retry_clock{};
int64_t now() { return esp_timer_get_time() / 1000; }

bool station_only() {
    wifi_mode_t mode{};
    return ::network.address && esp_wifi_get_mode(&mode) == ESP_OK && mode == WIFI_MODE_STA;
}

void finish(const char *result) {
    // Caller holds lock.
    state = result;
    deadline = 0;
    *pending = false;
}

Offer offer() {
    const auto &info = updater->update_info;
    return validate_offer(updater->get_source_url(), info.title, ESPHOME_PROJECT_VERSION,
                          info.latest_version, info.firmware_url, info.md5);
}

void on_state() {
    std::lock_guard<std::mutex> guard(lock);
    if (state == "checking") {
        const auto result = offer();
        if (result != Offer::invalid) retry_clock = false;
        if (result == Offer::newer && updater->state == update::UPDATE_STATE_AVAILABLE) {
            latest = updater->update_info.latest_version;
            finish("available");
            deadline = now() + 600000;
        } else {
            finish(result == Offer::current ? "current" : "invalid");
        }
    } else if (state == "installing") {
        if (updater->state != update::UPDATE_STATE_INSTALLING) {
            finish("failed");
        } else if (updater->update_info.has_progress) {
            progress = unsigned(updater->update_info.progress);
        }
    }
}

bool receive(httpd_req_t *req, uint8_t *buf, size_t size, int64_t end) {
    while (size) {
        if (now() >= end || !station_only()) return false;
        const int n = httpd_req_recv(req, reinterpret_cast<char *>(buf), size);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) return false;
        size -= n;
        buf += n;
    }
    return true;
}

// Receive a plain ESP-IDF OTA application, never an installer or partition table.
// IDF validates the full image and appended SHA-256 before changing the boot slot.
bool write_image(httpd_req_t *req) {
    const auto end = now() + 180000;
    const auto *target = esp_ota_get_next_update_partition(nullptr);
    if (!target || req->content_len < 320 || req->content_len > target->size || req->content_len % 16) return false;
    uint8_t buf[2048];
    constexpr size_t header = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    constexpr size_t prefix = header + sizeof(esp_app_desc_t);
    if (!receive(req, buf, prefix, end)) return false;
    esp_image_header_t image;
    uint32_t magic;
    std::memcpy(&image, buf, sizeof(image));
    std::memcpy(&magic, buf + header, sizeof(magic));
    if (image.magic != ESP_IMAGE_HEADER_MAGIC || image.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID ||
        image.hash_appended != 1 || magic != ESP_APP_DESC_MAGIC_WORD) return false;

    auto writer = ota::make_ota_backend();
    if (writer->begin(req->content_len) != ota::OTA_RESPONSE_OK) return false;
    size_t chunk = prefix;
    for (size_t pos = 0; pos < req->content_len;) {
        if ((pos && !receive(req, buf, chunk, end)) || writer->write(buf, chunk) != ota::OTA_RESPONSE_OK) {
            writer->abort();
            return false;
        }
        pos += chunk;
        chunk = std::min(sizeof(buf), req->content_len - pos);
        std::lock_guard<std::mutex> guard(lock);
        progress = 100 * pos / req->content_len;
    }
    return writer->end() == ota::OTA_RESPONSE_OK;
}

void upload_task(void *arg) {
    auto *req = static_cast<httpd_req_t *>(arg);
    const bool ok = write_image(req);
    if (ok) {
        httpd_resp_sendstr(req, "OK");
    } else {
        httpd_resp_set_hdr(req, "Connection", "close");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Image rejected or transfer interrupted");
        // Stop receiving before the HTTP server resumes ownership of this socket.
        shutdown(httpd_req_to_sockfd(req), SHUT_RDWR);
    }
    httpd_req_async_handler_complete(req);
    if (ok) {
        controller->restart_after_save();
    } else {
        std::lock_guard<std::mutex> guard(lock);
        finish("rejected");
    }
    vTaskDelete(nullptr);
}

bool header_is(httpd_req_t *req, const char *name, const char *expected) {
    char value[48]{};
    return httpd_req_get_hdr_value_str(req, name, value, sizeof(value)) == ESP_OK &&
           std::strcmp(value, expected) == 0;
}
}  // namespace

void init(Guard *guard, http_request::HttpRequestUpdate *update, std::atomic<bool> *busy) {
    controller = guard;
    updater = update;
    pending = busy;
    updater->add_on_state_callback(on_state);
}

void close_upload() {
    std::lock_guard<std::mutex> guard(lock);
    window.close();
}

void tick(bool hotspot) {
    std::lock_guard<std::mutex> guard(lock);
    // ESPHome confirms the new slot after safe_mode's boot interval.
    if (!boot_ready) {
        esp_ota_img_states_t image_state;
        boot_ready = esp_ota_get_state_partition(esp_ota_get_running_partition(), &image_state) == ESP_OK &&
                     image_state == ESP_OTA_IMG_VALID;
    }
    if (hotspot || !::network.address) window.close();
    if ((state == "checking" || state == "installing") && deadline &&
        (now() >= deadline || updater->status_has_error())) finish("failed");
    if (state == "available" && now() >= deadline) {
        latest.clear();
        state = "idle";
    }
}

std::string status() {
    std::lock_guard<std::mutex> guard(lock);
    return "\nupdates=" + state + " latest=" + (latest.empty() ? "-" : latest) +
           " boot_ready=" + std::to_string(boot_ready) + " update_pct=" + std::to_string(progress) +
           " upload_s=" + std::to_string(window.remaining(now(), ::network.generation));
}

esp_err_t upload(httpd_req_t *req) {
    if (!station_only() || !header_is(req, "X-Aux-Guard", "upload") ||
        !header_is(req, "Content-Type", "application/octet-stream") || req->content_len == 0) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Upload unavailable");
        return ESP_FAIL;
    }
    bool accepted = false;
    {
        std::lock_guard<std::mutex> guard(lock);
        if (boot_ready && window.remaining(now(), ::network.generation) && !pending->exchange(true)) {
            accepted = window.consume(now(), ::network.generation);
            if (accepted) {
                state = "uploading";
                latest.clear();
                progress = 0;
            } else {
                *pending = false;
            }
        }
    }
    if (!accepted) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Press BOOT for one upload");
        return ESP_FAIL;  // Close without draining an unauthorized image.
    }
    httpd_req_t *copy{};
    if (httpd_req_async_handler_begin(req, &copy) == ESP_OK) {
        if (xTaskCreate(upload_task, "guard-upload", 12288, copy, 3, nullptr) == pdPASS) return ESP_OK;
        httpd_req_async_handler_complete(copy);
    }
    std::lock_guard<std::mutex> guard(lock);
    finish("failed");
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Upload unavailable");
    return ESP_FAIL;
}

void command(httpd_req_t *req, const std::string &body) {
    if (!station_only() || !header_is(req, "X-Aux-Guard", "update") ||
        !header_is(req, "Content-Type", "application/octet-stream") || body.size() != req->content_len) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Only on home Wi-Fi");
        return;
    }
    const bool check = std::strcmp(req->uri, "/firmware/check") == 0;
    int64_t epoch = 0;
    if (check) {
        // Cold boot may have no wall clock. Only use a bounded browser timestamp
        // for a TLS check if the clock is unset. No background time service.
        const auto result = std::from_chars(body.data(), body.data() + body.size(), epoch);
        if (result.ec != std::errc{} || result.ptr != body.data() + body.size() ||
            epoch < 1704067200 || epoch >= 4102444800LL) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Check the browser clock");
            return;
        }
    }
    {
        std::lock_guard<std::mutex> guard(lock);
        if (!boot_ready || (!check && (state != "available" || body != latest || now() >= deadline)) || pending->exchange(true)) {
            httpd_resp_set_status(req, "409 Conflict");
            httpd_resp_sendstr(req, "Check for updates again");
            return;
        }
        progress = 0;
        if (check) {
            latest.clear();
            state = "checking";
            deadline = 0;  // Arm in the main loop after clearing any previous error.
        } else {
            window.close();
            state = "installing";
            deadline = now() + 180000;
        }
    }
    httpd_resp_sendstr(req, "OK");
    controller->run_update(epoch);
}
}  // namespace firmware

void Guard::allow_upload() {
    using namespace firmware;
    std::lock_guard<std::mutex> guard(lock);
    if (boot_ready && station_only() && !pending->load()) window.open(now(), ::network.generation);
}

void Guard::run_update(int64_t epoch) {
    defer([this, epoch] {
        using namespace firmware;
        bool valid;
        {
            std::lock_guard<std::mutex> guard(lock);
            valid = station_only() && (epoch ? state == "checking" :
                    (state == "installing" && latest == updater->update_info.latest_version &&
                     updater->state == update::UPDATE_STATE_AVAILABLE && offer() == aux_update::Offer::newer));
            if (!valid) finish("failed");
        }
        if (!valid) return;
        firmware_update_->status_clear_error();
        if (epoch) {
            {
                std::lock_guard<std::mutex> guard(lock);
                // Retry a cold-start time hint if the previous HTTPS check failed.
                if (retry_clock || time(nullptr) < 1704067200) {
                    timeval timestamp{.tv_sec = static_cast<time_t>(epoch), .tv_usec = 0};
                    settimeofday(&timestamp, nullptr);
                    retry_clock = true;
                }
                deadline = now() + 35000;
            }
            firmware_update_->check();
        } else {
            firmware_update_->perform(false);
        }
    });
}
}  // namespace esphome::midea_aux_guard
#endif
