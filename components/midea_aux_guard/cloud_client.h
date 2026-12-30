#pragma once
#include "esphome/core/defines.h"
#ifdef USE_AUX_GUARD_DASHBOARD
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_http_server.h"

#include <array>
#include <cctype>
#include <cstring>
#include <string>
#include <sys/time.h>

namespace cloud_client {
struct Route { const char *local; const char *alias; };
inline constexpr Route routes[] = {
    {"/cloud/identify", "/v1/user/login/id/get"},
    {"/cloud/login", "/mj/user/login"},
    {"/cloud/appliances", "/v1/appliance/home/list/get"},
    {"/cloud/homes", "/v1/homegroup/list/get"},
    {"/cloud/pairs", "/v2/iot/secure/getToken"},
};

// Use the browser's UTC clock for the first certificate check after a cold boot.
// No calls to an external time service are needed for LAN operation.
inline bool set_clock(const char *value) {
    if (strlen(value) != 10 || strspn(value,"0123456789") != 10) return false;
    const auto seconds = strtoll(value, nullptr, 10);
    if (seconds < 1735689600LL || seconds >= 4102444800LL) return false;
    timeval t{.tv_sec=seconds, .tv_usec=0};
    return settimeofday(&t, nullptr) == 0;
}

inline esp_err_t send(httpd_req_t *req, const char *alias, const std::string &body) {
    std::string url = "https://mp-prod.smartmidea.net/mas/v5/app/proxy?alias=";
    url += alias;
    esp_http_client_config_t config{};
    config.url = url.c_str();
    config.method = HTTP_METHOD_POST;
    config.timeout_ms = 10000;
    config.disable_auto_redirect = true;
    config.buffer_size = 3072;
    config.buffer_size_tx = 3072;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    auto client = esp_http_client_init(&config);
    if (!client) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Client unavailable");
    auto exchange = [&]() {
        if (esp_http_client_set_header(client, "Content-Type", "application/json; charset=utf-8") != ESP_OK)
            return false;
        for (const char *name : {"random","sign","secretVersion","accessToken"}) {
            const size_t n = httpd_req_get_hdr_value_len(req, name);
            if (!n && !strcmp(name, "accessToken")) continue;
            if (!n || n > 2048) return false;
            std::string value(n + 1, '\0');
            if (httpd_req_get_hdr_value_str(req, name, value.data(), value.size()) != ESP_OK) return false;
            value.resize(n);
            if (value.find_first_of("\r\n") != std::string::npos) return false;
            if (!strcmp(name, "random") && !set_clock(value.c_str())) return false;
            if (esp_http_client_set_header(client, name, value.c_str()) != ESP_OK) return false;
        }
        if (esp_http_client_open(client, body.size()) != ESP_OK ||
            esp_http_client_write(client, body.data(), body.size()) != int(body.size())) return false;
        const auto length = esp_http_client_fetch_headers(client);
        if (length < 0 || length > 512*1024 || esp_http_client_get_status_code(client) != 200) return false;
        return true;
    };
    esp_err_t result = ESP_FAIL;
    if (exchange()) {
        // Stream even large households without keeping a cloud response in the heap.
        httpd_resp_set_type(req, "application/json");
        char part[1536];
        size_t total = 0;
        while (true) {
            const int n = esp_http_client_read(client, part, sizeof(part));
            if (n < 0 || total + n > 512*1024) break;
            if (n > 0) {
                if (httpd_resp_send_chunk(req, part, n) != ESP_OK) break;
                total += n;
            }
            if (n == 0) {
                if (total && esp_http_client_is_complete_data_received(client))
                    result = httpd_resp_send_chunk(req, nullptr, 0);
                break;
            }
        }
    } else {
        result = httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Meiju connection failed");
    }
    esp_http_client_cleanup(client);
    return result;
}
} // namespace cloud_client

#endif
