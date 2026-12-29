#pragma once

#include "aux_control.h"
#include <optional>

// One in-memory snapshot per AC. All timestamps are seconds since board boot.
struct AcActivity {
    bool online{}, power{}, aux{};
    unsigned mode{}, fan{}, swing{}, shutoffs{};
    int target{}, from{}, to{}; // tenths of a degree Celsius
    std::optional<int> room;
    int timer_on = -1, timer_off = -1;
    int64_t seen = -1, last_on = -1, last_off = -1, last_temp = -1, last_aux = -1;

    void observe(const Bytes &s, int64_t now, std::optional<aux_control::Readback> result = {}) {
        if (s.size() < 23 || s[0] != 0xc0) return;
        const bool next_power = s[1] & 1;
        const unsigned next_mode = s[2] >> 5;
        const int next_target = (16 + (s[2] & 15)) * 10 + ((s[2] & 16) ? 5 : 0);
        // The first reply on each connection establishes a baseline. A setpoint
        // loaded by powering up or switching modes is not a temperature change.
        if (online && power != next_power) {
            if (next_power) last_on = now;
            else last_off = now;
        }
        if (online && power && next_power && mode == next_mode && mode >= 1 && mode <= 4 &&
            target != next_target) {
            from = target;
            to = next_target;
            last_temp = now;
        }
        online = true;
        seen = now;
        power = next_power;
        mode = next_mode;
        target = next_target;
        aux = s[9] & 8;
        fan = s[3] & 0x7f;
        swing = s[7] & 15;
        timer_on = aux_control::timer_minutes(s, 4);
        timer_off = aux_control::timer_minutes(s, 5);
        // C0 reports half degrees unless a separate decimal digit is present.
        const int raw = s[11] - 50, decimal = s[15] & 15;
        room.reset();
        if (s[11] != 0xff && decimal <= 9) {
            room = decimal ? (raw / 2) * 10 + (raw < 0 ? -decimal : decimal) : raw * 5;
        }
        if (result == aux_control::Readback::confirmed) {
            last_aux = now;
            ++shutoffs;
        }
    }

    void append_status(std::string &body, const std::string &prefix) const {
        if (seen < 0) return;
        auto add = [&](const char *field, int64_t value) {
            if (value >= 0) body += prefix + field + "=" + std::to_string(value);
        };
        auto temperature = [&](const char *field, int value) {
            const int magnitude = value < 0 ? -value : value;
            body += prefix + field + "=" + (value < 0 ? "-" : "") + std::to_string(magnitude / 10)
                    + "." + std::to_string(magnitude % 10);
        };
        add("_seen_s", seen);
        add("_last_on_s", last_on);
        add("_last_off_s", last_off);
        add("_last_temp_s", last_temp);
        if (last_temp >= 0) {
            temperature("_temp_from_c", from);
            temperature("_temp_to_c", to);
        }
        add("_last_aux_off_s", last_aux);
        add("_aux_off", shutoffs);
        if (!online) return;
        add("_power", power);
        add("_mode", mode);
        add("_aux_heating", aux);
        temperature("_target_c", target);
        if (room) temperature("_room_c", *room);
        add("_fan", fan);
        add("_swing", swing);
        add("_timer_on_min", timer_on);
        add("_timer_off_min", timer_off);
    }
};

AcActivity ac_activity(size_t index);
