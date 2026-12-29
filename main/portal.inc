// All handlers run on the same HTTP server. Serialize with USB setup.
struct WebTrial {
    std::string client;
    std::string marker; // Public, per join. Never accepted as a setup credential.
    Bytes wifi;
    Bytes proposal;
    std::string ticket;
    int64_t confirm_by{};
    int64_t close_ap_at{};
    int64_t expires{};
    unsigned calls{};
    unsigned logins{};
};
WebTrial trial;
static constexpr int64_t second_us = 1'000'000;

void portal_tick(int64_t now) {
    if (!setup_ap) return;
    if (trial.close_ap_at && now >= trial.close_ap_at) {
        trial.close_ap_at = 0;
        hotspot_open = false;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        web_stage = 2;
        trial.expires = now + 600 * second_us;
    }
    if (trial.confirm_by && now >= trial.confirm_by) {
        trial.proposal.clear();
        trial.ticket.clear();
        trial.confirm_by = 0;
    }
    if (now >= trial.expires && !trial.confirm_by && pending_setup.empty()) {
        if (networks.empty()) portal_request = skip_setup;
        esp_restart();
    }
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

bool from_hotspot(httpd_req_t *r) {
    in_addr local{};
    return setup_ap && hotspot_open && destination_ip(r,local) && local.s_addr==inet_addr("192.168.4.1");
}

bool on_interface(httpd_req_t *r, bool ap) {
    in_addr local{};
    char host[48]{}, ip[INET_ADDRSTRLEN]{};
    if (!destination_ip(r,local) ||
        httpd_req_get_hdr_value_str(r, "Host", host, sizeof(host)) != ESP_OK ||
        !inet_ntop(AF_INET, &local, ip, sizeof(ip))) return false;
    if (ap ? strcmp(ip,"192.168.4.1") != 0 : local.s_addr != network.address.load()) return false;
    return host == std::string(ip) || host == std::string(ip)+":80";
}

std::string random_hex() {
    char code[33];
    snprintf(code,sizeof(code),"%08" PRIx32 "%08" PRIx32 "%08" PRIx32 "%08" PRIx32,
             esp_random(),esp_random(),esp_random(),esp_random());
    return code;
}

std::string staged_join(const Bytes &data, const char *client) {
    if (trial.client == client && !trial.wifi.empty() && network.address) {
        // AP channel migration can drop the first HTTP response.
    } else {
        if (!trial.client.empty() || !pending_setup.empty()) return "BUSY";
        auto selected = networks;
        std::vector<Wifi> extra;
        if (data.size()==1 && data[0]==0) {
            bool joined=network.address.load()!=0;
            for (const auto &wifi : selected) {
                if(joined)break;
                if (join_wifi(wifi)) {
                    prefer_wifi(selected, wifi);
                    joined=true;
                    break;
                }
                esp_wifi_disconnect();
            }
            if (!joined) return "FAILED";
        } else {
            if (!read_networks(data,extra) || extra.size()!=1) return "INVALID";
            const auto &wifi = extra.front();
            if (!prefer_wifi(selected, wifi)) return "FULL";
            if (network.address) {
                esp_wifi_disconnect();
                xEventGroupWaitBits(wifi_events,disconnect,pdFALSE,pdFALSE,pdMS_TO_TICKS(2000));
            }
            if (!join_wifi(wifi)) {
                esp_wifi_disconnect();
                return "FAILED";
            }
        }
        trial.wifi=encode_networks(selected);
        trial.client=client;
        trial.marker=random_hex();
        trial.close_ap_at=esp_timer_get_time()+120*second_us;
        trial.expires=std::max(trial.expires,trial.close_ap_at);
    }
    in_addr a{network.address.load()};
    char ip[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET,&a,ip,sizeof(ip));
    return std::string("OK ")+ip+" "+trial.marker;
}

std::string preview_enrollment(const Bytes &data) {
    trial.proposal.clear();
    trial.ticket.clear();
    trial.confirm_by=0;
    std::vector<Appliance> added;
    if (trial.wifi.empty() || !read_appliances(data,added)) return "INVALID";
    const auto mask=network.address ? check_appliances(added, trial.expires) : 0;
    const auto now=esp_timer_get_time();
    if (now>=trial.expires) return "EXPIRED";
    auto combined=appliances;
    if (!combine_profiles(combined, added, mask)) return "FULL";
    trial.proposal = Setup{encode_appliances(combined),trial.wifi}.encode();
    trial.ticket=random_hex();
    trial.confirm_by=now+120*second_us;
    web_stage=4;
    return "OK "+std::to_string(mask)+" "+trial.ticket;
}

// The old tab is still on the hotspot origin. It may check the new IP
// without sending the session token or reading any private controller data.
esp_err_t setup_ready(httpd_req_t *req) {
    std::lock_guard<std::mutex> lock(setup_lock);
    if (!setup_ap || hotspot_open || !on_interface(req,false) || trial.marker.empty() ||
        esp_timer_get_time()>=trial.expires)
        return httpd_resp_send_err(req,HTTPD_404_NOT_FOUND,"Not found");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"Access-Control-Allow-Origin","http://192.168.4.1");
    httpd_resp_set_type(req,"text/plain");
    return httpd_resp_sendstr(req,trial.marker.c_str());
}

esp_err_t setup_post(httpd_req_t *req) {
    std::lock_guard<std::mutex> lock(setup_lock);
    const bool ap=hotspot_open;
    // A random AP request ID deduplicates join retries. On the LAN the
    // temporary setup window is open. Require a custom same-origin header
    // so cross-site forms cannot submit settings. No secret in the URL.
    char secret[34]{};
    if (!setup_ap || !on_interface(req,ap) ||
        httpd_req_get_hdr_value_str(req,"X-Setup",secret,sizeof(secret))!=ESP_OK ||
        (ap && (strlen(secret)!=32 || strspn(secret,"0123456789abcdef")!=32 ||
                (strcmp(req->uri,"/join") && strcmp(req->uri,"/leave")))) ||
        (!ap && (strcmp(secret,"lan") || trial.wifi.empty() || !strcmp(req->uri,"/join") || !strcmp(req->uri,"/leave"))))
        return httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"Setup unavailable");
    if (!req->content_len || req->content_len>4096) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid length");
    std::string data(req->content_len,'\0');
    for (size_t pos=0;pos<data.size();) {
        const auto n=httpd_req_recv(req,data.data()+pos,data.size()-pos);
        if (n<=0) return ESP_FAIL;
        pos+=n;
    }
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    const std::string path(req->uri);
    if (!portal::can_submit(path, esp_timer_get_time(), trial.expires, trial.confirm_by))
        return httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"Setup expired");
    bool restart=false;
    std::string response="INVALID";
    if (ap) {
        if (path=="/join") response=staged_join(Bytes(data.begin(),data.end()),secret);
        else if (path=="/leave" && trial.client==secret && !trial.wifi.empty()) {
            response="OK";
            trial.close_ap_at=esp_timer_get_time()+1200000;
        }
    } else if (path=="/session") {
        response="OK";
    } else if (path=="/verify") {
        response=preview_enrollment(Bytes(data.begin(),data.end()));
    } else if (path=="/commit") {
        const bool first = blank_board();
        if (trial.ticket.empty() || trial.proposal.empty() || data!=trial.ticket ||
            esp_timer_get_time()>=trial.confirm_by) {
            response="EXPIRED";
        } else if (!put_blob("setup",trial.proposal) || get_blob("setup")!=trial.proposal) {
            response="STORAGE";
        } else {
            response="OK";
            if (first) {
                // Only this original, no-store save response may show the code.
                OtaIdentity created;
                if (create_ota(created)) response += " " + created.code();
                else response = "OK USB";
            }
            restart=true;
        }
    } else if (path=="/cancel") {
        if (networks.empty()) portal_request=skip_setup;
        response="OK";
        restart=true;
    } else {
        for (const auto &route:cloud_client::routes) {
            if (path!=route.local) continue;
            if (++trial.calls>96 || (path=="/cloud/login" && ++trial.logins>3)) {
                httpd_resp_set_status(req,"429 Too Many Requests");
                return httpd_resp_sendstr(req,"Setup limit reached");
            }
            web_stage=3;
            return cloud_client::send(req,route.alias,data);
        }
    }
    const auto sent=httpd_resp_sendstr(req,response.c_str());
    if (restart) {
        vTaskDelay(pdMS_TO_TICKS(700));
        esp_restart();
    }
    return sent;
}

// The default ESP-IDF SoftAP DHCP server offers its own IP as DNS.
// Bind only to this IP and interface. Do not run during normal operation.
void captive_dns(void *) {
    int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    struct ifreq ap{};
    sockaddr_in bind_to{};
    bind_to.sin_family=AF_INET;
    bind_to.sin_port=htons(53);
    bind_to.sin_addr.s_addr=inet_addr("192.168.4.1");
    timeval timeout{.tv_sec=0,.tv_usec=300000};
    if (fd>=0 && esp_netif_get_netif_impl_name(setup_ap,ap.ifr_name)==ESP_OK &&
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
        ESP_LOGW(tag,"Setup DNS unavailable. Open the AP address directly.");
    }
    if (fd>=0) close(fd);
    vTaskDelete(nullptr);
}

esp_err_t redirect_to_setup(httpd_req_t *r) {
    httpd_resp_set_status(r,"302 Found");
    httpd_resp_set_hdr(r,"Location","http://192.168.4.1/setup");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_type(r,"text/html; charset=utf-8");
    return httpd_resp_sendstr(r,"<!doctype html><title>Aux Guard</title>"
                               "<a href='http://192.168.4.1/setup'>Set up Wi-Fi</a>");
}

esp_err_t setup_missing(httpd_req_t *r, httpd_err_code_t) {
    if (r->method==HTTP_GET && from_hotspot(r)) return redirect_to_setup(r);
    return httpd_resp_send_err(r,HTTPD_404_NOT_FOUND,"Not found");
}

esp_err_t available_networks(httpd_req_t *r) {
    if (!from_hotspot(r) || !on_interface(r,true))
        return httpd_resp_send_err(r,HTTPD_404_NOT_FOUND,"Not found");
    std::lock_guard<std::mutex> lock(setup_lock);
    if (!hotspot_open || !trial.client.empty() || !pending_setup.empty() || esp_timer_get_time()>=trial.expires)
        return httpd_resp_send_err(r,HTTPD_403_FORBIDDEN,"Scan unavailable");
    wifi_scan_config_t config{};
    config.show_hidden=false;
    config.scan_type=WIFI_SCAN_TYPE_ACTIVE;
    config.scan_time.active.min=60;
    config.scan_time.active.max=150;
    if (esp_wifi_scan_start(&config,true)!=ESP_OK)
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Scan busy");
    uint16_t found=0;
    auto result=esp_wifi_scan_get_ap_num(&found);
    std::vector<portal::Network> list;
    wifi_ap_record_t entry{};
    for (unsigned n=0;result==ESP_OK && n<found && n<96;n++) {
        result=esp_wifi_scan_get_ap_record(&entry);
        if (result!=ESP_OK) break;
        const auto *name=reinterpret_cast<const char*>(entry.ssid);
        portal::remember(list,{std::string(name,strnlen(name,32)),entry.rssi,entry.authmode==WIFI_AUTH_OPEN});
    }
    esp_wifi_clear_ap_list();
    if (result!=ESP_OK)
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Scan incomplete");
    const auto text=portal::network_list(list);
    httpd_resp_set_type(r,"text/plain; charset=utf-8");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    return httpd_resp_send(r,text.data(),text.size());
}
