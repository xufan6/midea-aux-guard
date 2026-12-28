#pragma once

#include "config.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <utility>

inline constexpr unsigned max_networks = 8;
inline constexpr unsigned max_credentials = 4;
struct Wifi {
    std::string ssid;
    std::string password;
};

// Only reorder the staged list. Cancelling setup keeps the saved order.
inline bool prefer_wifi(std::vector<Wifi> &list, const Wifi &wifi) {
    auto it = std::find_if(list.begin(), list.end(), [&](const Wifi &w) {
        return w.ssid == wifi.ssid && w.password == wifi.password;
    });
    if (it != list.end()) std::rotate(list.begin(), it, it + 1);
    else if (list.size() >= max_networks) return false;
    else list.insert(list.begin(), wifi);
    return true;
}

class Reader {
public:
    explicit Reader(const Bytes &data) : data_(data) {}
    unsigned byte() { return offset_ < data_.size() ? data_[offset_++] : 256; }
    bool read(void *output, size_t count) {
        if (left() < count) return false;
        std::memcpy(output, data_.data() + offset_, count);
        offset_ += count;
        return true;
    }
    bool read_bytes(Bytes &output, size_t count) {
        if (left() < count) return false;
        output.resize(count);
        return read(output.data(), count);
    }
    size_t left() const { return data_.size() - offset_; }
private:
    const Bytes &data_;
    size_t offset_{};
};

// An eight-AC request with four pairs each must fit the 4096-byte setup limit.
inline constexpr unsigned label_bytes = 48;
static_assert(2 + max_appliances * (17 + max_credentials*96 + 2*(1+label_bytes)) <= 4096);

inline bool read_label(Reader &input, std::string &out) {
    const unsigned n = input.byte();
    if (n > label_bytes || n > input.left()) return false;
    out.resize(n);
    if (n && !input.read(out.data(), n)) return false;
    return std::none_of(out.begin(), out.end(), [](unsigned char c) { return c < 32 || c == 127; });
}

// Preserve the whitespace-separated ASCII status format for every UTF-8 name.
inline std::string encoded_label(const std::string &text) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(3 * text.size());
    for (unsigned char b : text) {
        if (std::isalnum(b) || b == '-' || b == '_' || b == '.') out.push_back(char(b));
        else {
            out.push_back('%');
            out.push_back(hex[b >> 4]);
            out.push_back(hex[b & 15]);
        }
    }
    return out;
}

inline bool read_appliances(const Bytes &data, std::vector<Appliance> &result) {
    Reader input(data);
    const unsigned version = input.byte();
    if (version != 1 && version != 2) return false;
    const unsigned count = input.byte();
    if (!count || count > max_appliances) return false;
    std::vector<Appliance> parsed;
    for (unsigned i = 0; i < count; ++i) {
        Appliance item;
        if (!input.read(&item.id, 8) || item.id == 0 || item.id > 0xffffffffffffULL ||
            !input.read(item.model.data(), 8)) return false;
        if (std::any_of(parsed.begin(), parsed.end(), [&](const Appliance &p) { return p.id == item.id; }))
            return false;
        for (unsigned j = 0; j < 8; ++j) {
            const auto c = static_cast<unsigned char>(item.model[j]);
            if (!std::isalnum(c)) return false;
        }
        const unsigned pairs = input.byte();
        if (pairs > max_credentials) return false;
        item.credentials.resize(pairs);
        for (auto &pair : item.credentials) {
            if (!input.read(pair.token.data(), pair.token.size()) || !input.read(pair.key.data(), pair.key.size()))
                return false;
        }
        if (version == 2 && (!read_label(input, item.name) || !read_label(input, item.room))) return false;
        parsed.push_back(std::move(item));
    }
    if (input.left()) return false;
    result = std::move(parsed);
    return true;
}

inline Bytes encode_appliances(const std::vector<Appliance> &items) {
    Bytes data{2, uint8_t(items.size())};
    for (const auto &item : items) {
        for (unsigned n = 0; n < 8; ++n) data.push_back(item.id >> (8 * n));
        data.insert(data.end(), item.model.begin(), item.model.begin() + 8);
        data.push_back(item.credentials.size());
        for (const auto &pair : item.credentials) {
            data.insert(data.end(), pair.token.begin(), pair.token.end());
            data.insert(data.end(), pair.key.begin(), pair.key.end());
        }
        for (const auto *label : {&item.name, &item.room}) {
            data.push_back(uint8_t(label->size()));
            data.insert(data.end(), label->begin(), label->end());
        }
    }
    return data;
}

inline bool combine_profiles(std::vector<Appliance> &combined, std::vector<Appliance> &added,
                             unsigned verified) {
    for (size_t i = 0; i < added.size(); ++i) {
        auto &item = added[i];
        auto found = std::find_if(combined.begin(), combined.end(),
                                  [&](const Appliance &old) { return old.id == item.id; });
        if (found == combined.end()) combined.push_back(std::move(item));
        else {
            if (!item.name.empty()) found->name = std::move(item.name);
            if (!item.room.empty()) found->room = std::move(item.room);
            if (item.credentials.empty()) continue;
            if (found->credentials.empty() || (verified & (1U << i))) {
                found->credentials = std::move(item.credentials);
                found->model = item.model;
                continue;
            }
            // Offline: keep the old pairs first and use spare slots for distinct candidates.
            auto &saved = found->credentials;
            for (const auto &pair : item.credentials) {
                if (saved.size() >= max_credentials) break;
                if (std::none_of(saved.begin(), saved.end(), [&](const DeviceCredential &old) {
                    return old.token == pair.token && old.key == pair.key;
                })) saved.push_back(pair);
            }
        }
    }
    return combined.size() <= max_appliances;
}
