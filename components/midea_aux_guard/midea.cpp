// Midea V3 wire interoperability follows midea-lan/midea-local (MIT).
#include "config.h"
#include "ac_activity.h"
#include <mutex>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "psa/crypto.h"

NetworkState network;
ControllerStats controller_stats;

namespace {
constexpr char tag[] = "midea";
constexpr uint8_t envelope_key[] = {
    0x6a, 0x92, 0xef, 0x40, 0x6b, 0xad, 0x2f, 0x03, 0x59, 0xba, 0xad, 0x99, 0x41, 0x71, 0xea, 0x6d,
};
constexpr char packet_suffix[] = "xhdiwjnchekd4d512chdjx5d8e4c394D2D7S";
constexpr std::array<uint8_t, 72> discovery_packet = [] {
    std::array<uint8_t, 72> packet{0x5a, 0x5a, 0x01, 0x11, 0x48, 0x00, 0x92};
    constexpr uint8_t end[] = {
        0x7f, 0x75, 0xbd, 0x6b, 0x3e, 0x4f, 0x8b, 0x76, 0x2e, 0x84, 0x9c, 0x6e, 0x57, 0x8d, 0x65, 0x90,
        0x03, 0x6e, 0x9d, 0x43, 0x42, 0xa5, 0x0f, 0x1f, 0x56, 0x9e, 0xb8, 0xec, 0x91, 0x8e, 0x92, 0xe5,
    };
    for (size_t i = 0; i < sizeof(end); ++i) packet[40 + i] = end[i];
    return packet;
}();

struct Endpoint {
    uint32_t address{};
    unsigned generation{};
};
struct Device {
    const Appliance *profile{};
    Endpoint endpoint{};
    unsigned attempts{};
    const DeviceCredential *active{};  // protected by activity_lock
};
std::vector<Device> devices;
std::array<AcActivity, max_appliances> activity;
std::mutex activity_lock;
portMUX_TYPE endpoints_lock = portMUX_INITIALIZER_UNLOCKED;

int64_t millis_now() { return esp_timer_get_time() / 1000; }

struct Socket {
    int fd{-1};
    ~Socket() { if (fd >= 0) close(fd); }
};

Endpoint address_of(const Device &device) {
    portENTER_CRITICAL(&endpoints_lock);
    Endpoint address = device.endpoint;
    portEXIT_CRITICAL(&endpoints_lock);
    return address;
}

bool aes(const uint8_t *key, size_t key_size, psa_algorithm_t algorithm, bool encrypt, Bytes &data) {
    if (data.empty() || data.size() % 16 != 0) return false;
    auto attributes = psa_key_attributes_init();
    psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attributes, key_size * 8);
    psa_set_key_usage_flags(&attributes, encrypt ? PSA_KEY_USAGE_ENCRYPT : PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attributes, algorithm);
    mbedtls_svc_key_id_t key_id{};
    if (psa_import_key(&attributes, key, key_size, &key_id) != PSA_SUCCESS) return false;
    psa_cipher_operation_t operation = PSA_CIPHER_OPERATION_INIT;
    psa_status_t status = encrypt ? psa_cipher_encrypt_setup(&operation, key_id, algorithm)
                                  : psa_cipher_decrypt_setup(&operation, key_id, algorithm);
    if (status == PSA_SUCCESS && algorithm == PSA_ALG_CBC_NO_PADDING) {
        const uint8_t iv[16]{};
        status = psa_cipher_set_iv(&operation, iv, sizeof(iv));
    }
    Bytes result(data.size() + 16);
    size_t used = 0, tail = 0;
    if (status == PSA_SUCCESS)
        status = psa_cipher_update(&operation, data.data(), data.size(), result.data(), result.size(), &used);
    if (status == PSA_SUCCESS)
        status = psa_cipher_finish(&operation, result.data() + used, result.size() - used, &tail);
    psa_cipher_abort(&operation);
    psa_destroy_key(key_id);
    if (status != PSA_SUCCESS || used + tail != data.size()) return false;
    result.resize(used + tail);
    data.swap(result);
    return true;
}

Bytes digest(psa_algorithm_t algorithm, const Bytes &bytes) {
    Bytes result(32);
    size_t size = 0;
    if (psa_hash_compute(algorithm, bytes.data(), bytes.size(), result.data(), result.size(), &size) != PSA_SUCCESS)
        return {};
    result.resize(size);
    return result;
}

void append(Bytes &bytes, const Bytes &other) { bytes.insert(bytes.end(), other.begin(), other.end()); }

uint64_t device_id(const uint8_t *bytes, unsigned count) {
    uint64_t result = 0;
    for (unsigned i = 0; i < count; ++i) result |= uint64_t(bytes[i]) << (8 * i);
    return result;
}

bool ready(int fd, bool writing, int timeout_ms) {
    if (timeout_ms < 0) return false;
    fd_set descriptors;
    FD_ZERO(&descriptors);
    FD_SET(fd, &descriptors);
    timeval timeout{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    return select(fd + 1, writing ? nullptr : &descriptors, writing ? &descriptors : nullptr,
                  nullptr, &timeout) > 0;
}

bool receive_exact(int fd, uint8_t *data, size_t size) {
    while (size) {
        const auto received = recv(fd, data, size, 0);
        if (received <= 0) return false;
        data += received;
        size -= received;
    }
    return true;
}

bool send_exact(int fd, const Bytes &data) {
    for (size_t offset = 0; offset < data.size();) {
        auto count = send(fd, data.data() + offset, data.size() - offset, 0);
        if (count <= 0) return false;
        offset += count;
    }
    return true;
}

bool connect_to(Socket &socket, uint32_t address) {
    socket.fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket.fd < 0) return false;
    timeval timeout{3, 0};
    setsockopt(socket.fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(socket.fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    fcntl(socket.fd, F_SETFL, O_NONBLOCK);
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    peer.sin_port = htons(6444);
    peer.sin_addr.s_addr = address;
    if (connect(socket.fd, reinterpret_cast<sockaddr *>(&peer), sizeof(peer)) < 0) {
        if (errno != EINPROGRESS || !ready(socket.fd, true, 2500)) return false;
        int error = 0;
        socklen_t size = sizeof(error);
        if (getsockopt(socket.fd, SOL_SOCKET, SO_ERROR, &error, &size) != 0 || error != 0) return false;
    }
    fcntl(socket.fd, F_SETFL, 0);
    return true;
}

uint8_t crc8(const Bytes &body) {
    uint8_t crc = 0;
    for (uint8_t byte : body) {
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0x8c : 0);
    }
    return crc;
}

using aux_control::eligible;
using aux_control::off_command;
using aux_control::Readback;
using aux_control::timer_minutes;

class Session {
public:
    Session(int socket, uint64_t device) : fd(socket), id(device) {}

    bool authenticate(const DeviceCredential &credential) {
        const Bytes token(credential.token.begin(), credential.token.end());
        if (!send_exact(fd, frame(0, token))) return false;
        Bytes reply;
        if (receive(reply, 3000, 1) != Result::packet || reply.size() != 64) return false;
        Bytes plain(reply.begin(), reply.begin() + 32);
        if (!aes(credential.key.data(), credential.key.size(), PSA_ALG_CBC_NO_PADDING, false, plain)) return false;
        if (digest(PSA_ALG_SHA_256, plain) != Bytes(reply.begin() + 32, reply.end())) return false;
        for (unsigned i = 0; i < key.size(); ++i) key[i] = plain[i] ^ credential.key[i];
        count = 0;
        if (!send_command(0xa0, Bytes(19), false)) return false;
        // Some firmware does not answer this probe. The normal status query still follows.
        Bytes response;
        const Result result = read_command(response, 1800);
        if (result == Result::error) return false;
        if (result == Result::packet && response[9] == 0xa0) version = response[8];
        return true;
    }

    bool status(Bytes &body) {
        Bytes query(20);
        query[0] = 0x41;
        query[1] = 0x81;
        query[3] = 0xff;
        if (!send_command(3, query)) return false;
        const auto deadline = millis_now() + 3200;
        while (millis_now() < deadline) {
            Bytes command;
            if (read_command(command, deadline - millis_now()) != Result::packet) return false;
            if (command[9] == 3 && command[10] == 0xc0 && command.size() >= 34) {
                body.assign(command.begin() + 10, command.end() - 1);
                return true;
            }
        }
        return false;
    }

    bool off(const Bytes &state, int aligned_index) {
        auto body = off_command(state, aligned_index);
        return !body.empty() && send_command(2, std::move(body));
    }

    enum class Result { packet, timeout, error };

    bool heartbeat() {
        return send_packet({});
    }

    Result listen(bool &changed, int milliseconds) {
        Bytes command;
        Result result = read_command(command, milliseconds);
        changed = result == Result::packet && (command[9] == 4 || command[9] == 5);
        return result;
    }

private:
    int fd;
    uint64_t id;
    std::array<uint8_t, 32> key{};
    uint16_t count{};
    uint8_t version{};
    uint8_t message_id{};

    Bytes frame(uint8_t kind, const Bytes &payload) {
        Bytes bytes{0x83, 0x70, 0, 0, 0x20, kind};
        Bytes data{uint8_t(count >> 8), uint8_t(count)};
        ++count;
        append(data, payload);
        if (kind == 6) {
            const size_t padding = (16 - data.size() % 16) % 16;
            const size_t original = data.size();
            data.resize(original + padding);
            if (padding) esp_fill_random(data.data() + original, padding);
            bytes[5] |= padding << 4;
            const size_t size = data.size() + 32 - 2;
            bytes[2] = size >> 8;
            bytes[3] = size;
            Bytes signed_data = bytes;
            append(signed_data, data);
            const Bytes check = digest(PSA_ALG_SHA_256, signed_data);
            if (check.size() != 32 || !aes(key.data(), key.size(), PSA_ALG_CBC_NO_PADDING, true, data)) return {};
            append(data, check);
        } else {
            bytes[2] = payload.size() >> 8;
            bytes[3] = payload.size();
        }
        append(bytes, data);
        return bytes;
    }

    Result receive(Bytes &payload, int timeout_ms, uint8_t expected) {
        if (!ready(fd, false, timeout_ms)) return Result::timeout;
        Bytes header(6);
        if (!receive_exact(fd, header.data(), header.size()) || header[0] != 0x83 || header[1] != 0x70 ||
            header[4] != 0x20 || (header[5] & 15) != expected) return Result::error;
        const size_t size = (size_t(header[2]) << 8) + header[3] + 2;
        if (size < 2 || size > 1024) return Result::error;
        Bytes data(size);
        if (!receive_exact(fd, data.data(), size)) return Result::error;
        if (expected == 3) {
            if (size < 48) return Result::error;
            Bytes check(data.end() - 32, data.end());
            data.resize(size - 32);
            if (!aes(key.data(), key.size(), PSA_ALG_CBC_NO_PADDING, false, data)) return Result::error;
            append(header, data);
            const size_t padding = header[5] >> 4;
            if (digest(PSA_ALG_SHA_256, header) != check || padding > data.size() - 2) return Result::error;
            data.resize(data.size() - padding);
        }
        payload.assign(data.begin() + 2, data.end());
        return Result::packet;
    }

    bool send_command(uint8_t kind, Bytes body, bool crc = true) {
        if (crc) {
            body.push_back(++message_id);
            body.push_back(crc8(body));
        }
        Bytes data{0xaa, uint8_t(10 + body.size()), 0xac, 0, 0, 0, 0, 0, version, kind};
        if (kind == 0xa0) data[8] = 0;
        append(data, body);
        uint8_t sum = 0;
        for (size_t i = 1; i < data.size(); ++i) sum += data[i];
        data.push_back(-sum);
        const size_t padding = 16 - data.size() % 16;
        data.insert(data.end(), padding, padding);
        if (!aes(envelope_key, sizeof(envelope_key), PSA_ALG_ECB_NO_PADDING, true, data)) return false;
        return send_packet(data);
    }

    bool send_packet(const Bytes &data) {
        Bytes packet(40);
        packet[0] = 0x5a;
        packet[1] = 0x5a;
        packet[2] = 1;
        packet[3] = data.empty() ? 0x10 : 0x11;
        packet[4] = 56 + data.size();
        packet[5] = (56 + data.size()) >> 8;
        packet[6] = data.empty() ? 0x7b : 0x20;
        const std::time_t now = std::time(nullptr);
        std::tm date{};
        gmtime_r(&now, &date);
        packet[13] = date.tm_sec;
        packet[14] = date.tm_min;
        packet[15] = date.tm_hour;
        packet[16] = date.tm_mday;
        packet[17] = date.tm_mon + 1;
        packet[18] = (date.tm_year + 1900) % 100;
        packet[19] = (date.tm_year + 1900) / 100;
        for (unsigned i = 0; i < 8; ++i) packet[20 + i] = id >> (i * 8);
        append(packet, data);
        Bytes with_suffix = packet;
        with_suffix.insert(with_suffix.end(), packet_suffix, packet_suffix + sizeof(packet_suffix) - 1);
        const Bytes check = digest(PSA_ALG_MD5, with_suffix);
        if (check.size() != 16) return false;
        append(packet, check);
        const Bytes encoded = frame(6, packet);
        return !encoded.empty() && send_exact(fd, encoded);
    }

    Result read_command(Bytes &body, int timeout_ms) {
        const int64_t deadline = millis_now() + timeout_ms;
        Bytes packet;
        while (true) {
            const Result result = receive(packet, deadline - millis_now(), 3);
            if (result != Result::packet) return result;
            if (packet.size() < 56 || packet[0] != 0x5a || packet[1] != 0x5a) return Result::error;
            const uint64_t reply_id = device_id(packet.data() + 20, 6);
            if (reply_id && reply_id != id) return Result::error;
            // A heartbeat acknowledgement can precede an actual status response.
            if (packet[2] == 1 && (packet[3] == 0x10 || packet[3] == 0)) continue;
            if (packet.size() == 56) return Result::error;
            break;
        }
        body.assign(packet.begin() + 40, packet.end() - 16);
        if (!aes(envelope_key, sizeof(envelope_key), PSA_ALG_ECB_NO_PADDING, false, body)) return Result::error;
        const unsigned padding = body.back();
        if (padding == 0 || padding > 16 || padding > body.size() ||
            !std::all_of(body.end() - padding, body.end(), [padding](uint8_t byte) { return byte == padding; }))
            return Result::error;
        body.resize(body.size() - padding);
        return body.size() > 10 && body[0] == 0xaa && body[2] == 0xac ? Result::packet : Result::error;
    }
};

bool maintain(Session &session, Device &device, Endpoint endpoint, const DeviceCredential &credential) {
    Bytes last;
    auto &attempts = device.attempts;
    const size_t index = &device - devices.data();
    auto record = [&](const Bytes &frame, std::optional<Readback> result = {}) {
        std::lock_guard<std::mutex> guard(activity_lock);
        device.active = &credential;
        activity[index].observe(frame, millis_now() / 1000, result);
    };
    int64_t timer_wait_started = 0;
    auto next_query = millis_now();
    auto next_heartbeat = next_query;
    bool healthy = false;
    while (network.address && network.generation == endpoint.generation &&
           address_of(device).address == endpoint.address) {
        if (millis_now() < next_query) {
            if (millis_now() >= next_heartbeat) {
                if (!session.heartbeat()) break;
                next_heartbeat = next_query;
            }
            bool notification = false;
            const auto result = session.listen(notification, std::min<int64_t>(1000, next_query - millis_now()));
            if (result == Session::Result::error) break;
            if (!notification) continue;
        }
        Bytes current;
        if (!session.status(current)) break;
        record(current);
        if (!healthy) {
            ++controller_stats.online;
            healthy = true;
            ESP_LOGI(tag, "AC %u connected", unsigned(index + 1));
        }
        next_query = millis_now() + status_poll_seconds * 1000;
        next_heartbeat = next_query - 15000;
        if (!eligible(current)) {
            attempts = 0;
            timer_wait_started = 0;
        } else if (attempts < aux_control::max_attempts) {
            const int off_timer = timer_minutes(current, 5);
            const int on_timer = timer_minutes(current, 4);
            const unsigned timer_index = off_timer >= 0 ? 5 : (on_timer >= 0 ? 4 : 0);
            int aligned = -1;
            bool should_write = timer_index == 0;
            if (timer_index && off_timer != 0 && off_timer != 1) {
                if (!timer_wait_started) timer_wait_started = millis_now();
                if (!last.empty() && timer_minutes(last, timer_index) - timer_minutes(current, timer_index) == 1)
                    aligned = timer_index;
                should_write = aligned > 0 || millis_now() - timer_wait_started >= 65000;
            }
            if (should_write && network.generation == endpoint.generation &&
                address_of(device).address == endpoint.address) {
                ++attempts;
                if (!session.off(current, aligned)) break;
                Bytes verified;
                if (!session.status(verified)) break;
                const auto result = aux_control::check_readback(current, verified, attempts);
                record(verified, result);
                if (result == Readback::mismatch) {
                    ESP_LOGW(tag, "%s unexpected settings after write", device.profile->model.data());
                } else if (result == Readback::confirmed) {
                    ++controller_stats.aux_off;
                    ESP_LOGI(tag, "AC %u auxiliary heat off, read back", unsigned(index + 1));
                }
                current = std::move(verified);
                timer_wait_started = 0;
            }
        }
        last = std::move(current);
    }
    if (healthy) {
        std::lock_guard<std::mutex> guard(activity_lock);
        activity[index].online = false;
        device.active = nullptr;
        --controller_stats.online;
    }
    return healthy;
}

void worker(void *argument) {
    auto &device = *static_cast<Device *>(argument);
    size_t next_candidate = 0;
    while (true) {
        Endpoint endpoint = address_of(device);
        if (network.address && endpoint.address && network.generation == endpoint.generation) {
            Socket socket;
            const auto &credentials = device.profile->credentials;
            const auto candidate = next_candidate++ % credentials.size();
            if (connect_to(socket, endpoint.address)) {
                Session session(socket.fd, device.profile->id);
                if (session.authenticate(credentials[candidate]) && maintain(session, device, endpoint, credentials[candidate])) {
                    next_candidate = candidate;
                } else {
                    ESP_LOGW(tag, "AC %u waiting for V3 status", unsigned(&device - devices.data() + 1));
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}

void scan_once(std::vector<Device> &targets, unsigned generation) {
    Socket socket;
    socket.fd = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket.fd >= 0) {
        int yes = 1;
        setsockopt(socket.fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
        sockaddr_in destination{};
        destination.sin_family = AF_INET;
        destination.sin_addr.s_addr = network.broadcast;
        for (uint16_t port : {6445, 20086}) {
            destination.sin_port = htons(port);
            sendto(socket.fd, discovery_packet.data(), discovery_packet.size(), 0,
                   reinterpret_cast<sockaddr *>(&destination), sizeof(destination));
        }
        const auto deadline = millis_now() + 3500;
        while (millis_now() < deadline && network.generation == generation &&
               ready(socket.fd, false, deadline - millis_now())) {
            uint8_t reply[512];
            sockaddr_in source{};
            socklen_t length = sizeof(source);
            const auto size = recvfrom(socket.fd, reply, sizeof(reply), 0,
                                       reinterpret_cast<sockaddr *>(&source), &length);
            if (size < 104 || reply[0] != 0x83 || reply[1] != 0x70 || reply[8] != 0x5a || reply[9] != 0x5a)
                continue;
            const uint64_t id = device_id(reply + 28, 6);
            for (auto &device : targets) {
                if (device.profile->id != id) continue;
                portENTER_CRITICAL(&endpoints_lock);
                device.endpoint = {source.sin_addr.s_addr, generation};
                portEXIT_CRITICAL(&endpoints_lock);
            }
        }
    }
}

void discover(void *) {
    unsigned generation = 0;
    int64_t next = 0;
    while (true) {
        if (!network.setup_active && network.address && network.broadcast && (millis_now() >= next || generation != network.generation)) {
            generation = network.generation;
            next = millis_now() + 45000;
            scan_once(devices, generation);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
} // namespace

AcActivity ac_activity(size_t index) {
    if (index >= activity.size()) return {};
    std::lock_guard<std::mutex> guard(activity_lock);
    return activity[index];
}

// The first-run check never enters maintain(), which is the only control path.
unsigned check_appliances(const std::vector<Appliance> &profiles, int64_t deadline_us) {
    // Keep the original indices for the result mask. Missing credentials
    // alone should never delay a save for another discovery round.
    if (std::none_of(profiles.begin(), profiles.end(), [](const auto &p) { return !p.credentials.empty(); }))
        return 0;
    std::vector<Device> targets;
    for (const auto &profile : profiles) targets.push_back({&profile, {}});
    const unsigned generation = network.generation;
    scan_once(targets, generation);
    if (std::any_of(targets.begin(), targets.end(), [](const Device &item) {
            return !item.profile->credentials.empty() && !item.endpoint.address;
        })) scan_once(targets, generation);

    unsigned verified = 0;
    for (size_t index = 0; index < targets.size(); ++index) {
        const auto &target = targets[index];
        if (generation != network.generation) break;
        // Reuse a recent authenticated reply for this exact credential during
        // re-enrollment. A second TCP login can displace the controller.
        {
            std::lock_guard<std::mutex> guard(activity_lock);
            for (size_t i = 0; i < devices.size(); ++i) {
                const Device &running = devices[i];
                if (running.profile->id != target.profile->id || !running.active ||
                    millis_now() / 1000 - activity[i].seen > status_poll_seconds ||
                    address_of(running).generation != generation) continue;
                for (const auto &pair : target.profile->credentials)
                    if (pair.token == running.active->token && pair.key == running.active->key)
                        verified |= 1U << index;
            }
        }
        if ((verified & (1U << index)) || !target.endpoint.address) continue;
        for (const auto &credential : target.profile->credentials) {
            if (deadline_us && esp_timer_get_time() >= deadline_us) return verified;
            Socket socket;
            if (!connect_to(socket, target.endpoint.address)) break;
            Session session(socket.fd, target.profile->id);
            Bytes current;
            if (session.authenticate(credential) && session.status(current)) {
                verified |= 1U << index;
                break;
            }
        }
    }
    return generation == network.generation ? verified : 0;
}

void start_midea(std::vector<Appliance> &appliances) {
    if (appliances.empty()) return;
    devices.reserve(appliances.size());
    for (auto &profile : appliances) devices.push_back({&profile, {}});
    for (auto &device : devices) {
        if (!device.profile->credentials.empty() &&
            xTaskCreate(worker, "midea-ac", 8192, &device, 4, nullptr) != pdPASS) abort();
    }
    if (xTaskCreate(discover, "midea-discovery", 4096, nullptr, 4, nullptr) != pdPASS) abort();
}
