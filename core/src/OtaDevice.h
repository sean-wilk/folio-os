#pragma once
#if !FOLIO_AB_LAB
#error The stock partition map must never link an OTA writer
#endif
#include "OtaPins.h"
#include "OtaPolicy.h"
#include <bootloader_common.h>
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_flash_encrypt.h>
#include <esp_ota_ops.h>
#include <esp_secure_boot.h>
#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error IDF application rollback is required in addition to the tested bootloader
#endif

namespace core::ota {
class Device {
  const esp_partition_t* target = nullptr;
  esp_ota_handle_t handle{};
  bool (*power)();
  bool hasLayout(bool pending) {
    uint32_t bytes;
    esp_chip_info_t chip{};
    esp_chip_info(&chip);
    if (chip.model != CHIP_ESP32S3 || chip.revision != pins::Revision ||
        esp_flash_get_size(nullptr, &bytes) != ESP_OK || bytes != 0x1000000 ||
        esp_flash_get_physical_size(nullptr, &bytes) != ESP_OK || bytes != 0x1000000 ||
        esp_flash_encryption_enabled() || esp_secure_boot_enabled() || sodium_init() < 0)
      return false;
    // Independently pin the actual bootloader bytes, table and XTSF area.
    if (!matches(0x8000, 3072, pins::Table) || !matches(0, 0x8000, pins::Boot) ||
        !matches(0x7f0000, 0x7e0000, pins::Resources))
      return false;
    auto* active = esp_ota_get_running_partition();
    auto* boot = esp_ota_get_boot_partition();
    auto* next = esp_ota_get_next_update_partition(nullptr);
    if (!active || !boot || !next || active->address != boot->address || active->size != Capacity ||
        next->size != Capacity ||
        !((active->address == A && next->address == B) || (active->address == B && next->address == A)) ||
        (target && target->address != next->address))
      return false;
    esp_ota_select_entry_t slots[2]{};
    for (int i = 0; i < 2; i++)
      if (esp_flash_read(nullptr, &slots[i], 0xe000 + i * 4096, sizeof slots[i]) != ESP_OK) return false;
    const auto record = [&](int i) {
      auto& s = slots[i];
      return Record{s.ota_seq, s.ota_state, s.crc == bootloader_common_ota_select_crc(&s)};
    };
    const int newest = bootloader_common_get_active_otadata(slots);
    if (newest < 0 || newest > 1 || !records(record(newest), record(1 - newest), active->address, pending))
      return false;
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(active, &state) != ESP_OK ||
        state != (pending ? ESP_OTA_IMG_PENDING_VERIFY : ESP_OTA_IMG_VALID))
      return false;
    target = next;
    return true;
  }
  static bool matches(uint32_t offset, uint32_t bytes, const uint8_t expected[32]) {
    uint8_t block[2048], hash[32];
    crypto_hash_sha256_state state;
    if (crypto_hash_sha256_init(&state)) return false;
    for (uint32_t i = 0; i < bytes; i += sizeof block) {
      const auto n = std::min<uint32_t>(sizeof block, bytes - i);
      if (esp_flash_read(nullptr, block, offset + i, n) != ESP_OK ||
          crypto_hash_sha256_update(&state, block, n))
        return false;
      if (!(i % 131072)) delay(1);
    }
    return !crypto_hash_sha256_final(&state, hash) && sodium_memcmp(expected, hash, 32) == 0;
  }

 public:
  explicit Device(bool (*checkPower)() = nullptr) : power(checkPower) {}
  bool powered() { return power && power(); }
  bool safe() { return hasLayout(false); }
  bool begin(size_t n) { return target && n <= Capacity && esp_ota_begin(target, n, &handle) == ESP_OK; }
  bool write(const uint8_t* b, size_t n) {
    // Flash programming can suspend access to PSRAM. Stage in internal task RAM.
    uint8_t block[4096];
    if (n > sizeof block) return false;
    memcpy(block, b, n);
    const bool ok = esp_ota_write(handle, block, n) == ESP_OK;
    delay(1);
    return ok;
  }
  void abort() { esp_ota_abort(handle); }
  bool finish() { return esp_ota_end(handle) == ESP_OK; }
  bool readback(const Release& r) {
    uint8_t hash[32];
    return !sodium_hex2bin(hash, 32, r.hash, 64, nullptr, nullptr, nullptr) &&
           matches(target->address, r.bytes, hash);
  }
  bool select() { return target && esp_ota_set_boot_partition(target) == ESP_OK; }
  bool trial() {
    esp_ota_img_states_t state;
    auto* running = esp_ota_get_running_partition();
    return running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
  }
  bool safeTrial() { return hasLayout(true) && esp_ota_check_rollback_is_possible(); }
  bool confirm() { return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK; }
  void rollback() {
    // If metadata cannot be marked, restart unconfirmed. The rollback-capable
    // bootloader must abandon a pending trial on restart.
    if (safeTrial()) esp_ota_mark_app_invalid_rollback_and_reboot();
    esp_restart();
  }
};
}  // namespace core::ota
