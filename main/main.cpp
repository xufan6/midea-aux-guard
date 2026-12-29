#include "config.h"
#include "ac_activity.h"
#include "profiles.h"
#include "ota_identity.h"
#include "reset_button.h"
#include "cloud_client.h"
#include "portal_helpers.h"
#include <cerrno>
#include "esp_attr.h"

#include <algorithm>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>

#include "driver/gpio.h"
#include "driver/temperature_sensor.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_image_format.h"
#include "esp_event.h"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/base64.h"
#include "nvs_flash.h"
#include "psa/crypto.h"

NetworkState network;
ControllerStats controller_stats;

namespace {
constexpr char tag[] = "guard";
constexpr int got_ip = BIT0;
constexpr int disconnect = BIT1;
constexpr uint16_t ota_port = 8443;
constexpr uint16_t discovery_port = 34845;
constexpr char ota_probe[] = "MIDEA-AUX-OTA?";
constexpr char ota_answer[] = "MIDEA-AUX-OTA/1";

std::vector<Appliance> appliances;
std::vector<Wifi> networks;
OtaIdentity ota;
#include "update.inc"
EventGroupHandle_t wifi_events;
esp_netif_t *setup_ap = nullptr;
RTC_NOINIT_ATTR uint32_t portal_request;
constexpr uint32_t open_setup=0x47325331, skip_setup=0x47325332;
std::atomic<bool> hotspot_open{false};
std::atomic<unsigned> web_stage{0};
void portal_tick(int64_t now);

Bytes get_blob(const char *name) {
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

bool put_blob(const char *name, const Bytes &data) {
    nvs_handle_t handle;
    if (nvs_open("midea_guard", NVS_READWRITE, &handle) != ESP_OK) return false;
    bool saved = nvs_set_blob(handle, name, data.data(), data.size()) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return saved;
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

Setup load_setup() {
    Setup setup;
    const auto data = get_blob("setup");
    if (!setup.decode(data)) return {};
    return setup;
}

bool save_setting(const char *name, const Bytes &data) {
    const auto previous = get_blob("setup");
    Setup setup;
    if (!setup.decode(previous)) return false;
    if (std::strcmp(name, "wifi") == 0) setup.wifi = data;
    else if (std::strcmp(name, "devices") == 0) setup.devices = data;
    else return false;
    return put_blob("setup", setup.encode());
}

bool setting_missing(const char *name) {
    // An unreadable or partial installation must never be treated as a blank board.
    nvs_handle_t handle;
    const auto result = nvs_open("midea_guard", NVS_READONLY, &handle);
    if (result == ESP_ERR_NVS_NOT_FOUND) return true;
    if (result != ESP_OK) return false;
    size_t size = 0;
    const auto state = nvs_get_blob(handle, name, nullptr, &size);
    nvs_close(handle);
    return state == ESP_ERR_NVS_NOT_FOUND;
}

bool blank_board() { return setting_missing("setup"); }

bool create_ota(OtaIdentity &identity) {
    if (!setting_missing("ota")) return false;
    const auto data = OtaIdentity::generate();
    return !data.empty() && put_blob("ota", data) && get_blob("ota") == data && identity.load(data);
}

// Both reset paths hold setup_lock. Only clear the application settings.
bool reset_settings() {
    nvs_handle_t handle;
    if (nvs_open("midea_guard", NVS_READWRITE, &handle) != ESP_OK) return false;
    bool cleared = nvs_erase_all(handle) == ESP_OK && nvs_commit(handle) == ESP_OK;
    for (const char *key : {"setup", "ota"}) {
        size_t size = 0;
        if (nvs_get_blob(handle, key, nullptr, &size) != ESP_ERR_NVS_NOT_FOUND) cleared = false;
    }
    nvs_close(handle);
    return cleared;
}

bool merge_profiles(std::vector<Appliance> &added, unsigned verified) {
    const auto existing = load_setup().devices;
    std::vector<Appliance> combined;
    if (!existing.empty() && !read_appliances(existing, combined)) return false;
    if (!combine_profiles(combined, added, verified)) return false;
    const auto bytes = encode_appliances(combined);
    return save_setting("devices", bytes) && load_setup().devices == bytes;
}

bool read_networks(const Bytes &data, std::vector<Wifi> &result) {
    Reader input(data);
    if (input.byte() != 1) return false;
    const unsigned count = input.byte();
    if (count > max_networks) return false;
    std::vector<Wifi> parsed;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned ssid_size = input.byte(), pass_size = input.byte();
        if (!ssid_size || ssid_size > 32 || pass_size > 64 || (pass_size && pass_size < 8)) return false;
        Wifi item{std::string(ssid_size, '\0'), std::string(pass_size, '\0')};
        if (!input.read(item.ssid.data(), ssid_size) || !input.read(item.password.data(), pass_size) ||
            item.ssid.find('\0') != std::string::npos || item.password.find('\0') != std::string::npos)
            return false;
        parsed.push_back(std::move(item));
    }
    if (input.left()) return false;
    result = std::move(parsed);
    return true;
}

Bytes encode_networks(const std::vector<Wifi> &combined) {
    Bytes data{1, uint8_t(combined.size())};
    for (const auto &item : combined) {
        data.push_back(item.ssid.size());
        data.push_back(item.password.size());
        data.insert(data.end(), item.ssid.begin(), item.ssid.end());
        data.insert(data.end(), item.password.begin(), item.password.end());
    }
    return data;
}

std::string status_text(const std::vector<Appliance> &configured, size_t wifi_count, bool ota_available) {
    unsigned pairs = 0;
    for (const auto &item : configured) pairs += item.credentials.size();
    in_addr address{network.address.load()};
    char ip[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, &address, ip, sizeof(ip));
    esp_pm_config_t power{};
    esp_pm_get_configuration(&power);
    char result[420];
    const auto *app = esp_app_get_description();
    const auto id = [](const uint8_t *bytes) {
        char out[17];
        for (size_t i = 0; i < 8; ++i) snprintf(out + i * 2, 3, "%02x", bytes[i]);
        return std::string(out);
    };
    snprintf(result, sizeof(result),
           "version=%s slot=%s devices=%u pairs=%u wifi=%u ip=%s ota=%d online=%u aux_off=%u last_device=%04u "
           "cpu_max_mhz=%d cpu_min_mhz=%d auto_light_sleep=%d poll_s=%d nvs=plain usb_ota=%d build=%s board=%s",
           esp_app_get_description()->version, esp_ota_get_running_partition()->label,
           unsigned(configured.size()), pairs, unsigned(wifi_count), ip,
           ota_available, controller_stats.online.load(), controller_stats.aux_off.load(),
           controller_stats.last_device_suffix.load(), power.max_freq_mhz, power.min_freq_mhz,
           power.light_sleep_enable, status_poll_seconds, int(update_ready.load()),
           id(app->app_elf_sha256).c_str(), id(ota.fingerprint.data()).c_str());
    return result;
}

void status(const std::string &request_id = "") {
    std::vector<Appliance> configured;
    std::vector<Wifi> wifi;
    const Setup saved = load_setup();
    read_appliances(saved.devices, configured);
    read_networks(saved.wifi, wifi);
    printf("MIDEA_STATUS %s%s setup=%s portal=%u\n", request_id.c_str(),
           status_text(configured, wifi.size(), ota.valid()).c_str(), blank_board() ? "empty" : "locked",
           unsigned(hotspot_open.load()));
    fflush(stdout);
}

bool join_wifi(const Wifi &item);

std::string hotspot_name() {
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP));
    char ssid[16];
    snprintf(ssid, sizeof(ssid), "AuxSetup-%02X%02X", mac[4], mac[5]);
    return ssid;
}

// USB and the initial setup hotspot share one pending configuration.
std::mutex setup_lock;
Bytes pending_setup;
Bytes checked_profiles;
unsigned checked_mask{};
std::string confirmation;
int64_t expires_at;


void cancel_trial() {
    checked_profiles.clear();
    checked_mask = 0;
    if (pending_setup.empty()) return;
    pending_setup.clear();
    confirmation.clear();
    if (esp_wifi_disconnect() == ESP_OK && network.address)
        xEventGroupWaitBits(wifi_events, disconnect, pdFALSE, pdFALSE, pdMS_TO_TICKS(1000));
    wifi_config_t empty{};
    esp_wifi_set_config(WIFI_IF_STA, &empty);
}

std::string try_setup(const Bytes &data) {
    if (!blank_board()) return "MIDEA_ERROR configured";
    cancel_trial();
    Setup setup;
    std::vector<Wifi> wifi;
    std::vector<Appliance> selected;
    if (!setup.decode(data) || !read_appliances(setup.devices, selected) ||
        !read_networks(setup.wifi, wifi) || wifi.size() != 1)
        return "MIDEA_ERROR invalid_input";

    pending_setup = data;
    const bool connected = join_wifi(wifi.front());
    const unsigned mask = connected ? check_appliances(selected) : 0;
    char code[17];
    snprintf(code, sizeof(code), "%08" PRIx32 "%08" PRIx32, esp_random(), esp_random());
    confirmation = code;
    expires_at = esp_timer_get_time() + 120'000'000;
    return "MIDEA_OK trial verified=" + std::to_string(mask) +
           " wifi=" + std::to_string(connected) + " " + confirmation;
}

std::string confirm_trial(const std::string &code) {
    if (pending_setup.empty() || code != confirmation || !blank_board() ||
        esp_timer_get_time() >= expires_at) return "MIDEA_ERROR expired";
    if (!put_blob("setup", pending_setup) || get_blob("setup") != pending_setup)
        return "MIDEA_ERROR storage";
    pending_setup.clear();
    confirmation.clear();
    return "MIDEA_OK saved";
}

void restart_controller(bool reset) {
    if (reset && !reset_settings()) {
        puts("MIDEA_ERROR storage");
        fflush(stdout);
        return;
    }
    puts(reset ? "MIDEA_OK reset" : "MIDEA_OK restart");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(300));
    esp_restart();
}

void command(const std::string &line) {
    std::lock_guard<std::mutex> lock(setup_lock);
    if (line.rfind("FW_", 0) == 0) {
        usb_update(line);
        fflush(stdout);
        return;
    }
    if (update.slot) {
        puts("MIDEA_ERROR busy");
        fflush(stdout);
        return;
    }
    if (line == "CANCEL") {
        cancel_trial();
        puts("MIDEA_OK cancelled");
        fflush(stdout);
        return;
    }
    if (line == "OTA CODE") {
        auto code = ota.code();
        if (code.empty()) puts("MIDEA_ERROR ota_unavailable");
        else printf("MIDEA_OK code %s\n", code.c_str());
        fflush(stdout);
        return;
    }
    if (line == "STATUS") {
        status();
        return;
    }
    if (line.size() == 23 && line.compare(0, 7, "STATUS ") == 0 &&
        std::all_of(line.begin() + 7, line.end(), [](unsigned char c) { return std::isxdigit(c); })) {
        status(line.substr(7) + " ");
        return;
    }
    if (line == "OPEN SETUP") {
        portal_request=open_setup;
        printf("MIDEA_OK portal %s\n",hotspot_name().c_str());
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(250));
        esp_restart();
    }
    if (line == "RESTART" || line == "RESET SETTINGS") {
        const bool reset = line == "RESET SETTINGS";
        restart_controller(reset);
        return;
    }
    const size_t separator = line.find(' ');
    if (separator == std::string::npos) return;
    const std::string action = line.substr(0, separator);
    if (action == "SAVE") {
        puts(confirm_trial(line.substr(separator + 1)).c_str());
        fflush(stdout);
        return;
    }
    const char *name = nullptr;
    if (action == "WIFI" || action == "WIFI_APPEND") name = "wifi";
    if (!name && action != "TRY" && action != "CHECK" && action != "ADD") return;
    const auto *encoded = reinterpret_cast<const uint8_t *>(line.data() + separator + 1);
    Bytes data(line.size() - separator);
    size_t size = 0;
    if (mbedtls_base64_decode(data.data(), data.size(), &size, encoded, line.size() - separator - 1)) {
        puts("MIDEA_ERROR invalid_input");
        fflush(stdout);
        return;
    }
    data.resize(size);
    if (action == "TRY") {
        puts(try_setup(data).c_str());
        fflush(stdout);
        return;
    }
    // A USB check only vouches for the exact list and order it received.
    const unsigned verified = action == "ADD" && data == checked_profiles ? checked_mask : 0;
    cancel_trial();
    std::vector<Appliance> parsed_appliances;
    if (action == "CHECK" || action == "ADD") {
        if (!read_appliances(data, parsed_appliances)) puts("MIDEA_ERROR invalid_input");
        else if (action == "CHECK") {
            if (!networks.empty() && !network.address)
                xEventGroupWaitBits(wifi_events, got_ip, pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
            const auto mask = network.address ? check_appliances(parsed_appliances) : 0;
            if (mask) {
                checked_profiles = std::move(data);
                checked_mask = mask;
            }
            printf("MIDEA_OK check verified=%u wifi=%u\n", mask, unsigned(network.address != 0));
        } else {
            puts(merge_profiles(parsed_appliances, verified) ? "MIDEA_OK added" : "MIDEA_ERROR merge");
        }
        fflush(stdout);
        return;
    }
    std::vector<Wifi> parsed_wifi;
    bool valid = read_networks(data, parsed_wifi) && !parsed_wifi.empty();
    if (valid && action == "WIFI_APPEND") {
        std::vector<Wifi> combined;
        read_networks(load_setup().wifi, combined);
        for (auto &item : parsed_wifi) {
            if (std::none_of(combined.begin(), combined.end(), [&](const Wifi &old) {
                    return old.ssid == item.ssid && old.password == item.password;
                })) combined.push_back(std::move(item));
        }
        valid = combined.size() <= max_networks;
        if (valid) {
            data = encode_networks(combined);
        }
    }
    if (valid && save_setting(name, data)) printf("MIDEA_OK %s\n", name);
    else printf("MIDEA_ERROR %s\n", name);
    fflush(stdout);
}

void usb_console(void *) {
    constexpr gpio_num_t boot_pin = GPIO_NUM_0;
    gpio_config_t pin{};
    pin.pin_bit_mask = 1ULL << boot_pin;
    pin.mode = GPIO_MODE_INPUT;
    pin.pull_up_en = GPIO_PULLUP_ENABLE;
    pin.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&pin));
    ResetButton button;
    std::string line;
    bool overflow = false;
    uint8_t buffer[192];
    while (true) {
        const int count = usb_serial_jtag_read_bytes(buffer, sizeof(buffer), pdMS_TO_TICKS(100));
        {
            std::lock_guard<std::mutex> lock(setup_lock);
            const auto now = esp_timer_get_time();
            if (update.slot && now >= update.deadline) update.cancel();
            if (!update.slot && button.sample(gpio_get_level(boot_pin) == 0, now / 1000)) restart_controller(true);
            if (!update.slot && button.take_setup()) {
                portal_request=open_setup;
                esp_restart();
            }
            if (!pending_setup.empty() && now >= expires_at) cancel_trial();
            portal_tick(now);
        }
        for (int i = 0; i < count; ++i) {
            if (buffer[i] == '\n') {
                if (!overflow) command(line);
                line.clear();
                overflow = false;
            } else if (buffer[i] != '\r' && !overflow) {
                if (line.size() < 14000) line.push_back(buffer[i]);
                else overflow = true;
            }
        }
    }
}

void wifi_event(void *, esp_event_base_t base, int32_t event, void *data) {
    if (base == IP_EVENT && event == IP_EVENT_STA_GOT_IP) {
        const auto *lease = static_cast<ip_event_got_ip_t *>(data);
        network.broadcast = lease->ip_info.ip.addr | ~lease->ip_info.netmask.addr;
        ++network.generation;
        network.address = lease->ip_info.ip.addr;
        xEventGroupClearBits(wifi_events, disconnect);
        xEventGroupSetBits(wifi_events, got_ip);
    } else if (base == WIFI_EVENT && event == WIFI_EVENT_STA_DISCONNECTED) {
        network.address = 0;
        ++network.generation;
        xEventGroupClearBits(wifi_events, got_ip);
        xEventGroupSetBits(wifi_events, disconnect);
    }
}

bool join_wifi(const Wifi &item) {
    wifi_config_t config{};
    std::memcpy(config.sta.ssid, item.ssid.data(), item.ssid.size());
    std::memcpy(config.sta.password, item.password.data(), item.password.size());
    config.sta.threshold.authmode = item.password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
    config.sta.pmf_cfg.capable = true;
    xEventGroupClearBits(wifi_events, got_ip | disconnect);
    if (esp_wifi_set_config(WIFI_IF_STA, &config) != ESP_OK || esp_wifi_connect() != ESP_OK) return false;
    const auto bits = xEventGroupWaitBits(wifi_events, got_ip | disconnect, pdFALSE, pdFALSE,
                                          pdMS_TO_TICKS(16000));
    return (bits & got_ip) && network.address;
}

void wifi_connect(void *) {
    const unsigned retry_delays[] = {5000, 10000, 20000, 40000, 60000};
    unsigned retry = 0;
    size_t preferred = 0;
    while (true) {
        bool connected = false;
        for (size_t index = 0; index < networks.size(); ++index) {
            const size_t candidate = (preferred + index) % networks.size();
            if (join_wifi(networks[candidate])) {
                preferred = candidate;
                retry = 0;
                connected = true;
                xEventGroupWaitBits(wifi_events, disconnect, pdFALSE, pdFALSE, portMAX_DELAY);
                break;
            }
            esp_wifi_disconnect();
            vTaskDelay(pdMS_TO_TICKS(300));
        }
        if (!connected) {
            vTaskDelay(pdMS_TO_TICKS(retry_delays[retry]));
            retry = std::min<unsigned>(retry + 1, 4);
        }
    }
}

bool authorized(httpd_req_t *request) {
    if (!ota.valid()) return false;
    char authorization[80];
    const std::string expected = "Bearer " + OtaIdentity::hex_string(ota.token);
    unsigned difference = 0;
    if (httpd_req_get_hdr_value_str(request, "Authorization", authorization, sizeof(authorization)) != ESP_OK ||
        std::strlen(authorization) != expected.size()) {
        return false;
    }
    for (size_t i = 0; i < expected.size(); ++i) difference |= authorization[i] ^ expected[i];
    return difference == 0;
}

esp_err_t unauthorized(httpd_req_t *request) {
    // Let the server drain any unread body before closing the connection.
    httpd_resp_set_status(request, "401 Unauthorized");
    return httpd_resp_sendstr(request, "Unauthorized");
}

bool read_chip_temperature(float &celsius) {
    const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    temperature_sensor_handle_t sensor = nullptr;
    if (temperature_sensor_install(&config, &sensor) != ESP_OK) return false;

    esp_err_t result = temperature_sensor_enable(sensor);
    if (result == ESP_OK) {
        result = temperature_sensor_get_celsius(sensor, &celsius);
        temperature_sensor_disable(sensor);
    }
    temperature_sensor_uninstall(sensor);
    return result == ESP_OK;
}

esp_err_t local_status(httpd_req_t *request) {
    char temperature[16] = "unavailable";
    float celsius;
    if (read_chip_temperature(celsius))
        std::snprintf(temperature, sizeof(temperature), "%.1f", double(celsius));

    char signal[16] = "unavailable";
    int rssi;
    if (esp_wifi_sta_get_rssi(&rssi) == ESP_OK)
        std::snprintf(signal, sizeof(signal), "%d", rssi);

    std::string body = status_text(appliances, networks.size(), ota.valid());
    body += hotspot_open ? "\nportal=1" : "\nportal=0";
    body += "\nsetup_step="+std::to_string(web_stage.load());
    for (size_t i = 0; i < appliances.size(); ++i) {
        const auto &item = appliances[i];
        const auto activity = ac_activity(i);
        const char *state = item.credentials.empty() ? "pending" :
                            activity.online ? "online" : "offline";
        char info[68];
        snprintf(info, sizeof(info), "\nac%u=%s,%04u,%s", unsigned(i + 1),
                 item.model.data(), unsigned(item.id % 10000), state);
        body += info;
        if (!hotspot_open) {
            const auto prefix = "\nac" + std::to_string(i+1);
            if (!item.name.empty()) body += prefix + "_name=" + encoded_label(item.name);
            if (!item.room.empty()) body += prefix + "_room=" + encoded_label(item.room);
            if (!setup_ap) activity.append_status(body, prefix);
        }
    }
    // Sample uptime after the AC snapshots so no event appears in the future.
    char snapshot[160];
    std::snprintf(snapshot, sizeof(snapshot),
                  "\nchip_temp_c=%s\nwifi_rssi_dbm=%s\nuptime_s=%" PRId64 "\nheap_internal_free_bytes=%" PRIu32,
                  temperature, signal, esp_timer_get_time() / 1'000'000, esp_get_free_internal_heap_size());
    body += snapshot;
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, body.c_str());
}

#include "portal.inc"

esp_err_t web_home(httpd_req_t *request) {
    extern const char html[] asm("_binary_status_html_start");
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const bool hotspot=from_hotspot(request);
    constexpr char policy[]="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                            "frame-ancestors 'none'; form-action 'none'; base-uri 'none'; connect-src 'self'";
    std::string csp=policy;
    if (hotspot) csp+=" http://*:80/setup-ready";
    httpd_resp_set_hdr(request,"Content-Security-Policy",csp.c_str());
    httpd_resp_set_hdr(request, "Referrer-Policy", "no-referrer");
    extern const char join_html[] asm("_binary_join_html_start");
    extern const char enroll_html[] asm("_binary_enroll_html_start");
    if (hotspot) {
        if (!on_interface(request,true)) return redirect_to_setup(request);
        return httpd_resp_sendstr(request,join_html);
    }
    if (setup_ap && !hotspot_open && !strcmp(request->uri,"/") && on_interface(request,false))
        return httpd_resp_sendstr(request,enroll_html);
    return httpd_resp_sendstr(request, html);
}

esp_err_t receive_update(httpd_req_t *request);

httpd_handle_t start_web() {
    httpd_handle_t server = nullptr;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_open_sockets = 3;
    config.recv_wait_timeout = 4;
    config.lru_purge_enable = true;
    config.stack_size = setup_ap ? 20480 : 10240;
    config.max_uri_handlers = setup_ap ? 18 : 4;
    if (httpd_start(&server, &config) != ESP_OK) return nullptr;
    auto add = [&](const char *uri, httpd_method_t method, esp_err_t (*handle)(httpd_req_t *)) {
        httpd_uri_t handler{};
        handler.uri = uri;
        handler.method = method;
        handler.handler = handle;
        return httpd_register_uri_handler(server, &handler) == ESP_OK;
    };
    bool ok=add("/", HTTP_GET, web_home) && add("/status", HTTP_GET, local_status);
    if (!setup_ap && ota.valid()) {
        ok = ok && add("/firmware", HTTP_POST, [](httpd_req_t *request) {
            char pin[65]{};
            if (httpd_req_get_hdr_value_str(request, "X-Guard-Pin", pin, sizeof(pin)) != ESP_OK ||
                OtaIdentity::hex_string(ota.fingerprint) != pin) return unauthorized(request);
            return receive_update(request);
        });
    }
    if (setup_ap) {
        ok=ok && add("/setup",HTTP_GET,web_home)
              && add("/networks",HTTP_GET,available_networks)
              && add("/setup-ready",HTTP_GET,setup_ready)
              && httpd_register_err_handler(server,HTTPD_404_NOT_FOUND,setup_missing)==ESP_OK;
        for (const char *uri : {"/join","/leave","/session","/verify","/commit","/cancel"})
            ok=ok && add(uri,HTTP_POST,setup_post);
        for (const auto &route:cloud_client::routes) ok=ok && add(route.local,HTTP_POST,setup_post);
    }
    if (!ok) {
        httpd_stop(server);
        return nullptr;
    }
    return server;
}

esp_err_t receive_update(httpd_req_t *request) {
    if (!authorized(request)) return unauthorized(request);
    std::unique_lock<std::mutex> guard(setup_lock, std::try_to_lock);
    auto reject = [request](const char *status, const char *reason) {
        httpd_resp_set_status(request, status);
        return httpd_resp_sendstr(request, reason);
    };
    if (!guard || !update_ready || update.slot) return reject("409 Conflict", "Update unavailable");
    if (!update.start(request->content_len)) return reject("400 Bad Request", "Invalid application size");

    auto buffer = std::make_unique<uint8_t[]>(4096);
    while (update.written < update.expected) {
        size_t size = std::min<size_t>(4096, update.expected - update.written);
        size_t received = 0;
        while (received < size) {
            int count = httpd_req_recv(request, reinterpret_cast<char *>(buffer.get() + received), size - received);
            if (count <= 0 || esp_timer_get_time() > update.deadline) {
                update.cancel();
                return reject("400 Bad Request", "Incomplete application");
            }
            received += count;
        }
        if (!update.append(buffer.get(), size)) {
            update.cancel();
            return reject("400 Bad Request", "Invalid application");
        }
    }
    if (!update.finish()) return reject("400 Bad Request", "Image verification failed");
    httpd_resp_sendstr(request, "Update verified; rebooting");
    vTaskDelay(pdMS_TO_TICKS(250));
    esp_restart();
    return ESP_OK;
}

void ota_service(void *) {
    httpd_handle_t server = nullptr;
    httpd_handle_t viewer = nullptr;
    int udp = -1;
    unsigned generation = 0;
    while (true) {
        if (!network.address || generation != network.generation) {
            if (server) {
                httpd_ssl_stop(server);
                server = nullptr;
            }
            if (viewer) {
                httpd_stop(viewer);
                viewer = nullptr;
            }
            if (udp >= 0) close(udp);
            udp = -1;
            generation = network.generation;
        }
        if (!viewer && network.address) viewer = start_web();
        if (!server && ota.valid() && network.address) {
            httpd_ssl_config_t config = HTTPD_SSL_CONFIG_DEFAULT();
            config.port_secure = ota_port;
            config.httpd.max_open_sockets = 3;
            config.httpd.recv_wait_timeout = 8;
            config.servercert = ota.certificate.data();
            config.servercert_len = ota.certificate.size();
            config.prvtkey_pem = ota.private_key.data();
            config.prvtkey_len = ota.private_key.size();
            if (httpd_ssl_start(&server, &config) == ESP_OK) {
                httpd_uri_t handler{};
                handler.uri = "/firmware";
                handler.method = HTTP_POST;
                handler.handler = receive_update;
                if (httpd_register_uri_handler(server, &handler) != ESP_OK) {
                    httpd_ssl_stop(server);
                    server = nullptr;
                }
            }
        }
        if (udp < 0 && (viewer || server)) {
            udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (udp >= 0) {
                timeval timeout{0, 750000};
                setsockopt(udp, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
                sockaddr_in address{};
                address.sin_family = AF_INET;
                address.sin_port = htons(discovery_port);
                if (bind(udp, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0) {
                    close(udp);
                    udp = -1;
                }
            }
        }
        if (udp >= 0) {
            char buffer[64];
            sockaddr_in sender{};
            socklen_t size = sizeof(sender);
            const auto count = recvfrom(udp, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr *>(&sender), &size);
            constexpr size_t probe_size = sizeof(ota_probe) - 1;
            const bool targeted = ota.valid() && count == int(probe_size + ota.fingerprint.size()) &&
                !std::memcmp(buffer + probe_size, ota.fingerprint.data(), ota.fingerprint.size());
            if ((count == probe_size || targeted) && !std::memcmp(buffer, ota_probe, probe_size))
                sendto(udp, ota_answer, sizeof(ota_answer) - 1, 0, reinterpret_cast<sockaddr *>(&sender), size);
        } else {
            vTaskDelay(pdMS_TO_TICKS(1500));
        }
    }
}
} // namespace

extern "C" void app_main() {
    // Check the layout before opening the configuration partition.
    const auto *settings = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
    if (!settings || settings->address != 0x9000 || settings->size != 0x8000) {
        ESP_LOGE(tag, "Unexpected configuration partition layout");
        abort();
    }
    ESP_ERROR_CHECK(nvs_flash_init());
    if (psa_crypto_init() != PSA_SUCCESS) abort();
    const Setup saved = load_setup();
    read_appliances(saved.devices, appliances);
    read_networks(saved.wifi, networks);
    ota.load(get_blob("ota"));

    usb_serial_jtag_driver_config_t serial{.tx_buffer_size = 512, .rx_buffer_size = 4096};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&serial));
    usb_serial_jtag_vfs_use_driver();

    esp_pm_config_t power{.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
                          .min_freq_mhz = 40, .light_sleep_enable = true};
    if (esp_pm_configure(&power) != ESP_OK) ESP_LOGW(tag, "Automatic light sleep unavailable");
    {
        wifi_events = xEventGroupCreate();
        if (!wifi_events) abort();
        ESP_ERROR_CHECK(esp_netif_init());
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        auto *station = esp_netif_create_default_wifi_sta();
        if (!station) abort();
        ESP_ERROR_CHECK(esp_netif_set_hostname(station, "midea-aux-guard"));
        const uint32_t request=esp_reset_reason()==ESP_RST_SW ? portal_request : 0;
        portal_request=0;
        if ((blank_board() && request!=skip_setup) || (request==open_setup && (!networks.empty() || blank_board()))) {
            setup_ap = esp_netif_create_default_wifi_ap();
            if (!setup_ap) abort();
        }
        wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&wifi));
        ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
        ESP_ERROR_CHECK(esp_wifi_set_mode(setup_ap ? WIFI_MODE_APSTA : WIFI_MODE_STA));
        if (setup_ap) {
            wifi_config_t config{};
            const auto ssid = hotspot_name();
            std::copy(ssid.begin(), ssid.end(), config.ap.ssid);
            config.ap.ssid_len = ssid.size();
            hotspot_open = true;
            web_stage = 1;
            trial.expires = esp_timer_get_time() + 300 * second_us;
            config.ap.max_connection = 1;
            config.ap.authmode = WIFI_AUTH_OPEN;
            ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &config));
        }
        ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, nullptr));
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, nullptr));
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
    }
    // First USB enrollment and configured boards without a code provision on boot.
    if (!networks.empty() && !ota.valid() && !create_ota(ota))
        ESP_LOGE(tag, "Could not initialize OTA");
    if (setup_ap && !networks.empty()) {
        // Settle the STA channel before a client joins the setup AP.
        join_wifi(networks.front());
    }
    if (setup_ap && !start_web()) {
        portal_request=skip_setup;
        esp_restart();
    }
    if (setup_ap && xTaskCreate(captive_dns,"setup-dns",4096,nullptr,4,nullptr)!=pdPASS)
        ESP_LOGW(tag,"Use the manual address to set up Wi-Fi");
    if (!setup_ap && !networks.empty()) {
        if (xTaskCreate(wifi_connect, "wifi-connect", 4096, nullptr, 5, nullptr) != pdPASS) abort();
        start_midea(appliances);
        if (xTaskCreate(ota_service, "lan-services", 6144, nullptr, 4, nullptr) != pdPASS) abort();
    }
    status();
    if (xTaskCreate(usb_console, "usb-config", 10240, nullptr, 5, nullptr) != pdPASS) abort();

    // Keep rollback available until all required local tasks have started.
    // No Wi-Fi or AC connection is required for this check.
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
        if (setup_ap || networks.empty() || appliances.empty() || !ota.valid()) {
            ESP_LOGE(tag, "Cannot load saved settings after OTA");
            ESP_ERROR_CHECK(esp_ota_mark_app_invalid_rollback_and_reboot());
            return;
        }
        ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
    }
    update_ready = !setup_ap && !networks.empty() && !appliances.empty() && ota.valid();
}
