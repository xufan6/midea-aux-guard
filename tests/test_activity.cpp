#include "ac_activity.h"
#include <cassert>

static Bytes reply(bool on, int mode, int temp, bool aux = false) {
    Bytes b(23);
    b[0] = 0xc0;
    b[1] = on;
    b[2] = (mode << 5) | (temp / 10 - 16) | (temp % 10 ? 16 : 0);
    b[3] = 102;
    b[7] = 12;
    b[9] = aux ? 8 : 0;
    b[11] = 92;
    b[15] = 6;
    return b;
}

static std::string report(const AcActivity &ac) {
    std::string body;
    ac.append_status(body, "\nac1");
    return body;
}

int main() {
    AcActivity ac, other;
    auto cold = reply(false, 4, 210);
    auto on = reply(true, 4, 230, true);
    ac.observe(Bytes{0xc0}, 0);
    ac.observe(Bytes(23), 1);
    assert(!ac.online && report(ac).empty());
    ac.observe(cold, 2);
    assert(ac.seen == 2 && ac.last_off == -1);
    ac.observe(on, 6);
    ac.observe(on, 7);
    assert(ac.last_on == 6 && ac.last_temp == -1 && ac.aux);
    assert(ac.fan == 102 && ac.swing == 12 && ac.room == 216);
    auto changed = reply(true, 4, 245, true);
    ac.observe(changed, 12);
    assert(ac.last_temp == 12 && ac.from == 230 && ac.to == 245);
    auto disabled = reply(true, 4, 245);
    ac.observe(disabled, 13); // Remote or app, no command from this board.
    assert(!ac.aux && ac.last_aux == -1 && !ac.shutoffs);
    unsigned attempts = 1;
    ac.observe(changed, 14);
    ac.observe(changed, 15, aux_control::check_readback(changed, changed, attempts));
    auto mismatch = disabled;
    mismatch[3] = 40;
    ac.observe(mismatch, 16, aux_control::check_readback(changed, mismatch, attempts));
    assert(!ac.shutoffs && ac.last_aux == -1);
    ac.observe(changed, 17);
    ac.observe(disabled, 18, aux_control::check_readback(changed, disabled, attempts));
    ac.observe(disabled, 60);
    assert(ac.shutoffs == 1 && ac.last_aux == 18 && !ac.aux);
    assert(ac.last_temp == 12 && ac.last_on == 6);
    ac.observe(reply(true, 2, 260), 70);
    ac.observe(cold, 85);
    ac.observe(reply(false, 4, 250), 90);
    assert(ac.last_off == 85 && ac.last_temp == 12);
    ac.online = false;
    const auto offline = report(ac);
    assert(offline.find("ac1_seen_s=90") != std::string::npos);
    assert(offline.find("ac1_temp_to_c=24.5") != std::string::npos);
    assert(offline.find("ac1_last_aux_off_s=18") != std::string::npos);
    assert(offline.find("ac1_power=") == std::string::npos);
    assert(offline.find("ac1_room_c=") == std::string::npos);
    ac.observe(on, 200);
    assert(ac.last_on == 6 && ac.last_off == 85 && ac.last_temp == 12);
    ac.online = false;
    ac.observe(reply(true, 4, 260), 220);
    assert(ac.last_temp == 12 && ac.target == 260);
    ac.observe(changed, 221);
    assert(ac.last_temp == 221 && ac.from == 260 && ac.to == 245);
    ac.observe(disabled, 222, aux_control::check_readback(changed, disabled, attempts));
    assert(ac.shutoffs == 2 && ac.last_aux == 222);
    assert(report(other).empty());
    on[11] = 0xff;
    aux_control::set_timer(on, 5, 21);
    other.observe(on, 0);
    assert(!other.room && other.timer_off == 21 && other.timer_on < 0);
    assert(other.last_on == -1 && other.last_aux == -1);
    assert(report(other).find("ac1_seen_s=0") != std::string::npos);
    assert(report(other).find("ac1_timer_off_min=21") != std::string::npos);
    on[11] = 91;
    on[15] = 0;
    other.observe(on, 2);
    assert(other.room == 205);
    on[11] = 49;
    on[15] = 4;
    other.observe(on, 3);
    assert(other.room == -4 && report(other).find("ac1_room_c=-0.4") != std::string::npos);
    other.observe(reply(true, 5, 170), 4);
    other.observe(reply(true, 5, 180), 5);
    assert(other.last_temp == -1 && other.shutoffs == 0);
}
