#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace portal {
// A pending review may finish, but cannot extend the window for new requests.
inline bool can_submit(const std::string &path, int64_t now, int64_t expires, int64_t confirm_by) {
    return now < expires || (now < confirm_by && (path == "/commit" || path == "/cancel"));
}

// The setup AP has no upstream DNS. Only answer system portal checks.
inline bool probe_name(const std::string &host) {
    for (auto name : {"captive.apple.com", "www.apple.com", "www.appleiphonecell.com",
                      "www.airport.us", "www.ibook.info", "www.itools.info", "www.thinkdifferent.us",
                      "www.apple.com.cn", "connectivitycheck.gstatic.com", "connectivitycheck.android.com",
                      "connectivitycheck.platform.hicloud.com", "connectivitycheck.platform.hihonorcloud.com",
                      "connect.rom.miui.com", "connectivitycheck.gstatic.cn", "clients3.google.com",
                      "www.google.com", "www.google.cn", "www.gstatic.com", "www.msftconnecttest.com",
                      "ipv6.msftconnecttest.com", "www.msftncsi.com", "dns.msftncsi.com",
                      "detectportal.firefox.com", "nmcheck.gnome.org", "connectivity-check.ubuntu.com"})
        if (host == name) return true;
    return false;
}

// Answer one ordinary IN question in place. Drop malformed questions and
// compression pointers, and omit any EDNS records from the response.
inline size_t dns_reply(uint8_t *p, size_t len, size_t capacity) {
    if (len < 17 || len > capacity || (p[2] & 0xfa) || p[4] || p[5] != 1 || p[6] || p[7] || p[8] || p[9])
        return 0;
    std::string host;
    size_t pos=12;
    while (pos<len && p[pos]) {
        const size_t n=p[pos++];
        if (n>63 || pos+n>=len || pos+n-12>254) return 0;
        if (!host.empty()) host.push_back('.');
        for (size_t i=0;i<n;i++) {
            auto ch=p[pos++];
            if (ch>='A' && ch<='Z') ch+='a'-'A';
            if ((ch<'a' || ch>'z') && (ch<'0' || ch>'9') && ch!='-' && ch!='_') return 0;
            host.push_back(char(ch));
        }
    }
    if (host.empty() || pos+5>len || p[pos+3]!=0 || p[pos+4]!=1) return 0;
    const bool known=probe_name(host);
    const bool answer=known && p[pos+1]==0 && p[pos+2]==1;
    pos+=5;
    // Pointer to QNAME, type A, class IN, zero TTL, IPv4 address.
    constexpr uint8_t record[]={0xc0,12,0,1,0,1,0,0,0,0,0,4,192,168,4,1};
    if (answer && pos+sizeof(record)>capacity) return 0;
    p[2]=uint8_t(0x84 | (p[2]&1));
    p[3]=known ? 0 : 3;
    p[7]=answer ? 1 : 0;
    p[10]=p[11]=0;
    if (answer) {
        memcpy(p+pos,record,sizeof(record));
        pos+=sizeof(record);
    }
    return pos;
}

struct Network {
    std::string ssid;
    int rssi;
    bool open;
};
inline void remember(std::vector<Network> &list, const Network &item) {
    if (item.ssid.empty() || item.ssid.size()>32 || item.ssid.find('\0')!=std::string::npos) return;
    for (auto &old : list) {
        if (old.ssid!=item.ssid) continue;
        // Prefer protected networks if the same name is advertised both ways.
        if ((old.open && !item.open) || (old.open==item.open && old.rssi<item.rssi)) old=item;
        return;
    }
    list.push_back(item);
}

inline std::string network_list(std::vector<Network> &list) {
    std::sort(list.begin(),list.end(),[](const Network &a,const Network &b){
        return a.rssi==b.rssi ? a.ssid<b.ssid : a.rssi>b.rssi;
    });
    // Encode SSID bytes as hex. A name may itself contain newlines or quotes.
    constexpr char digits[]="0123456789abcdef";
    std::string out;
    out.reserve(list.size()*73);
    for (const auto &item : list) {
        out+=std::to_string(item.rssi);
        out+=item.open ? " 1 " : " 0 ";
        for (unsigned char b : item.ssid) {
            out+=digits[b>>4];
            out+=digits[b&15];
        }
        out+='\n';
    }
    return out;
}
} // namespace portal
