#include "profiles.h"
#include <cassert>

static void test_wifi_priority() {
    std::vector<Wifi> saved{{"A",""}, {"B",""}};
    auto trial = saved;
    assert(prefer_wifi(trial, {"C",""}));
    assert(trial.front().ssid == "C" && saved.front().ssid == "A");
    assert(prefer_wifi(trial, trial.back()));
    assert(trial.size() == 3 && trial[0].ssid == "B" && trial[1].ssid == "C");
    assert(prefer_wifi(trial, {"B","new-password"}));
    assert(trial[0].password == "new-password" && trial[1].password.empty());
    trial.resize(max_networks, {"D",""});
    assert(!prefer_wifi(trial, {"E",""}));
    assert(prefer_wifi(trial, {"A",""}) && trial[0].ssid == "A");
}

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
    assert(combine_profiles(saved, added, 2));  // Only the second input verified.
    assert(saved[0].credentials.size() == 1 && saved[0].credentials[0].key[0] == 1);
    assert(saved[1].name == "Renamed" && saved[1].credentials.size() == 2);
    assert(saved[1].credentials[0].key[0] == 0 && saved[1].credentials[1].key[0] == 1);
    second.credentials.resize(3);
    for (unsigned i=0; i<3; ++i) second.credentials[i].token[0] = i+1;
    added = {second};
    assert(combine_profiles(saved, added, 0));
    assert(saved[1].credentials.size() == 4 && saved[1].credentials[0].token[0] == 0);
    added = {second};
    assert(combine_profiles(saved, added, 1));
    assert(saved[1].credentials.size() == 3 && saved[1].credentials[0].token[0] == 1);
}

int main() {
    test_wifi_priority();
    test_credential_merge();
    Appliance unit{};
    unit.id=7;
    std::memcpy(unit.model.data(),"TEST1234",8);
    unit.credentials.resize(1);
    unit.credentials[0].token[0]=42;
    std::vector<Appliance> recovered;
    auto old=encode_appliances({unit});
    old[0]=1;
    old.resize(old.size()-2);
    assert(read_appliances(old,recovered) && recovered[0].name.empty());
    unit.name="卧室 & AC";
    unit.room="North=1";
    unit.credentials.clear();
    std::vector<Appliance> extra{unit};
    assert(combine_profiles(recovered,extra,0));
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
