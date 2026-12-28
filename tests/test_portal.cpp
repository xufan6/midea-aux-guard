#include "portal_helpers.h"
#include <cassert>
#include <string>
#include <vector>
using namespace portal;

static std::vector<uint8_t> question(std::string name, unsigned type=1) {
    std::vector<uint8_t> data{0x7a,0x45,1,0,0,1,0,0,0,0,0,0};
    size_t start=0;
    while (start<name.size()) {
        auto end=name.find('.',start);
        if (end==std::string::npos) end=name.size();
        data.push_back(uint8_t(end-start));
        data.insert(data.end(),name.begin()+start,name.begin()+end);
        start=end+1;
    }
    data.insert(data.end(),{0,0,uint8_t(type),0,1});
    return data;
}

int main() {
    // A review started at 590 s may finish at 709 s, but cannot start another one.
    assert(can_submit("/verify", 590, 600, 0));
    for (auto path : {"/verify", "/session", "/cloud/login"})
        assert(!can_submit(path, 600, 600, 710));
    for (auto path : {"/commit", "/cancel"}) {
        assert(can_submit(path, 709, 600, 710));
        assert(!can_submit(path, 710, 600, 710));
        assert(!can_submit(path, 600, 600, 0));
    }
    for (auto name : {"CAPTIVE.apple.com","connectivitycheck.gstatic.com","www.msftconnecttest.com"}) {
        auto q=question(name);
        const auto len=q.size();
        q.resize(576);
        for (size_t n=0;n<len;n++) {
            auto short_packet=q;
            assert(!dns_reply(short_packet.data(),n,q.size()));
        }
        assert(!dns_reply(q.data(),len,len));
        auto n=dns_reply(q.data(),len,q.size());
        assert(n==len+16 && q[0]==0x7a && q[1]==0x45 && q[7]==1 && (q[2]&0x80));
        assert(q[n-4]==192 && q[n-3]==168 && q[n-2]==4 && q[n-1]==1);
        assert(!dns_reply(q.data(),n,q.size()));
    }
    auto unsupported=question("example.invalid");
    assert(dns_reply(unsupported.data(),unsupported.size(),unsupported.size())==unsupported.size());
    assert(unsupported[3]==3 && !unsupported[7]);
    auto ipv6=question("captive.apple.com",28);
    assert(dns_reply(ipv6.data(),ipv6.size(),ipv6.size())==ipv6.size());
    assert(!ipv6[3] && !ipv6[7]);
    auto compressed=question("captive.apple.com");
    compressed[12]=0xc0;
    assert(!dns_reply(compressed.data(),compressed.size(),compressed.size()));

    std::vector<Network> networks;
    remember(networks,{"",-10,false});
    remember(networks,{std::string(33,'x'),-15,true});
    remember(networks,{"Test",-80,false});
    remember(networks,{"Test",-40,false});
    remember(networks,{"Test",-20,true});
    remember(networks,{"<hi>",-30,true});
    remember(networks,{"\xe5\xae\xb6",-65,false});
    assert(network_list(networks)=="-30 1 3c68693e\n-40 0 54657374\n-65 0 e5aeb6\n");
}
