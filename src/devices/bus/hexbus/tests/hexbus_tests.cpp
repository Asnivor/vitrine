// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Hexbus's two chips talking to one another, a byte each way.

#include "devices/bus/hexbus/hexbus.h"
#include "devices/bus/hexbus/oso.h"
#include "devices/bus/hexbus/tp0370.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

namespace {

using namespace vitrine::devices;

constexpr int kData = 0;
constexpr int kControl = 1; // status when read
// The console's chip.
constexpr std::uint8_t kMessage = 0x08; // BAV down
constexpr std::uint8_t kSend = 0x04;
constexpr std::uint8_t kReceive = 0x02;
constexpr std::uint8_t kSent = 0x80;
constexpr std::uint8_t kReceived = 0x40;
// The device's.
constexpr std::uint8_t kLetGo = 0x00;
constexpr std::uint8_t kHandshake = 0x10;
constexpr std::uint8_t kInhibit = 0x40;

struct Bus {
  Hexbus bus;
  HexbusOso console{bus, 0};
  Tp0370 device{bus, 1};
  Bus() {
    console.reset();
    device.reset();
    device.write(kControl, kInhibit); // waits for a message
  }
  void run(int cycles) {
    for (int i = 0; i < cycles; ++i) {
      console.tick();
    }
  }
  // A half byte, as a device's program takes it.
  int take() {
    REQUIRE(device.interrupt());
    device.write(kControl, kHandshake);
    CHECK_FALSE(device.interrupt());
    const int half = device.read(kData) >> 4;
    device.write(kControl, kLetGo);
    return half;
  }
  void give(int half) {
    device.write(kData, static_cast<std::uint8_t>(half << 4));
    device.write(kControl, kHandshake);
    run(40);
    device.write(kControl, kLetGo);
    run(40);
  }
};

} // namespace

TEST_CASE("Hexbus: a byte goes to a device in two halves, the lower first", "[hexbus]") {
  Bus rig;
  rig.console.write(kControl, kMessage);
  rig.run(4);
  rig.console.write(kControl, kMessage | kSend);
  rig.console.write(kData, 0x65);
  rig.run(100);
  CHECK((rig.device.read(kControl) & 0xC0) == 0xC0); // a message begins
  CHECK(rig.take() == 5);
  rig.run(100);
  CHECK((rig.device.read(kControl) & 0xC0) == 0x80);
  CHECK((rig.console.read(kControl) & kSent) == 0);
  CHECK(rig.take() == 6);
  rig.run(100);
  CHECK((rig.console.read(kControl) & kSent) != 0);
  CHECK((rig.console.read(kControl) & kSent) == 0); // reading it cleared it
}

TEST_CASE("Hexbus: the console waits for a slow device", "[hexbus]") {
  Bus rig;
  rig.console.write(kControl, kMessage);
  rig.run(4);
  rig.console.write(kControl, kMessage | kSend);
  rig.console.write(kData, 0x12);
  rig.run(10'000);
  CHECK(rig.bus.lines().handshake);
  CHECK(rig.take() == 2);
  rig.run(100);
  CHECK(rig.take() == 1);
}

TEST_CASE("Hexbus: a device's answer, and its data lines let go after it", "[hexbus]") {
  Bus rig;
  rig.console.write(kControl, kMessage);
  rig.run(4);
  rig.console.write(kControl, kMessage | kReceive);
  rig.give(0x3);
  rig.give(0xA);
  CHECK((rig.console.read(kControl) & kReceived) != 0);
  CHECK(rig.bus.lines().handshake); // until the byte is read
  CHECK(rig.console.read(kData) == 0xA3);
  rig.run(4);
  CHECK_FALSE(rig.bus.lines().handshake);
  CHECK(rig.bus.lines().data == 15);
}

TEST_CASE("Hexbus: a device that ignores messages leaves the lines alone", "[hexbus]") {
  Bus rig;
  constexpr std::uint8_t kIgnoreMessages = 0x80;
  rig.device.write(kControl, kIgnoreMessages);
  rig.console.write(kControl, kMessage);
  rig.run(4);
  rig.console.write(kControl, kMessage | kSend);
  rig.console.write(kData, 0x65);
  rig.run(100);
  CHECK_FALSE(rig.device.interrupt());
}
