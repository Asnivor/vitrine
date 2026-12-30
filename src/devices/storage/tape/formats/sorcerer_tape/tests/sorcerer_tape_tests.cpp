// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <exception>
#include <string_view>

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& tape, std::string_view name, std::uint16_t load, const Bytes& data) {
  Bytes h(name.begin(), name.end());
  h.resize(5, ' ');
  h.push_back(0x55);
  h.push_back(0);
  for (const auto w : {static_cast<std::uint16_t>(data.size()), load, std::uint16_t{0}}) {
    h.push_back(static_cast<std::uint8_t>(w));
    h.push_back(static_cast<std::uint8_t>(w >> 8));
  }
  h.resize(16);
  tape.insert(tape.end(), 100, 0);
  tape.push_back(1);
  tape.insert(tape.end(), h.begin(), h.end());
  tape.push_back(devices::sorcerer_tape_check(h));
  tape.insert(tape.end(), 100, 0);
  tape.push_back(1);
  for (std::size_t at = 0; at < data.size(); at += 256) {
    const auto block = std::span(data).subspan(at, std::min<std::size_t>(256, data.size() - at));
    tape.insert(tape.end(), block.begin(), block.end());
    tape.push_back(devices::sorcerer_tape_check(block));
  }
}

Bytes numbers(std::size_t count) {
  Bytes b;
  for (std::size_t i = 0; i < count; ++i) {
    b.push_back(static_cast<std::uint8_t>(i * 7 + 1));
  }
  return b;
}

// What the machine's receiver makes of a signal: its bits from where it changes within each cell, then the bytes.
Bytes received(const devices::TapeBlock& block) {
  constexpr double kCell = 16.0 * 110 * 3'500'000 / (12'638'000 / 6);
  std::vector<double> changes;
  double time = 0;
  for (const auto period : block.periods) {
    changes.push_back(time += period);
  }
  std::vector<bool> bits;
  std::size_t at = 0;
  for (double cell = 0; at < changes.size(); cell += kCell) {
    const bool one = changes[at] < cell + kCell * 3 / 8;
    bits.push_back(one);
    at += one ? 2 : 1;
  }
  Bytes out;
  for (std::size_t i = 0; i + 11 <= bits.size();) {
    if (bits[i]) {
      ++i;
      continue;
    }
    std::uint8_t value = 0;
    for (std::size_t b = 0; b < 8; ++b) {
      value |= static_cast<std::uint8_t>(bits[i + 1 + b] ? 1 << b : 0);
    }
    out.push_back(value);
    i += 11;
  }
  return out;
}

} // namespace

TEST_CASE("Sorcerer tape: its files are found, whatever comes before them", "[sorcerer][tape]") {
  Bytes tape(4, 0xFF);
  put(tape, "HELLO", 0x01D5, numbers(700));
  put(tape, "CODE", 0x0100, numbers(256));
  REQUIRE(devices::is_sorcerer_tape(tape));
  const auto files = devices::sorcerer_tape_files(tape);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "HELLO");
  CHECK(files[0].basic());
  CHECK(files[0].data == numbers(700));
  CHECK(files[0].bad_blocks == 0);
  CHECK_FALSE(files[0].cut_short);
  CHECK(files[1].name == "CODE");
  CHECK(files[1].load == 0x0100);
  CHECK(files[1].data == numbers(256));
}

TEST_CASE("Sorcerer tape: a damaged or cut tape says so", "[sorcerer][tape]") {
  Bytes tape;
  put(tape, "TEST", 0x0100, numbers(600));
  auto damaged = tape;
  damaged[219 + 300] ^= 1; // in the second block
  CHECK(devices::sorcerer_tape_files(damaged).at(0).bad_blocks == 1);
  tape.resize(tape.size() - 50);
  const auto cut = devices::sorcerer_tape_files(tape);
  REQUIRE(cut.size() == 1);
  CHECK(cut[0].cut_short);
  CHECK(cut[0].data.size() < 600);
}

TEST_CASE("Sorcerer tape: other tapes aren't taken for one", "[sorcerer][tape]") {
  CHECK_FALSE(devices::is_sorcerer_tape(Bytes(5000, 0)));
  CHECK_FALSE(devices::is_sorcerer_tape(numbers(5000)));
  CHECK_THROWS_AS(devices::read_sorcerer_tape(numbers(5000)), devices::TapeFormatError);
}

TEST_CASE("Sorcerer tape: the signal carries the image's bytes", "[sorcerer][tape]") {
  Bytes tape;
  put(tape, "TEST", 0x0100, numbers(600));
  const auto blocks = devices::read_sorcerer_tape(tape);
  REQUIRE(blocks.size() == 1);
  CHECK(received(blocks[0]) == tape);
}

TEST_CASE("Sorcerer tape: cuts through the header and block data are contained", "[sorcerer][tape][damage]") {
  Bytes tape;
  put(tape, "CUT", 0x0100, numbers(300));

  for (std::size_t length : {101u, 109u, 117u, 218u, 219u, 300u, 475u}) {
    const Bytes cut(tape.begin(), tape.begin() + length);
    try {
      const auto files = devices::sorcerer_tape_files(cut);
      for (const auto& file : files) {
        CHECK(file.data.size() <= 300);
      }
    } catch (const devices::TapeFormatError&) {
    } catch (const std::exception& error) {
      FAIL("Sorcerer cut threw std::exception: " << error.what());
    } catch (...) {
      FAIL("Sorcerer cut threw an unexpected exception");
    }
  }

  auto bad_check = tape;
  bad_check[117] ^= 0xFF;
  CHECK(devices::sorcerer_tape_files(bad_check).empty());
  CHECK_FALSE(devices::is_sorcerer_tape(bad_check));
}

TEST_CASE("Sorcerer tape: hostile uniform and empty files are refused", "[sorcerer][tape][damage]") {
  CHECK_FALSE(devices::is_sorcerer_tape(Bytes{}));
  CHECK_FALSE(devices::is_sorcerer_tape(Bytes(300, 0)));
  CHECK_FALSE(devices::is_sorcerer_tape(Bytes(300, 0xFF)));
  CHECK(devices::sorcerer_tape_files(Bytes{}).empty());
  CHECK(devices::sorcerer_tape_files(Bytes(300, 0)).empty());
  CHECK(devices::sorcerer_tape_files(Bytes(300, 0xFF)).empty());
  CHECK_THROWS_AS(devices::read_sorcerer_tape(Bytes{}), devices::TapeFormatError);
  CHECK_THROWS_AS(devices::read_sorcerer_tape(Bytes(300, 0)), devices::TapeFormatError);
  CHECK_THROWS_AS(devices::read_sorcerer_tape(Bytes(300, 0xFF)), devices::TapeFormatError);
}
