#pragma once
#include "esphome/core/defines.h"
#ifdef USE_AUX_GUARD_DASHBOARD
#include "guard.h"
#include "esp_http_server.h"

namespace esphome::midea_aux_guard::firmware {
void init(Guard *guard, http_request::HttpRequestUpdate *update, std::atomic<bool> *busy);
void tick(bool hotspot);
void close_upload();
std::string status();
esp_err_t upload(httpd_req_t *req);
void command(httpd_req_t *req, const std::string &body);
}
#endif
