// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TMS9914A: two of them on one cable, a controller and a device, as the processors at both ends see them, and the
// chip with a disk unit.

#include "devices/io/tms9914/tms9914.h"
#include "devices/storage/drives/hp_amigo/amigo_drive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::AmigoDrive;
using vitrine::devices::HpibLines;
using vitrine::devices::Tms9914;

// Registers, and auxiliary commands with their set bit.
constexpr unsigned kStatus0 = 0, kStatus1 = 1, kBus = 3, kData = 7;
constexpr unsigned kMask0 = 0, kMask1 = 1, kCommand = 3, kAddress = 4, kSerialPoll = 5;
constexpr std::uint8_t kSet = 0x80;
constexpr std::uint8_t kReset = 0x00, kRelease = 0x01, kHoldAll = 0x03, kReleaseHeld = 0x02, kEnd = 0x08,
                       kListen = 0x09;
constexpr std::uint8_t kTalk = 0x0A, kStandby = 0x0B, kTakeControl = 0x0C, kParallelPoll = 0x0E, kClear = 0x0F;
constexpr std::uint8_t kRemote = 0x10;
constexpr std::uint8_t kByteIn = 0x20, kByteOut = 0x10, kEndIn = 0x08;

struct Cable {
  Tms9914 controller{2};
  Tms9914 device{2};
  AmigoDrive drive{0};
  std::int64_t now = 0;

  explicit Cable(std::uint8_t device_address = 5) {
    drive.reset();
    for (Tms9914* chip : {&controller, &device}) {
      chip->reset();
      chip->write(kCommand, kReset | kSet);
      chip->write(kMask0, 0);
      chip->write(kMask1, 0);
      chip->write(kAddress, chip == &device ? device_address : 21);
      chip->write(kCommand, kReset);
    }
    controller.write(kCommand, kRemote | kSet);
    controller.write(kCommand, kClear | kSet);
    run(1000);
    controller.write(kCommand, kClear);
    run(100);
  }
  static HpibLines join(const HpibLines& a, const HpibLines& b) {
    return {static_cast<std::uint8_t>(a.dio & b.dio),
            a.atn && b.atn,
            a.eoi && b.eoi,
            a.dav && b.dav,
            a.nrfd && b.nrfd,
            a.ndac && b.ndac,
            a.ifc && b.ifc,
            a.ren && b.ren,
            a.srq && b.srq};
  }
  void run(int clocks) {
    for (const std::int64_t end = now + clocks; now < end; ++now) {
      controller.run_to(now);
      device.run_to(now);
      for (int round = 0; round < 8; ++round) {
        controller.update(join(device.lines(), drive.lines()));
        device.update(join(controller.lines(), drive.lines()));
        drive.update(join(controller.lines(), device.lines()));
      }
    }
  }
  void command(Tms9914& chip, std::uint8_t value) {
    chip.write(kCommand, value);
    run(60);
  }
  void send_commands(std::initializer_list<std::uint8_t> bytes) {
    for (const std::uint8_t byte : bytes) {
      controller.write(kData, byte);
      run(200);
    }
  }
};

} // namespace

TEST_CASE("TMS9914: a controller clears the interface and takes the cable", "[tms9914]") {
  Cable cable;
  CHECK(cable.controller.controls());
  CHECK_FALSE(cable.device.controls());
  CHECK_FALSE(cable.controller.lines().atn); // it may send commands
  CHECK((cable.controller.read(kStatus0) & kByteOut) != 0);
  CHECK((cable.device.read(kBus) & 0x80) != 0); // which the device sees
}

TEST_CASE("TMS9914: a message from the controller to a device, with its end", "[tms9914]") {
  Cable cable;
  cable.device.write(kMask0, kByteIn);
  cable.send_commands({0x3F, 0x25});
  CHECK((cable.device.read(2) & 0x04) != 0); // it listens
  cable.command(cable.controller, kTalk | kSet);
  cable.command(cable.controller, kStandby);
  CHECK(cable.controller.lines().atn);
  const std::vector<std::uint8_t> message{0x12, 0x00, 0xFF, 0x5A};
  for (std::size_t index = 0; index < message.size(); ++index) {
    if (index + 1 == message.size()) {
      cable.controller.write(kCommand, kEnd);
    }
    CHECK_FALSE(cable.device.interrupt());
    cable.controller.write(kData, message[index]);
    cable.run(200);
    CHECK(cable.device.interrupt());
    const std::uint8_t status = cable.device.read(kStatus0);
    CHECK((status & kByteIn) != 0);
    CHECK(((status & kEndIn) != 0) == (index + 1 == message.size()));
    CHECK(cable.device.read(kData) == message[index]);
    cable.run(60);
  }
}

TEST_CASE("TMS9914: a listener that holds off keeps the talker waiting", "[tms9914]") {
  Cable cable;
  cable.command(cable.device, kHoldAll | kSet);
  cable.send_commands({0x25});
  cable.command(cable.controller, kTalk | kSet);
  cable.command(cable.controller, kStandby);
  cable.controller.write(kData, 1);
  cable.run(200);
  CHECK(cable.device.read(kData) == 1);
  cable.controller.write(kData, 2);
  cable.run(2000);
  CHECK(cable.device.read(kData) == 1); // the second is still at the talker
  cable.command(cable.device, kReleaseHeld);
  cable.run(200);
  CHECK(cable.device.read(kData) == 2);
}

TEST_CASE("TMS9914: a device asks for service and answers the serial poll", "[tms9914]") {
  Cable cable;
  cable.controller.read(kStatus1);
  cable.device.write(kSerialPoll, 0x43);
  cable.run(60);
  CHECK_FALSE(cable.controller.lines().srq == cable.device.lines().srq);
  CHECK((cable.controller.read(kStatus1) & 0x02) != 0);
  cable.send_commands({0x18, 0x45}); // serial poll enable, talk
  cable.command(cable.controller, kListen | kSet);
  cable.command(cable.controller, kStandby);
  cable.run(300);
  CHECK((cable.controller.read(kStatus0) & kByteIn) != 0);
  CHECK(cable.controller.read(kData) == 0x43);
  CHECK(cable.device.lines().srq); // it has been heard
}

TEST_CASE("TMS9914: with a disk unit, Identify and the parallel poll", "[tms9914][amigo]") {
  Cable cable;
  cable.send_commands({0x5F, 0x60}); // nobody talks, then address 0 as a secondary
  cable.command(cable.controller, kListen | kSet);
  cable.command(cable.controller, kStandby);
  cable.run(200);
  CHECK(cable.controller.read(kData) == 0x01);
  cable.run(200);
  CHECK(cable.controller.read(kData) == 0x04);
  cable.command(cable.controller, kTakeControl);
  cable.command(cable.controller, kListen);
  CHECK_FALSE(cable.controller.lines().atn);
  cable.send_commands({0x5F, 0x20, 0x68, 0x3F}); // an empty command
  cable.command(cable.controller, kParallelPoll | kSet);
  CHECK_FALSE(cable.controller.lines().eoi);
  CHECK((cable.controller.read(6) & 0x7F) == 0); // only the line of address 0 may answer
  cable.command(cable.controller, kParallelPoll);
  cable.run(60);
  CHECK(cable.controller.lines().eoi);
}

TEST_CASE("TMS9914: nobody at the address it calls", "[tms9914]") {
  Cable cable;
  cable.send_commands({0x3F});
  cable.command(cable.controller, kTalk | kSet);
  cable.command(cable.controller, kStandby);
  cable.controller.read(kStatus1);
  cable.controller.write(kData, 1);
  cable.run(500);
  CHECK((cable.controller.read(kStatus1) & 0x40) != 0); // the handshake's error
  (void)kRelease;
}
