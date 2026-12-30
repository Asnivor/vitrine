// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc6001_tape/pc6001_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

TEST_CASE("PC-6001 raw tapes and a single P6T stream", "[pc6001]") {
  const std::uint8_t raw[]{0xD3, 0x55};
  const std::uint8_t wrapped[]{0xD3, 0x55, 'P', '6', 2, 0, 0, 0};
  using vitrine::devices::read_pc6001_tape;
  const auto signal = read_pc6001_tape(raw, "demo.cas", true);
  REQUIRE(signal.size() == 1);
  CHECK(signal.front().periods == read_pc6001_tape(wrapped, "demo.p6t", true).front().periods);
  CHECK(signal.front().periods.size() < read_pc6001_tape(raw, "demo.p6", false).front().periods.size());
  CHECK_THROWS(read_pc6001_tape(raw, "demo.p6t", true));
}

namespace vitrine::devices {

TEST_CASE("Every PC-6001 P6T prefix is handled without another exception type", "[pc6001][damage]") {
  std::vector<std::uint8_t> tape = {0xD3, 0x55, 'P', '6', 2, 0, 0, 0};
  for (std::size_t length = 0; length <= tape.size(); ++length) {
    try {
      const auto blocks = read_pc6001_tape(std::span<const std::uint8_t>(tape.data(), length), "demo.p6t", true);
      CHECK_FALSE(blocks.empty());
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("PC-6001 P6T prefix threw an exception outside std::runtime_error");
    }
  }
}

TEST_CASE("PC-6001 P6T directory pointer values cannot escape the image", "[pc6001][damage]") {
  const auto wrapped_with_pointer = [](std::uint32_t pointer) {
    std::vector<std::uint8_t> tape = {0xD3, 0x55, 'P', '6'};
    tape.push_back(static_cast<std::uint8_t>(pointer));
    tape.push_back(static_cast<std::uint8_t>(pointer >> 8));
    tape.push_back(static_cast<std::uint8_t>(pointer >> 16));
    tape.push_back(static_cast<std::uint8_t>(pointer >> 24));
    return tape;
  };

  CHECK_THROWS_AS(read_pc6001_tape(wrapped_with_pointer(0), "demo.p6t", true), std::runtime_error);
  CHECK_THROWS_AS(read_pc6001_tape(wrapped_with_pointer(1), "demo.p6t", true), std::runtime_error);
  CHECK_THROWS_AS(read_pc6001_tape(wrapped_with_pointer(4), "demo.p6t", true), std::runtime_error);
  CHECK_THROWS_AS(read_pc6001_tape(wrapped_with_pointer(0xFFFFFFFF), "demo.p6t", true), std::runtime_error);

  std::vector<std::uint8_t> valid = {0xD3, 0x55, 'P', '6', 2, 0, 0, 0};
  const auto blocks = read_pc6001_tape(valid, "demo.p6t", true);
  REQUIRE(blocks.size() == 1);
  const auto raw = read_pc6001_tape(std::span<const std::uint8_t>(valid.data(), 2), "demo.cas", true);
  REQUIRE(raw.size() == 1);
  CHECK(blocks.front().periods == raw.front().periods);
}

TEST_CASE("PC-6001 raw prefixes never ask for a large allocation", "[pc6001][damage]") {
  std::vector<std::uint8_t> tape;
  tape.assign(300, 0);
  for (std::size_t length = 0; length <= tape.size(); ++length) {
    try {
      const auto blocks = read_pc6001_tape(std::span<const std::uint8_t>(tape.data(), length), "demo.p6", true);
      CHECK(blocks.size() <= 1);
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("PC-6001 raw prefix threw an exception outside std::runtime_error");
    }
  }
}

TEST_CASE("PC-6001 empty zero and FF tapes have bounded results", "[pc6001][damage]") {
  const std::vector<std::uint8_t> empty;
  CHECK_THROWS_AS(read_pc6001_tape(empty, "demo.cas", true), std::runtime_error);
  CHECK_THROWS_AS(read_pc6001_tape(empty, "demo.p6", false), std::runtime_error);
  CHECK_THROWS_AS(read_pc6001_tape(empty, "demo.p6t", true), std::runtime_error);

  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> tape(300, value);
    std::vector<TapeBlock> blocks;
    CHECK_NOTHROW(blocks = read_pc6001_tape(tape, "demo.cas", true));
    CHECK(blocks.size() <= 1);
  }
}

TEST_CASE("PC-6001 P6T rejects a directory that points into its pointer field", "[pc6001][damage]") {
  std::vector<std::uint8_t> tape = {0xD3, 0x55, 'P', '6', 0, 0, 0, 0};
  const std::size_t pointer_field = tape.size() - 4;
  tape[tape.size() - 4] = static_cast<std::uint8_t>(pointer_field);

  CHECK_THROWS_AS(read_pc6001_tape(tape, "demo.p6t", true), std::runtime_error);
}

} // namespace vitrine::devices
