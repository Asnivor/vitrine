// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The hard disk card: its firmware on a 6502, as the ROM starts it and as ProDOS calls it, and its states.

#include "devices/bus/apple2/block_card/block_card.h"
#include "devices/cpu/m6502/m6502.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::size_t kBlock = devices::AppleBlockDisk::kBlock;
constexpr std::uint16_t kSlot = 0xc700, kPorts = 0xc0f0, kNextSlot = 0xfaba;
enum : std::uint8_t { kStatus, kRead, kWrite, kFormat };

// Enough of an Apple II: memory, the card, and a 6502 that is sent to an address and stops at another.
struct Machine {
  struct Bus {
    Machine* machine;
    std::uint8_t read(std::uint16_t address) { return machine->read(address); }
    void write(std::uint16_t address, std::uint8_t value) { machine->write(address, value); }
  };
  std::array<std::uint8_t, 0x10000> memory{};
  devices::BlockCard card;
  Bus bus{this};
  devices::M6502<Bus> cpu{bus, devices::M6502Variant::Nmos6502};

  std::uint8_t read(std::uint16_t address) {
    if ((address & 0xff00) == kSlot && card.present()) {
      return devices::BlockCard::rom(static_cast<std::uint8_t>(address));
    }
    return (address & 0xfff0) == kPorts ? card.read_port(address & 15) : memory[address];
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if ((address & 0xfff0) == kPorts) {
      card.write_port(address & 15, value);
    } else {
      memory[address] = value;
    }
  }
  void put(std::uint16_t address, std::initializer_list<int> code) {
    for (const int value : code) {
      memory[address++] = static_cast<std::uint8_t>(value);
    }
  }
  // Runs from `from` until the processor fetches from one of `stops`; the address it came to, or 0.
  std::uint16_t run(std::uint16_t from, std::initializer_list<std::uint16_t> stops) {
    memory[0xfffc] = static_cast<std::uint8_t>(from);
    memory[0xfffd] = static_cast<std::uint8_t>(from >> 8);
    cpu.reset();
    constexpr int kLongest = 40'000;
    for (int cycle = 0; cycle < kLongest; ++cycle) {
      cpu.tick();
      if (cpu.sync() && std::ranges::find(stops, cpu.PC) != stops.end()) {
        return cpu.PC;
      }
    }
    return 0;
  }
  struct Answer {
    bool failed;
    std::uint8_t a;
    int blocks;
  };
  // Calls the driver as ProDOS does, and takes its answer from memory.
  Answer call(std::uint8_t command, std::uint8_t unit, std::uint16_t block, std::uint16_t buffer = 0x2000) {
    put(0x42, {command, unit, buffer & 0xff, buffer >> 8, block & 0xff, block >> 8});
    put(0x300, {0x20, card.rom(0xff), 0xc7,                   // JSR the driver
                0x8d, 0x00,           0x04, 0x8e, 0x01, 0x04, // STA $400; STX $401
                0x8c, 0x02,           0x04,                   // STY $402
                0xa9, 0x00,           0x2a, 0x8d, 0x03, 0x04, // LDA #0; ROL A; STA $403
                0x4c, 0x12,           0x03});                 // JMP here
    REQUIRE(run(0x300, {0x312}) == 0x312);
    return {memory[0x403] != 0, memory[0x400], memory[0x401] | memory[0x402] << 8};
  }
};

devices::AppleBlockDisk disk_of(std::size_t blocks) {
  std::vector<std::uint8_t> image(blocks * kBlock);
  for (std::size_t at = 0; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at * 7 + at / kBlock);
  }
  return devices::AppleBlockDisk::load(std::move(image), "hdv");
}

} // namespace

TEST_CASE("Hard disk card: the firmware has a disk card's marks and starts block 0", "[block_card]") {
  CHECK(devices::BlockCard::rom(1) == 0x20);
  CHECK(devices::BlockCard::rom(3) == 0x00);
  CHECK(devices::BlockCard::rom(5) == 0x03);
  CHECK(devices::BlockCard::rom(7) == 0x3c);

  Machine machine;
  CHECK_FALSE(machine.card.present());
  auto disk = disk_of(4);
  machine.card.set_disk(0, &disk);
  CHECK(machine.card.present());
  CHECK(machine.run(kSlot, {0x801, kNextSlot}) == 0x801);
  CHECK(machine.cpu.X == 0x70);
  CHECK(std::ranges::equal(disk.block(0), std::span(machine.memory).subspan(0x800, kBlock)));

  auto blank = devices::AppleBlockDisk::load(std::vector<std::uint8_t>(4 * kBlock), "hdv");
  machine.card.set_disk(0, &blank);
  CHECK(machine.run(kSlot, {0x801, kNextSlot}) == kNextSlot);

  machine.card.set_disk(0, nullptr); // it stays for the system that is running, and is gone after a reset
  CHECK(machine.card.present());
  CHECK(machine.run(kSlot, {0x801, kNextSlot}) == kNextSlot);
  machine.card.reset();
  CHECK_FALSE(machine.card.present());
}

TEST_CASE("Hard disk card: ProDOS asks, reads and writes both disks", "[block_card]") {
  Machine machine;
  auto first = disk_of(300);
  auto second = disk_of(8);
  machine.card.set_disk(0, &first);
  const auto missing = machine.call(kStatus, 0xf0, 0);
  CHECK(missing.failed);
  CHECK(missing.a == 0x28);
  machine.card.set_disk(1, &second);

  const auto status = machine.call(kStatus, 0x70, 0);
  CHECK_FALSE(status.failed);
  CHECK(status.a == 0);
  CHECK(status.blocks == 300);
  CHECK(machine.call(kStatus, 0xf0, 0).blocks == 8);

  CHECK_FALSE(machine.call(kRead, 0x70, 299).failed);
  CHECK(std::ranges::equal(first.block(299), std::span(machine.memory).subspan(0x2000, kBlock)));
  CHECK(machine.call(kRead, 0x70, 300).a == 0x27); // past the end

  machine.memory[0x2000] = 0x5a;
  machine.memory[0x21ff] = 0xa5;
  CHECK_FALSE(machine.call(kWrite, 0xf0, 5).failed);
  CHECK(second.block(5)[0] == 0x5a);
  CHECK(second.block(5)[kBlock - 1] == 0xa5);
  CHECK(second.written().has_value());
  CHECK_FALSE(first.written().has_value());
  CHECK_FALSE(machine.call(kFormat, 0xf0, 0).failed);

  second.set_write_protected(true);
  const auto refused = machine.call(kWrite, 0xf0, 6);
  CHECK(refused.failed);
  CHECK(refused.a == 0x2b);
  CHECK(machine.call(kStatus, 0xf0, 0).blocks == 8);
  CHECK(machine.card.accesses(0) == 1);
  CHECK(machine.card.accesses(1) == 1);
}

TEST_CASE("Hard disk card: a state in the middle of a block goes on from there", "[block_card]") {
  auto disk = disk_of(4);
  devices::BlockCard card, other;
  card.set_disk(0, &disk);
  card.write_port(3, 2);
  card.write_port(0, kRead);
  constexpr int kPart = 200;
  for (int at = 0; at < kPart; ++at) {
    card.read_port(5);
  }
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  card.sync_state(writer);
  other.set_disk(0, &disk);
  auto reader = emu::StateArchive::reader(state);
  other.sync_state(reader);
  CHECK(other.read_port(5) == disk.block(2)[kPart]);
}
