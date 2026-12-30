// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mcp7940n/mcp7940n.h"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::Mcp7940n;
using vitrine::emu::StateArchive;

constexpr std::uint32_t kHz = 1000;

void put(Mcp7940n& clock, std::initializer_list<int> bytes) {
  clock.start(false);
  for (const int byte : bytes) {
    clock.write(static_cast<std::uint8_t>(byte));
  }
}

} // namespace

TEST_CASE("MCP7940N: a second before a leap day carries through", "[x16]") {
  Mcp7940n clock(kHz);
  clock.set_time({24, 2, 28, 7, 23, 59, 59});
  clock.advance(kHz - 1);
  CHECK(clock.peek(4) == 0x28);
  clock.advance(1);
  CHECK(clock.peek(0) == 0x80);
  CHECK(clock.peek(2) == 0x00);
  CHECK((clock.peek(3) & 7) == 1);
  CHECK(clock.peek(4) == 0x29);
  clock.advance(std::uint64_t{86'400} * kHz);
  CHECK(clock.peek(4) == 0x01);
  CHECK(clock.peek(5) == 0x23); // March of a leap year
}

TEST_CASE("MCP7940N: registers follow one another, and the memory keeps what it is given", "[x16]") {
  Mcp7940n clock(kHz);
  put(clock, {0x00, 0xD8, 0x59, 0x71, 0x08, 0x31, 0x12, 0x99}); // 58 seconds, 11 in the evening, 31 December 2099
  clock.advance(std::uint64_t{2} * kHz);
  CHECK(clock.peek(2) == 0x52); // midnight, as twelve in the morning
  CHECK(clock.peek(4) == 0x01);
  CHECK(clock.peek(6) == 0x00);

  put(clock, {0x5F, 0x12, 0x34}); // the memory's last byte, then its first
  put(clock, {0x5F});
  clock.start(true);
  CHECK(clock.read() == 0x12);
  CHECK(clock.read() == 0x34);

  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  clock.sync_state(writer);
  Mcp7940n other(kHz);
  auto reader = StateArchive::reader(state);
  other.sync_state(reader);
  CHECK(other.peek(0x20) == 0x34);
  CHECK(other.peek(2) == 0x52);
}

TEST_CASE("MCP7940N: clearing the oscillator ST bit stops counting", "[x16]") {
  Mcp7940n clock(kHz);
  clock.set_time({24, 6, 15, 6, 12, 34, 56});

  put(clock, {0x00, 0x56}); // ST clear: the clock is stopped
  clock.advance(std::uint64_t{10} * kHz);
  CHECK(clock.peek(0) == 0x56);
  CHECK(clock.peek(1) == 0x34);

  put(clock, {0x00, 0x80 | 0x57}); // ST set: starts from 57
  clock.advance(kHz);
  CHECK(clock.peek(0) == (0x80 | 0x58));
  CHECK(clock.peek(1) == 0x34);
}

TEST_CASE("MCP7940N: a register pointer wraps from 31 back to the first register", "[x16]") {
  Mcp7940n clock(kHz);
  put(clock, {0x1F, 0x00});
  put(clock, {0x00});
  clock.start(true);
  CHECK(clock.read() == 0x00); // writing register 31 advances to register 0
}

TEST_CASE("MCP7940N: restoring midway through a memory write continues identically", "[x16]") {
  Mcp7940n first(kHz);
  put(first, {0x20, 0x77}); // 0x20 has been selected and half the write has completed

  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  first.sync_state(writer);

  Mcp7940n restored(kHz);
  auto reader = StateArchive::reader(state);
  restored.sync_state(reader);

  first.write(0x88);
  restored.write(0x88);
  put(first, {0x21});
  put(restored, {0x21});
  first.start(true);
  restored.start(true);
  CHECK(first.read() == 0x88);
  CHECK(restored.read() == 0x88);
  CHECK(first.peek(0x21) == 0x88);
  CHECK(restored.peek(0x21) == 0x88);
}
