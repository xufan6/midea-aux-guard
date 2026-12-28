// Host tests for the same command encoder used by the ESP32. All frames are synthetic.
#include "aux_control.h"

#include <cassert>
#include <iostream>

using namespace aux_control;

static Bytes heating() {
    Bytes state(23);
    state[0] = 0xc0;
    state[1] = 1;
    state[2] = 0x87;
    state[3] = 60;
    state[7] = 0x0c;
    state[9] = 0x08;
    return state;
}

static void test_write_gate() {
    const auto state = heating();
    for (unsigned length = 0; length < state.size(); ++length)
        assert(off_command(Bytes(state.begin(), state.begin() + length), -1).empty());
    for (int mode = 0; mode < 8; ++mode) {
        for (int power : {0, 1}) {
            for (int aux : {0, 8}) {
                auto candidate = state;
                candidate[1] = power;
                candidate[2] = (mode << 5) | 7;
                candidate[9] = aux;
                assert(!off_command(candidate, -1).empty() == (power && mode == 4 && aux));
            }
        }
    }
    auto unrelated = state;
    unrelated[0] = 0xa0;
    assert(off_command(unrelated, -1).empty());
}

static void test_settings() {
    const auto state = heating();
    const auto body = off_command(state, -1);
    assert(body.size() == 23 && body[0] == 0x40 && body[1] == 3);
    assert(body[9] == 0x10 && same_settings(state, body));
    assert(!(body[3] & 0x80));
    auto readback = state;
    readback[9] = 0;
    assert(same_settings(state, readback));
    assert(off_command(readback, -1).empty());
    for (unsigned int index : {1, 2, 3, 7}) {
        auto changed = readback;
        changed[index] ^= 1;
        assert(!same_settings(state, changed));
    }
}

static void test_readback() {
    const auto before = heating();
    auto off = before;
    off[9] = 0;
    unsigned attempts = 0;
    // Each new status arrives with heat enabled again, with no idle poll in between.
    for (unsigned i = 0; i < 3; ++i) {
        assert(attempts < max_attempts);
        ++attempts;
        assert(check_readback(before, off, attempts) == Readback::confirmed);
        assert(attempts == 0);
    }
    for (unsigned i = 1; i <= max_attempts; ++i) {
        ++attempts;
        assert(check_readback(before, before, attempts) == Readback::still_enabled);
        assert(attempts == i);
    }
    assert(attempts == max_attempts);
    auto changed = off;
    changed[2] ^= 1;
    auto timed = before;
    set_timer(timed, 5, 21);
    for (const auto &after : {changed, Bytes{}}) {
        attempts = 1;
        assert(check_readback(before, after, attempts) == Readback::mismatch);
        assert(attempts == max_attempts);
    }
    attempts = 1;
    assert(check_readback(timed, off, attempts) == Readback::mismatch);
    assert(attempts == max_attempts);
}

static void test_countdown() {
    auto state = heating();
    assert(timer_minutes(state, 5) == -1);
    // 60 min until on, 21 min until off. The two timers share byte 6.
    state[4] = 0x84;
    state[5] = 0x81;
    state[6] = 0xf9;
    assert(timer_minutes(state, 4) == 60 && timer_minutes(state, 5) == 21);
    auto body = off_command(state, -1);
    assert((body[3] & 0x80) && same_settings(state, body));
    assert(body[4] == 0x84 && body[5] == 0x81 && body[6] == 0xf9);
    body = off_command(state, 5);
    assert(timer_minutes(body, 4) == 60 && timer_minutes(body, 5) == 22);
    body = off_command(state, 4);
    assert(timer_minutes(body, 4) == 61 && timer_minutes(body, 5) == 21);
    for (unsigned index : {4, 5}) {
        auto after = state;
        for (int delta = -3; delta <= 3; ++delta) {
            set_timer(after, index, timer_minutes(state, index) + delta);
            assert(timer_preserved(state, after, index) == (delta >= -2 && delta <= 2));
        }
        after[index] = 0;
        assert(!timer_preserved(state, after, index));
        assert(!timer_preserved(after, state, index));
        assert(timer_preserved(after, after, index));
    }
    auto reset = state;
    set_timer(reset, 5, 30);
    assert(!timer_preserved(state, reset, 5));
}

int main() {
    test_write_gate();
    test_settings();
    test_readback();
    test_countdown();
    std::cout << "Write gate, settings and countdown checks passed.\n";
}
