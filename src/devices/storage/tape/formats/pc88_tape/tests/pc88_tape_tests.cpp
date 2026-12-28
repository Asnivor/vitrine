// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <stdexcept>
#include <vector>

TEST_CASE("NEC raw tapes have start, eight data and two stop bits", "[pc88][pc88tape]") {
  const std::array<std::uint8_t, 1> data{0};
  for (const bool fast : {false, true}) {
    const auto blocks = vitrine::devices::read_pc88_tape(data, "test.cmt", fast);
    REQUIRE(blocks.size() == 1);
    int duration = 0;
    for (int period : blocks.front().periods) {
      duration += period;
    }
    CHECK(duration == 14'000'000 + 11 * 3'500'000 / (fast ? 1200 : 600));
  }
}

TEST_CASE("NEC monitor files that follow each other get a leader each", "[pc88][pc88tape]") {
  const std::vector<std::uint8_t> file{0x3A, 0x80, 0x00, 0x80, 0x3A, 0x01, 0x05, 0xFA, 0x3A, 0x00, 0x00};
  auto two = file;
  two.insert(two.end(), file.begin(), file.end());
  const auto length = [](const std::vector<std::uint8_t>& image) {
    const auto blocks = vitrine::devices::read_pc88_tape(image, "test.cmt", false);
    const auto& periods = blocks.front().periods;
    return std::accumulate(periods.begin(), periods.end(), std::int64_t{0});
  };
  constexpr std::int64_t kSecond = 3'500'000;
  const auto bytes_of_one = static_cast<std::int64_t>(file.size()) * 11 * kSecond / 600;
  const auto added = length(two) - length(file);
  CHECK(added >= 2 * kSecond + bytes_of_one - 1);
  CHECK(added <= 2 * kSecond + bytes_of_one + 1);
}

namespace vitrine::devices {

TEST_CASE("Every PC-88 T88 prefix is handled at every byte position", "[pc88][pc88tape][damage]") {
  std::vector<std::uint8_t> tape;
  tape.insert(tape.end(), {'P', 'C', '-', '8', '8', '0', '1', ' ', 'T', 'a', 'p', 'e',
                           ' ', 'I', 'm', 'a', 'g', 'e', '(', 'T', '8', '8', ')', 0});
  tape.insert(tape.end(), {0x01, 0x01, 13, 0});
  tape.insert(tape.end(), 12, 0);
  tape.push_back(0xA5);
  tape.insert(tape.end(), {0, 0, 0, 0});

  for (std::size_t length = 0; length <= tape.size(); ++length) {
    try {
      const auto blocks = read_pc88_tape(std::span<const std::uint8_t>(tape.data(), length), "test.t88", false);
      CHECK(blocks.size() <= 1);
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("PC-88 T88 prefix threw an exception outside std::runtime_error");
    }
  }
}

TEST_CASE("PC-88 T88 record fields reject hostile values", "[pc88][pc88tape][damage]") {
  const auto tape_with_record = [](std::uint16_t tag, std::uint16_t size, const std::vector<std::uint8_t>& record) {
    std::vector<std::uint8_t> tape;
    tape.insert(tape.end(), {'P', 'C', '-', '8', '8', '0', '1', ' ', 'T', 'a', 'p', 'e',
                             ' ', 'I', 'm', 'a', 'g', 'e', '(', 'T', '8', '8', ')', 0});
    tape.push_back(static_cast<std::uint8_t>(tag));
    tape.push_back(static_cast<std::uint8_t>(tag >> 8));
    tape.push_back(static_cast<std::uint8_t>(size));
    tape.push_back(static_cast<std::uint8_t>(size >> 8));
    tape.insert(tape.end(), record.begin(), record.end());
    return tape;
  };

  std::vector<std::uint8_t> timing(8, 0);
  timing[6] = 22;
  CHECK_THROWS_AS(read_pc88_tape(tape_with_record(259, 8, timing), "test.t88", false), std::runtime_error);

  std::vector<std::uint8_t> zero_ticks(8, 0);
  CHECK_THROWS_AS(read_pc88_tape(tape_with_record(256, 8, zero_ticks), "test.t88", false), std::runtime_error);

  std::vector<std::uint8_t> truncated_record(12, 0);
  CHECK_THROWS_AS(read_pc88_tape(tape_with_record(257, 65535, truncated_record), "test.t88", false),
                  std::runtime_error);

  std::vector<std::uint8_t> no_signal;
  no_signal.insert(no_signal.end(), {'P', 'C', '-', '8', '8', '0', '1', ' ', 'T', 'a', 'p', 'e',
                                     ' ', 'I', 'm', 'a', 'g', 'e', '(', 'T', '8', '8', ')', 0});
  no_signal.insert(no_signal.end(), {0, 0, 0, 0});
  CHECK_THROWS_AS(read_pc88_tape(no_signal, "test.t88", false), std::runtime_error);
}

TEST_CASE("Every PC-88 monitor tape prefix is handled at every byte position", "[pc88][pc88tape][damage]") {
  const std::vector<std::uint8_t> file{0x3A, 0x80, 0x00, 0x80, 0x3A, 0x01, 0x05, 0xFA, 0x3A, 0x00, 0x00};
  std::vector<std::uint8_t> tape(300, 0);
  tape.insert(tape.begin(), file.begin(), file.end());
  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> prefix(tape.begin(), tape.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto blocks = read_pc88_tape(prefix, "test.cmt", false);
      CHECK(blocks.size() <= 1);
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("PC-88 monitor prefix threw an exception outside std::runtime_error");
    }
  }
}

TEST_CASE("PC-88 CMT empty zero and FF images are bounded", "[pc88][pc88tape][damage]") {
  const std::vector<std::uint8_t> empty;
  CHECK_NOTHROW(read_pc88_tape(empty, "test.cmt", false));

  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> tape(300, value);
    const auto blocks = read_pc88_tape(tape, "test.cmt", true);
    REQUIRE(blocks.size() == 1);
    CHECK_FALSE(blocks.front().periods.empty());
  }
}

TEST_CASE("PC-88 unknown T88 byte patterns stay below a large allocation", "[pc88][pc88tape][damage]") {
  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> tape(300, value);
    try {
      const auto blocks = read_pc88_tape(tape, "test.t88", false);
      CHECK(blocks.size() <= 1);
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("PC-88 hostile T88 pattern threw an exception outside std::runtime_error");
    }
  }
  const std::vector<std::uint8_t> empty;
  try {
    const auto blocks = read_pc88_tape(empty, "test.t88", false);
    CHECK(blocks.size() <= 1);
  } catch (const std::runtime_error&) {
  } catch (...) {
    FAIL("PC-88 empty T88 threw an exception outside std::runtime_error");
  }
}

TEST_CASE("PC-88 T88 framing mode extremes give at most one signal block", "[pc88][pc88tape][damage]") {
  for (const std::uint16_t mode : {std::uint16_t{0}, std::uint16_t{16}, std::uint16_t{32}, std::uint16_t{64},
                                   std::uint16_t{128}, std::uint16_t{192}, std::uint16_t{255}, std::uint16_t{65535}}) {
    std::vector<std::uint8_t> tape;
    tape.insert(tape.end(), {'P', 'C', '-', '8', '8', '0', '1', ' ', 'T', 'a', 'p', 'e',
                             ' ', 'I', 'm', 'a', 'g', 'e', '(', 'T', '8', '8', ')', 0});
    tape.insert(tape.end(), {0x01, 0x01, 13, 0});
    tape.insert(tape.end(), 10, 0);
    tape.push_back(static_cast<std::uint8_t>(mode));
    tape.push_back(static_cast<std::uint8_t>(mode >> 8));
    tape.push_back(0xA5);
    tape.insert(tape.end(), {0, 0, 0, 0});

    const auto blocks = read_pc88_tape(tape, "test.t88", false);
    REQUIRE(blocks.size() == 1);
    CHECK_FALSE(blocks.front().periods.empty());
  }
}

} // namespace vitrine::devices
