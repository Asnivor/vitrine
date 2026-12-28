// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/apple2_tape/apple2_tape.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <span>
#include <vector>

using namespace vitrine::devices;

namespace {

// A record as the ROM writes it, in the tape formats' clock.
void write_record(TapeBlock& block, std::span<const std::uint8_t> data, bool spoilt = false) {
  constexpr int kTone = 2275, kSyncOne = 700, kSyncTwo = 875, kZero = 875, kOne = 1750;
  constexpr int kToneHalves = 2000;
  block.periods.insert(block.periods.end(), kToneHalves, kTone);
  block.periods.push_back(kSyncOne);
  block.periods.push_back(kSyncTwo);
  const auto byte = [&](std::uint8_t value) {
    for (int bit = 7; bit >= 0; --bit) {
      block.periods.insert(block.periods.end(), 2, (value >> bit & 1) != 0 ? kOne : kZero);
    }
  };
  std::uint8_t sum = 0xFF;
  for (const auto value : data) {
    byte(value);
    sum ^= value;
  }
  byte(spoilt ? static_cast<std::uint8_t>(sum ^ 1) : sum);
}

TapeBlock tape_of(std::span<const std::vector<std::uint8_t>> records) {
  TapeBlock block;
  for (const auto& record : records) {
    write_record(block, record);
  }
  return block;
}

} // namespace

TEST_CASE("Apple II tape records are read back", "[apple2_tape]") {
  const std::vector<std::vector<std::uint8_t>> written{{0x05, 0x00}, {0x01, 0x80, 0xFF, 0x00, 0x55}};
  const TapeBlock block = tape_of(written);
  const auto records = read_apple2_tape(std::span(&block, 1), 4);
  REQUIRE(records.size() == 2);
  CHECK(records[0].good);
  CHECK(records[0].data == written[0]);
  CHECK(records[1].good);
  CHECK(records[1].data == written[1]);
  CHECK(records[0].start >= 2000 * 2275);
  CHECK(records[0].end > records[0].start);
  CHECK(records[1].start >= records[0].end + 1990 * 2275);
  CHECK(apple2_tape_kind(records) == Apple2TapeKind::kIntegerBasic);
  CHECK(read_apple2_tape(std::span(&block, 1), 1).size() == 1);
}

TEST_CASE("Apple II tapes are told apart by their first record", "[apple2_tape]") {
  const std::vector<std::vector<std::uint8_t>> applesoft{{0x05, 0x00, 0x55}, {1, 2, 3, 4, 5}};
  const TapeBlock basic = tape_of(applesoft);
  CHECK(apple2_tape_kind(read_apple2_tape(std::span(&basic, 1), 4)) == Apple2TapeKind::kApplesoft);

  const std::vector<std::vector<std::uint8_t>> memory{{0x4C, 0x03, 0x08, 0x60}};
  const TapeBlock code = tape_of(memory);
  CHECK(apple2_tape_kind(read_apple2_tape(std::span(&code, 1), 4)) == Apple2TapeKind::kMemory);
  CHECK(apple2_tape_kind({}) == Apple2TapeKind::kNothing);
}

TEST_CASE("An Apple II tape record with a wrong sum is kept and marked", "[apple2_tape]") {
  TapeBlock block;
  const std::vector<std::uint8_t> data{1, 2, 3, 4};
  write_record(block, data, true);
  const auto records = read_apple2_tape(std::span(&block, 1), 4);
  REQUIRE(records.size() == 1);
  CHECK_FALSE(records[0].good);
  CHECK(records[0].data == data);
}
