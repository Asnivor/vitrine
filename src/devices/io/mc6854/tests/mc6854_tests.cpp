// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6854/mc6854.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Mc6854;

constexpr int kSecondRequest = 0x02;

void start(Mc6854& chip) {
  chip.reset();
  chip.write(0, 0xC1);
  chip.write(3, 0x1E); // words of eight bits
  chip.write(0, 0x00);
  chip.write(1, 0x01);
}

// What a program gets of a frame: each byte, with the second status as it was before it.
struct Got {
  std::uint8_t status;
  std::uint8_t value;
};
void take(Mc6854& chip, std::vector<Got>& got) {
  const int status = chip.read(0);
  if ((status & kSecondRequest) != 0) {
    const std::uint8_t second = chip.read(1);
    if ((second & 0x03) != 0) {
      got.push_back({second, chip.read(2)});
    }
    chip.write(1, 0x21);
  } else if ((status & 0x01) != 0) {
    got.push_back({0, chip.read(2)});
  }
}

} // namespace

TEST_CASE("MC6854: a frame crosses a line", "[mc6854]") {
  Mc6854 sender;
  Mc6854 receiver;
  start(sender);
  start(receiver);
  const std::vector<std::uint8_t> frame = {0x01, 0x13, 0x00, 0x7E, 0xFF};
  std::size_t next = 0;
  std::vector<Got> got;
  for (int time = 0; time < 20; ++time) {
    while (next < frame.size() && (sender.read(0) & 0x40) != 0) {
      sender.write(2, frame[next++]);
      if (next == frame.size()) {
        sender.write(1, 0x11);
      }
    }
    receiver.receive(sender.send());
    take(receiver, got);
  }
  REQUIRE(got.size() == frame.size());
  for (std::size_t index = 0; index < frame.size(); ++index) {
    CHECK(got[index].value == frame[index]);
  }
  CHECK(got.front().status == 0x01);
  CHECK(got[1].status == 0x00);
  CHECK(got.back().status == 0x02);
}

TEST_CASE("MC6854: a station on a loop waits for the line", "[mc6854]") {
  Mc6854 server;
  Mc6854 station;
  start(server);
  start(station);
  station.write(0, 0x01);
  station.write(1, 0xE8); // on line in a loop
  station.write(0, 0x00);
  server.write(2, 0x05);
  server.write(2, 0x33);
  server.write(1, 0x11);
  std::vector<std::uint8_t> back;
  for (int time = 0; time < 20; ++time) {
    if (time == 3) {
      station.write(2, 0x85);
      station.write(1, 0x11);
    }
    const auto symbol = station.relay(server.send());
    if (symbol.kind == Mc6854::Kind::Data) {
      back.push_back(symbol.value);
    }
  }
  CHECK(back == std::vector<std::uint8_t>{0x05, 0x33, 0x85});
}

TEST_CASE("MC6854: a frame can be dropped, and an unfed one is aborted", "[mc6854]") {
  Mc6854 sender;
  Mc6854 receiver;
  start(sender);
  start(receiver);
  std::vector<Got> got;
  sender.write(2, 0x05);
  sender.write(2, 0x06);
  sender.write(2, 0x07);
  for (int time = 0; time < 3; ++time) {
    receiver.receive(sender.send());
  }
  CHECK((receiver.read(1) & 0x01) != 0);
  receiver.write(0, 0x20);
  for (int time = 0; time < 5; ++time) {
    receiver.receive(sender.send());
    take(receiver, got);
  }
  CHECK(got.empty());
  CHECK((sender.read(0) & 0x20) != 0); // underrun
}

TEST_CASE("MC6854: reset gives idle status and no interrupts", "[mc6854]") {
  Mc6854 chip;
  chip.reset();

  // Receive and send reset leave only the room bit set in status 1.
  CHECK(chip.read(0) == 0x40);
  CHECK(chip.read(1) == 0x00);
  CHECK_FALSE(chip.request_to_send());
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.send().kind == Mc6854::Kind::Idle);
}

TEST_CASE("MC6854: a three-byte frame sends in order and then reports complete", "[mc6854]") {
  Mc6854 chip;
  start(chip);
  chip.write(2, 0x10);
  chip.write(2, 0x20);
  chip.write(2, 0x30);
  chip.write(2, 0x40); // the fourth byte is ignored because the queue is full
  chip.write(1, 0x11);

  CHECK(chip.send().kind == Mc6854::Kind::Flag);
  CHECK(chip.send().kind == Mc6854::Kind::Data);
  const Mc6854::Symbol second = chip.send();
  const Mc6854::Symbol third = chip.send();
  CHECK(second.value == 0x20);
  CHECK(third.value == 0x30);
  CHECK(chip.send().kind == Mc6854::Kind::Check);
  CHECK(chip.send().kind == Mc6854::Kind::Check);
  CHECK(chip.send().kind == Mc6854::Kind::Flag);
  CHECK((chip.read(0) & 0x40) != 0);
}

TEST_CASE("MC6854: a savestate restores a frame partway through sending", "[mc6854]") {
  Mc6854 original;
  start(original);
  original.write(2, 0x71);
  original.write(2, 0x82);
  original.write(2, 0x93);
  original.write(1, 0x11);
  CHECK(original.send().kind == Mc6854::Kind::Flag);

  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    original.sync_state(writer);
  }

  Mc6854 restored;
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    restored.sync_state(reader);
  }

  for (int time = 0; time < 5; ++time) {
    const Mc6854::Symbol a = original.send();
    const Mc6854::Symbol b = restored.send();
    CHECK(a.kind == b.kind);
    CHECK(a.value == b.value);
  }
  CHECK(original.read(0) == restored.read(0));
  CHECK(original.read(1) == restored.read(1));
}
