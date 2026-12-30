// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Watara Supervision with small cartridges of ours (banking, the controls, the timer's rates, a mid-frame scroll)
// and with three real games (local). Its own test ROM is in tests/roms/svision.

#include "cores/shared/tests/test_machine.h"
#include "devices/video/svision_lcd/svision_lcd.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using devices::SvisionLcd;

namespace {

const std::filesystem::path kRoms = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "roms" / "svision";
const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/svision";

// A cartridge of `size` bytes (a multiple of 16K) with `code` at CPU address `at` in its fixed last 16K, and all
// three vectors pointing to `at`.
std::vector<std::uint8_t> make_cartridge(std::size_t size, std::span<const std::uint8_t> code, std::uint16_t at) {
  std::vector<std::uint8_t> cartridge(size, 0xFF);
  const std::size_t offset = size - 0x4000 + (at - 0xC000);
  for (std::size_t index = 0; index < code.size(); ++index) {
    cartridge[offset + index] = code[index];
  }
  const auto set_vector = [&](std::size_t position, std::uint16_t value) {
    cartridge[position] = static_cast<std::uint8_t>(value & 0xFF);
    cartridge[position + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  set_vector(size - 6, at);
  set_vector(size - 4, at);
  set_vector(size - 2, at);
  return cartridge;
}

std::uint8_t peek_ram(TestMachine& machine, std::uint16_t address) { return machine.peek(address, "RAM"); }
void poke_ram(TestMachine& machine, std::uint16_t address, std::uint8_t value) {
  machine.session().core().service<emu::MemoryDomains>()->find("RAM")->poke(address, value);
}

} // namespace

TEST_CASE("Supervision: without a cartridge the screen is light grey", "[svision]") {
  TestMachine machine("svision", "");
  machine.run(3);
  const auto video = machine.session().core().video();
  REQUIRE(video.width == SvisionLcd::kWidth);
  REQUIRE(video.height == SvisionLcd::kHeight);
  for (int y = 0; y < video.height; ++y) {
    for (int x = 0; x < video.width; ++x) {
      REQUIRE(video.row(y)[static_cast<std::size_t>(x)] == SvisionLcd::kGreys[0]);
    }
  }
}

TEST_CASE("Supervision: each control sets its bit in the key register, active low", "[svision]") {
  TestMachine machine("svision", "");
  // LDA $2020; STA $0000; JMP $C000
  const std::array<std::uint8_t, 10> code = {0xAD, 0x20, 0x20, 0x8D, 0x00, 0x00, 0x4C, 0x00, 0xC0, 0xEA};
  machine.insert("cartridge", make_cartridge(0x8000, std::span(code).first(9), 0xC000), "keys.bin");
  machine.run(2);
  CHECK(peek_ram(machine, 0) == 0xFF);
  constexpr std::array<std::pair<const char*, std::uint8_t>, 8> kBits = {{{"P1 Up", 0xF7},
                                                                          {"P1 Down", 0xFB},
                                                                          {"P1 Left", 0xFD},
                                                                          {"P1 Right", 0xFE},
                                                                          {"P1 A", 0xDF},
                                                                          {"P1 B", 0xEF},
                                                                          {"P1 Select", 0xBF},
                                                                          {"P1 Start", 0x7F}}};
  auto& session = machine.session();
  for (const auto& [name, expected] : kBits) {
    const auto button = session.controller().find_button(name);
    INFO(name);
    REQUIRE(button.has_value());
    auto input = session.make_input();
    input.set_pressed(*button, true);
    session.run_frame(input);
    CHECK(peek_ram(machine, 0) == expected);
    machine.run(1);
    CHECK(peek_ram(machine, 0) == 0xFF);
  }
}

TEST_CASE("Supervision: the lower bank switches in sixteen K banks and wraps", "[svision]") {
  // LDA $0001; STA $2026; LDA $8000; STA $0000; JMP $C100
  const std::array<std::uint8_t, 16> code = {0xAD, 0x01, 0x00, 0x8D, 0x26, 0x20, 0xAD, 0x00,
                                             0x80, 0x8D, 0x00, 0x00, 0x4C, 0x00, 0xC1, 0xEA};
  {
    auto cartridge = make_cartridge(0x10000, std::span(code).first(15), 0xC100);
    cartridge[0x0000] = 0x10;
    cartridge[0x4000] = 0x21;
    cartridge[0x8000] = 0x32;
    cartridge[0xC000] = 0x43;
    TestMachine machine("svision", "");
    machine.insert("cartridge", std::move(cartridge), "banks64.bin");
    machine.run(1);
    constexpr std::array<std::uint8_t, 5> kMarkers = {0x10, 0x21, 0x32, 0x43, 0x10}; // bank 4 wraps to bank 0
    for (std::size_t bank = 0; bank < kMarkers.size(); ++bank) {
      poke_ram(machine, 1, static_cast<std::uint8_t>((bank << 5) | 0x08));
      machine.run(1);
      INFO("bank " << bank);
      CHECK(peek_ram(machine, 0) == kMarkers[bank]);
    }
  }
  {
    auto cartridge = make_cartridge(0x8000, std::span(code).first(15), 0xC100);
    cartridge[0x0000] = 0x10;
    cartridge[0x4000] = 0x21;
    TestMachine machine("svision", "");
    machine.insert("cartridge", std::move(cartridge), "banks32.bin");
    machine.run(1);
    poke_ram(machine, 1, static_cast<std::uint8_t>((1 << 5) | 0x08));
    machine.run(1);
    CHECK(peek_ram(machine, 0) == 0x21);
    poke_ram(machine, 1, static_cast<std::uint8_t>((2 << 5) | 0x08)); // wraps to bank 0
    machine.run(1);
    CHECK(peek_ram(machine, 0) == 0x10);
  }
}

TEST_CASE("Supervision: a 512K Magnum cartridge banks by register 2021h and bit 5 of 2026h", "[svision]") {
  // LDA $0002; STA $2021; LDA $0001; STA $2026; LDA $8000; STA $0000; JMP $C100
  const std::array<std::uint8_t, 21> code = {0xAD, 0x02, 0x00, 0x8D, 0x21, 0x20, 0xAD, 0x01, 0x00, 0x8D, 0x26,
                                             0x20, 0xAD, 0x00, 0x80, 0x8D, 0x00, 0x00, 0x4C, 0x00, 0xC1};
  auto cartridge = make_cartridge(0x80000, code, 0xC100);
  // Magnum bank index = low nibble of 2021h * 2 + bit 5 of 2026h.
  cartridge[7 * 0x4000] = 0x77;
  cartridge[8 * 0x4000] = 0x88;
  TestMachine machine("svision", "");
  machine.insert("cartridge", std::move(cartridge), "magnum.bin");
  machine.run(1);
  // bank 7 = nibble 3, bit 5 set
  poke_ram(machine, 2, 3);
  poke_ram(machine, 1, 0x20 | 0x08);
  machine.run(1);
  CHECK(peek_ram(machine, 0) == 0x77);
  // bank 8 = nibble 4, bit 5 clear
  poke_ram(machine, 2, 4);
  poke_ram(machine, 1, 0x08);
  machine.run(1);
  CHECK(peek_ram(machine, 0) == 0x88);
}

TEST_CASE("Supervision: the timer counts at 256 cycles a unit, or 16384 with bit 4 of the control register",
          "[svision]") {
  // start: LDA $2024; LDA $0001; STA $2026; LDA $0000; STA $2023; LDX #0; LDY #0;
  // loop: INX; BNE next; INY; next: LDA $2027; AND #1; BEQ loop;
  //       STX $0002; STY $0003; JMP start
  const std::array<std::uint8_t, 39> code = {0xAD, 0x24, 0x20, 0xAD, 0x01, 0x00, 0x8D, 0x26, 0x20, 0xAD,
                                             0x00, 0x00, 0x8D, 0x23, 0x20, 0xA2, 0x00, 0xA0, 0x00, 0xE8,
                                             0xD0, 0x01, 0xC8, 0xAD, 0x27, 0x20, 0x29, 0x01, 0xF0, 0xF5,
                                             0x8E, 0x02, 0x00, 0x8C, 0x03, 0x00, 0x4C, 0x00, 0xC0};
  TestMachine machine("svision", "");
  machine.insert("cartridge", make_cartridge(0x8000, code, 0xC000), "timer.bin");
  const auto measure = [&](std::uint8_t value, std::uint8_t bank) {
    poke_ram(machine, 0, value);
    poke_ram(machine, 1, bank);
    machine.run(1);
    return static_cast<int>(peek_ram(machine, 2)) | (static_cast<int>(peek_ram(machine, 3)) << 8);
  };
  const int zero = measure(0, 0x00); // expires at once
  INFO("zero " << zero);
  CHECK(zero == 1);
  const int slow = measure(1, 0x00);
  INFO("slow " << slow);
  CHECK(slow >= 16);
  CHECK(slow <= 21);
  const int slow4 = measure(4, 0x00);
  INFO("slow4 " << slow4);
  CHECK(slow4 >= 70);
  CHECK(slow4 <= 77);
  const int fast = measure(1, 0x10); // bit 4: 64 times as long
  INFO("fast " << fast);
  CHECK(fast >= 1160);
  CHECK(fast <= 1180);
}

TEST_CASE("Supervision: a scroll written in mid-picture shows on the lines below it", "[svision]") {
  const std::array<std::uint8_t, 42> code = {0xA9, 0xA0, 0x8D, 0x00, 0x20, 0xEA, 0xEA, 0x8D, 0x01, 0x20, 0xEA,
                                             0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xA9, 0x08, 0x8D, 0x26, 0x20, 0xA9,
                                             0xC0, 0x8D, 0x23, 0x20, 0xAD, 0x27, 0x20, 0x29, 0x01, 0xF0, 0xF9,
                                             0xA9, 0x08, 0x8D, 0x02, 0x20, 0x4C, 0x26, 0xC0, 0xEA};
  TestMachine machine("svision", "");
  machine.insert("cartridge", make_cartridge(0x8000, std::span(code).first(41), 0xC000), "split.bin");
  auto* video_ram = machine.session().core().service<emu::MemoryDomains>()->find("Video RAM");
  REQUIRE(video_ram != nullptr);
  for (std::uint64_t at = 0; at < SvisionLcd::kVideoRamSize; ++at) {
    video_ram->poke(at, 0x55); // shade 1 everywhere
  }
  for (int line = 0; line < SvisionLcd::kHeight; ++line) {
    video_ram->poke(static_cast<std::uint64_t>(line * SvisionLcd::kLineBytes + 2), 0xFF); // shade 3 two bytes across
  }
  auto settings = machine.session().settings();
  settings.set("slow_lcd", false);
  machine.session().put_settings(settings);
  machine.run(1);
  const auto video = machine.session().core().video();
  CHECK(video.row(0)[0] == SvisionLcd::kGreys[1]);
  // The scan is on its second field when the timer ends, 49,152 clocks on, and in its 40th line.
  CHECK(video.row(38)[0] == SvisionLcd::kGreys[1]);
  CHECK(video.row(42)[0] == SvisionLcd::kGreys[3]);
  CHECK(video.row(100)[0] == SvisionLcd::kGreys[3]);
  CHECK(video.row(159)[0] == SvisionLcd::kGreys[1]); // from the first field

  settings.set("slow_lcd", true);
  machine.session().put_settings(settings);
  for (std::uint64_t at = 0; at < SvisionLcd::kVideoRamSize; ++at) {
    video_ram->poke(at, 0xFF);
  }
  machine.run(1);
  const std::uint32_t on_its_way = machine.session().core().video().row(100)[8];
  CHECK((on_its_way < SvisionLcd::kGreys[1] && on_its_way > SvisionLcd::kGreys[3]));
  machine.run(10);
  CHECK(machine.session().core().video().row(100)[8] == SvisionLcd::kGreys[3]);
}

TEST_CASE("Supervision: the chip copies to the video RAM at five bytes in six clocks", "[svision]") {
  // LDA #$E0; STA $2009; LDA #$40; STA $200B; LDA #2; STA $200C; LDA #$80; STA $200D; three NOPs; STA $200D; JMP self
  const std::array<std::uint8_t, 29> code = {0xA9, 0xE0, 0x8D, 0x09, 0x20, 0xA9, 0x40, 0x8D, 0x0B, 0x20,
                                             0xA9, 0x02, 0x8D, 0x0C, 0x20, 0xA9, 0x80, 0x8D, 0x0D, 0x20,
                                             0xEA, 0xEA, 0xEA, 0x8D, 0x0D, 0x20, 0x4C, 0x1A, 0xC0};
  auto cartridge = make_cartridge(0x8000, code, 0xC000);
  for (std::size_t index = 0; index < 0x1020; ++index) {
    cartridge[0x6000 + index] = static_cast<std::uint8_t>(index * 3 + 1);
  }
  TestMachine machine("svision", "");
  machine.insert("cartridge", std::move(cartridge), "copy.bin");
  machine.run(1);
  // The second start goes on from the first, with the longest length: 4,096 bytes more.
  int wrong = 0;
  for (std::uint16_t index = 0; index < 0x1020; ++index) {
    wrong += machine.peek(index, "Video RAM") != static_cast<std::uint8_t>(index * 3 + 1) ? 1 : 0;
  }
  CHECK(wrong == 0);
  CHECK(machine.peek(0x1020, "Video RAM") == 0);
}

TEST_CASE("Supervision: the test ROM replays the same after a state saved in play", "[svision][determinism]") {
  TestMachine machine("svision", "");
  machine.insert_file("cartridge", kRoms / "svision.bin");
  cores::testing::check_replay(machine, 180, [](int frame) {
    if (frame % 60 < 4) {
      return std::vector<std::string>{"P1 Start"};
    }
    if (frame % 60 < 8) {
      return std::vector<std::string>{"P1 A", "P1 Right"};
    }
    return std::vector<std::string>{};
  });
}

TEST_CASE("Supervision: three real cartridges start and take Start (local)", "[svision][local]") {
  constexpr std::array<std::pair<const char*, const char*>, 3> kGames = {
      {{"blockbus", "blockbus/sv10001.bin"}, {"alien", "alien/sv10010.bin"}, {"climber", "climber/climber.bin"}}};
  for (const auto& [name, file] : kGames) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("svision", "");
      machine.insert_file("cartridge", kCartridges / file);
      machine.run(120);
      const auto before = machine.picture();
      CHECK(machine.lit_pixels() > 200);
      machine.press({"P1 Start"}, 8, 60);
      INFO(name);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}
