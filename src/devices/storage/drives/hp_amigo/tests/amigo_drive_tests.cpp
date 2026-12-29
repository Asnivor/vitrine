// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Amigo disk unit from a controller's end of the HP-IB cable: the handshake, Identify, DSJ, the parallel poll,
// a sector written and read back, and the status.

#include "devices/storage/drives/hp_amigo/amigo_drive.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::AmigoDrive;
using vitrine::devices::HpibLines;

constexpr std::uint8_t kListen = 0x20; // the unit is at address 0
constexpr std::uint8_t kTalk = 0x40;
constexpr std::uint8_t kUnlisten = 0x3F;
constexpr std::uint8_t kUntalk = 0x5F;
constexpr std::uint8_t kSecondary = 0x60;

struct Controller {
  AmigoDrive unit{0};
  AmigoDrive::Disk disk;
  HpibLines lines;

  Controller() {
    unit.reset();
    disk.data.assign(AmigoDrive::kDiskBytes, 0xE5);
  }
  // One byte with the three-wire handshake, as a command (with ATN) or as data.
  void send(std::uint8_t byte, bool command, bool end = false) {
    lines = {};
    lines.atn = !command;
    unit.update(lines);
    REQUIRE(unit.lines().nrfd);       // ready
    REQUIRE_FALSE(unit.lines().ndac); // and nothing accepted yet
    lines.dio = static_cast<std::uint8_t>(~byte);
    lines.eoi = !end;
    lines.dav = false;
    unit.update(lines);
    REQUIRE(unit.lines().ndac); // accepted
    lines.dav = true;
    lines.dio = 0xFF;
    lines.eoi = true;
    unit.update(lines);
  }
  void commands(std::initializer_list<std::uint8_t> bytes) {
    for (const std::uint8_t byte : bytes) {
      send(byte, true);
    }
  }
  void message(const std::vector<std::uint8_t>& bytes) {
    for (std::size_t index = 0; index < bytes.size(); ++index) {
      send(bytes[index], false, index + 1 == bytes.size());
    }
  }
  // What the unit sends until its END, or `most` bytes.
  std::vector<std::uint8_t> receive(std::size_t most) {
    std::vector<std::uint8_t> bytes;
    lines = {};
    while (bytes.size() < most) {
      lines.nrfd = true;
      lines.ndac = false;
      unit.update(lines);
      if (unit.lines().dav) {
        break; // nothing offered
      }
      bytes.push_back(static_cast<std::uint8_t>(~unit.lines().dio));
      const bool end = !unit.lines().eoi;
      lines.nrfd = false;
      lines.ndac = true;
      unit.update(lines);
      if (end) {
        break;
      }
    }
    lines = {};
    unit.update(lines);
    return bytes;
  }
  // A parallel poll: does the unit answer on DIO8, the line of address 0?
  bool poll() {
    lines = {};
    lines.atn = false;
    lines.eoi = false;
    unit.update(lines);
    const bool answer = (unit.lines().dio & 0x80) == 0;
    lines = {};
    unit.update(lines);
    return answer;
  }
  void command(std::uint8_t secondary, const std::vector<std::uint8_t>& bytes) {
    commands({kListen, static_cast<std::uint8_t>(kSecondary | secondary)});
    message(bytes);
    commands({kUnlisten});
  }
  std::vector<std::uint8_t> ask(std::uint8_t secondary, std::size_t most) {
    commands({kTalk, static_cast<std::uint8_t>(kSecondary | secondary)});
    auto bytes = receive(most);
    commands({kUntalk});
    return bytes;
  }
};

} // namespace

TEST_CASE("Amigo disk unit: Identify, and DSJ after power-on", "[amigo][capricorn]") {
  Controller controller;
  controller.commands({kUntalk, kSecondary}); // no talk address: the secondary is the unit's own
  CHECK(controller.receive(4) == std::vector<std::uint8_t>{0x01, 0x04});
  CHECK_FALSE(controller.poll());
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{2});
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{0});
  // another unit's address is not ours
  controller.commands({kUntalk, kSecondary | 3});
  CHECK(controller.receive(4).empty());
}

TEST_CASE("Amigo disk unit: a sector written and read back", "[amigo][capricorn]") {
  Controller controller;
  controller.unit.insert(0, &controller.disk);
  const std::vector<std::uint8_t> seek{0x02, 0x00, 0x00, 0x05, 0x01, 0x03}; // cylinder 5, head 1, sector 3
  const std::size_t offset = ((5 * 2 + 1) * 16 + 3) * 256;

  controller.command(0x08, seek);
  CHECK(controller.poll());
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{0});
  CHECK_FALSE(controller.poll());

  controller.command(0x08, {0x08, 0x00});
  CHECK(controller.poll());
  std::vector<std::uint8_t> sector(256);
  for (std::size_t index = 0; index < sector.size(); ++index) {
    sector[index] = static_cast<std::uint8_t>(index * 7 + 1);
  }
  controller.command(0x00, sector);
  CHECK(controller.poll());
  CHECK(controller.disk.changed());
  CHECK(controller.disk.data[offset] == sector[0]);
  CHECK(controller.disk.data[offset + 255] == sector[255]);
  CHECK(controller.disk.data[offset - 1] == 0xE5);
  CHECK(controller.disk.data[offset + 256] == 0xE5);
  CHECK(controller.unit.transfers() == 1);

  // the address counted on: seek back, and read
  controller.command(0x08, seek);
  controller.command(0x08, {0x05, 0x00});
  CHECK(controller.poll());
  CHECK(controller.ask(0x00, 256) == sector);

  // the logical address is now the sector after
  controller.command(0x08, {0x14, 0x00});
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x00, 0x05, 0x01, 0x04});

  // verifying more sectors than there are stops past the last cylinder: how the Series 80 measures a disk
  controller.command(0x08, {0x02, 0x00, 0x00, 0x00, 0x00, 0x00});
  controller.command(0x08, {0x07, 0x00, 0x7F, 0x00});
  controller.command(0x08, {0x14, 0x00});
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x00, 0x21, 0x00, 0x00});
}

TEST_CASE("Amigo disk unit: the status, a disk that may not be written and a drive with none", "[amigo][capricorn]") {
  Controller controller;
  controller.unit.insert(0, &controller.disk);
  controller.command(0x08, {0x03, 0x00});
  // all well, unit 0, the drive's type, and "first status": the disk is new to the unit
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x00, 0x00, 0x0C, 0x08});
  controller.command(0x08, {0x03, 0x00});
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x00, 0x00, 0x0C, 0x00});

  controller.disk.write_protected = true;
  controller.command(0x08, {0x08, 0x00});
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{1});
  controller.command(0x08, {0x03, 0x00});
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x13, 0x00, 0x0C, 0x40});
  CHECK_FALSE(controller.disk.changed());

  controller.command(0x08, {0x05, 0x01}); // drive 1 is empty
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{1});
  CHECK(controller.ask(0x00, 300) == std::vector<std::uint8_t>{0}); // no sector comes, only an END
  controller.command(0x08, {0x02, 0x01, 0x00, 0x00, 0x00, 0x00});   // nor can it seek
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{1});
  controller.command(0x08, {0x03, 0x01});
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x13, 0x01, 0x8C, 0x0B});

  controller.command(0x08, {0x3E}); // no such command
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{1});
  controller.command(0x08, {0x03, 0x00});
  CHECK(controller.ask(0x08, 8).front() == 0x01);
}

TEST_CASE("Amigo disk unit: Amigo clear and device clear set DSJ to zero", "[amigo][capricorn]") {
  Controller controller;
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{2});

  // Secondary 10 is the Amigo clear command and one byte is received.
  controller.commands({kListen, kSecondary | 0x10});
  controller.send(0, false, true);
  controller.commands({kUnlisten});
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{0});

  controller.commands({kListen});
  controller.commands({0x14});
  controller.commands({kUnlisten});
  CHECK(controller.ask(0x10, 4) == std::vector<std::uint8_t>{0});
}

TEST_CASE("Amigo disk unit: cold load read starts at cylinder zero", "[amigo][capricorn]") {
  Controller controller;
  controller.unit.insert(0, &controller.disk);

  controller.command(0x08, {0x02, 0x00, 0x00, 0x09, 0x01, 0x03});
  controller.command(0x08, {0x00, 0x00});
  CHECK(controller.poll());
  controller.command(0x08, {0x14, 0x00});
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x00, 0x00, 0x00, 0x00});
}

TEST_CASE("Amigo disk unit: format fills every byte and resets the address", "[amigo][capricorn]") {
  Controller controller;
  controller.unit.insert(0, &controller.disk);
  controller.command(0x08, {0x02, 0x00, 0x00, 0x05, 0x01, 0x03});
  controller.command(0x08, {0x18, 0x00, 0x00, 0x00, 0x6B});
  CHECK(controller.poll());
  CHECK(controller.disk.changed());
  CHECK(controller.disk.data.front() == 0x6B);
  CHECK(controller.disk.data.back() == 0x6B);
  controller.command(0x08, {0x14, 0x00});
  CHECK(controller.ask(0x08, 8) == std::vector<std::uint8_t>{0x00, 0x00, 0x00, 0x00});
}

TEST_CASE("Amigo disk unit: a short write fills the rest of the sector with zero", "[amigo][capricorn]") {
  Controller controller;
  controller.unit.insert(0, &controller.disk);
  const std::size_t offset = 3 * 256;
  controller.command(0x08, {0x02, 0x00, 0x00, 0x00, 0x00, 0x03});
  controller.command(0x08, {0x08, 0x00});
  controller.commands({kListen, kSecondary | 0x00});
  controller.send(0xA5, false, false);
  controller.send(0x5A, false, false);
  controller.send(0x18, false, false);
  controller.commands({kUnlisten});

  CHECK(controller.disk.data[offset] == 0xA5);
  CHECK(controller.disk.data[offset + 1] == 0x5A);
  CHECK(controller.disk.data[offset + 2] == 0x18);
  CHECK(controller.disk.data[offset + 3] == 0);
  CHECK(controller.disk.data[offset + 255] == 0);
  CHECK(controller.disk.changed());
  CHECK(controller.unit.transfers() == 1);
}
