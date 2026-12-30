// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Hexbus's two chips talking to one another, a byte each way.

#include "devices/bus/hexbus/hexbus.h"
#include "devices/bus/hexbus/oso.h"
#include "devices/bus/hexbus/tp0370.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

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

TEST_CASE("Hexbus: TP0370 reset status and subsequent reads expose the bus state", "[hexbus]") {
  Hexbus bus;
  Tp0370 device{bus, 1};
  device.reset();

  // Reset ignores messages and incoming bytes, so status 0x40 is the device-not-ready bit.
  CHECK(device.read(kControl) == 0x40);
  device.write(kControl, kLetGo);
  CHECK(device.read(kControl) == 0);

  device.write(kControl, 0x20);
  CHECK(device.read(kControl) == 0x20); // BAV is low only while this device pulls it.

  device.write(kControl, kHandshake);
  CHECK(device.read(kControl) == 0x10); // HSK is low while the device holds it.
  device.write(kControl, kLetGo);
  CHECK(device.read(kControl) == 0);
}

TEST_CASE("Hexbus: TP0370 interrupt acknowledgement clears only the interrupt latch", "[hexbus]") {
  Bus rig;
  rig.console.write(kControl, kMessage);
  rig.run(4);
  rig.console.write(kControl, kMessage | kSend);
  rig.console.write(kData, 0xA5);
  rig.run(100);
  REQUIRE(rig.device.interrupt());

  rig.device.write(kData, 0xC0); // Writing data changes transmit and does not acknowledge.
  CHECK(rig.device.interrupt());
  rig.device.write(kControl, kHandshake); // Bit 4 acknowledges the interrupt on the TP0370.
  CHECK_FALSE(rig.device.interrupt());

  // The acknowledged half remains the last received byte, and is still above the CPU's data register.
  CHECK(rig.device.read(kData) == 0x50);
  rig.device.write(kControl, kLetGo);
}

TEST_CASE("Hexbus: OSO status reports available edges and clears event bits on status read", "[hexbus]") {
  Hexbus bus;
  HexbusOso console{bus, 0};
  console.reset();

  console.write(kControl, kMessage);
  console.tick();
  // BAV rose: the OSO sets available-high/low event bit 0x20 and the live BAV bit 0x08.
  CHECK((console.read(kControl) & 0x38) == 0x28);
  CHECK((console.read(kControl) & 0x38) == 0x08);

  console.write(kControl, kLetGo);
  console.tick();
  // BAV fell: event bit 0x10 replaces 0x20, and the live BAV bit has gone.
  CHECK((console.read(kControl) & 0x38) == 0x10);
  CHECK((console.read(kControl) & 0x38) == 0);
}

TEST_CASE("Hexbus: OSO sender continues identically after a halfway savestate", "[hexbus]") {
  Hexbus first_bus;
  HexbusOso first{first_bus, 0};
  first.reset();
  first.write(kData, 0xA5);
  first.write(kControl, kMessage | kSend);
  for (int cycle = 0; cycle < 10; ++cycle) {
    first.tick();
  }

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);

  Hexbus second_bus;
  HexbusOso second{second_bus, 0};
  second.reset();
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();

  for (int cycle = 0; cycle < 200; ++cycle) {
    first.tick();
    second.tick();
  }

  CHECK(second.peek(kControl) == first.peek(kControl));
  CHECK(second.peek(kData) == first.peek(kData));
  CHECK(second_bus.lines() == first_bus.lines());
  CHECK((first.read(kControl) & kSent) != 0);
  CHECK((second.read(kControl) & kSent) != 0);
}
