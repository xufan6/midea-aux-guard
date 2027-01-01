#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include <string>

using Bytes = std::vector<uint8_t>;
inline constexpr int status_poll_seconds = 30;
inline constexpr unsigned max_appliances = 8;

struct DeviceCredential {
    std::array<uint8_t, 64> token{};
    std::array<uint8_t, 32> key{};
};

struct Appliance {
    uint64_t id{};
    std::array<char, 9> model{};
    std::vector<DeviceCredential> credentials;
    std::string name;
    std::string room;
};

struct NetworkState {
    std::atomic<uint32_t> address{0};   // Network byte order. Zero means disconnected.
    std::atomic<uint32_t> broadcast{0};
    std::atomic<unsigned> generation{0};
    std::atomic<uint8_t> disconnect_reason{0};
    std::atomic<bool> setup_active{false};

    void connected(uint32_t ip, uint32_t netmask) {
        address = 0;
        broadcast = ip | ~netmask;
        ++generation;
        address = ip;
    }

    void disconnected(uint8_t reason = 0) {
        address = 0;
        disconnect_reason = reason;
        ++generation;
    }
};

struct ControllerStats {
    std::atomic<unsigned> online{0};
    std::atomic<unsigned> aux_off{0};
};

extern NetworkState network;
extern ControllerStats controller_stats;

unsigned check_appliances(const std::vector<Appliance> &profiles, int64_t deadline_us = 0);
void start_midea(std::vector<Appliance> &appliances);
