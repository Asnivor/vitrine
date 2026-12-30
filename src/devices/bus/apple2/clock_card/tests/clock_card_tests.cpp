// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The clock card: its firmware on a 6502, as ProDOS calls it and as BASIC does.

#include "devices/bus/apple2/clock_card/clock_card.h"
#include "devices/cpu/m6502/m6502.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

using namespace vitrine;

namespace {

constexpr std::uint16_t kSlot = 0xc500, kPort = 0xc0d0, kCaller = 0x0300, kStop = 0x0303;
constexpr int kSecond = 1000;

// Enough of an Apple II: memory, the card, and a 6502 that calls an address.
struct Machine {
  struct Bus {
    Machine* machine;
    std::uint8_t read(std::uint16_t address) {
      return (address & 0xff00) == kSlot ? devices::ClockCard::rom(static_cast<std::uint8_t>(address))
             : address == kPort          ? machine->card.read_port()
                                         : machine->memory[address];
    }
    void write(std::uint16_t address, std::uint8_t value) {
      if (address == kPort) {
        machine->card.write_port(value);
      } else {
        machine->memory[address] = value;
      }
    }
  };
  std::array<std::uint8_t, 0x10000> memory{};
  devices::ClockCard card;
  Bus bus{this};
  devices::M6502<Bus> cpu{bus, devices::M6502Variant::Nmos6502};

  explicit Machine(const char* start) : card(devices::parse_start_time(start).value()) {
    memory[0xff58] = 0x60; // the ROM's RTS
    memory[0xfdf0] = 0x60; // and its way to the screen
    memory[kStop] = 0xea;
  }
  bool call(std::uint16_t address) {
    memory[kCaller] = 0x20;
    memory[kCaller + 1] = static_cast<std::uint8_t>(address);
    memory[kCaller + 2] = static_cast<std::uint8_t>(address >> 8);
    memory[0xfffc] = static_cast<std::uint8_t>(kCaller);
    memory[0xfffd] = static_cast<std::uint8_t>(kCaller >> 8);
    cpu.reset();
    constexpr int kLongest = 10'000;
    for (int cycle = 0; cycle < kLongest; ++cycle) {
      cpu.tick();
      if (cpu.sync() && cpu.PC == kStop) {
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::string line() const {
    std::string text;
    for (std::size_t at = 0x200; memory[at] != 0x8d && text.size() < 40; ++at) {
      text.push_back(static_cast<char>(memory[at] & 0x7f));
    }
    return text;
  }
};

} // namespace

TEST_CASE("Apple II clock card: ProDOS reads the date and time", "[apple2][clock_card]") {
  Machine machine("1984-12-31 23:59:58");
  CHECK(devices::ClockCard::rom(0) == 0x08);
  CHECK(devices::ClockCard::rom(2) == 0x28);
  CHECK(devices::ClockCard::rom(4) == 0x58);
  CHECK(devices::ClockCard::rom(6) == 0x70);
  REQUIRE(machine.call(kSlot + 0x0b));
  REQUIRE(machine.call(kSlot + 0x08));
  CHECK(machine.line() == "12,01,31,23,59,58"); // a Monday
  machine.card.advance(3 * kSecond, kSecond);
  REQUIRE(machine.call(kSlot + 0x08));
  CHECK(machine.line() == "01,02,01,00,00,01");
}

TEST_CASE("Apple II clock card: from BASIC", "[apple2][clock_card]") {
  Machine machine("1986-07-06 09:05:30");
  REQUIRE(machine.call(kSlot));
  CHECK(machine.line() == "07,00,06,09,05,30");
  CHECK(machine.cpu.X == 17);
  CHECK(machine.cpu.A == 0x8d);
  // PR#5 gives the output back to the screen, with the character unharmed.
  machine.memory[0x36] = 0x00;
  machine.memory[0x37] = 0xc5;
  machine.memory[0x200] = 0;
  REQUIRE(machine.call(kSlot));
  CHECK(machine.memory[0x36] == 0xf0);
  CHECK(machine.memory[0x37] == 0xfd);
  CHECK(machine.memory[0x200] == 0);
}
