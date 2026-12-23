/* SPDX-FileCopyrightText: 2026 uaparit Basstardo */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>

#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <pebble/system/firmware_storage.h>

#define SLOT_0 PART_FIRMWARE_SLOT_0_OFFSET
#define SLOT_1 PART_FIRMWARE_SLOT_1_OFFSET

static const FirmwareHeader s_header = {
  .magic = FIRMWARE_HEADER_MAGIC,
  .header_length = sizeof(FirmwareHeader),
  .fw_timestamp = 0x8000000068e3a1b2ULL,
  .fw_start = 512,
  .fw_length = 1024,
  .fw_crc = 0x12345678,
};

static void prv_write_header(uint32_t addr, const FirmwareHeader *header) {
  pbl_test_assert_eq(pbl_flash_write(FLASH, addr, header, sizeof(*header)), 0);
}

PBL_TEST_SETUP(firmware_storage) {
  fake_spi_flash_init(SLOT_0, SLOT_1 + SUBSECTOR_SIZE_BYTES - SLOT_0);
}

PBL_TEST_TEARDOWN(firmware_storage) {
  fake_spi_flash_cleanup();
}

PBL_TEST(firmware_storage, demote_clears_only_priority) {
  prv_write_header(SLOT_0, &s_header);

  firmware_storage_demote_firmware_slot(0);

  const FirmwareHeader header = firmware_storage_read_firmware_header(SLOT_0);
  FirmwareHeader expected = s_header;
  expected.fw_timestamp = 0;
  pbl_test_assert_mem_eq(&header, &expected, sizeof(expected));
}

PBL_TEST(firmware_storage, demote_leaves_other_slot_untouched) {
  prv_write_header(SLOT_0, &s_header);
  prv_write_header(SLOT_1, &s_header);

  firmware_storage_demote_firmware_slot(1);

  const FirmwareHeader slot_0 = firmware_storage_read_firmware_header(SLOT_0);
  const FirmwareHeader slot_1 = firmware_storage_read_firmware_header(SLOT_1);
  pbl_test_assert_mem_eq(&slot_0, &s_header, sizeof(s_header));
  pbl_test_assert(slot_1.fw_timestamp == 0);
}

PBL_TEST(firmware_storage, demote_ignores_invalid_header) {
  firmware_storage_demote_firmware_slot(0);

  pbl_test_assert_eq(fake_flash_write_count(), 0);
}

PBL_TEST(firmware_storage, demote_skips_already_demoted_slot) {
  FirmwareHeader header = s_header;
  header.fw_timestamp = 0;
  prv_write_header(SLOT_0, &header);
  const uint32_t writes = fake_flash_write_count();

  firmware_storage_demote_firmware_slot(0);

  pbl_test_assert_eq(fake_flash_write_count(), writes);
}
