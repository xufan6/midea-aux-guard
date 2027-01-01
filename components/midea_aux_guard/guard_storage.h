#pragma once
#include "profiles.h"

namespace esphome::midea_aux_guard::storage {
bool begin();
int encrypted_slot();  // -1 unless a verified encrypted store is active.
bool can_encrypt();
int recovery_slots();  // Positive slot mask, 0 for normal operation, -1 on a failed rebind.
bool reuse_slot(unsigned slot);
Bytes devices();
bool save_devices(const Bytes &data);
bool save_wifi(const std::string &ssid, const std::string &password);
void enable_from_button();
void reset_from_button();
}  // namespace esphome::midea_aux_guard::storage
