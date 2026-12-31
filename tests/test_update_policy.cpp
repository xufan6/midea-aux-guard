#include "update_policy.h"
#include <cassert>
using namespace aux_update;

int main() {
    UploadWindow grant;
    constexpr int64_t start = 7000000000LL;
    assert(!grant.consume(start, 3));
    grant.open(start, 3);
    assert(grant.remaining(start, 3) == 600);
    assert(grant.remaining(start + 599999, 3) == 1);
    assert(!grant.consume(start + 600000, 3));
    grant.open(start, 3);
    assert(grant.consume(start + 1, 3));
    assert(!grant.consume(start + 1, 3));  // even if the first transfer failed
    grant.open(start, 3);
    assert(!grant.consume(start + 2, 4));  // Wi-Fi reconnected
    grant.open(start, 4);
    grant.close();  // enrollment or install
    assert(!grant.consume(start + 3, 4));
    assert(!UploadWindow{}.consume(start, 4));

    const std::string dir = "https://example.org/firmware/";
    const auto source = dir + "manifest.json";
    const auto s3 = dir + "aux-guard-s3-v0.10.0.ota.bin";
    const auto c3 = dir + "aux-guard-c3-v0.10.0.ota.bin";
#if defined(CONFIG_IDF_TARGET_ESP32C3)
    const auto &url = c3;
    const auto &other = s3;
#else
    const auto &url = s3;
    const auto &other = c3;
#endif
    const auto file = url.substr(dir.size());
    const auto title = "Midea Aux Guard";
    const auto md5 = std::string(32, 'a');
    const auto offer = [&](std::string path) {
        return validate_offer(source, title, "0.9.9", "0.10.0", path, md5);
    };
    assert(offer(url) == Offer::newer);
    assert(offer(other) == Offer::invalid);
    assert(offer("https://example.org.evil/firmware/" + file) == Offer::invalid);
    assert(offer("http" + url.substr(5)) == Offer::invalid);
    assert(offer(url + "?url=other") == Offer::invalid);
    assert(offer(dir + "../firmware/" + file) == Offer::invalid);
    assert(offer(url.substr(0, url.size() - 7) + "factory.bin") == Offer::invalid);
    assert(validate_offer(source, title, "0.10.0", "0.10.0", url, md5) == Offer::current);
    assert(validate_offer(source, title, "1.0.0", "0.10.0", url, md5) == Offer::current);
    assert(validate_offer(source, title, "0.9.9", "0.10.0", url, "bad") == Offer::invalid);
    assert(validate_offer(source, "Other", "0.9.9", "0.10.0", url, md5) == Offer::invalid);
    assert(validate_offer("http" + source.substr(5), title, "0.9.9", "0.10.0", url, md5) == Offer::invalid);
    Version parsed;
    for (auto s : {"", "0", "-1.2.3", "0.1.2.3", "0.1.", "1.02.3", "1.1.2beta", "1.1.4294967296"})
        assert(!parse_version(s, parsed));
}
