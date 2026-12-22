// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/apple_rtc/apple_rtc.h"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>
#include <vector>

using namespace vitrine;

namespace {

void send(devices::AppleRtc& rtc, std::initializer_list<int> bytes) {
  rtc.set_enabled(true);
  for (const int byte : bytes) {
    rtc.write_byte(static_cast<std::uint8_t>(byte));
  }
  rtc.set_enabled(false);
}

std::uint8_t query(devices::AppleRtc& rtc, std::initializer_list<int> bytes) {
  rtc.set_enabled(true);
  for (const int byte : bytes) {
    rtc.write_byte(static_cast<std::uint8_t>(byte));
  }
  const std::uint8_t value = rtc.read_byte();
  rtc.set_enabled(false);
  return value;
}

} // namespace

TEST_CASE("Apple clock: the seconds are read and set a byte at a time", "[applertc]") {
  devices::AppleRtc rtc;
  rtc.set_seconds(0x12345678);
  rtc.tick();
  CHECK(query(rtc, {0x81}) == 0x79);
  CHECK(query(rtc, {0x85}) == 0x56);
  CHECK(query(rtc, {0x8D}) == 0x12);
  send(rtc, {0x09, 0xAA});
  CHECK(rtc.seconds() == 0x12AA5679);
}

TEST_CASE("Apple clock: the extended commands reach all 256 bytes, and write protection stops them", "[applertc]") {
  devices::AppleRtc rtc;
  for (int address = 0; address < 256; ++address) {
    send(rtc, {0x38 | (address >> 5), (address & 0x1F) << 2, address ^ 0x5A});
  }
  int wrong = 0;
  for (int address = 0; address < 256; ++address) {
    wrong += query(rtc, {0xB8 | (address >> 5), (address & 0x1F) << 2}) == (address ^ 0x5A) ? 0 : 1;
  }
  CHECK(wrong == 0);
  CHECK(query(rtc, {0xC1}) == (0x10 ^ 0x5A)); // the short command for $10
  send(rtc, {0x35, 0x80});
  send(rtc, {0x38, 0x00, 0x11});
  CHECK(query(rtc, {0xB8, 0x00}) == 0x5A);
  send(rtc, {0x35, 0x00});
  send(rtc, {0x38, 0x00, 0x11});
  CHECK(query(rtc, {0xB8, 0x00}) == 0x11);
}

TEST_CASE("Apple clock: its state is saved within a transaction", "[applertc]") {
  devices::AppleRtc rtc;
  rtc.set_enabled(true);
  rtc.write_byte(0x3F);
  rtc.write_byte(0x7C);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  rtc.sync_state(writer);
  devices::AppleRtc copy;
  auto reader = emu::StateArchive::reader(state);
  copy.sync_state(reader);
  copy.write_byte(0x42);
  CHECK(copy.ram()[0xFF] == 0x42);
}
