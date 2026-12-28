// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/l3_tape/l3_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <new>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

std::vector<std::uint8_t> file_of(std::string_view name, std::uint8_t kind) {
  std::vector<std::uint8_t> header(20);
  for (std::size_t index = 0; index < 8; ++index) {
    header[index] = index < name.size() ? static_cast<std::uint8_t>(name[index]) : std::uint8_t{' '};
  }
  header[8] = kind;
  int sum = 20;
  for (const std::uint8_t value : header) {
    sum += value;
  }
  std::vector<std::uint8_t> image(90, 0xFF);
  image.insert(image.end(), {0x01, 0x3C, 0x00, 20});
  image.insert(image.end(), header.begin(), header.end());
  image.push_back(static_cast<std::uint8_t>(sum));
  image.insert(image.end(), {0, 0, 0});
  image.insert(image.end(), 90, 0xFF);
  image.insert(image.end(), {0x01, 0x3C, 0xFF, 0x00, 0xFF, 0, 0, 0});
  return image;
}

} // namespace

TEST_CASE("Level 3 tape: files and their headers", "[tape][l3_tape]") {
  auto image = file_of("MAZY", 2);
  REQUIRE(is_l3_tape(image));
  const auto file = l3_tape_file(image);
  REQUIRE(file.has_value());
  CHECK(file->name == "MAZY");
  CHECK(file->kind == L3File::Kind::MachineCode);

  const std::size_t first = image.size();
  const auto second = file_of("DATA", 1);
  image.insert(image.end(), second.begin(), second.end());
  const auto blocks = read_l3_tape(image);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].data.size() == first);
  CHECK(blocks[1].data == second);
}

TEST_CASE("Level 3 tape: the signal of a byte", "[tape][l3_tape]") {
  const auto image = file_of("A", 0);
  const auto blocks = read_l3_tape(image);
  const auto& periods = blocks.at(0).periods;
  // a second of ones, then FFh: a zero of four half waves and ten ones of eight
  constexpr std::size_t kCarrier = 600 * 8;
  REQUIRE(periods.size() > kCarrier + 84);
  CHECK(periods[0] == 729);
  CHECK(periods[kCarrier - 1] == 729);
  for (std::size_t index = 0; index < 4; ++index) {
    CHECK(periods[kCarrier + index] == 1458);
  }
  CHECK(periods[kCarrier + 4] == 729);
  CHECK(periods[kCarrier + 83] == 729);
  CHECK(periods[kCarrier + 84] == 1458);
}

TEST_CASE("Level 3 tape: what isn't one", "[tape][l3_tape]") {
  auto image = file_of("A", 0);
  image[95] = 'B';
  CHECK_FALSE(is_l3_tape(image));
  CHECK_FALSE(l3_tape_file(image).has_value());
  CHECK_THROWS_AS(read_l3_tape(image), TapeFormatError);
  CHECK_FALSE(is_l3_tape({}));
  CHECK_FALSE(is_l3_tape(file_of("GAME", 'B'))); // a Thomson's, GAME.BAS
}

namespace vitrine::devices {

TEST_CASE("Level 3 tape damage: every prefix through the first 300 bytes", "[tape][l3_tape][damage]") {
  const auto image = file_of("DAMAGE", 2);
  for (std::size_t length = 0; length <= 300 && length <= image.size(); ++length) {
    INFO("prefix length " << length);
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    const bool detected = is_l3_tape(cut);
    CHECK(detected == l3_tape_file(cut).has_value());
    bool accepted = false;
    bool format_error = false;
    try {
      const auto blocks = read_l3_tape(cut);
      accepted = blocks.empty() == false;
    } catch (const TapeFormatError&) {
      format_error = true;
    } catch (const std::bad_alloc&) {
      FAIL("std::bad_alloc");
    } catch (const std::length_error&) {
      FAIL("std::length_error");
    } catch (const std::out_of_range&) {
      FAIL("std::out_of_range");
    } catch (const std::exception& error) {
      FAIL(error.what());
    } catch (...) {
      FAIL("unknown exception");
    }
    CHECK((accepted || format_error));
  }
}

TEST_CASE("Level 3 tape damage: cuts through the header and a record", "[tape][l3_tape][damage]") {
  auto image = file_of("MAZY", 2);
  image.insert(image.end() - 8, {0x01, 0x3C, 0x01, 0x03, 'A', 'B', 'C', 0xE7});
  for (std::size_t length = 90; length <= 300 && length <= image.size(); ++length) {
    INFO("record or header length " << length);
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto files = l3_tape_files(cut);
      const bool harmless = files.empty() || !files[0].problem.empty() || files[0].data.size() <= 3;
      CHECK((length < 115 ? files.empty() : harmless));
    } catch (const std::bad_alloc&) {
      FAIL("std::bad_alloc");
    } catch (const std::length_error&) {
      FAIL("std::length_error");
    } catch (const std::out_of_range&) {
      FAIL("std::out_of_range");
    } catch (const std::exception& error) {
      FAIL(error.what());
    } catch (...) {
      FAIL("unknown exception");
    }
  }
}

TEST_CASE("Level 3 tape damage: header kind and checksum", "[tape][l3_tape][damage]") {
  auto image = file_of("TEST", 0);
  image[98] = 0xFF;
  CHECK_FALSE(l3_tape_file(image).has_value());
  CHECK_FALSE(is_l3_tape(image));
  CHECK_THROWS_AS(read_l3_tape(image), TapeFormatError);

  image = file_of("TEST", 0);
  image[95] ^= 0x01;
  CHECK_FALSE(l3_tape_file(image).has_value());
  CHECK_FALSE(is_l3_tape(image));
  CHECK_THROWS_AS(read_l3_tape(image), TapeFormatError);
}

TEST_CASE("Level 3 tape damage: hostile all-byte and empty inputs", "[tape][l3_tape][damage]") {
  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> image(300, value);
    CHECK_FALSE(is_l3_tape(image));
    CHECK_FALSE(l3_tape_file(image).has_value());
    CHECK_THROWS_AS(read_l3_tape(image), TapeFormatError);
  }
  CHECK_FALSE(is_l3_tape(std::vector<std::uint8_t>{}));
  CHECK_FALSE(l3_tape_file(std::vector<std::uint8_t>{}).has_value());
  CHECK_THROWS_AS(read_l3_tape(std::vector<std::uint8_t>{}), TapeFormatError);
  CHECK(l3_tape_files(std::vector<std::uint8_t>{}).empty());
}

TEST_CASE("Level 3 tape damage: record lengths at zero and 255", "[tape][l3_tape][damage]") {
  auto image = file_of("ZERO", 0);
  image.insert(image.end() - 8, {0x01, 0x3C, 0x01, 0x00, 0x00});
  try {
    const auto zero = l3_tape_files(image);
    CHECK(zero.empty() == false);
  } catch (const std::exception&) {
    FAIL("A zero record length must not throw std::exception");
  }

  image = file_of("LONG", 0);
  image.insert(image.end() - 8, {0x01, 0x3C, 0x01, 0xFF, 'X'});
  try {
    const auto too_long = l3_tape_files(image);
    CHECK(too_long.empty() == false);
  } catch (const std::bad_alloc&) {
    FAIL("std::bad_alloc");
  } catch (const std::length_error&) {
    FAIL("std::length_error");
  } catch (const std::out_of_range&) {
    FAIL("std::out_of_range");
  } catch (const std::exception& error) {
    FAIL(error.what());
  } catch (...) {
    FAIL("unknown exception");
  }
}

} // namespace vitrine::devices
