// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/intel_hex/intel_hex.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> bytes_of(std::string_view text) { return {text.begin(), text.end()}; }

} // namespace

TEST_CASE("Intel HEX: lines that follow on are one part", "[intel_hex]") {
  const auto program = read_intel_hex(bytes_of("; a remark\r\n"
                                               ":03010000010203F6\r\n"
                                               ":020103000405F1\r\n"
                                               ":01020000AA53\r\n"
                                               ":00010001FE\r\n"
                                               "ignored"));
  REQUIRE(program);
  REQUIRE(program->parts.size() == 2);
  CHECK(program->parts[0].address == 0x0100);
  CHECK(program->parts[0].bytes == std::vector<std::uint8_t>{1, 2, 3, 4, 5});
  CHECK(program->parts[1].address == 0x0200);
  CHECK(program->start == 0x0100);
  CHECK(program->lowest() == 0x0100);
}

TEST_CASE("Intel HEX: what isn't one", "[intel_hex]") {
  CHECK_FALSE(read_intel_hex(bytes_of("")));
  CHECK_FALSE(read_intel_hex(bytes_of("10 PRINT\n")));
  CHECK_FALSE(read_intel_hex(bytes_of(":03010000010203F7\n"))); // its check is wrong
  CHECK_FALSE(read_intel_hex(bytes_of(":03010000010203\n")));   // or missing
  CHECK_FALSE(read_intel_hex(bytes_of(":0301000001G203F6\n")));
  CHECK_FALSE(read_intel_hex(bytes_of(":00000001FF\n"))); // it has no data
}

TEST_CASE("Intel HEX: every prefix through the header and data is refused safely", "[intel_hex][damage]") {
  const auto whole = bytes_of(":03010000010203F6\r\n"
                              ":020103000405F1\r\n"
                              ":00010001FE\r\n");
  for (std::size_t length = 0; length <= whole.size(); ++length) {
    std::vector<std::uint8_t> cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length));
    const auto result = read_intel_hex(cut);
    if (result) {
      CHECK(result->parts.size() <= 2);
      CHECK(result->lowest() >= 0);
    }
  }
}

TEST_CASE("Intel HEX: empty and uniform bytes give no program", "[intel_hex][damage]") {
  CHECK_FALSE(read_intel_hex(std::vector<std::uint8_t>{}));
  CHECK_FALSE(read_intel_hex(std::vector<std::uint8_t>(300, 0x00)));
  CHECK_FALSE(read_intel_hex(std::vector<std::uint8_t>(300, 0xFF)));
}
