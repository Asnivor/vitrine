// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/adb/adb_transceiver.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kMicrosecond = 1000000;  // a clock of this frequency is a microsecond
constexpr std::uint8_t kTalkMouse = 0x3c;
constexpr std::uint8_t kTalkKeyboard = 0x2c;
constexpr std::uint8_t kListenMouse3 = 0x3b;
constexpr std::uint8_t kTalkMouse3 = 0x3f;

// The computer's side: a shift register on the clock and data lines.
struct Bench {
  AdbKeyboard keyboard;
  AdbMouse mouse;
  AdbTransceiver transceiver;

  Bench() {
    transceiver.connect(0, &keyboard);
    transceiver.connect(1, &mouse);
    transceiver.reset();
  }

  // Shifts a byte out under the transceiver's clock.
  void send(std::uint8_t state, std::uint8_t byte) {
    transceiver.set_state(state);
    bool data = true;
    int bits = 0;
    bool clock = transceiver.clock_line();
    for (int time = 0; time < 5000 && bits < 9; ++time) {
      transceiver.advance(1, kMicrosecond, data);
      if (clock && !transceiver.clock_line()) {
        data = ((byte >> (7 - bits)) & 1) != 0;
      }
      if (!clock && transceiver.clock_line() && ++bits == 8) {
        break;
      }
      clock = transceiver.clock_line();
    }
    REQUIRE(bits == 8);
  }
  std::uint8_t receive(std::uint8_t state) {
    transceiver.set_state(state);
    return shift_in(20000);
  }
  std::uint8_t shift_in(int longest) {
    int value = 0;
    int bits = 0;
    bool clock = transceiver.clock_line();
    for (int time = 0; time < longest && bits < 8; ++time) {
      transceiver.advance(1, kMicrosecond, true);
      if (!clock && transceiver.clock_line()) {
        value = (value << 1) | (transceiver.data_line() ? 1 : 0);
        ++bits;
      }
      clock = transceiver.clock_line();
    }
    REQUIRE(bits == 8);
    return static_cast<std::uint8_t>(value);
  }
  void idle() { transceiver.set_state(AdbTransceiver::kIdle); }
};

} // namespace

TEST_CASE("ADB: the mouse reports its movement and button, and then has nothing to say", "[adb]") {
  AdbMouse mouse;
  CHECK_FALSE(mouse.talk(0));
  mouse.move(5, -3);
  mouse.set_button(true);
  CHECK(mouse.service_request());
  CHECK(mouse.talk(0) == AdbDevice::Reply{0x7d, 0x85});
  CHECK_FALSE(mouse.talk(0));
  mouse.move(100, 0);  // more than one report holds
  CHECK(mouse.talk(0) == AdbDevice::Reply{0x00, 0x80 | 63});
  CHECK(mouse.talk(0) == AdbDevice::Reply{0x00, 0x80 | 37});
}

TEST_CASE("ADB: the keyboard reports two changes at a time, a modifier before the key pressed with it", "[adb]") {
  AdbKeyboard keyboard;
  AdbKeyboard::Keys keys{};
  constexpr std::size_t kKeyI = 0x22;
  keys[kKeyI] = true;
  keys[AdbKeyboard::kCommand] = true;
  keyboard.set_keys(keys);
  CHECK(keyboard.talk(0) == AdbDevice::Reply{AdbKeyboard::kCommand, kKeyI});
  CHECK(keyboard.talk(2)->at(0) == 0xfe);
  keyboard.set_keys({});
  CHECK(keyboard.talk(0) == AdbDevice::Reply{0x80 | kKeyI, 0x80 | AdbKeyboard::kCommand});
  CHECK_FALSE(keyboard.talk(0));
  keys = {};
  keys[kKeyI] = true;
  keyboard.set_keys(keys);
  CHECK(keyboard.talk(0) == AdbDevice::Reply{kKeyI, 0xff});
}

TEST_CASE("ADB: a device changes its address by register 3, and back at a reset", "[adb]") {
  AdbMouse mouse;
  CHECK(mouse.talk(3) == AdbDevice::Reply{0x63, 0x01});
  mouse.listen(3, {0x09, 0xfe});
  CHECK(mouse.address() == 9);
  mouse.listen(3, {0x00, 0x04});  // a handler that it hasn't got
  CHECK(mouse.handler() == 1);
  mouse.reset();
  CHECK(mouse.address() == 3);
}

TEST_CASE("ADB: a key held through a reset is reported again", "[adb]") {
  AdbKeyboard keyboard;
  AdbKeyboard::Keys keys{};
  constexpr std::size_t kKeyX = 0x07;
  keys[kKeyX] = true;
  keyboard.set_keys(keys);
  CHECK(keyboard.talk(0) == AdbDevice::Reply{kKeyX, 0xff});
  keyboard.set_keys(keys);
  CHECK_FALSE(keyboard.talk(0));
  keyboard.reset();
  CHECK_FALSE(keyboard.talk(0));
  keyboard.set_keys(keys);
  CHECK(keyboard.talk(0) == AdbDevice::Reply{kKeyX, 0xff});
}

TEST_CASE("ADB transceiver: an answer that wasn't fetched is sent when the bus goes idle", "[adb]") {
  Bench bench;
  AdbKeyboard::Keys keys{};
  constexpr std::size_t kKeyX = 0x07;
  keys[kKeyX] = true;
  bench.keyboard.set_keys(keys);
  bench.send(AdbTransceiver::kCommand, kTalkKeyboard);
  CHECK(bench.receive(AdbTransceiver::kIdle) == kTalkKeyboard);
  CHECK(bench.receive(AdbTransceiver::kEven) == kKeyX);
  CHECK(bench.receive(AdbTransceiver::kOdd) == 0xff);
}

TEST_CASE("ADB transceiver: a command and its answer, a byte for each state", "[adb]") {
  Bench bench;
  bench.mouse.move(2, 1);
  bench.send(AdbTransceiver::kCommand, kTalkMouse);
  CHECK(bench.receive(AdbTransceiver::kEven) == 0x81);
  CHECK_FALSE(bench.transceiver.interrupt());
  CHECK(bench.receive(AdbTransceiver::kOdd) == 0x82);
  CHECK_FALSE(bench.transceiver.interrupt());
  bench.idle();
}

TEST_CASE("ADB transceiver: nobody's answer has /INT low, and so has another device's wish", "[adb]") {
  Bench bench;
  bench.send(AdbTransceiver::kCommand, kTalkMouse);
  bench.receive(AdbTransceiver::kEven);
  CHECK(bench.transceiver.interrupt());
  bench.idle();
  CHECK_FALSE(bench.transceiver.interrupt());

  AdbKeyboard::Keys keys{};
  keys[0] = true;
  bench.keyboard.set_keys(keys);
  bench.mouse.move(1, 1);
  bench.send(AdbTransceiver::kCommand, kTalkMouse);
  bench.receive(AdbTransceiver::kEven);
  bench.receive(AdbTransceiver::kOdd);
  CHECK(bench.transceiver.interrupt());
  bench.idle();
}

TEST_CASE("ADB transceiver: Listen moves a device to another address", "[adb]") {
  Bench bench;
  bench.send(AdbTransceiver::kCommand, kListenMouse3);
  bench.send(AdbTransceiver::kEven, 0x0f);
  bench.send(AdbTransceiver::kOdd, 0xfe);
  bench.idle();
  CHECK(bench.mouse.address() == 0x0f);
  bench.send(AdbTransceiver::kCommand, kTalkMouse3);
  bench.receive(AdbTransceiver::kEven);
  CHECK(bench.transceiver.interrupt());
}

TEST_CASE("ADB transceiver: when idle it repeats the last Talk, and speaks up when that is answered", "[adb]") {
  Bench bench;
  bench.send(AdbTransceiver::kCommand, kTalkKeyboard);
  bench.receive(AdbTransceiver::kEven);
  bench.idle();
  bool quiet = true;
  for (int time = 0; time < 50000; ++time) {
    bench.transceiver.advance(1, kMicrosecond, true);
    quiet = quiet && bench.transceiver.clock_line();
  }
  CHECK(quiet);
  AdbKeyboard::Keys keys{};
  keys[0x0b] = true;
  bench.keyboard.set_keys(keys);
  bench.shift_in(30000);
  CHECK(bench.receive(AdbTransceiver::kEven) == 0x0b);
  CHECK(bench.receive(AdbTransceiver::kOdd) == 0xff);
}

TEST_CASE("ADB transceiver: a state saved in the middle of a byte carries on the same", "[adb]") {
  Bench bench;
  bench.mouse.move(9, 9);
  bench.send(AdbTransceiver::kCommand, kTalkMouse);
  bench.transceiver.set_state(AdbTransceiver::kEven);
  for (int time = 0; time < 3500; ++time) {
    bench.transceiver.advance(1, kMicrosecond, true);
  }
  std::vector<std::byte> bytes;
  auto writer = emu::StateArchive::writer(bytes);
  bench.transceiver.sync_state(writer);
  Bench other;
  auto reader = emu::StateArchive::reader(bytes);
  other.transceiver.sync_state(reader);
  bool same = true;
  for (int time = 0; time < 4000; ++time) {
    bench.transceiver.advance(1, kMicrosecond, true);
    other.transceiver.advance(1, kMicrosecond, true);
    same = same && bench.transceiver.clock_line() == other.transceiver.clock_line() &&
           bench.transceiver.data_line() == other.transceiver.data_line();
  }
  CHECK(same);
}

} // namespace vitrine::devices
