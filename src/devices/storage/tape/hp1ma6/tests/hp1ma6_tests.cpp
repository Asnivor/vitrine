// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HP-85's tape unit driven as its ROM drives it: a record written on a blank cartridge and read back, the
// tachometer, a gap, a hole, and the write-protect tab.

#include "devices/storage/tape/hp1ma6/hp1ma6.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace {

using vitrine::devices::Hp1ma6;
using vitrine::devices::HtiTape;

constexpr int kClock = 613'000;
constexpr int kStep = 20; // cycles between looks at the status, as a short loop of the ROM's
constexpr std::uint8_t kRun = Hp1ma6::kPowerUp | Hp1ma6::kMotorOn;

struct Deck {
  HtiTape tape;
  Hp1ma6 unit{kClock};
  std::uint8_t seen = 0; // every status bit seen in the last run

  Deck() {
    unit.insert(&tape, false);
    (void)unit.read(0);
  }
  // Runs for `cycles`, giving `bytes` one at a time as the unit asks, and returns the bytes it had ready.
  std::vector<std::uint8_t> run(int cycles, std::deque<std::uint8_t> bytes = {}, bool collect = false) {
    std::vector<std::uint8_t> read;
    seen = 0;
    for (int at = 0; at < cycles; at += kStep) {
      unit.advance(kStep);
      const std::uint8_t status = unit.read(0);
      seen |= status;
      if ((status & Hp1ma6::kReady) != 0) {
        if (!bytes.empty()) {
          unit.write(1, bytes.front());
          bytes.pop_front();
        } else if (collect) {
          read.push_back(unit.read(1));
        }
      }
    }
    return read;
  }
  void stop() {
    unit.write(0, Hp1ma6::kPowerUp);
    run(kClock / 10); // from full speed it takes a twentieth of a second
  }
};

} // namespace

TEST_CASE("HP 1MA6: a cartridge shows as in after the status is read once", "[hp1ma6][capricorn]") {
  HtiTape tape;
  Hp1ma6 unit(kClock);
  CHECK((unit.read(0) & Hp1ma6::kCassetteIn) == 0);
  unit.insert(&tape, false);
  CHECK((unit.read(0) & Hp1ma6::kCassetteIn) == 0);
  CHECK((unit.read(0) & Hp1ma6::kCassetteIn) != 0);
  unit.insert(nullptr, false);
  CHECK((unit.read(0) & Hp1ma6::kCassetteIn) == 0);
  CHECK((unit.read(0) & Hp1ma6::kCassetteIn) == 0);
}

TEST_CASE("HP 1MA6: the motor takes the tape to its speed and counts it", "[hp1ma6][capricorn]") {
  Deck deck;
  deck.unit.write(0, kRun | Hp1ma6::kForward | Hp1ma6::kFast);
  deck.run(kClock / 10);
  CHECK(deck.unit.moving());
  CHECK((deck.seen & Hp1ma6::kTach) != 0);
  CHECK((deck.seen & Hp1ma6::kReady) == 0);
  // a tenth of a second at 60 inches a second, less what the start took (0.05 s to speed: 1.5 inches lost)
  const auto gone = deck.unit.position() - Hp1ma6::kInsertedAt;
  CHECK(gone > 4 * HtiTape::kInch);
  CHECK(gone < 5 * HtiTape::kInch);
  deck.stop();
  CHECK_FALSE(deck.unit.moving());
  CHECK((deck.unit.read(0) & Hp1ma6::kReady) != 0);

  // back past the hole that marks the tape's start, 8 inches before where a cartridge goes in
  deck.unit.write(0, kRun | Hp1ma6::kFast);
  deck.run(kClock / 2);
  CHECK((deck.seen & Hp1ma6::kHole) != 0);
  CHECK(deck.unit.position() < 72 * HtiTape::kInch);
}

TEST_CASE("HP 1MA6: a record written and read back", "[hp1ma6][capricorn]") {
  Deck deck;
  // the first byte ends the preamble with its 1; the unit takes it when it is at speed
  deck.unit.write(1, 0x01);
  deck.unit.write(0, kRun | Hp1ma6::kForward | Hp1ma6::kWriteSync);
  CHECK((deck.unit.read(0) & Hp1ma6::kWriteEnabled) != 0);
  deck.run(kClock / 20, {0xA5, 0x3C, 0xFF, 0xFF, 0xFF});
  deck.stop();
  CHECK(deck.unit.take_changed());
  CHECK(deck.tape.words(0) > 0);
  CHECK(deck.tape.words(1) == 0);

  // back to before it, an inch at the slow speed
  deck.unit.write(0, kRun);
  deck.run(kClock / 10);
  deck.stop();
  CHECK(deck.unit.position() < Hp1ma6::kInsertedAt);

  deck.unit.write(0, kRun | Hp1ma6::kForward);
  const auto read = deck.run(kClock / 4, {}, true);
  CHECK((deck.seen & Hp1ma6::kGap) != 0); // the blank tape before the record, and after
  REQUIRE(read.size() >= 3);
  CHECK(read[0] == 0xA5);
  CHECK(read[1] == 0x3C);
  CHECK(read[2] == 0xFF);
  CHECK_FALSE(deck.unit.take_changed());
}

TEST_CASE("HP 1MA6: a gap written over a record, and the tab that forbids it", "[hp1ma6][capricorn]") {
  Deck deck;
  deck.unit.write(1, 0x01);
  deck.unit.write(0, kRun | Hp1ma6::kForward | Hp1ma6::kWriteSync);
  deck.run(kClock / 20, {0xA5, 0x3C, 0xFF});
  deck.stop();
  deck.unit.write(0, kRun | Hp1ma6::kFast);
  deck.run(kClock / 20);
  deck.stop();
  REQUIRE_FALSE(deck.tape.empty());

  deck.unit.set_write_protected(true);
  deck.unit.write(0, kRun | Hp1ma6::kForward | Hp1ma6::kWriteSync | Hp1ma6::kWriteGap);
  CHECK((deck.unit.read(0) & Hp1ma6::kWriteEnabled) == 0); // the ROM stops here
  deck.stop();

  deck.unit.set_write_protected(false);
  deck.unit.write(0, kRun | Hp1ma6::kForward | Hp1ma6::kWriteSync | Hp1ma6::kWriteGap);
  CHECK((deck.unit.read(0) & Hp1ma6::kWriteEnabled) != 0);
  deck.run(kClock); // ten inches, from well before the record to well after
  deck.stop();
  CHECK(deck.tape.empty());
}

TEST_CASE("HP 1MA6: reverse motion clamps at the beginning and writes the second track", "[hp1ma6][capricorn]") {
  Deck deck;
  deck.unit.write(1, 0x01);
  deck.unit.write(0, kRun | Hp1ma6::kTrack | Hp1ma6::kForward | Hp1ma6::kWriteSync);
  deck.run(kClock / 20, {0xA5, 0x5A, 0xFF});
  deck.stop();
  CHECK(deck.tape.words(0) == 0);
  CHECK(deck.tape.words(1) > 0);

  deck.unit.write(0, kRun | Hp1ma6::kTrack | Hp1ma6::kFast);
  deck.run(kClock * 2);
  deck.stop();
  CHECK(deck.unit.position() == 0);
}

TEST_CASE("HP 1MA6: a state in the middle of a write continues exactly alike", "[hp1ma6][capricorn]") {
  HtiTape left_tape;
  HtiTape right_tape;
  Hp1ma6 left(kClock);
  Hp1ma6 right(kClock);
  left.insert(&left_tape, false);
  right.insert(&right_tape, false);

  left.write(1, 0x01);
  right.write(1, 0x01);
  left.write(0, kRun | Hp1ma6::kForward | Hp1ma6::kWriteSync);
  right.write(0, kRun | Hp1ma6::kForward | Hp1ma6::kWriteSync);

  left.advance(kClock / 40);
  right.advance(kClock / 40);
  left.write(1, 0xA5);
  right.write(1, 0xA5);
  left.advance(kClock / 40);
  right.advance(kClock / 40);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  left.sync_state(writer);
  writer.finish();

  auto reader = vitrine::emu::StateArchive::reader(state);
  right.sync_state(reader);
  reader.finish();
  right.reattach(&right_tape);

  for (int at = 0; at < kClock / 20; at += kStep) {
    left.advance(kStep);
    right.advance(kStep);
  }
  left.write(0, Hp1ma6::kPowerUp);
  right.write(0, Hp1ma6::kPowerUp);
  left.advance(kClock / 10);
  right.advance(kClock / 10);

  CHECK(right.position() == left.position());
  CHECK(right.moving() == left.moving());
  const bool right_changed = right.take_changed();
  const bool left_changed = left.take_changed();
  CHECK(right_changed == left_changed);
  CHECK(right_tape.same_words(left_tape));
}
