#include "profiles.h"
#include <cassert>

static void test_credential_merge() {
    Appliance first{}, second{};
    first.id = 1;
    second.id = 2;
    DeviceCredential old{}, fresh{};
    fresh.key[0] = 1;
    first.credentials = second.credentials = {old};
    std::vector<Appliance> saved{first, second};
    first.credentials = {fresh};
    second.name = "Renamed";
    second.credentials = {fresh, old, fresh};
    std::vector<Appliance> added{second, first};
    assert(combine_profiles(saved, added, 2, 3));  // Only the second input verified.
    assert(saved[0].credentials.size() == 1 && saved[0].credentials[0].key[0] == 1);
    assert(saved[1].name == "Renamed" && saved[1].credentials.size() == 2);
    assert(saved[1].credentials[0].key[0] == 0 && saved[1].credentials[1].key[0] == 1);
    second.credentials.resize(3);
    for (unsigned i=0; i<3; ++i) second.credentials[i].token[0] = i+1;
    added = {second};
    assert(combine_profiles(saved, added, 0, 1));
    assert(saved[1].credentials.size() == 4 && saved[1].credentials[0].token[0] == 0);
    added = {second};
    assert(combine_profiles(saved, added, 1, 1));
    assert(saved[1].credentials.size() == 3 && saved[1].credentials[0].token[0] == 1);
}

static void test_selection() {
    Enrollment batch;
    batch.confirm_by = 101;
    batch.ticket = std::string(32, 'a');
    batch.candidates.resize(8);
    for (size_t i = 0; i < batch.candidates.size(); ++i) {
        batch.candidates[i].id = i + 1;
        batch.candidates[i].credentials.resize(1);
        batch.candidates[i].credentials.front().key[0] = 1;
    }
    auto request = [&](unsigned bits) { return batch.ticket + static_cast<char>(bits); };
    assert(batch.selection(request(128), 100) == 128);
    assert(!batch.selection(request(0), 100));
    assert(!batch.selection(request(3), 101));
    assert(!batch.selection(batch.ticket, 100));
    assert(!batch.selection(request(1) + 'a', 100));
    assert(!batch.selection(std::string(32, 'b') + char(1), 100));
    const auto original = batch.candidates;
    batch.candidates.resize(3);
    assert(!batch.selection(request(8), 100));
    for (unsigned bits = 1; bits <= 7; ++bits) {
        std::vector<Appliance> saved;
        assert(combine_profiles(saved, batch.candidates, 4, batch.selection(request(bits), 100)));
        size_t index = 0;
        for (unsigned i = 0; i < 3; ++i)
            if (bits & (1U << i)) assert(saved.at(index++).id == i + 1);
        assert(index == saved.size());
    }
    auto saved = original;
    saved[2].credentials[0].key[0] = 42;
    batch.candidates[0].id = 9;
    // Full: discard the temporary proposal, retry a subset against the same ticket.
    auto proposal = saved;
    assert(!combine_profiles(proposal, batch.candidates, 4, 5));
    assert(proposal.size() == max_appliances);
    assert(combine_profiles(saved, batch.candidates, 4, 4));
    assert(saved.size() == 8 && saved[2].credentials.size() == 1 && saved[2].credentials[0].key[0] == 1);
    assert(!combine_profiles(saved, batch.candidates, 4, 0));
    assert(!combine_profiles(saved, batch.candidates, 4, 8));
}

int main() {
    test_selection();
    test_credential_merge();
    Appliance unit{};
    unit.id=7;
    std::memcpy(unit.model.data(),"TEST1234",8);
    unit.credentials.resize(1);
    unit.credentials[0].token[0]=42;
    std::vector<Appliance> recovered;
    auto data_with_credentials=encode_appliances({unit});
    assert(read_appliances(data_with_credentials,recovered) && recovered[0].name.empty());
    data_with_credentials[0]=1;
    assert(!read_appliances(data_with_credentials,recovered));
    unit.name="卧室 & AC";
    unit.room="North=1";
    unit.credentials.clear();
    std::vector<Appliance> extra{unit};
    assert(combine_profiles(recovered,extra,0,1));
    assert(recovered.size()==1 && recovered[0].credentials[0].token[0]==42);
    auto data=encode_appliances(recovered);
    assert(data[0]==2 && read_appliances(data,recovered));
    assert(recovered[0].name==unit.name && recovered[0].room==unit.room);
    assert(encoded_label(unit.room)=="North%3D1");
    assert(encoded_label("风 %\n")=="%E9%A3%8E%20%25%0A");
    for (size_t n=0;n<data.size();++n) assert(!read_appliances(Bytes(data.begin(),data.begin()+n),recovered));
    data.back()='\n';
    assert(!read_appliances(data,recovered));
    unit.name=std::string(49,'A');
    assert(!read_appliances(encode_appliances({unit}),recovered));
}
