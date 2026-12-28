// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/comx/comx_program.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using vitrine::devices::is_comx_program;
using vitrine::devices::kComxFormat;
using vitrine::devices::kPecomFormat;
using vitrine::devices::kTmc600Format;
using vitrine::devices::read_comx_program;

std::vector<std::uint8_t> file(std::uint8_t kind, std::string_view magic, std::vector<std::uint8_t> rest) {
  std::vector<std::uint8_t> out = {kind};
  for (const char letter : magic) {
    out.push_back(static_cast<std::uint8_t>(letter));
  }
  out.insert(out.end(), rest.begin(), rest.end());
  return out;
}

const std::vector<std::uint8_t> kWords = {0x44, 0x0C, 0x44, 0x11, 0x44, 0x1A, 0x44, 0x1B, 0x44, 0x1C, 0xAA, 0xBB};

} // namespace

TEST_CASE("BASIC programs come with their pointers", "[comxprogram]") {
  const auto program = read_comx_program(file(2, "COMX", kWords), kComxFormat);
  CHECK(program.basic);
  CHECK_FALSE(program.start.has_value());
  REQUIRE(program.blocks.size() == 6);
  CHECK(program.blocks[0].address == 0x4400);
  CHECK(program.blocks[0].data == std::vector<std::uint8_t>{0xAA, 0xBB});
  CHECK(program.blocks[1].address == 0x4281);
  CHECK(program.blocks[1].data == std::vector<std::uint8_t>{0x44, 0x0C});
  CHECK(program.blocks[5].address == 0x4299);
  CHECK(program.blocks[5].data == std::vector<std::uint8_t>{0x44, 0x1C});
}

TEST_CASE("BASIC programs with relative pointers", "[comxprogram]") {
  const auto program =
      read_comx_program(file(6, "TMC6", {0, 0x0C, 0, 0x11, 0, 0x1A, 0, 0x1B, 0, 0x1C, 0xAA}), kTmc600Format);
  REQUIRE(program.blocks.size() == 6);
  CHECK(program.blocks[0].address == 0x6300);
  CHECK(program.blocks[2].address == 0x6183);
  CHECK(program.blocks[2].data == std::vector<std::uint8_t>{0x63, 0x11});
}

TEST_CASE("F&M BASIC programs go higher, on the COMX only", "[comxprogram]") {
  CHECK(read_comx_program(file(3, "COMX", kWords), kComxFormat).blocks[0].address == 0x6700);
  CHECK_THROWS_AS(read_comx_program(file(3, "P-64", kWords), kPecomFormat), std::runtime_error);
}

TEST_CASE("Machine code goes to its start", "[comxprogram]") {
  const auto program = read_comx_program(file(1, "P-64", {0x30, 0x00, 0x30, 0x02, 0x30, 0x01, 1, 2, 3}), kPecomFormat);
  CHECK_FALSE(program.basic);
  CHECK(program.start == std::uint16_t{0x3001});
  REQUIRE(program.blocks.size() == 1);
  CHECK(program.blocks[0].address == 0x3000);
  CHECK(program.blocks[0].data == std::vector<std::uint8_t>{1, 2, 3});
}

TEST_CASE("Broken and foreign program files are refused", "[comxprogram]") {
  CHECK_FALSE(is_comx_program(file(2, "COMX", kWords), kPecomFormat));
  CHECK_THROWS_AS(read_comx_program(file(2, "COMX", kWords), kPecomFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program(file(2, "COMX", {0x44, 0x0C}), kComxFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program(file(5, "COMX", kWords), kComxFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program(file(9, "COMX", kWords), kComxFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program({}, kComxFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program(file(1, "COMX", {0xFF, 0xFF, 0, 0, 0, 0, 1, 2}), kComxFormat), std::runtime_error);
}

TEST_CASE("COMX BASIC header cut at every prefix is refused", "[comxprogram][damage]") {
  const auto image = file(2, "COMX", kWords);

  for (std::size_t length = 0; length < image.size(); ++length) {
    if (length <= 15) {
      CHECK_THROWS_AS(read_comx_program(std::span<const std::uint8_t>(image.data(), length), kComxFormat),
                      std::runtime_error);
    } else {
      const auto program = read_comx_program(std::span<const std::uint8_t>(image.data(), length), kComxFormat);
      CHECK(program.basic);
    }
  }
}

TEST_CASE("COMX hostile all-zero, all-FF and empty input", "[comxprogram][damage]") {
  CHECK_THROWS_AS(read_comx_program({}, kComxFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program(std::vector<std::uint8_t>(300, 0), kComxFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program(std::vector<std::uint8_t>(300, 0xFF), kComxFormat), std::runtime_error);

  std::vector<std::uint8_t> zeros(12);
  zeros[0] = 1;
  for (std::size_t index = 1; index < 5; ++index) {
    zeros[index] = static_cast<std::uint8_t>("COMX"[index - 1]);
  }
  const auto program = read_comx_program(zeros, kComxFormat);
  CHECK(program.blocks.size() == 1);
  CHECK(program.blocks[0].address == 0);
  CHECK(program.start == std::uint16_t{0});
}

TEST_CASE("COMX BASIC pointers handle maximum values and relative zero", "[comxprogram][damage]") {
  const auto maximum = file(2, "COMX", {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xAA});
  const auto maximum_program = read_comx_program(maximum, kComxFormat);
  REQUIRE(maximum_program.blocks.size() == 6);
  CHECK(maximum_program.blocks[1].data == std::vector<std::uint8_t>({0xFF, 0xFF}));
  CHECK(maximum_program.blocks[1].address == 0x4281);

  const auto relative = file(6, "TMC6", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xAA});
  const auto relative_program = read_comx_program(relative, kTmc600Format);
  REQUIRE(relative_program.blocks.size() == 6);
  CHECK(relative_program.blocks[0].address == 0x6300);
  CHECK(relative_program.blocks[1].data == std::vector<std::uint8_t>({0x63, 0x00}));

  CHECK_THROWS_AS(read_comx_program(file(5, "COMX", kWords), kComxFormat), std::runtime_error);
  CHECK_THROWS_AS(read_comx_program(file(9, "COMX", kWords), kComxFormat), std::runtime_error);
}
