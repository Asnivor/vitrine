// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/apple2_tape/apple2_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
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

TEST_CASE("Apple II tape records with weak short waves are read from a WAV", "[apple2_tape]") {
  constexpr int kRate = 22050;
  const std::vector<std::vector<std::uint8_t>> written{{0x20, 0x84, 0xFE, 0x00, 0x2F, 0xFB, 0x55, 0x01}};
  const TapeBlock block = tape_of(written);
  // weaker short waves, on a slope that the long ones leave behind
  const auto wav = [&](double weak, double slope) {
    std::vector<std::uint8_t> out{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    const auto little = [&](std::uint32_t value, int count) {
      for (int i = 0; i < count; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
      }
    };
    little(16, 4);
    little(1, 2);
    little(1, 2);
    little(kRate, 4);
    little(kRate * 2, 4);
    little(2, 2);
    little(16, 2);
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    little(0x7FFFFFFF, 4);
    double time = 0, end = 0, shift = 0;
    double sign = 1;
    for (const int period : block.periods) {
      constexpr int kShort = 1000;
      const double begin = end;
      end += period / 3.5e6 * kRate;
      const double strength = period < kShort ? weak : 1.0;
      shift = period < kShort ? shift * 0.95 : slope;
      for (; time < end; ++time) {
        const double wave = std::sin(std::numbers::pi * (time - begin) / (end - begin));
        little(static_cast<std::uint16_t>(static_cast<std::int16_t>(16'000 * (sign * strength * wave + shift))), 2);
      }
      sign = -sign;
    }
    return out;
  };
  struct Tape {
    double weak, slope;
  };
  for (const auto& [weak, slope] : {Tape{1.0, 0}, Tape{0.2, 0}, Tape{0.15, 0.25}}) {
    const auto signal = read_apple2_wav(wav(weak, slope));
    const auto records = read_apple2_tape(signal, 4);
    CAPTURE(weak, slope);
    REQUIRE(records.size() == 1);
    CHECK(records[0].good);
    CHECK(records[0].data == written[0]);
  }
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

TEST_CASE("Apple II tape cuts every prefix of a record", "[apple2_tape][damage]") {
  TapeBlock block;
  write_record(block, std::vector<std::uint8_t>{0x05, 0x00, 0xFF, 0x55});
  for (std::size_t length = 0; length <= block.periods.size() && length <= 300; ++length) {
    TapeBlock cut = block;
    cut.periods.resize(length);
    if (!cut.levels.empty() && cut.levels.size() > length) {
      cut.levels.resize(length);
    }
    const auto records = read_apple2_tape(std::span(&cut, 1), 4);
    CHECK(records.size() <= 4);
  }
}

TEST_CASE("Apple II tape count and empty input limits", "[apple2_tape][damage]") {
  TapeBlock block;
  write_record(block, std::vector<std::uint8_t>{1, 2});
  std::span<const TapeBlock> one(&block, 1);

  CHECK(read_apple2_tape(one, 0).empty());
  CHECK(read_apple2_tape(one, 1).size() <= 1);
  CHECK(read_apple2_tape(one, std::numeric_limits<std::size_t>::max()).size() <= 2);
  CHECK(read_apple2_tape({}, 1).empty());
  CHECK(apple2_tape_kind(read_apple2_tape({}, 1)) == Apple2TapeKind::kNothing);
}

TEST_CASE("Apple II tape period zero and maximum values", "[apple2_tape][damage]") {
  TapeBlock zero;
  zero.periods.assign(300, 0);
  zero.levels.assign(300, 1);
  CHECK(read_apple2_tape(std::span(&zero, 1), 4).empty());

  TapeBlock largest;
  largest.periods.assign(300, std::numeric_limits<int>::max());
  largest.levels.assign(300, 1);
  const auto records = read_apple2_tape(std::span(&largest, 1), 4);
  CHECK(records.size() <= 4);

  TapeBlock negative;
  negative.periods.assign(300, std::numeric_limits<int>::min());
  negative.levels.assign(300, 0);
  CHECK(read_apple2_tape(std::span(&negative, 1), 4).size() <= 4);
}

TEST_CASE("Apple II tape uniform FF and zero levels", "[apple2_tape][damage]") {
  TapeBlock ff;
  ff.periods.assign(300, 2275);
  ff.levels.assign(300, 0xFF);
  CHECK(read_apple2_tape(std::span(&ff, 1), 4).size() <= 4);

  TapeBlock zero;
  zero.periods.assign(300, 2275);
  zero.levels.assign(300, 0);
  CHECK(read_apple2_tape(std::span(&zero, 1), 4).size() <= 4);
}

TEST_CASE("An Apple II tape record whose last wave fades into the silence is whole", "[apple2_tape]") {
  const std::vector<std::vector<std::uint8_t>> written{{0x20, 0x84, 0xFE, 0x20}, {1, 2, 3, 5}};
  for (const auto& data : written) {
    TapeBlock block;
    write_record(block, data);
    block.periods.back() = 40'000;
    const auto records = read_apple2_tape(std::span(&block, 1), 4);
    REQUIRE(records.size() == 1);
    CHECK(records[0].good);
    CHECK(records[0].data == data);
  }
}
