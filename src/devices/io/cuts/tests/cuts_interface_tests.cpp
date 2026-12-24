// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/cuts/cuts_interface.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::CutsInterface;

// Sends bytes from one interface to another, with some of the leader's tone first.
std::vector<std::uint8_t> pass(bool slow, const std::vector<std::uint8_t>& bytes) {
  CutsInterface sender;
  CutsInterface receiver;
  sender.set_slow(slow);
  receiver.set_slow(slow);
  std::vector<std::uint8_t> out;
  std::size_t next = 0;
  const int per_character = 11 * (slow ? 64 : 16);
  const int leader = 1005;
  const int total = leader + per_character * (static_cast<int>(bytes.size()) + 2);
  for (int tick = 0; tick < total; ++tick) {
    if (tick >= leader && next < bytes.size() && sender.buffer_empty()) {
      sender.write_data(bytes[next]);
      ++next;
    }
    sender.tick(false);
    receiver.tick(sender.output());
    if (receiver.data_ready()) {
      CHECK_FALSE(receiver.framing_error());
      CHECK_FALSE(receiver.overrun());
      out.push_back(receiver.read_data());
    }
  }
  return out;
}

} // namespace

TEST_CASE("CUTS: what one interface sends, another receives, at both speeds", "[cuts]") {
  std::vector<std::uint8_t> bytes;
  for (int value = 0; value < 256; ++value) {
    bytes.push_back(static_cast<std::uint8_t>(value * 73));
  }
  CHECK(pass(false, bytes) == bytes);
  CHECK(pass(true, bytes) == bytes);
}

TEST_CASE("CUTS: a character that isn't read in time is overrun, and silence drops the one arriving", "[cuts]") {
  CutsInterface sender;
  CutsInterface receiver;
  const auto run = [&](int ticks) {
    for (int tick = 0; tick < ticks; ++tick) {
      sender.tick(false);
      receiver.tick(sender.output());
    }
  };
  run(100);
  sender.write_data(0x55);
  run(200);
  CHECK(receiver.data_ready());
  sender.write_data(0xAA);
  run(200);
  CHECK(receiver.overrun());
  CHECK(receiver.read_data() == 0xAA);
  CHECK_FALSE(receiver.data_ready());

  sender.write_data(0x00);
  run(60);
  for (int tick = 0; tick < 100; ++tick) {
    receiver.tick(false);
  }
  sender.reset();
  run(100);
  CHECK_FALSE(receiver.data_ready());
  sender.write_data(0x3C);
  run(200);
  CHECK(receiver.data_ready());
  CHECK(receiver.read_data() == 0x3C);
}
