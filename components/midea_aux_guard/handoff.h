#pragma once
#include <algorithm>
#include <cstdint>

namespace portal {
// Access on the main loop or the web task under storage_lock. The provisioning
// window runs from boot and bounds every attempt, including page reloads.
struct Handoff {
    static constexpr uint32_t window = 300;
    enum State { Idle, Starting, Checking, Ready, Closing, Failed };
    State state{Idle};
    const char *error{};
    uint32_t deadline{}, ip{};
    unsigned generation{};

    bool busy() const { return state != Idle && state != Failed; }
    bool start(uint32_t now) {
        if (busy() || now + 5 >= window) return false;
        state = Starting;
        deadline = std::min(now + 30, window);
        return true;
    }
    void checking(unsigned current) {
        generation = current;
        state = Checking;
    }
    bool fresh(uint32_t now, uint32_t lease, unsigned current) const {
        return state == Checking && now < deadline && lease && current != generation;
    }
    void saved(uint32_t now, uint32_t lease, unsigned current) {
        state = Ready;
        ip = lease;
        generation = current;
        deadline = std::min(now + 90, window);
    }
    bool matches(uint32_t lease, unsigned current) const {
        return state == Ready && ip == lease && generation == current;
    }
    void fail(const char *why) {
        state = Failed;
        ip = 0;
        error = why;
    }
};
}  // namespace portal
