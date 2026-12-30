// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/mc1000_tape/mc1000_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <new>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

std::vector<std::uint8_t> cas(std::string_view name) {
  std::vector<std::uint8_t> image(name.begin(), name.end());
  constexpr unsigned kStart = 0x03D5;
  constexpr unsigned kSize = 200;
  for (const unsigned address : {kStart, kStart + kSize}) {
    image.push_back(static_cast<std::uint8_t>(address & 0xFF));
    image.push_back(static_cast<std::uint8_t>(address >> 8));
  }
  for (unsigned index = 0; index < kSize; ++index) {
    image.push_back(static_cast<std::uint8_t>(index * 13));
  }
  return image;
}

} // namespace

TEST_CASE("MC-1000 tapes: a file goes onto tape and comes back", "[tape][mc1000]") {
  const auto basic = cas("HELLO\r");
  REQUIRE(devices::is_mc1000_cas(basic));
  const auto file = devices::decode_mc1000_tape(devices::mc1000_tape_blocks(basic));
  REQUIRE(file.has_value());
  CHECK(file->name() == "HELLO");
  CHECK(file->is_basic());
  CHECK(file->start == 0x03D5);
  CHECK(file->data == devices::read_mc1000_cas(basic).data);
  CHECK(file->data.size() == 200);

  const auto code = cas(std::string_view("\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 14));
  const auto game = devices::decode_mc1000_tape(devices::mc1000_tape_blocks(code));
  REQUIRE(game.has_value());
  CHECK_FALSE(game->is_basic());
  CHECK(game->data.size() == 200);
}

TEST_CASE("MC-1000 tapes: other files", "[tape][mc1000]") {
  auto image = cas("HELLO\r");
  image.pop_back();
  CHECK_FALSE(devices::is_mc1000_cas(image));
  CHECK_THROWS_AS(devices::mc1000_tape_blocks(image), devices::TapeFormatError);
  CHECK_FALSE(devices::is_mc1000_cas(std::vector<std::uint8_t>(5)));
  CHECK_FALSE(devices::decode_mc1000_tape({}).has_value());
}

namespace vitrine::devices {

TEST_CASE("MC-1000 tape damage: every prefix through the first 300 bytes", "[tape][mc1000][damage]") {
  const auto image = cas("HELLO\r");
  for (std::size_t length = 0; length <= 300 && length <= image.size(); ++length) {
    INFO("prefix length " << length);
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    const bool is_valid = is_mc1000_cas(cut);
    bool read_succeeded = false;
    try {
      static_cast<void>(read_mc1000_cas(cut));
      read_succeeded = true;
    } catch (const TapeFormatError&) {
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
    CHECK(is_valid == read_succeeded);
  }
}

TEST_CASE("MC-1000 tape damage: addresses at zero and the largest 16-bit value", "[tape][mc1000][damage]") {
  std::vector<std::uint8_t> zero = {'\r', 0, 0, 0, 0};
  CHECK_FALSE(is_mc1000_cas(zero));
  CHECK_THROWS_AS(read_mc1000_cas(zero), TapeFormatError);

  std::vector<std::uint8_t> largest;
  largest.push_back('\r');
  for (const std::uint8_t value : {std::uint8_t{0x00}, std::uint8_t{0x00}, std::uint8_t{0xFF}, std::uint8_t{0xFF}}) {
    largest.push_back(value);
  }
  largest.insert(largest.end(), 65535, 'A');
  CHECK(is_mc1000_cas(largest));
  const auto file = read_mc1000_cas(largest);
  CHECK(file.start == 0);
  CHECK(file.end == 0xFFFF);
  CHECK(file.data.size() == 65535);

  std::vector<std::uint8_t> reversed = {'\r', 0xFF, 0xFF, 0, 0};
  CHECK_FALSE(is_mc1000_cas(reversed));
  CHECK_THROWS_AS(read_mc1000_cas(reversed), TapeFormatError);
}

TEST_CASE("MC-1000 tape damage: hostile all-byte and empty inputs", "[tape][mc1000][damage]") {
  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> image(300, value);
    CHECK_FALSE(is_mc1000_cas(image));
    CHECK_THROWS_AS(read_mc1000_cas(image), TapeFormatError);
  }
  CHECK_FALSE(is_mc1000_cas(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_mc1000_cas(std::vector<std::uint8_t>{}), TapeFormatError);
  CHECK_FALSE(decode_mc1000_tape({}).has_value());
}

TEST_CASE("MC-1000 tape damage: cut and hostile decoded signals", "[tape][mc1000][damage]") {
  const auto image = cas("HELLO\r");
  auto blocks = mc1000_tape_blocks(image);
  REQUIRE(blocks.size() == 1);
  for (std::size_t length = 0; length <= 300 && length <= blocks[0].periods.size(); ++length) {
    INFO("period length " << length);
    std::vector<TapeBlock> cut;
    cut.push_back(blocks[0]);
    cut[0].periods.resize(length);
    try {
      const auto file = decode_mc1000_tape(cut);
      CHECK((file.has_value() == false || file->data.size() <= 200));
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

TEST_CASE("MC-1000 tape damage: mismatched and repeated address ranges", "[tape][mc1000][damage]") {
  std::vector<std::uint8_t> equal = {'\r', 0xD5, 0x03, 0xD5, 0x03};
  CHECK_FALSE(is_mc1000_cas(equal));
  CHECK_THROWS_AS(read_mc1000_cas(equal), TapeFormatError);

  const std::vector<std::uint8_t> short_data = {'\r', 0xD5, 0x03, 0xD6, 0x03};
  CHECK_FALSE(is_mc1000_cas(short_data));
  CHECK_THROWS_AS(read_mc1000_cas(short_data), TapeFormatError);

  std::vector<std::uint8_t> exact = {'\r', 0x00, 0x00, 0x02, 0x00, 'A', 'B'};
  CHECK(is_mc1000_cas(exact));
  const auto file = read_mc1000_cas(exact);
  CHECK(file.start == 0);
  CHECK(file.end == 2);
  CHECK(file.data == std::vector<std::uint8_t>{'A', 'B'});
}

} // namespace vitrine::devices
