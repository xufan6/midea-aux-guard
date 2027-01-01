#include "portal_helpers.h"
#include "handoff.h"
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
    Handoff join;
    assert(!join.busy() && !join.matches(123, 1));
    assert(join.start(1) && !join.start(2));
    assert(!join.fresh(2, 123, 1)); // queued, not tried yet
    join.checking(2);
    assert(!join.fresh(3, 123, 2)); // stale lease
    assert(!join.fresh(3, 0, 3)); // DHCP pending
    assert(!join.fresh(31, 123, 3)); // too late
    join.fail("timeout");
    assert(!join.busy() && !join.matches(123, 3));
    assert(join.start(32));
    join.checking(4);
    assert(join.fresh(35, 123, 5));
    join.saved(35, 123, 5);
    assert(join.deadline == 125 && join.matches(123, 5) && !join.start(38));
    assert(!join.matches(0, 5) && !join.matches(123, 6));
    join.fail("lost");
    assert(join.start(282));
    join.checking(6);
    assert(join.deadline == 300 && join.fresh(288, 123, 7));
    join.saved(288, 123, 7);
    assert(join.deadline == 300);
    join.fail("storage");
    assert(!join.start(299));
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
