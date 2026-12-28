#pragma once

#include "profiles.h"
#include "mbedtls/base64.h"
#include "mbedtls/pk.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

// Only the certificate fingerprint and upload token leave the device as an update code.
struct OtaIdentity {
    std::array<uint8_t, 32> fingerprint{}, token{};
    Bytes certificate, private_key;

    bool valid() const { return !certificate.empty() && !private_key.empty(); }

    std::string code() const {
        if (!valid()) return {};
        uint8_t raw[64], encoded[89];
        memcpy(raw, fingerprint.data(), 32);
        memcpy(raw + 32, token.data(), 32);
        size_t len;
        if (mbedtls_base64_encode(encoded, sizeof(encoded), &len, raw, sizeof(raw)) || len != 88)
            return {};
        std::string result(reinterpret_cast<char *>(encoded), 86); // omit the two padding bytes
        std::replace(result.begin(), result.end(), '+', '-');
        std::replace(result.begin(), result.end(), '/', '_');
        return "AG1-" + result;
    }

    static std::string hex_string(const std::array<uint8_t, 32> &bytes) {
        constexpr char hex[] = "0123456789abcdef";
        std::string value;
        value.reserve(64);
        for (uint8_t b : bytes) {
            value += hex[b >> 4];
            value += hex[b & 15];
        }
        return value;
    }

    bool load(const Bytes &data) {
        Reader in(data);
        uint16_t cert_size, key_size;
        OtaIdentity id;
        if (in.byte() != 2 || !in.read(id.token.data(), id.token.size()) ||
            !in.read(&cert_size, 2) || !in.read(&key_size, 2) || !cert_size || !key_size ||
            !in.read_bytes(id.certificate, cert_size) || !in.read_bytes(id.private_key, key_size) ||
            in.left()) return false;
        size_t size;
        if (psa_hash_compute(PSA_ALG_SHA_256, id.certificate.data(), cert_size,
                             id.fingerprint.data(), id.fingerprint.size(), &size) != PSA_SUCCESS ||
            size != id.fingerprint.size()) return false;
        *this = std::move(id);
        return true;
    }

    // Called only with the Wi-Fi radio running. Use a fresh key and independent token per board.
    static Bytes generate() {
        auto attributes = psa_key_attributes_init();
        psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
        psa_set_key_bits(&attributes, 256);
        psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_EXPORT);
        psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
        psa_key_id_t key_id;
        const auto status = psa_generate_key(&attributes, &key_id);
        psa_reset_key_attributes(&attributes);
        if (status != PSA_SUCCESS) return {};
        mbedtls_pk_context key;
        mbedtls_pk_init(&key);
        const int copied = mbedtls_pk_copy_from_psa(key_id, &key);
        psa_destroy_key(key_id);
        mbedtls_x509write_cert cert;
        mbedtls_x509write_crt_init(&cert);
        Bytes data;
        if (!copied) data = issue(cert, key);
        mbedtls_x509write_crt_free(&cert);
        mbedtls_pk_free(&key);
        return data;
    }

private:
    static Bytes issue(mbedtls_x509write_cert &cert, mbedtls_pk_context &key) {
        constexpr char name[] = "CN=midea-aux-guard";
        uint8_t serial[16];
        if (psa_generate_random(serial, sizeof(serial)) != PSA_SUCCESS) return {};
        serial[0] = (serial[0] & 0x7f) | 1;
        mbedtls_x509write_crt_set_md_alg(&cert, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&cert, &key);
        mbedtls_x509write_crt_set_issuer_key(&cert, &key);
        if (mbedtls_x509write_crt_set_serial_raw(&cert, serial, sizeof(serial)) ||
            mbedtls_x509write_crt_set_subject_name(&cert, name) ||
            mbedtls_x509write_crt_set_issuer_name(&cert, name) ||
            mbedtls_x509write_crt_set_validity(&cert, "20250101000000", "20491231235959")) return {};

        // Both mbedTLS DER writers place their output at the end of the buffer.
        Bytes der(1024), pk(256);
        int c = mbedtls_x509write_crt_der(&cert, der.data(), der.size());
        int k = mbedtls_pk_write_key_der(&key, pk.data(), pk.size());
        if (c <= 0 || k <= 0) return {};
        Bytes data(33);
        data[0] = 2;
        if (psa_generate_random(data.data() + 1, 32) != PSA_SUCCESS) return {};
        data.insert(data.end(), {uint8_t(c), uint8_t(c >> 8), uint8_t(k), uint8_t(k >> 8)});
        data.insert(data.end(), der.end() - c, der.end());
        data.insert(data.end(), pk.end() - k, pk.end());
        return data;
    }
};
