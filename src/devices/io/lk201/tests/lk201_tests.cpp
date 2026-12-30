// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/lk201/lk201.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kLetterA = 0xC2;
constexpr int kLetterB = 0xD9;
constexpr int kShift = 0xAE;
constexpr int kControl = 0xAF;
constexpr int kReturn = 0xBD;
constexpr int kAllUps = 0xB3;
constexpr int kMetronome = 0xB4;
constexpr int kSecond = Lk201::kBitsPerSecond;

struct Bench {
  Bench() {
    keyboard.power_on();
    run(kSecond / 10);
    at_start = std::move(sent);
    sent.clear();
  }
  void run(int bits) {
    for (int bit = 0; bit < bits; ++bit) {
      keyboard.clock();
      if (const int value = keyboard.take_sent(); value >= 0) {
        sent.push_back(value);
      }
    }
  }
  std::vector<int> hold(std::initializer_list<int> codes, int bits = kSecond / 20) {
    Lk201::Keys keys;
    for (const int code : codes) {
      keys.set(static_cast<std::size_t>(code));
    }
    sent.clear();
    keyboard.set_keys(keys);
    run(bits);
    return sent;
  }
  std::vector<int> command(std::initializer_list<int> bytes) {
    sent.clear();
    for (const int byte : bytes) {
      keyboard.receive(static_cast<std::uint8_t>(byte));
    }
    run(kSecond / 20);
    return sent;
  }

  Lk201 keyboard;
  std::vector<int> at_start;
  std::vector<int> sent;
};

using Codes = std::vector<int>;

} // namespace

TEST_CASE("LK201: it says after its test that all is well", "[lk201]") {
  Bench bench;
  CHECK(bench.at_start == Codes{1, 0, 0, 0});
}

TEST_CASE("LK201: letters send a code when pressed, Shift and Ctrl also when let go", "[lk201]") {
  Bench bench;
  CHECK(bench.hold({kLetterA}) == Codes{kLetterA});
  CHECK(bench.hold({}).empty());
  CHECK(bench.hold({kShift}) == Codes{kShift});
  CHECK(bench.hold({kShift, kControl}) == Codes{kControl});
  CHECK(bench.hold({kShift}) == Codes{kControl}); // its code again: another of the kind is still down
  CHECK(bench.hold({}) == Codes{kAllUps});
}

TEST_CASE("LK201: a held letter repeats with metronomes, 30 a second after 500 ms", "[lk201]") {
  Bench bench;
  CHECK(bench.hold({kLetterA}, kSecond * 48 / 100).size() == 1);
  bench.sent.clear();
  bench.run(kSecond);
  CHECK(bench.sent.size() >= 28);
  CHECK(bench.sent.size() <= 31);
  CHECK(bench.sent == Codes(bench.sent.size(), kMetronome));

  // Another key takes over, and when it goes the first says who it is again.
  CHECK(bench.hold({kLetterA, kLetterB}).front() == kLetterB);
  CHECK(bench.hold({kLetterA}).front() == kLetterA);
  CHECK(bench.hold({}).empty());
  CHECK(bench.hold({kReturn}, kSecond) == Codes{kReturn}); // Return doesn't repeat
}

TEST_CASE("LK201: the machine sets how a division works, its lamps and its bell", "[lk201]") {
  constexpr int kDone = 0xBA;
  constexpr int kWrong = 0xB6;
  Bench bench;
  CHECK(bench.command({1 << 3 | 3 << 1 | 0x80}) == Codes{kDone}); // the letters: down and up
  CHECK(bench.hold({kLetterA}, kSecond) == Codes{kLetterA});
  CHECK(bench.hold({}) == Codes{kAllUps});
  CHECK(bench.command({15 << 3 | 0x80}) == Codes{kWrong}); // there is no fifteenth
  CHECK(bench.command({0xD3}).empty());                    // all as at the start again
  CHECK(bench.hold({kLetterA}, kSecond).size() > 10);
  (void)bench.hold({});

  CHECK(bench.command({0x13, 0x85}).empty());
  CHECK(bench.keyboard.lamps() == 5);
  CHECK(bench.command({0x11, 0x81}).empty());
  CHECK(bench.keyboard.lamps() == 4);

  bench.keyboard.receive(0xA7);
  CHECK(bench.keyboard.loudness() == 6);
  bench.run(kSecond * 126 / 1000);
  CHECK(bench.keyboard.loudness() == 0);
  bench.command({0x23, 0x80}); // as loud as it goes
  bench.keyboard.receive(0xA7);
  CHECK(bench.keyboard.loudness() == 8);
}

TEST_CASE("LK201: told to stop, it says so, and later that keys were lost", "[lk201]") {
  constexpr int kLocked = 0xB7;
  constexpr int kLost = 0xB5;
  Bench bench;
  CHECK(bench.command({0x89}) == Codes{kLocked});
  CHECK(bench.hold({kLetterA}).empty());
  CHECK(bench.hold({}).empty());
  CHECK(bench.command({0x8B}) == Codes{kLetterA}); // it kept it, and up to four

  (void)bench.command({0x89});
  for (int press = 0; press < 5; ++press) {
    CHECK(bench.hold({kReturn}).empty());
    CHECK(bench.hold({}).empty());
  }
  CHECK(bench.command({0x8B}) == Codes{kReturn, kReturn, kReturn, kReturn, kLost});
}

TEST_CASE("LK201: its state goes on where it was", "[lk201]") {
  Bench bench;
  (void)bench.hold({kShift, kLetterA}, kSecond / 3);
  std::vector<std::byte> bytes;
  auto writer = emu::StateArchive::writer(bytes);
  bench.keyboard.sync_state(writer);
  Bench other;
  auto reader = emu::StateArchive::reader(bytes);
  other.keyboard.sync_state(reader);
  bench.sent.clear();
  bench.run(kSecond);
  other.run(kSecond);
  CHECK(bench.sent == other.sent);
  CHECK_FALSE(bench.sent.empty());
}

TEST_CASE("LK201: a division can get a 10 ms delay and 20 repeats a second", "[lk201]") {
  Bench bench;
  CHECK(bench.command({0x78, 0x02, 0x94}) == Codes{0xBA});
  CHECK(bench.hold({kLetterA}, kSecond / 10) == Codes{kLetterA, kMetronome, kMetronome});
  bench.sent.clear();
  bench.run(kSecond);
  CHECK(bench.sent.size() >= 18);
  CHECK(bench.sent.size() <= 22);
  CHECK(bench.sent == Codes(bench.sent.size(), kMetronome));
}

TEST_CASE("LK201: identity returns its 01 00 answer", "[lk201]") {
  Bench bench;
  CHECK(bench.command({0xAB}) == Codes{1, 0});
}

TEST_CASE("LK201: repeat state resumes the metronome at the same point", "[lk201]") {
  Bench bench;
  (void)bench.hold({kLetterA}, kSecond * 3 / 10);
  std::vector<std::byte> bytes;
  auto writer = emu::StateArchive::writer(bytes);
  bench.keyboard.sync_state(writer);
  Bench other;
  auto reader = emu::StateArchive::reader(bytes);
  other.keyboard.sync_state(reader);
  bench.sent.clear();
  bench.run(kSecond);
  other.run(kSecond);
  CHECK(bench.sent == other.sent);
  CHECK(bench.sent.size() >= 20);
  CHECK(bench.sent.size() <= 25);
}

} // namespace vitrine::devices
