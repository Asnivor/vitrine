// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstring>
#include <vector>

namespace vitrine::devices {

TEST_CASE("C64 TAP versions and overflow pulses", "[c64tap]") {
  std::vector<std::uint8_t> file(20 + 3);
  std::memcpy(file.data(), "C64-TAPE-RAW", 12);
  file[12] = 0;
  file[13] = 0;
  file[14] = 0;
  file[16] = 3;
  file[20] = 0x30;
  file[21] = 0;
  file[22] = 0x20;
  const auto pulses = read_c64_tap_pulses(file, 985'248);
  CHECK(pulses == std::vector<std::uint32_t>{0x30 * 8, 256 * 8, 0x20 * 8});

  file[12] = 1;
  file[16] = 6;
  file.resize(26);
  file[20] = 0;
  file[21] = 0xe8;
  file[22] = 0x03;
  file[23] = 0;
  file[24] = 0x00;
  file[25] = 0x00;
  const auto expanded = read_c64_tap_pulses(file, 985'248);
  CHECK(expanded == std::vector<std::uint32_t>{1000});

  file[12] = 2;
  file[16] = 4;
  file.resize(24);
  file[20] = 4;
  file[21] = 6;
  file[22] = 8;
  file[23] = 12;
  const auto paired = read_c64_tap_pulses(file, 985'248);
  CHECK(paired == std::vector<std::uint32_t>{80, 160});
}

TEST_CASE("C64 TAP rejects bad signatures and versions", "[c64tap]") {
  CHECK_FALSE(is_c64_tap({}));
  CHECK_FALSE(is_c64_tap(std::vector<std::uint8_t>(20, 0)));
  CHECK_THROWS_AS(read_c64_tap_pulses({}, 985'248), TapeFormatError);

  std::vector<std::uint8_t> file(20);
  std::memcpy(file.data(), "C64-TAPE-RAW", 12);
  file[12] = 3;
  CHECK_THROWS_AS(read_c64_tap_pulses(file, 985'248), TapeFormatError);

  file[12] = 1;
  file[16] = 3;
  file.resize(21);
  file[20] = 0;
  CHECK(read_c64_tap_pulses(file, 985'248).empty());
}

TEST_CASE("Commodore KERNAL record encoding and decoding", "[c64tap]") {
  const std::vector<std::uint8_t> data = {0x60, 0x01, 0xea};
  const auto pulses = cbm_tape::encode_file("TEST", cbm_tape::FileType::Program, 0x0801, data, 985'248);
  const auto records = cbm_tape::decode(pulses);
  REQUIRE(records.size() == 4);
  CHECK(records[0].checksum_ok);
  CHECK(records[1].checksum_ok);
  const auto header = cbm_tape::header(records[0].payload);
  REQUIRE(header.has_value());
  CHECK(header->type == cbm_tape::FileType::Program);
  CHECK(header->start == 0x0801);
  CHECK(header->end == 0x0804);
  CHECK(header->name == "TEST");
  CHECK(records[2].payload == data);
  CHECK_FALSE(cbm_tape::header(std::span<const std::uint8_t>()).has_value());

  std::vector<std::uint32_t> damaged = pulses;
  if (!damaged.empty()) {
    damaged.front() = 1;
  }
  CHECK_FALSE(cbm_tape::decode(damaged).empty());
}

} // namespace vitrine::devices
