#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

namespace aux_update {

// Protected by the same mutex as update state. The lease is never persisted.
class UploadWindow {
 public:
    void open(int64_t now_ms, unsigned network) {
        deadline_ = now_ms + 600000;
        generation_ = network;
    }
    void close() { deadline_ = 0; }
    unsigned remaining(int64_t now_ms, unsigned network) const {
        if (network != generation_ || now_ms >= deadline_) return 0;
        return (deadline_ - now_ms + 999) / 1000;
    }
    bool consume(int64_t now_ms, unsigned network) {
        const bool ok = remaining(now_ms, network) != 0;
        close();
        return ok;
    }

 private:
    int64_t deadline_{};
    unsigned generation_{};
};

using Version = std::array<unsigned, 3>;
inline bool parse_version(std::string_view s, Version &v) {
    for (auto &n : v) {
        if (s.empty() || (s.size() > 1 && s[0] == '0' && s[1] != '.')) return false;
        const auto end = s.data() + s.size();
        const auto result = std::from_chars(s.data(), end, n);
        if (result.ec != std::errc{}) return false;
        if (&n == &v.back()) return result.ptr == end;
        if (result.ptr == end || *result.ptr != '.') return false;
        s.remove_prefix(result.ptr - s.data() + 1);
    }
    return false;
}

enum class Offer { invalid, current, newer };
inline Offer validate_offer(const std::string &source, const std::string &title, const std::string &current,
                            const std::string &next, const std::string &url, const std::string &md5) {
    Version from{}, to{};
    constexpr std::string_view manifest = "manifest.json";
    if (source.compare(0, 8, "https://") || source.size() <= manifest.size() ||
        source.compare(source.size() - manifest.size(), manifest.size(), manifest) ||
        title != "Midea Aux Guard" || !parse_version(current, from) || !parse_version(next, to) ||
        md5.size() != 32 || md5.find_first_not_of("0123456789abcdef") != std::string::npos)
        return Offer::invalid;
#if defined(CONFIG_IDF_TARGET_ESP32C3)
    constexpr auto prefix = "aux-guard-c3-v";
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
    constexpr auto prefix = "aux-guard-s3-v";
#else
#error "The firmware feed supports only ESP32-C3 and ESP32-S3."
#endif
    const auto expected = source.substr(0, source.size() - manifest.size()) + prefix + next + ".ota.bin";
    if (url != expected) return Offer::invalid;
    return to > from ? Offer::newer : Offer::current;
}
}  // namespace aux_update
