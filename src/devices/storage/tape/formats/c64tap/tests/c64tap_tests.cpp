// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstring>
#include <string>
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

TEST_CASE("C64 TAP header addresses wrap at the 16-bit boundary", "[c64tap]") {
  const std::vector<std::uint8_t> data = {0x12, 0x34};
  const auto pulses = cbm_tape::encode_file("EDGE", cbm_tape::FileType::Program, 0xFFFF, data, 985'248);
  const auto records = cbm_tape::decode(pulses);
  REQUIRE(records.size() == 4);

  const auto header = cbm_tape::header(records.front().payload);
  REQUIRE(header.has_value());
  CHECK(header->start == 0xFFFF);

  // The end address is two bytes: 0xFFFF plus two data bytes wraps to 0x0001.
  CHECK(records.front().payload[3] == 0x01);
  CHECK(records.front().payload[4] == 0x00);
  CHECK(records[2].payload == data);
  CHECK(records[3].payload == data);
}

TEST_CASE("Commodore KERNAL header maps PETSCII letters and rejects bad headers", "[c64tap]") {
  std::vector<std::uint8_t> payload(192, 0x20);
  payload[0] = static_cast<std::uint8_t>(cbm_tape::FileType::SeqHeader);
  payload[1] = 0x34;
  payload[2] = 0x12;
  payload[3] = 0x78;
  payload[4] = 0x56;
  payload[5] = 0xC1; // PETSCII A
  payload[6] = 0xC2; // PETSCII B

  const auto header = cbm_tape::header(payload);
  REQUIRE(header.has_value());
  CHECK(header->type == cbm_tape::FileType::SeqHeader);
  CHECK(header->start == 0x1234);
  CHECK(header->end == 0x5678);
  CHECK(header->name == "AB");

  payload[0] = 0;
  CHECK_FALSE(cbm_tape::header(payload).has_value());
  payload[0] = 6;
  CHECK_FALSE(cbm_tape::header(payload).has_value());
  payload.resize(191);
  payload[0] = static_cast<std::uint8_t>(cbm_tape::FileType::Program);
  CHECK_FALSE(cbm_tape::header(payload).has_value());
}

TEST_CASE("C64 TAP deck blocks split at a one-tenth-second gap", "[c64tap]") {
  const std::vector<std::uint32_t> pulses = {
      cbm_tape::kShort,
      985'248 / 10,
      cbm_tape::kShort,
  };
  const auto blocks = c64_tape_blocks(pulses, 985'248);
  REQUIRE(blocks.size() == 3);

  CHECK(blocks[0].type == TapeBlockType::C64TurboData);
  CHECK(blocks[1].type == TapeBlockType::Pause);
  CHECK(blocks[1].pause_ms == 99);
  CHECK(blocks[2].type == TapeBlockType::C64TurboData);
}

TEST_CASE("C64 TAP is safe at every prefix of a valid image", "[c64tap][damage]") {
  std::vector<std::uint8_t> file(20 + 300);
  std::memcpy(file.data(), "C64-TAPE-RAW", 12);
  file[12] = 1;
  file[13] = 0;
  file[14] = 0;
  file[16] = 0x2C;
  file[17] = 0x01;
  file[18] = 0;
  file[19] = 0;
  for (std::size_t index = 0; index < 300; ++index) {
    file[20 + index] = static_cast<std::uint8_t>(index);
  }

  for (std::size_t length = 0; length <= file.size(); ++length) {
    const std::span<const std::uint8_t> prefix(file.data(), length);
    if (!is_c64_tap(prefix)) {
      CHECK_THROWS_AS(read_c64_tap_pulses(prefix, 985'248), TapeFormatError);
    } else {
      try {
        const auto pulses = read_c64_tap_pulses(prefix, 985'248);
        CHECK(pulses.size() <= 300);
      } catch (const TapeFormatError& error) {
        CHECK_FALSE(std::string(error.what()).empty());
      }
    }
  }
}

TEST_CASE("C64 TAP version, size and cut fields reject damage without runaway allocation", "[c64tap][damage]") {
  std::vector<std::uint8_t> file(20);
  std::memcpy(file.data(), "C64-TAPE-RAW", 12);

  file[12] = 3;
  CHECK_THROWS_AS(read_c64_tap_pulses(file, 985'248), TapeFormatError);

  file[12] = 0;
  file[16] = 0;
  file[17] = 0;
  file[18] = 0;
  file[19] = 0;
  CHECK(read_c64_tap_pulses(file, 985'248).empty());

  file[16] = 0xFF;
  file[17] = 0xFF;
  file[18] = 0xFF;
  file[19] = 0xFF;
  CHECK(read_c64_tap_pulses(file, 985'248).empty());

  file[12] = 2;
  file[16] = 3;
  file.resize(23);
  file[20] = 1;
  file[21] = 2;
  file[22] = 3;
  const auto cut_pair = read_c64_tap_pulses(file, 985'248);
  CHECK(cut_pair.size() <= 1);

  CHECK_FALSE(is_c64_tap(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_c64_tap(std::vector<std::uint8_t>(300, 0)));
  CHECK_FALSE(is_c64_tap(std::vector<std::uint8_t>(300, 0xFF)));
}

TEST_CASE("Commodore KERNAL decoding tolerates empty and hostile pulses", "[c64tap][damage]") {
  CHECK(cbm_tape::decode(std::span<const std::uint32_t>{}).empty());
  CHECK(cbm_tape::decode(std::vector<std::uint32_t>(300, 0)).empty());
  CHECK(cbm_tape::decode(std::vector<std::uint32_t>(300, 0xFFFFFFFF)).empty());

  const std::vector<std::uint32_t> short_run(19, cbm_tape::kShort);
  CHECK(cbm_tape::decode(short_run).empty());
  CHECK_FALSE(cbm_tape::header(std::span<const std::uint8_t>{}).has_value());

  std::vector<std::uint8_t> payload(192, 0);
  CHECK_FALSE(cbm_tape::header(payload).has_value());
  payload.assign(192, 0xFF);
  payload[0] = 1;
  const auto header = cbm_tape::header(payload);
  REQUIRE(header.has_value());
  CHECK(header->start == 0xFFFF);
  CHECK(header->end == 0xFFFF);
  CHECK(header->name.find('?') != std::string::npos);
}

TEST_CASE("Commodore KERNAL headers reject wrong sizes and type fields", "[c64tap][damage]") {
  std::vector<std::uint8_t> payload(192, 0);
  payload[0] = 0;
  CHECK_FALSE(cbm_tape::header(payload).has_value());
  payload[0] = 6;
  CHECK_FALSE(cbm_tape::header(payload).has_value());

  payload[0] = static_cast<std::uint8_t>(cbm_tape::FileType::EndOfTape);
  payload[1] = 0;
  payload[2] = 0;
  payload[3] = 0xFF;
  payload[4] = 0xFF;
  const auto header = cbm_tape::header(payload);
  REQUIRE(header.has_value());
  CHECK(header->type == cbm_tape::FileType::EndOfTape);
  CHECK(header->start == 0);
  CHECK(header->end == 0xFFFF);

  payload.resize(191);
  CHECK_FALSE(cbm_tape::header(payload).has_value());
  CHECK_FALSE(cbm_tape::header(std::vector<std::uint8_t>(193, 0)).has_value());
}

} // namespace vitrine::devices
