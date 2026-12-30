// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The card with a small program of its own in place of Luxor's firmware: it waits for a byte from the machine and
// gives back its complement, and its NMI (the bus's command 1) raises a status bit.

#include "devices/storage/drives/luxor_55_21046/luxor_55_21046.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

using vitrine::devices::Luxor5521046;

namespace {

constexpr std::int64_t kHostHz = 3'000'000;
constexpr std::uint8_t kAddressOf830 = 45;
constexpr std::uint8_t kIdle = 0x01; // in the status

std::vector<std::uint8_t> echo_rom() {
  constexpr std::array<std::uint8_t, 17> kProgram = {0x3E, 0x01,  // LD A,1
                                                     0xD3, 0x2C,  // OUT (2C),A    let busy go
                                                     0xDB, 0x58,  // IN A,(58)     bit 0: not busy
                                                     0x1F,        // RRA
                                                     0x38, 0xFB,  // JR C,-3       until the machine has sent something
                                                     0xDB, 0x0C,  // IN A,(0C)
                                                     0xEE, 0xFF,  // XOR FF
                                                     0xD3, 0x1C,  // OUT (1C),A
                                                     0x18, 0xF3}; // JR back
  constexpr std::array<std::uint8_t, 6> kNmi = {0x3E, 0x41, 0xD3, 0x2C, 0xED, 0x45};
  constexpr std::ptrdiff_t kNmiAddress = 0x66;
  std::vector<std::uint8_t> rom(Luxor5521046::kRomBytes, 0);
  std::copy(kProgram.begin(), kProgram.end(), rom.begin());
  std::copy(kNmi.begin(), kNmi.end(), rom.begin() + kNmiAddress);
  return rom;
}

} // namespace

TEST_CASE("Luxor 55 21046 answers its own address only and hands bytes over", "[abc80][abc800][luxor_55_21046]") {
  Luxor5521046 card(Luxor5521046::Unit::Abc830, echo_rom(), kHostHz);
  std::int64_t time = 1000;
  card.run_to(time);
  CHECK(card.bus_status() == 0xFF);
  card.bus_select(kAddressOf830 - 1); // the ABC 832's
  CHECK(card.bus_status() == 0xFF);
  card.bus_select(kAddressOf830);
  CHECK((card.bus_status() & kIdle) != 0);

  card.bus_output(0x5A);
  CHECK((card.bus_status() & kIdle) == 0);
  time += 1000;
  card.run_to(time);
  CHECK((card.bus_status() & kIdle) != 0);
  CHECK(card.bus_input() == 0xA5);
  time += 1000;
  card.run_to(time); // the card takes the read for another byte sent, and lets busy go again

  const std::uint8_t before = card.bus_status();
  card.bus_command1();
  time += 1000;
  card.run_to(time);
  CHECK((card.bus_status() ^ before) == 0x40);
}

TEST_CASE("Luxor 55 21046 comes back from a state in the middle of its program", "[abc80][abc800][luxor_55_21046]") {
  Luxor5521046 card(Luxor5521046::Unit::Abc832, echo_rom(), kHostHz);
  constexpr std::uint8_t kAddressOf832 = 44;
  card.run_to(777);
  card.bus_select(kAddressOf832);
  card.bus_output(0x0F);
  card.run_to(790);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  card.sync_state(writer);

  Luxor5521046 other(Luxor5521046::Unit::Abc832, echo_rom(), kHostHz);
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.sync_state(reader);
  for (Luxor5521046* each : {&card, &other}) {
    each->run_to(2000);
    CHECK(each->selected());
    CHECK(each->bus_input() == 0xF0);
  }
  CHECK(card.program_counter() == other.program_counter());
}

TEST_CASE("Luxor 55 21046 needs an 8K ROM", "[abc80][abc800][luxor_55_21046]") {
  CHECK_THROWS_AS(Luxor5521046(Luxor5521046::Unit::Abc838, std::vector<std::uint8_t>(0x1000), kHostHz),
                  std::invalid_argument);
}

TEST_CASE("Luxor 55 21046 status NMI sets only its data bits", "[abc80][abc800][luxor_55_21046]") {
  Luxor5521046 card(Luxor5521046::Unit::Abc832, echo_rom(), kHostHz);
  constexpr std::uint8_t kAddressOf832 = 44;
  card.run_to(1000);
  card.bus_select(kAddressOf832);

  // The status latch accepts 0xCE as data and busy is inactive in this echo ROM state.
  card.bus_command1();
  card.run_to(2000);
  CHECK((card.bus_status() & kIdle) != 0);
  card.run_to(3000);
  CHECK(card.bus_status() == 0x8F); // 0x41 is masked to 0x40, and 0x30 present is inverted
}

TEST_CASE("Luxor 55 21046 bus output and input keep the busy latch until the card reads",
          "[abc80][abc800][luxor_55_21046]") {
  Luxor5521046 card(Luxor5521046::Unit::Abc830, echo_rom(), kHostHz);
  card.bus_select(kAddressOf830);

  card.bus_output(0x5A);
  CHECK(card.bus_status() == 0xCE); // present, status release cleared, and busy set
  CHECK(card.bus_input() == 0x00);
  CHECK(card.bus_status() == 0xCE);
}

TEST_CASE("Luxor 55 21046 restoration continues an in-flight echo", "[abc80][abc800][luxor_55_21046]") {
  Luxor5521046 card(Luxor5521046::Unit::Abc830, echo_rom(), kHostHz);
  constexpr std::uint8_t kAddressOf830 = 45;
  card.bus_select(kAddressOf830);
  card.bus_output(0x33);
  card.run_to(777);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  card.sync_state(writer);

  Luxor5521046 other(Luxor5521046::Unit::Abc830, echo_rom(), kHostHz);
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.sync_state(reader);

  card.run_to(2000);
  other.run_to(2000);
  CHECK(card.bus_input() == 0xCC);
  CHECK(other.bus_input() == 0xCC);
  CHECK(card.program_counter() == other.program_counter());
}
