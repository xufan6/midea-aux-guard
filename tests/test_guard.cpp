#include "guard_storage.h"
#include <cassert>

int main() {
    // DHCP changes must invalidate all old endpoints, even with the same address.
    NetworkState link;
    link.connected(0x2a01a8c0, 0x00ffffff);
    assert(link.address == 0x2a01a8c0 && link.broadcast == 0xff01a8c0);
    const unsigned generation = link.generation;
    link.disconnected();
    assert(!link.address && link.generation != generation);
    link.connected(0x2a01a8c0, 0x00ffffff);
    assert(link.generation == generation + 2);
    link.connected(0x1102000a, 0x0000ffff);
    assert(link.address == 0x1102000a && link.broadcast == 0xffff000a);

    assert(get_blob("devices").empty() && !opened);
    Appliance first{}, pending{};
    first.id = 11;
    pending.id = 12;
    first.credentials.resize(2);
    std::memcpy(first.model.data(), "UNIT0011", 8);
    std::memcpy(pending.model.data(), "UNIT0012", 8);
    record = encode_appliances({first, pending});
    std::vector<Appliance> loaded;
    assert(read_appliances(get_blob("devices"), loaded) && !opened);
    assert(loaded.size() == 2 && loaded[0].credentials.size() == 2 && loaded[1].credentials.empty());
    fail_read = true;
    assert(get_blob("devices").empty() && !opened);
    fail_read = false;
    record.pop_back();
    assert(!read_appliances(get_blob("devices"), loaded) && !opened);
}
