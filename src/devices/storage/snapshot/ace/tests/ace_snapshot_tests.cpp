// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/ace/ace_snapshot.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

namespace {

void write_word(std::array<std::uint8_t, 0x10000>& memory, std::uint16_t address, std::uint16_t value) {
  memory[address] = static_cast<std::uint8_t>(value);
  memory[address + 1] = static_cast<std::uint8_t>(value >> 8);
}

std::vector<std::uint8_t> encode_ace(const std::array<std::uint8_t, 0x10000>& memory) {
  std::vector<std::uint8_t> encoded;
  for (std::uint32_t address = 0x2000; address < 0x8000;) {
    const std::uint8_t value = memory[address];
    std::uint32_t count = 1;
    while (address + count < 0x8000 && count < 240 && memory[address + count] == value) {
      ++count;
    }
    if (value == 0xED) {
      encoded.push_back(0xED);
      encoded.push_back(1);
      encoded.push_back(value);
    } else if (count == 1) {
      encoded.push_back(value);
    } else {
      encoded.push_back(0xED);
      encoded.push_back(static_cast<std::uint8_t>(count));
      encoded.push_back(value);
    }
    address += count;
  }
  encoded.push_back(0xED);
  encoded.push_back(0);
  return encoded;
}

} // namespace

TEST_CASE("ACE snapshot memory and CPU state", "[ace]") {
  std::array<std::uint8_t, 0x10000> memory{};
  memory[0x2000] = 0x11;
  memory[0x2001] = 0xED;
  for (std::uint32_t address = 0x2002; address <= 0x2009; ++address) {
    memory[address] = 0x42;
  }
  memory[0x7FFF] = 0x99;
  write_word(memory, 0x2080, 0x4000);
  write_word(memory, 0x2100, 0x1234);
  write_word(memory, 0x2104, 0x5678);
  write_word(memory, 0x2108, 0x9ABC);
  write_word(memory, 0x210C, 0xDEF0);
  write_word(memory, 0x2110, 0x0123);
  write_word(memory, 0x2114, 0x4567);
  write_word(memory, 0x2118, 0x7DEF);
  write_word(memory, 0x211C, 0x89AB);
  write_word(memory, 0x2120, 0x1020);
  write_word(memory, 0x2124, 0x3040);
  write_word(memory, 0x2128, 0x5060);
  write_word(memory, 0x212C, 0x7080);
  memory[0x2130] = 3;
  memory[0x2134] = 1;
  memory[0x2138] = 0;
  memory[0x213C] = 0xF1;
  memory[0x2140] = 0xA5;

  const std::vector<std::uint8_t> encoded = encode_ace(memory);
  CHECK(is_ace_snapshot(encoded));
  const AceSnapshot snapshot = read_ace_snapshot(encoded);
  CHECK(snapshot.memory[0x2000] == 0x11);
  CHECK(snapshot.memory[0x2001] == 0xED);
  CHECK(snapshot.memory[0x2002] == 0x42);
  CHECK(snapshot.memory[0x7FFF] == 0x99);
  REQUIRE(snapshot.registers);
  CHECK(snapshot.af == 0x1234);
  CHECK(snapshot.bc == 0x5678);
  CHECK(snapshot.de == 0x9ABC);
  CHECK(snapshot.hl == 0xDEF0);
  CHECK(snapshot.ix == 0x0123);
  CHECK(snapshot.iy == 0x4567);
  CHECK(snapshot.sp == 0x7DEF);
  CHECK(snapshot.pc == 0x89AB);
  CHECK(snapshot.af2 == 0x1020);
  CHECK(snapshot.bc2 == 0x3040);
  CHECK(snapshot.de2 == 0x5060);
  CHECK(snapshot.hl2 == 0x7080);
  CHECK(snapshot.interrupt_mode == 3);
  CHECK(snapshot.iff1 == 1);
  CHECK(snapshot.iff2 == 0);
  CHECK(snapshot.i == 0xF1);
  CHECK(snapshot.r == 0xA5);
  CHECK(snapshot.stack_pointer);
}

TEST_CASE("ACE snapshot damaged files are refused", "[ace]") {
  CHECK_FALSE(is_ace_snapshot({}));
  CHECK_THROWS_AS(read_ace_snapshot({}), std::runtime_error);
  CHECK_THROWS_AS(read_ace_snapshot(std::vector<std::uint8_t>{0xED}), std::runtime_error);
  CHECK_THROWS_AS(read_ace_snapshot(std::vector<std::uint8_t>{0xED, 1}), std::runtime_error);
  CHECK_THROWS_AS(read_ace_snapshot(std::vector<std::uint8_t>{0xED, 2}), std::runtime_error);

  std::vector<std::uint8_t> wrong_signature(0x100, 0);
  wrong_signature.back() = 0xED;
  wrong_signature.push_back(1);
  CHECK_FALSE(is_ace_snapshot(wrong_signature));
  CHECK_THROWS_AS(read_ace_snapshot(wrong_signature), std::runtime_error);

  CHECK_NOTHROW(read_ace_snapshot(std::vector<std::uint8_t>{0xED, 0})); // the end may come early
}

TEST_CASE("ACE snapshot compressed runs cut short are refused", "[ace][damage]") {
  const std::vector<std::vector<std::uint8_t>> damaged = {
      {0xED, 1},
      {0xED, 2},
      {0xED, 255},
      {0xED, 2, 0xAA, 0xED},
  };

  for (const auto& file : damaged) {
    CHECK_FALSE(is_ace_snapshot(file));
    CHECK_THROWS_AS(read_ace_snapshot(file), std::runtime_error);
  }
}

TEST_CASE("ACE snapshot zero FF and empty images are refused or bounded", "[ace][damage]") {
  CHECK_FALSE(is_ace_snapshot({}));
  CHECK_THROWS_AS(read_ace_snapshot({}), std::runtime_error);

  const std::vector<std::uint8_t> zero(300, 0);
  const std::vector<std::uint8_t> ff(300, 0xFF);
  CHECK_FALSE(is_ace_snapshot(zero));
  CHECK_FALSE(is_ace_snapshot(ff));
  CHECK_THROWS_AS(read_ace_snapshot(zero), std::runtime_error);
  CHECK_THROWS_AS(read_ace_snapshot(ff), std::runtime_error);
}

TEST_CASE("ACE snapshot end marker and count 1 at short boundaries are guarded", "[ace][damage]") {
  const std::vector<std::uint8_t> end_only = {0xED, 0};
  const std::vector<std::uint8_t> literal_missing = {0xED, 1};
  const std::vector<std::uint8_t> literal = {0xED, 1, 0x5A, 0xED, 0};

  CHECK_NOTHROW(read_ace_snapshot(end_only));
  CHECK_FALSE(is_ace_snapshot(end_only));
  CHECK_THROWS_AS(read_ace_snapshot(literal_missing), std::runtime_error);
  const AceSnapshot snapshot = read_ace_snapshot(literal);
  CHECK(snapshot.memory[0x2000] == 0x5A);
  CHECK(snapshot.memory[0x2001] == 0);
}

} // namespace vitrine::devices
