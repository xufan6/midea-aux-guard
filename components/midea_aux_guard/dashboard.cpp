#include "esphome/core/defines.h"
#ifdef USE_AUX_GUARD_DASHBOARD
#include "guard.h"
#include "guard_storage.h"
#include "firmware.h"
#include "ac_activity.h"
#include "portal_helpers.h"
#include "cloud_client.h"
#include "esphome/core/application.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/components/wifi/wifi_component.h"
#include "driver/temperature_sensor.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cinttypes>
#include <memory>
#include <string_view>

namespace esphome::midea_aux_guard {
namespace {
constexpr int64_t second_us = 1000000;
Guard *controller;
const std::vector<Appliance> *profiles;
std::atomic<bool> hotspot_open{false};
std::atomic<uint32_t> setup_until{0};
std::atomic<bool> work_pending{false};

uint32_t seconds() { return uint32_t(esp_timer_get_time() / second_us); }
bool enrollment_open() { return ::network.address && seconds() < setup_until; }

struct Review {
    Bytes proposal;
    std::string ticket;
    int64_t confirm_by{};
};
Review review;

bool put_blob(const char *name, const Bytes &data) {
    nvs_handle_t handle;
    if (nvs_open("midea_guard", NVS_READWRITE, &handle) != ESP_OK) return false;
    bool saved = nvs_set_blob(handle, name, data.data(), data.size()) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return saved;
}

bool destination_ip(httpd_req_t *r, in_addr &local) {
    sockaddr_storage endpoint{};
    socklen_t len=sizeof(endpoint);
    if (getsockname(httpd_req_to_sockfd(r), reinterpret_cast<sockaddr*>(&endpoint), &len) != 0) return false;
    if (endpoint.ss_family==AF_INET) {
        local=reinterpret_cast<const sockaddr_in*>(&endpoint)->sin_addr;
    }
#if CONFIG_LWIP_IPV6
    else if (endpoint.ss_family==AF_INET6) {
        // ESP-IDF's dual-stack listener represents IPv4 peers using IPv4-mapped IPv6.
        const auto &v6=reinterpret_cast<const sockaddr_in6*>(&endpoint)->sin6_addr;
        if (!IN6_IS_ADDR_V4MAPPED(&v6)) return false;
        memcpy(&local,&v6.s6_addr[12],sizeof(local));
    }
#endif
    else return false;
    return true;
}

std::string random_hex() {
    char code[33];
    snprintf(code,sizeof(code),"%08" PRIx32 "%08" PRIx32 "%08" PRIx32 "%08" PRIx32,
             esp_random(),esp_random(),esp_random(),esp_random());
    return code;
}

// Bind only to this IP and interface. Do not run during normal operation.
void captive_dns(void *) {
    auto *setup_ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    int fd=::socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    struct ifreq ap{};
    sockaddr_in bind_to{};
    bind_to.sin_family=AF_INET;
    bind_to.sin_port=htons(53);
    bind_to.sin_addr.s_addr=inet_addr("192.168.4.1");
    timeval timeout{.tv_sec=0,.tv_usec=300000};
    if (setup_ap && fd>=0 && esp_netif_get_netif_impl_name(setup_ap,ap.ifr_name)==ESP_OK &&
        setsockopt(fd,SOL_SOCKET,SO_BINDTODEVICE,&ap,sizeof(ap))==0 &&
        setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))==0 &&
        bind(fd,reinterpret_cast<sockaddr*>(&bind_to),sizeof(bind_to))==0) {
        uint8_t buffer[576];
        while (hotspot_open.load()) {
            sockaddr_in peer{};
            socklen_t n=sizeof(peer);
            const int len=recvfrom(fd,buffer,sizeof(buffer),0,reinterpret_cast<sockaddr*>(&peer),&n);
            if (len<0) {
                if (errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR) continue;
                break;
            }
            if ((ntohl(peer.sin_addr.s_addr)>>8)!=0xc0a804) continue;
            const auto size=portal::dns_reply(buffer,size_t(len),sizeof(buffer));
            if (size && hotspot_open.load())
                sendto(fd,buffer,size,0,reinterpret_cast<sockaddr*>(&peer),n);
        }
    } else {
        ESP_LOGW("guard","Setup DNS unavailable. Open the AP address directly.");
    }
    if (fd>=0) close(fd);
    vTaskDelete(nullptr);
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


    const auto &appliances = *profiles;
    esp_pm_config_t pm{};
    esp_pm_get_configuration(&pm);
    in_addr ip{::network.address.load()};
    char address[INET_ADDRSTRLEN]{}, header[420];
    inet_ntop(AF_INET, &ip, address, sizeof(address));
    unsigned pairs = 0;
    for (const auto &ac : appliances) pairs += ac.credentials.size();
    const auto *app = esp_app_get_description();
    char build[17]{};
    for (size_t i = 0; i < 8; ++i) std::snprintf(build + i * 2, 3, "%02x", app->app_elf_sha256[i]);
    std::snprintf(header, sizeof(header),
        "runtime=esphome chip=" ESPHOME_VARIANT " version=%s slot=%s build=%s devices=%u pairs=%u ip=%s wifi=%u setup_step=%d "
        "online=%u aux_off=%u cpu_min_mhz=%d cpu_max_mhz=%d auto_light_sleep=%d poll_s=%d",
        ESPHOME_PROJECT_VERSION, esp_ota_get_running_partition()->label, build, unsigned(appliances.size()),
        pairs, address, unsigned(wifi::global_wifi_component->has_sta()), enrollment_open() ? 2 : 0, controller_stats.online.load(), controller_stats.aux_off.load(),
        pm.min_freq_mhz, pm.max_freq_mhz, pm.light_sleep_enable, status_poll_seconds);
    std::string body(header);
    for (size_t i = 0; i < appliances.size(); ++i) {
        const auto &item = appliances[i];
        const auto activity = ac_activity(i);
        const char *state = item.credentials.empty() ? "pending" :
                            activity.online ? "online" : "offline";
        char info[68];
        snprintf(info, sizeof(info), "\nac%u=%s,%04u,%s", unsigned(i + 1),
                 item.model.data(), unsigned(item.id % 10000), state);
        body += info;
        {
            const auto prefix = "\nac" + std::to_string(i+1);
            if (!item.name.empty()) body += prefix + "_name=" + encoded_label(item.name);
            if (!item.room.empty()) body += prefix + "_room=" + encoded_label(item.room);
            activity.append_status(body, prefix);
        }
    }
    // Sample uptime after the AC snapshots so no event appears in the future.
    char snapshot[160];
    std::snprintf(snapshot, sizeof(snapshot),
                  "\nchip_temp_c=%s\nwifi_rssi_dbm=%s\nuptime_s=%" PRId64 "\nheap_internal_free_bytes=%" PRIu32,
                  temperature, signal, esp_timer_get_time() / 1'000'000, esp_get_free_internal_heap_size());
    body += snapshot;
    body += firmware::status();
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, body.c_str());
}

std::string available_networks() {
    std::vector<portal::Network> list;
    auto *wifi = wifi::global_wifi_component;
    {
        wifi::ScanResultsLock lock(wifi);
        for (const auto &entry : wifi->get_scan_result()) {
            auto name = entry.get_ssid();
            if (!entry.get_is_hidden())
                portal::remember(list, {std::string(name.c_str(), name.size()), entry.get_rssi(), !entry.get_with_auth()});
        }
    }
    return portal::network_list(list);
}

std::string preview(const std::string &body) {
    review = {};
    std::vector<Appliance> incoming;
    if (!read_appliances(Bytes(body.begin(), body.end()), incoming)) return "INVALID";
    unsigned verified = check_appliances(incoming, int64_t(setup_until.load()) * second_us);
    if (!enrollment_open()) return "EXPIRED";
    auto combined = *profiles;
    if (!combine_profiles(combined, incoming, verified)) return "FULL";
    review.proposal = encode_appliances(combined);
    review.ticket = random_hex();
    const auto now = esp_timer_get_time();
    const auto remaining = (int64_t(setup_until.load()) * second_us - now) / second_us;
    const auto ttl = std::min<int64_t>(120, remaining);
    if (ttl <= 0) return "EXPIRED";
    review.confirm_by = now + ttl * second_us;
    return "OK " + std::to_string(verified) + " " + review.ticket + " " + std::to_string(ttl);
}

void setup_request(httpd_req_t *req, const std::string &body) {
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const std::string path(req->uri);
    if (!enrollment_open()) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Reopen setup with BOOT");
        return;
    }
    std::string reply;
    bool restart = false;
    if (path == "/session") {
        reply = "OK";
    } else if (path == "/verify") {
        reply = preview(body);
    } else if (path == "/commit") {
        if (review.proposal.empty() || body != review.ticket || esp_timer_get_time() >= review.confirm_by) {
            reply = "EXPIRED";
        } else if (!put_blob("devices", review.proposal) || get_blob("devices") != review.proposal) {
            reply = "STORAGE";
        } else {
            reply = "OK";
            restart = true;
            review = {};
            setup_until = 0;
        }
    } else if (path == "/cancel") {
        setup_until = 0;
        review = {};
        reply = "OK";
    } else {
        for (const auto &route : cloud_client::routes) {
            if (path == route.local) {
                if (cloud_client::send(req, route.alias, body) != ESP_OK)
                    httpd_sess_trigger_close(req->handle, httpd_req_to_sockfd(req));
                return;
            }
        }
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Unknown request");
        return;
    }
    httpd_resp_sendstr(req, reply.c_str());
    if (restart) controller->restart_after_save();
}

// Keep TLS, status previews and flash writes off ESPHome's loop and small HTTP stack.
// ESP-IDF owns the async request until the single worker completes it.
struct Work {
    httpd_req_t *req{};
    std::string body;
};
void work_task(void *arg) {
    {
        std::unique_ptr<Work> work(static_cast<Work *>(arg));
        setup_request(work->req, work->body);
        httpd_req_async_handler_complete(work->req);
    }
    work_pending = false;
    vTaskDelete(nullptr);
}

bool on_ap(httpd_req_t *req) {
    in_addr address{};
    return hotspot_open && destination_ip(req, address) && address.s_addr == inet_addr("192.168.4.1");
}

bool on_station(httpd_req_t *req) {
    in_addr address{};
    if (!::network.address || !destination_ip(req, address) || address.s_addr != ::network.address) return false;
    char host[84]{}, ip[INET_ADDRSTRLEN]{};
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK ||
        !inet_ntop(AF_INET, &address, ip, sizeof(ip))) return false;
    std::string domain = App.get_name().c_str();
    domain += ".local";
    for (auto &c : host) c = char(std::tolower(static_cast<unsigned char>(c)));
    return host == std::string(ip) || host == std::string(ip) + ":80" || host == domain || host == domain + ":80";
}

void page(httpd_req_t *req, const char *body) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
        "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
        "frame-ancestors 'none'; form-action 'none'; base-uri 'none'; connect-src 'self'");
    httpd_resp_sendstr(req, body);
}

class Dashboard final : public AsyncWebHandler {
 public:
    bool canHandle(AsyncWebServerRequest *request) const override {
        httpd_req_t *req = *request;
        std::string_view path(req->uri);
        if (request->method() == HTTP_GET)
            return path == "/" || path == "/status" || path == "/setup" || path == "/networks" || on_ap(req);
        return request->method() == HTTP_POST &&
               (path == "/firmware/check" || path == "/firmware/install" ||
                path == "/rescan" || path == "/join" || path == "/session" || path == "/verify" || path == "/commit" ||
                path == "/cancel" || path.starts_with("/cloud/"));
    }

    void handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) override {
        if (index == 0) body_.clear();
        if (total > 4096 || index != body_.size() || len > total - index) return;
        body_.append(reinterpret_cast<const char *>(data), len);
    }

    void handleRequest(AsyncWebServerRequest *request) override {
        httpd_req_t *req = *request;
        const std::string_view path(req->uri);
        const bool ap = on_ap(req);
        if (!ap && !on_station(req)) return request->send(403);
        if (request->method() == HTTP_GET) {
            extern const char join_html[] asm("_binary_join_html_start");
            extern const char status_html[] asm("_binary_status_html_start");
            extern const char enroll_html[] asm("_binary_enroll_html_start");
            if (ap) {
                if (path == "/networks") {
                    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
                    return request->send(200, "text/plain", available_networks().c_str());
                }
                if (path != "/" && path != "/setup") {
                    httpd_resp_set_status(req, "302 Found");
                    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
                    httpd_resp_sendstr(req, "");
                    return;
                }
                return page(req, join_html);
            }
            if (path == "/status") {
                local_status(req);
                return;
            }
            if (path == "/setup" && enrollment_open()) return page(req, enroll_html);
            if (path == "/" || path == "/setup") return page(req, status_html);
            return request->send(404);
        }
        std::string body;
        body.swap(body_);
        if (path == "/firmware/check" || path == "/firmware/install") {
            if (ap) return request->send(403);
            return firmware::command(req, body);
        }
        char header[8]{};
        if (httpd_req_get_hdr_value_str(req, "X-Setup", header, sizeof(header)) != ESP_OK ||
            std::strcmp(header, ap ? "wifi" : "lan") != 0 || (path == "/join" || path == "/rescan") != ap)
            return request->send(403);
        char type[48]{};
        const char *expected = path.starts_with("/cloud/") ? "application/json; charset=utf-8" : "application/octet-stream";
        if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type)) != ESP_OK ||
            std::strcmp(type, expected) != 0 || body.empty() || body.size() != request->contentLength())
            return request->send(400);
        if (path == "/rescan") {
            controller->rescan();
            return request->send(200, "text/plain", "OK");
        }
        if (ap) {
            size_t n = uint8_t(body.front());
            if (n == 0 || n > 32 || body.size() < n + 1 || body.size() > n + 65 ||
                body.find('\0') != std::string::npos) return request->send(400);
            auto pass = body.substr(n + 1);
            if (pass.size() && pass.size() < 8) return request->send(400);
            controller->configure_wifi(body.substr(1, n), std::move(pass));
            return request->send(200, "text/plain", "OK");
        }
        if (!enrollment_open()) return request->send(403);
        if (work_pending.exchange(true)) return request->send(409);
        auto *work = new Work{nullptr, std::move(body)};
        if (httpd_req_async_handler_begin(req, &work->req) != ESP_OK) {
            delete work;
            work_pending = false;
            return request->send(503);
        }
        if (xTaskCreate(work_task, "guard-setup", 14336, work, 3, nullptr) != pdPASS) {
            httpd_resp_send_err(work->req, HTTPD_500_INTERNAL_SERVER_ERROR, "Setup unavailable");
            httpd_req_async_handler_complete(work->req);
            delete work;
            work_pending = false;
        }
    }

 private:
    std::string body_;  // The ESP-IDF web server delivers request bodies serially.
};
Dashboard dashboard;
}  // namespace

void Guard::open_enrollment() {
    firmware::close_upload();
    if (::network.address) setup_until = seconds() + 600;
}

void Guard::restart_after_save() {
    set_timeout("guard-restart", 500, [] { App.safe_reboot(); });
}

void Guard::rescan() {
    defer([] {
        auto *wifi = wifi::global_wifi_component;
        // With a saved station, Wi-Fi drives scans and retries itself.
        if (hotspot_open && !wifi->has_sta()) wifi->start_scanning();
    });
}

void Guard::configure_wifi(std::string ssid, std::string password) {
    defer([ssid = std::move(ssid), password = std::move(password)] {
        if (hotspot_open) wifi::global_wifi_component->save_wifi_sta(ssid, password);
    });
}

void Guard::start_dashboard_() {
    controller = this;
    profiles = &appliances_;
    const auto saved = get_blob("devices");
    if (!saved.empty() && !read_appliances(saved, appliances_)) {
        appliances_.clear();
        ESP_LOGW("guard", "Invalid AC profiles. Re-enroll using Meiju.");
    }
    auto *base = web_server_base::global_web_server_base;
    firmware::init(this, firmware_update_, &work_pending);
    base->add_handler(&dashboard);
    base->init();
    // ESPHome owns GET, POST and OPTIONS. IDF's wildcard matcher accepts every
    // path for a registered method, so verify the entire URI before reading.
    const httpd_uri_t upload_route{
        .uri = "/firmware/upload",
        .method = HTTP_PUT,
        .handler = [](httpd_req_t *req) -> esp_err_t {
            if (std::strcmp(req->uri, "/firmware/upload") != 0 || !on_station(req) || hotspot_open) {
                httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Unavailable");
                return ESP_FAIL;
            }
            return firmware::upload(req);
        },
    };
    auto server = base->get_server()->get_server();
    if (!server || httpd_register_uri_handler(server, &upload_route) != ESP_OK)
        ESP_LOGE("guard", "Manual updates unavailable");
    this->set_interval("guard-setup", 1000, [first = appliances_.empty()]() mutable {
        auto *wifi = wifi::global_wifi_component;
        bool ap = wifi->is_ap_active();
        firmware::tick(ap);
        if (ap && !hotspot_open.exchange(true)) {
            xTaskCreate(captive_dns, "guard-dns", 4096, nullptr, 3, nullptr);
            if (!wifi->has_sta()) wifi->start_scanning();
        } else if (!ap) {
            hotspot_open = false;
        }
        if (!work_pending.exchange(true)) {
            if (!enrollment_open() || esp_timer_get_time() >= review.confirm_by) review = {};
            work_pending = false;
        }
        if (first && ::network.address) {
            controller->open_enrollment();
            first = false;
        }
    });
}

}  // namespace esphome::midea_aux_guard
#endif
