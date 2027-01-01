#include "storage_policy.h"
#include "config.h"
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

    using namespace esphome::midea_aux_guard::storage;
    for (int slots = 0; slots <= 63; ++slots) {
        assert(unbound(true, true, slots) == (slots ? Unbound::Recover : Unbound::Fresh));
        assert(unbound(false, true, slots) == Unbound::Stop);
        assert(unbound(true, false, slots) == Unbound::Stop);
        for (unsigned i = 0; i < 6; ++i)
            assert(offered(slots, i) == bool(slots & (1 << i)));
        assert(!offered(slots, 6) && !offered(slots, 255));
    }
    assert(unbound(true, true, -1) == Unbound::Stop);
    for (unsigned i = 0; i < 6; ++i) {
        assert(!offered(-1, i));  // Recovery blocked after a failed storage check.
        assert(!offered(0x7f, i));
    }
    assert(unbound(true, true, 64) == Unbound::Stop);
    using C = Context;
    using A = ButtonAction;
    Confirmation button;
    button.press(C::Setup, 1);
    assert(button.release(100, C::Setup, 1, true) == A::Ignore);
    button.press(C::Setup, 1);
    assert(button.arm(200, 1));
    assert(!button.arm(300, 1));  // cannot renew
    assert(button.release(400, C::Setup, 1, true) == A::Ignore);  // held before request
    assert(button.arm(1000, 1));
    assert(button.remaining(1000) == 60 && button.remaining(60999) == 1);
    button.press(C::Setup, 1);
    assert(button.release(61000, C::Setup, 1, true) == A::Ignore);
    assert(button.remaining(61000) == 0);
    for (auto from : {C::None, C::Setup, C::Home}) {
        for (auto to : {C::None, C::Setup, C::Home}) {
            for (bool tap : {false, true}) {
                assert(button.arm(1000, 1));
                button.press(from, 1);
                const auto expected = from != to ? A::Ignore :
                    from == C::Home ? (tap ? A::Upload : A::Enroll) :
                    from == C::Setup && tap ? A::Encrypt : A::Ignore;
                assert(button.release(4000, to, 1, tap) == expected);
                assert(button.release(4001, to, 1, tap) == A::Ignore);
                assert(button.arm(5000, 1));
                button.press(from, 1);
                assert(button.release(5300, to, 2, tap) == A::Ignore);
            }
        }
    }
    assert(button.arm(6000, 1));
    button.press(C::Setup, 2);
    assert(button.release(6400, C::Setup, 2, true) == A::Ignore);
    assert(button.arm(7000, 1));
    button = {}; // reboot
    button.press(C::Setup, 1);
    assert(button.release(7400, C::Setup, 1, true) == A::Ignore);
    button.press(C::Home, 4);
    assert(button.release(8000, C::Home, 4, true) == A::Upload);

    assert(action(Stage::Plain, false, true) == Action::LoadPlain);
    assert(action(Stage::Plain, false, false) == Action::Stop);
    assert(action(Stage::Reserved, false, true) == Action::Stop);
    assert(action(Stage::Reserved, true, false) == Action::Stop);
    for (auto state : {Stage::Encrypted, Stage::ResetEncrypted}) {
        assert(action(state, false, true) == Action::Stop);
        assert(action(state, false, false) == Action::Stop);
    }
    assert(action(Stage::Encrypted, true, false) == Action::LoadSecure);
    assert(action(Stage::ResetEncrypted, true, false) == Action::Reset);
    assert(action(Stage::ResetPlain, false, true) == Action::Reset);
    assert(action(Stage::ResetPlain, false, false) == Action::Stop);
    assert(action(static_cast<Stage>(250), true, true) == Action::Stop);
}
