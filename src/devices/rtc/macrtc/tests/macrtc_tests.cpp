// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/macrtc/macrtc.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {
namespace {

void send(MacRtc& rtc, int value) {
  for (int bit = 7; bit >= 0; --bit) {
    const bool data = ((value >> bit) & 1) != 0;
    rtc.set_lines(false, true, data);
    rtc.set_lines(false, false, data);
  }
}
int receive(MacRtc& rtc) {
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    rtc.set_lines(false, true, true);
    rtc.set_lines(false, false, true);
    value = (value << 1) | (rtc.data_out() ? 1 : 0);
  }
  return value;
}
void write(MacRtc& rtc, int command, int value) {
  send(rtc, command);
  send(rtc, value);
  rtc.set_lines(true, false, false);
}
int read(MacRtc& rtc, int command) {
  send(rtc, command | 0x80);
  const int value = receive(rtc);
  rtc.set_lines(true, false, false);
  return value;
}

} // namespace

TEST_CASE("Macintosh clock: the seconds count from 1904, and are read and set a byte at a time", "[macrtc]") {
  MacRtc rtc(MacRtc::Model::k3430040);
  CHECK(rtc.start("1904-01-01 00:00:00"));
  CHECK(rtc.seconds() == 0);
  CHECK(rtc.start("1984-01-24 10:00:00"));
  CHECK(rtc.seconds() == 2526631200u);
  CHECK_FALSE(rtc.start("1984-02-30 10:00:00"));
  CHECK_FALSE(rtc.start("1984-01-24"));
  rtc.tick_second();
  const auto seconds = static_cast<std::uint32_t>(read(rtc, 0x01) | (read(rtc, 0x05) << 8) | (read(rtc, 0x09) << 16)) |
                       (static_cast<std::uint32_t>(read(rtc, 0x0d)) << 24);
  CHECK(seconds == 2526631201u);
  write(rtc, 0x01, 0x55);
  CHECK((rtc.seconds() & 0xff) == 0x55);
}

TEST_CASE("Macintosh clock: the parameter RAM, and its write protection", "[macrtc]") {
  MacRtc rtc(MacRtc::Model::k3430040);
  CHECK(rtc.parameter_ram().size() == 20);
  for (int i = 0; i < 16; ++i) {
    write(rtc, 0x41 | (i << 2), 0xa0 + i);
  }
  write(rtc, 0x21, 0x77);
  CHECK(rtc.parameter_ram()[5] == 0xa5);
  CHECK(rtc.parameter_ram()[16] == 0x77);
  CHECK(read(rtc, 0x41 | (9 << 2)) == 0xa9);
  write(rtc, 0x35, 0x80);
  write(rtc, 0x41, 0x00);
  CHECK(read(rtc, 0x41) == 0xa0);
  write(rtc, 0x35, 0x00);
  write(rtc, 0x41, 0x00);
  CHECK(read(rtc, 0x41) == 0x00);
}

TEST_CASE("Macintosh clock: the later chip's 256 bytes by the extended commands", "[macrtc]") {
  MacRtc rtc(MacRtc::Model::k3430042);
  CHECK(rtc.parameter_ram().size() == 256);
  const auto high = [](int address) { return 0x38 | (address >> 5); };
  const auto low = [](int address) { return (address & 0x1f) << 2; };
  for (int address = 0; address < 256; ++address) {
    send(rtc, high(address));
    send(rtc, low(address));
    send(rtc, address ^ 0x5a);
    rtc.set_lines(true, false, false);
  }
  for (int address = 0; address < 256; ++address) {
    send(rtc, high(address) | 0x80);
    send(rtc, low(address));
    CHECK(receive(rtc) == (address ^ 0x5a));
    rtc.set_lines(true, false, false);
  }
  // the first chip's sixteen are the bytes from 16
  CHECK(read(rtc, 0x41) == (0x10 ^ 0x5a));
}

TEST_CASE("Macintosh clock: taking the enable away ends a command half sent", "[macrtc]") {
  MacRtc rtc(MacRtc::Model::k3430040);
  write(rtc, 0x41, 0x12);
  send(rtc, 0x41);
  rtc.set_lines(true, false, false);
  CHECK(read(rtc, 0x41) == 0x12);
}

} // namespace vitrine::devices
