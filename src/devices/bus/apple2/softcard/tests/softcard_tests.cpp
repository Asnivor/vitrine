// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SoftCard: where the Z80's addresses are in the Apple's, how the processors hand over, its speed and its states.

#include "devices/bus/apple2/softcard/softcard.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint16_t kSlotPage = 0xc700;

struct Machine;
struct Bus {
  Machine* machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
struct Machine {
  std::array<std::uint8_t, 0x10000> memory{};
  devices::SoftCard<Bus> card{Bus{this}};

  // Puts code where the Z80 finds it at 0.
  void load(const std::vector<std::uint8_t>& code) { std::ranges::copy(code, memory.begin() + 0x1000); }
  void run(int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      card.tick();
    }
  }
};
std::uint8_t Bus::read(std::uint16_t address) { return machine->memory[address]; }
void Bus::write(std::uint16_t address, std::uint8_t value) {
  if ((address & 0xff00) == kSlotPage) {
    machine->card.toggle();
    return;
  }
  machine->memory[address] = value;
}

} // namespace

TEST_CASE("SoftCard: the Z80 finds the Apple's memory in one piece from 0", "[softcard]") {
  using Card = devices::SoftCard<Bus>;
  CHECK(Card::apple_address(0x0000) == 0x1000);
  CHECK(Card::apple_address(0xafff) == 0xbfff);
  CHECK(Card::apple_address(0xb000) == 0xd000);
  CHECK(Card::apple_address(0xdfff) == 0xffff);
  CHECK(Card::apple_address(0xe700) == 0xc700);
  CHECK(Card::apple_address(0xf000) == 0x0000);
  CHECK(Card::apple_address(0xffff) == 0x0fff);
}

TEST_CASE("SoftCard: a write to its slot hands the machine over, and the Z80 goes on where it was", "[softcard]") {
  Machine machine;
  machine.load({
      0x3e,
      0x42, // LD A,&42
      0x32,
      0x00,
      0xf4, // LD (&F400),A: the text screen
      0x32,
      0x00,
      0xe7, // LD (&E700),A: to the 6502
      0x3c, // INC A
      0x32,
      0x01,
      0xf4, // LD (&F401),A
      0x18,
      0xfe, // JR self
  });
  machine.card.reset();
  machine.run(100);
  CHECK(machine.memory[0x400] == 0); // the 6502 has the bus

  machine.card.toggle();
  machine.run(100);
  CHECK_FALSE(machine.card.active());
  CHECK(machine.memory[0x400] == 0x42);
  CHECK(machine.memory[0x401] == 0);

  machine.card.toggle();
  machine.run(100);
  CHECK(machine.card.active());
  CHECK(machine.memory[0x401] == 0x43);

  machine.card.reset(); // from the start again
  machine.memory[0x400] = 0;
  machine.card.toggle();
  machine.run(100);
  CHECK(machine.memory[0x400] == 0x42);
}

TEST_CASE("SoftCard: the Z80 has two states in each of the Apple's cycles, and its states replay", "[softcard]") {
  Machine machine;
  machine.load({
      0x21,
      0x00,
      0x20, // LD HL,&2000
      0x34, // INC (HL): 11 states
      0x18,
      0xfd, // JR back: 12
  });
  machine.card.reset();
  machine.card.toggle();
  constexpr int kCycles = 1150;
  machine.run(kCycles);
  CHECK(machine.memory[0x3000] >= 98); // 2300 states at 23 for each turn, less the start
  CHECK(machine.memory[0x3000] <= 100);

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  machine.card.sync_state(writer);
  Machine other;
  other.memory = machine.memory;
  auto reader = emu::StateArchive::reader(state);
  other.card.sync_state(reader);
  machine.run(333);
  other.run(333);
  CHECK(other.memory == machine.memory);
}
