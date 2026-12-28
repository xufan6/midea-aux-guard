#pragma once

#include <cstdint>

// GPIO0 must be released both after boot and before the software restart.
class ResetButton {
public:
    bool take_setup() {
        const bool result = setup_;
        setup_ = false;
        return result;
    }

    bool sample(bool down, int64_t now_ms) {
        // A blocking USB operation can interrupt sampling. Never infer a hold across that gap.
        if (last_sample >= 0 && now_ms - last_sample > 500) {
            armed = false;
            pressed_at = released_at = -1;
        }
        last_sample = now_ms;

        if (down) {
            released_at = -1;
            if (armed && pressed_at < 0) pressed_at = now_ms;
            return false;
        }

        if (released_at < 0) released_at = now_ms;
        if (now_ms - released_at < 100) return false;
        const bool reset = armed && pressed_at >= 0 && released_at - pressed_at >= 10'000;
        setup_ = armed && !reset && pressed_at >= 0 && released_at - pressed_at >= 3000;
        pressed_at = -1;
        armed = true;
        return reset;
    }

private:
    int64_t last_sample{-1};
    int64_t pressed_at{-1};
    int64_t released_at{-1};
    bool armed{false};
    bool setup_{false};
};
