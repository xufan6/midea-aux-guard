#include "esphome/core/defines.h"
#ifdef USE_AUX_GUARD_DASHBOARD
#include "guard_storage.h"
#include "storage_policy.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esp_efuse.h"
#include "esp_efuse_table.h"
#include "esp_hmac.h"
#include "hal/efuse_hal.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "nvs_sec_provider.h"

#if CONFIG_NVS_ENCRYPTION || CONFIG_EFUSE_VIRTUAL || CONFIG_SECURE_FLASH_ENC_ENABLED
#error "Aux Guard expects ordinary default NVS and physical eFuses"
#endif

namespace esphome::midea_aux_guard::storage {
namespace {
// Fixed across OTA and rollback. A single bank holds either mode.
constexpr char store[] = "guard_secure", meta[] = "guard_meta";
constexpr uint8_t slots = EFUSE_BLK_KEY_MAX - EFUSE_BLK_KEY0;
constexpr uint8_t no_slot = 255;
using Proof = std::array<uint8_t, 32>;
struct Binding {
    uint8_t version{1};
    Stage stage{Stage::Plain};
    uint8_t slot{no_slot};
    Proof proof{};
};
static_assert(sizeof(Binding) == 35);
Binding binding;
bool initialized{};
std::atomic<int> recovery{0};  // Publish normal operation only after both records verify.
std::atomic<bool> unconfigured{false};
using Wifi = wifi::SavedWifiSettings;
static_assert(sizeof(Wifi) == 98);

bool region(const char *name, size_t offset, size_t size) {
    const auto *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, name);
    return p && p->address == offset && p->size == size && !p->encrypted && !p->readonly;
}

enum class Contents { Empty, Used, Error };

Contents contents(const char *name) {
    auto *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, name);
    if (!p) return Contents::Error;
    uint8_t buffer[256];
    for (size_t offset = 0; offset < p->size; offset += sizeof(buffer)) {
        if (esp_partition_read(p, offset, buffer, sizeof(buffer)) != ESP_OK) return Contents::Error;
        if (std::any_of(std::begin(buffer), std::end(buffer), [](uint8_t b) { return b != 0xff; }))
            return Contents::Used;
    }
    return Contents::Empty;
}

bool erase(const char *name) {
    return nvs_flash_erase_partition(name) == ESP_OK && contents(name) == Contents::Empty;
}

// Missing is distinct from an IO error. Every save is read back before the next step.
bool read(const char *part, Bytes &out) {
    nvs_handle_t h;
    out.clear();
    auto err = nvs_open_from_partition(part, "midea_guard", NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err != ESP_OK) return false;
    size_t size{};
    err = nvs_get_blob(h, "record", nullptr, &size);
    bool ok = err == ESP_ERR_NVS_NOT_FOUND;
    if (err == ESP_OK && size && size <= 4200) {
        out.resize(size);
        ok = nvs_get_blob(h, "record", out.data(), &size) == ESP_OK && size == out.size();
    }
    nvs_close(h);
    return ok;
}

bool write(const char *part, const Bytes &data) {
    nvs_handle_t h;
    if (nvs_open_from_partition(part, "midea_guard", NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_blob(h, "record", data.data(), data.size()) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    Bytes check;
    return ok && read(part, check) && check == data;
}

bool checkpoint(Stage stage) {
    binding.stage = stage;
    const auto *data = reinterpret_cast<const uint8_t *>(&binding);
    return write(meta, Bytes(data, data + sizeof(binding)));
}

auto block(unsigned slot) { return static_cast<esp_efuse_block_t>(EFUSE_BLK_KEY0 + slot); }
bool locked(esp_efuse_block_t b) {
    return esp_efuse_get_key_dis_read(b) && esp_efuse_get_key_dis_write(b) &&
           esp_efuse_get_keypurpose_dis_write(b);
}

// A matching purpose is not evidence of ownership. Enumerate, never auto-bind.
int inventory() {
    static_assert(slots == 6);
    if (efuse_hal_is_coding_error_in_block(0)) return -1;
    int mask = 0;
    for (unsigned i = 0; i < slots; ++i) {
        const auto b = block(i);
        const auto purpose = esp_efuse_get_key_purpose(b);
        if (purpose == ESP_EFUSE_KEY_PURPOSE_MAX || efuse_hal_is_coding_error_in_block(b)) return -1;
        if (purpose != ESP_EFUSE_KEY_PURPOSE_HMAC_UP) continue;
        if (!locked(b)) return -1;
        mask |= 1 << i;
    }
    return mask;
}

int candidate() {
    bool locked = true;
    if (esp_efuse_read_field_blob(ESP_EFUSE_WR_DIS_RD_DIS, &locked, 1) != ESP_OK || locked || inventory() != 0)
        return -1;
#ifdef CONFIG_IDF_TARGET_ESP32C3
    if (esp_efuse_check_errors() != ESP_OK) return -1;
#endif
    for (unsigned i = 0; i < slots; ++i)
        if (esp_efuse_key_block_unused(block(i))) return i;
    return -1;
}

bool proof(Proof &out) {
    if (binding.slot >= slots) return false;
    auto b = block(binding.slot);
    static constexpr char label[] = "midea-aux-guard/storage/v1";
    return esp_efuse_get_key_purpose(b) == ESP_EFUSE_KEY_PURPOSE_HMAC_UP &&
           locked(b) && !efuse_hal_is_coding_error_in_block(b) &&
           esp_hmac_calculate(static_cast<hmac_key_id_t>(binding.slot), label, sizeof(label), out.data()) == ESP_OK;
}

void wipe(void *p, size_t n) {
    auto *v = static_cast<volatile uint8_t *>(p);
    while (n--) *v++ = 0;
}

bool mount_secure() {
    nvs_sec_config_hmac_t conf{static_cast<hmac_key_id_t>(binding.slot)};
    nvs_sec_scheme_t *scheme{};
    nvs_sec_cfg_t keys{};
    // Read only. The IDF generation helper can start a second entropy source
    // while Wi-Fi owns the radio, or silently reuse a pre-existing HMAC key.
    const bool ok = nvs_sec_provider_register_hmac(&conf, &scheme) == ESP_OK &&
                    nvs_flash_read_security_cfg_v2(scheme, &keys) == ESP_OK &&
                    nvs_flash_secure_init_partition(store, &keys) == ESP_OK;
    wipe(&keys, sizeof(keys));
    return ok;
}

// A version and fixed-size Wi-Fi record followed by the optional AC blob.
// Even an empty encrypted store must have a readable, valid record.
Bytes empty_record() {
    Bytes data(1 + sizeof(Wifi));
    data[0] = 1;
    return data;
}

constexpr size_t prefix = 1 + sizeof(Wifi);
bool valid(const Bytes &data) {
    if (data.size() < prefix || data.front() != 1 || data[33] || data[98]) return false;
    if (data.size() == prefix) return true;
    std::vector<Appliance> checked;
    return read_appliances(Bytes(data.begin() + prefix, data.end()), checked);
}

bool read_saved(Bytes &data) {
    return initialized && read(store, data) && valid(data);
}

bool finish_reset(bool secure) {
    if (!erase(store) || !erase("nvs")) return false;
    if (secure && (!mount_secure() || !write(store, empty_record()))) return false;
    return checkpoint(secure ? Stage::Encrypted : Stage::Plain);
}

// Do not let ESPHome join a previously saved station during recovery.
bool absent(const char *ns, const char *key) {
    nvs_handle_t h;
    auto err = nvs_open(ns, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err != ESP_OK) return false;
    size_t size{};
    err = nvs_get_blob(h, key, nullptr, &size);
    nvs_close(h);
    return err == ESP_ERR_NVS_NOT_FOUND;
}

bool load(Bytes &data) {
    if (!region(store, 0x3e8000, 0x8000) || !region(meta, 0x3f0000, 0x4000)) return false;
    // IDF can initialize page headers during mount. Check raw flash first,
    // so a missing record on a damaged page never looks like a factory erase.
    const auto state = contents(meta);
    if (state == Contents::Error) return false;
    if (state == Contents::Empty) {
        const int mask = inventory();
        if (!absent("esphome", "88491487") || !absent("midea_guard", "devices")) return false;
        switch (unbound(true, contents(store) == Contents::Empty, mask)) {
            case Unbound::Stop: return false;
            case Unbound::Recover:
                recovery = mask;
                return true;  // Leave both partitions untouched until explicit consent.
            case Unbound::Fresh:
                if (nvs_flash_init_partition(meta) != ESP_OK || !checkpoint(Stage::Plain)) return false;
        }
    } else {
        Bytes raw;
        if (nvs_flash_init_partition(meta) != ESP_OK || !read(meta, raw) || raw.size() != sizeof(binding))
            return false;
        memcpy(&binding, raw.data(), sizeof(binding));
        if (binding.version != 1) return false;
    }
    Proof check{};
    const bool bound = proof(check) && binding.proof == check;
    const bool unclaimed = binding.slot == no_slot && binding.proof == Proof{} && inventory() == 0;
    switch (action(binding.stage, bound, unclaimed)) {
        case Action::LoadPlain:
            if (nvs_flash_init_partition(store) != ESP_OK || !read(store, data)) return false;
            if (!data.empty()) return valid(data);
            data = empty_record();
            return write(store, data);
        case Action::Reset:
            if (!finish_reset(bound)) return false;
            esp_restart();
        case Action::LoadSecure:
            return mount_secure() && read(store, data) && valid(data);
        default:
            return false;
    }
}
}  // namespace

bool begin() {
    Bytes data;
    if (!load(data)) return false;
    if (recovery) return true;  // Wi-Fi setup only. The store stays closed.
    Wifi net{};
    memcpy(&net, data.data() + 1, sizeof(net));
    if (net.ssid[0]) {
        wifi::WiFiAP ap;
        ap.set_ssid(net.ssid);
        ap.set_password(net.password);
        wifi::global_wifi_component->set_sta(ap);
    }
    unconfigured = data == empty_record();
    initialized = true;
    return true;
}

int encrypted_slot() {
    return initialized && binding.stage == Stage::Encrypted ? binding.slot : -1;
}

bool can_encrypt() { return initialized && unconfigured && binding.stage == Stage::Plain && candidate() >= 0; }

Bytes devices() {
    Bytes data;
    if (!read_saved(data)) return {};
    return Bytes(data.begin() + prefix, data.end());
}

bool save_wifi(const std::string &ssid, const std::string &password) {
    Bytes data;
    if (ssid.empty() || ssid.size() > 32 || password.size() > 64 || !read_saved(data)) return false;
    std::fill(data.begin() + 1, data.begin() + prefix, 0);
    std::copy(ssid.begin(), ssid.end(), data.begin() + 1);
    std::copy(password.begin(), password.end(), data.begin() + 34);
    if (!write(store, data)) return false;
    unconfigured = false;
    return true;
}

bool save_devices(const Bytes &devices) {
    Bytes data;
    if (!read_saved(data)) return false;
    data.resize(prefix);
    data.insert(data.end(), devices.begin(), devices.end());
    return valid(data) && write(store, data);
}

void reset_from_button() {
    if (!initialized) return;
    const bool secure = encrypted_slot() >= 0;
    if (checkpoint(secure ? Stage::ResetEncrypted : Stage::ResetPlain)) finish_reset(secure);
    esp_restart();
}

int recovery_slots() { return recovery.load(); }

bool reuse_slot(unsigned slot) {
    // A rejected selection changes nothing. Once a valid attempt starts,
    // block further setup on any failure, including a partial NVS write.
    const int offered_slots = recovery.load();
    if (initialized || !offered(offered_slots, slot)) return false;
    recovery = -1;
    if (inventory() != offered_slots || contents(meta) != Contents::Empty ||
        contents(store) != Contents::Empty) return false;
    binding.slot = static_cast<uint8_t>(slot);
    Proof check{};
    // Both write() and checkpoint() read back the exact bytes. The encrypted
    // partition stays mounted. Never erase, generate a key or fall back to plain.
    if (!proof(binding.proof) || !mount_secure() || !write(store, empty_record()) ||
        nvs_flash_init_partition(meta) != ESP_OK || !checkpoint(Stage::Encrypted) ||
        !proof(check) || check != binding.proof) return false;
    unconfigured = true;
    initialized = true;
    recovery = 0;
    return true;
}

void enable_from_button() {
    wifi_mode_t mode{};
    if (!can_encrypt() || esp_wifi_get_mode(&mode) != ESP_OK ||
        (mode != WIFI_MODE_AP && mode != WIFI_MODE_APSTA)) return;
    const int slot = candidate();
    Bytes source;
    if (slot < 0 || !read(store, source) || source != empty_record()) return;
    binding.slot = slot;
    // The only burn call. No reboot path can repeat it. The active Wi-Fi
    // radio supplies entropy to the hardware RNG (no bootloader_random_enable).
    if (esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK) return;
    if (checkpoint(Stage::Reserved) && candidate() == slot) {
        uint8_t key[32];
        esp_fill_random(key, sizeof(key));
        auto err = esp_efuse_write_key(block(slot), ESP_EFUSE_KEY_PURPOSE_HMAC_UP, key, sizeof(key));
        wipe(key, sizeof(key));
        if (err == ESP_OK && proof(binding.proof)) checkpoint(Stage::ResetEncrypted);
    }
    esp_restart();
}
}  // namespace esphome::midea_aux_guard::storage
#endif
