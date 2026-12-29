#pragma once

#include "config.h"

#include <algorithm>

namespace aux_control {
inline bool eligible(const Bytes &state) {
    return state.size() >= 23 && state[0] == 0xc0 && (state[1] & 1)
        && (state[2] >> 5) == 4 && (state[9] & 8);
}

inline bool same_settings(const Bytes &first, const Bytes &second) {
    return (first[1] & 1) == (second[1] & 1) && first[2] == second[2] &&
           (first[3] & 0x7f) == (second[3] & 0x7f) && (first[7] & 15) == (second[7] & 15);
}

inline int timer_minutes(const Bytes &state, unsigned index) {
    const uint8_t value = state[index];
    if (!(value & 0x80)) return -1;
    const int fine = index == 4 ? state[6] >> 4 : state[6] & 15;
    return ((value & 0x7c) >> 2) * 60 + (value & 3) * 15 + 15 - fine;
}

inline bool timer_preserved(const Bytes &before, const Bytes &after, unsigned index) {
    const int original = timer_minutes(before, index);
    const int remaining = timer_minutes(after, index);
    if (original < 0 || remaining < 0) return original == remaining;
    return remaining >= original - 2 && remaining <= original + 2;
}

inline constexpr unsigned max_attempts = 2;
enum class Readback { mismatch, still_enabled, confirmed };

inline Readback check_readback(const Bytes &before, const Bytes &after, unsigned &attempts) {
    if (!eligible(before) || after.size() < 23 || after[0] != 0xc0 ||
        !same_settings(before, after) || !timer_preserved(before, after, 4) ||
        !timer_preserved(before, after, 5)) {
        attempts = max_attempts;
        return Readback::mismatch;
    }
    if (after[9] & 8) return Readback::still_enabled;
    // The next notification may already be a new request for auxiliary heat.
    attempts = 0;
    return Readback::confirmed;
}

inline void set_timer(Bytes &body, unsigned index, int minutes) {
    const int fine = minutes % 15;
    body[index] = 0x80 | (minutes / 60 << 2) | (minutes % 60 / 15);
    if (index == 4) body[6] = (body[6] & 15) | ((15 - fine) << 4);
    else body[6] = (body[6] & 0xf0) | (15 - fine);
}

// Encode only the 0x40 command body. Empty means this snapshot must not trigger a write.
inline Bytes off_command(const Bytes &state, int aligned_index) {
    if (!eligible(state)) return {};
    Bytes body(23);
    body[0] = 0x40;
    body[1] = 0x03;
    body[2] = state[2];
    body[3] = state[3] & 0x7f;
    std::copy_n(state.begin() + 4, 3, body.begin() + 4);
    if ((body[4] | body[5]) & 0x80) body[3] |= 0x80;
    if (aligned_index > 0) set_timer(body, aligned_index, timer_minutes(state, aligned_index) + 1);
    body[7] = 0x30 | (state[7] & 0x0f);
    body[8] = state[8] & 0xa8;
    body[9] = 0x10 | (state[9] & 0x24) | ((state[9] & 0x10) ? 0x80 : 0) | ((state[8] & 0x40) ? 1 : 0);
    body[10] = state[10] & 7;
    body[17] = (state[9] & 2) ? 0x40 : 0;
    body[21] = state[21] & 0x80;
    body[22] = state[14] & 1;
    return body;
}
} // namespace aux_control
