// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/cuts/cuts_interface.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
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

TEST_CASE("CUTS: reset clears receive flags and leaves the transmit buffer empty", "[cuts]") {
  CutsInterface cuts;
  cuts.write_data(0xA5);
  CHECK_FALSE(cuts.buffer_empty());

  cuts.reset();
  CHECK(cuts.buffer_empty());
  CHECK_FALSE(cuts.data_ready());
  CHECK_FALSE(cuts.overrun());
  CHECK_FALSE(cuts.framing_error());
}

TEST_CASE("CUTS: one write consumes the transmitter wait and makes the buffer writable again", "[cuts]") {
  CutsInterface cuts;
  cuts.write_data(0x5A);
  CHECK_FALSE(cuts.buffer_empty());

  cuts.tick(false);
  CHECK(cuts.buffer_empty());
  for (int tick = 0; tick < 176; ++tick) {
    cuts.tick(false);
  }
  CHECK(cuts.buffer_empty());
}

TEST_CASE("CUTS: switching to slow mode makes the idle tone run at 2400 Hz", "[cuts]") {
  CutsInterface cuts;
  cuts.set_slow(true);

  cuts.tick(false);
  CHECK(cuts.output());
  cuts.tick(false);
  cuts.tick(false);
  cuts.tick(false);
  cuts.tick(false);
  CHECK_FALSE(cuts.output());
  cuts.tick(false);
  cuts.tick(false);
  cuts.tick(false);
  cuts.tick(false);
  CHECK(cuts.output());
}

TEST_CASE("CUTS: a state saved in the middle of a character finishes identically", "[cuts]") {
  CutsInterface sender;
  CutsInterface receiver;
  for (int tick = 0; tick < 100; ++tick) {
    sender.tick(false);
    receiver.tick(sender.output());
  }
  sender.write_data(0xA5);
  for (int tick = 0; tick < 80; ++tick) {
    sender.tick(false);
    receiver.tick(sender.output());
  }

  std::vector<std::byte> sender_state;
  {
    auto writer = vitrine::emu::StateArchive::writer(sender_state);
    sender.sync_state(writer);
  }
  std::vector<std::byte> receiver_state;
  {
    auto writer = vitrine::emu::StateArchive::writer(receiver_state);
    receiver.sync_state(writer);
  }

  CutsInterface sender_copy;
  {
    auto reader = vitrine::emu::StateArchive::reader(sender_state);
    sender_copy.sync_state(reader);
    reader.finish();
  }
  CutsInterface receiver_copy;
  {
    auto reader = vitrine::emu::StateArchive::reader(receiver_state);
    receiver_copy.sync_state(reader);
    reader.finish();
  }

  for (int tick = 0; tick < 1'000; ++tick) {
    sender.tick(false);
    receiver.tick(sender.output());
    sender_copy.tick(false);
    receiver_copy.tick(sender_copy.output());
  }

  REQUIRE(receiver.data_ready());
  REQUIRE(receiver_copy.data_ready());
  CHECK(receiver.read_data() == 0xA5);
  CHECK(receiver_copy.read_data() == 0xA5);
}
