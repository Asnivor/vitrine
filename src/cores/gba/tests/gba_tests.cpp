// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Game Boy Advance with programs that were tried on the real one, and with its own cartridges (both local). Our own
// ROM for it is in tests/roms/gba.

#include "cores/gba/cartridge.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/cpu/arm/thumb.h"
#include "devices/storage/cartridge/game_boy_advance/gba_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::gba::Board;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/gba";
const std::filesystem::path kOurs = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/gba/gba.bin";

std::vector<std::uint8_t> cartridge(std::string_view code, std::string_view library) {
  std::vector<std::uint8_t> rom(0x1000);
  std::ranges::copy(code, rom.begin() + 0xAC);
  std::ranges::copy(library, rom.begin() + 0x800);
  return rom;
}

// The picture of a program of Julian Smolka's, whose tests write "All tests passed" in its middle.
std::vector<std::uint32_t> picture_of(const std::filesystem::path& program, int frames) {
  TestMachine machine("gba", "gba", {{"boot_rom", false}});
  machine.insert_file("cartridge", program);
  machine.run(frames);
  return machine.picture();
}

} // namespace

TEST_CASE("GBA: what a cartridge has besides its ROM", "[gba]") {
  using Save = Board::Save;
  CHECK(cores::gba::identify_board(cartridge("ATSE", "")).save == Save::kNone);
  CHECK(cores::gba::identify_board(cartridge("ATSE", "SRAM_V113")).save == Save::kSram);
  CHECK(cores::gba::identify_board(cartridge("ATSE", "SRAM_F_V102")).save == Save::kSram);
  CHECK(cores::gba::identify_board(cartridge("ATSE", "EEPROM_V124")).save == Save::kEeprom);
  CHECK(cores::gba::identify_board(cartridge("ATSE", "FLASH_V126")).save == Save::kFlash64);
  CHECK(cores::gba::identify_board(cartridge("ATSE", "FLASH512_V131")).save == Save::kFlash64);
  CHECK(cores::gba::identify_board(cartridge("ATSE", "FLASH1M_V103")).save == Save::kFlash128);
  CHECK(cores::gba::identify_board(cartridge("AXVE", "SIIRTC_V001")).clock);
  CHECK(cores::gba::identify_board(cartridge("U3IE", "")).sun);
  CHECK(cores::gba::identify_board(cartridge("KYGE", "")).tilt);
  CHECK(cores::gba::identify_board(cartridge("RZWE", "")).gyro);
  CHECK(cores::gba::identify_board(cartridge("FSME", "")).mirrors);
  CHECK_THROWS(cores::gba::check_cartridge(std::vector<std::uint8_t>(100)));
}

TEST_CASE("GBA: a cartridge is known by its header", "[gba]") {
  auto rom = cores::testing::read_file(kOurs);
  CHECK(devices::is_gba_cartridge(rom));
  CHECK_FALSE(devices::is_gba_cartridge(std::span(rom).first(100)));
  rom[0xA1] ^= 1; // the sum is wrong
  CHECK_FALSE(devices::is_gba_cartridge(rom));
}

TEST_CASE("Thumb: instructions listed", "[gba][arm]") {
  const auto list = [](std::uint16_t code, std::uint16_t next = 0) {
    return devices::thumb_disassemble(0x08000100, code, next);
  };
  CHECK(list(0x2305) == "MOV R3, #&5");
  CHECK(list(0x1C5A) == "ADD R2, R3, #1");
  CHECK(list(0x4770) == "BX LR");
  CHECK(list(0xB510) == "PUSH {R4, LR}");
  CHECK(list(0xBD10) == "POP {R4, PC}");
  CHECK(list(0x4B02) == "LDR R3, [&0800010C]");
  CHECK(list(0xD1FC) == "BNE &080000FC");
  CHECK(list(0xE7FE) == "B &08000100");
  CHECK(list(0xDF05) == "SWI &05");
  CHECK(list(0xC107) == "STMIA R1!, {R0-R2}");
  CHECK(list(0xF000, 0xF801) == "BL &08000106");
}

TEST_CASE("GBA: programs that try the processor, the memory and the saves", "[gba]") {
  const auto folder = kGames / "tests/jsmolka";
  if (!std::filesystem::exists(folder)) {
    SKIP("Not here: " << folder.string());
  }
  const auto passed = picture_of(folder / "arm.gba", 60);
  for (const char* const name : {"thumb", "memory", "nes", "unsafe", "none", "sram", "bios"}) {
    CAPTURE(name);
    CHECK(picture_of(folder / (std::string(name) + ".gba"), 60) == passed);
  }
  CHECK(picture_of(folder / "flash64.gba", 200) == passed);
  CHECK(picture_of(folder / "flash128.gba", 300) == passed);
  CHECK(picture_of(folder / "hello.gba", 60) != passed);
}

TEST_CASE("GBA: programs that measure the console", "[gba]") {
  const auto folder = kGames / "tests/alyosha";
  if (!std::filesystem::exists(folder)) {
    SKIP("Not here: " << folder.string());
  }
  const auto passed = picture_of(kGames / "tests/jsmolka/arm.gba", 60);
  int count = 0;
  std::string failed;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    if (picture_of(entry.path(), 40) == passed) {
      ++count;
    } else {
      failed += "\n" + entry.path().stem().string();
    }
  }
  INFO(failed);
  CHECK(count == 59); // the rest is in docs/gba.md
}

TEST_CASE("GBA: the same after going back to a state", "[gba][determinism]") {
  for (const char* const game : {"", "mariokrt.gba", "boktai2.gba", "korokoro.gba"}) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("gba", "gba", {{"boot_rom", false}});
      machine.insert_file("cartridge", *game == '\0' ? kOurs : kGames / game);
      cores::testing::check_replay(machine, 400, [](int frame) {
        return frame % 40 < 6 ? std::vector<std::string>{frame % 80 < 40 ? "P1 A" : "P1 Start"}
                              : std::vector<std::string>{};
      });
    }
  }
}

TEST_CASE("GBA: nothing at power-on is left from the computer's memory", "[gba]") {
  const auto fill = [](std::uint8_t value) {
    std::vector<std::vector<std::uint8_t>> blocks;
    for (std::size_t size = 16; size < 1'000'000; size *= 2) {
      blocks.insert(blocks.end(), 20, std::vector<std::uint8_t>(size, value));
    }
  };
  fill(0xA5);
  TestMachine first("gba", "gba");
  fill(0x5A);
  TestMachine second("gba", "gba");
  first.run(1);
  second.run(1);
  // The first line that differs says what was left over.
  const std::string text = first.session().dump_state_text();
  const std::string other = second.session().dump_state_text();
  const auto place = static_cast<std::size_t>(std::ranges::mismatch(text, other).in1 - text.begin());
  const std::size_t line = place == 0 ? 0 : text.rfind('\n', place - 1) + 1;
  INFO(text.substr(line, 60) << " ... at " << place - line << ": " << text.substr(place, 40) << " / "
                             << (place < other.size() ? other.substr(place, 40) : std::string()));
  CHECK((first.session().save_state() == second.session().save_state()));
}
