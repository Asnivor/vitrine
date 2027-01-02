// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Game Boys with others' test programs and with cartridges (local). Their own test ROM is in tests/roms/gameboy.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kSuites = cores::testing::kLocalData / "consoles/gameboy/suites";
const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/gameboy/unpacked";
const std::filesystem::path kColorGames = cores::testing::kLocalData / "consoles/gbcolor/unpacked";

// mooneye's and SameSuite's programs end with these numbers in the registers if all is well.
bool passes(const std::string& model, const std::filesystem::path& program, bool boot_rom = true) {
  TestMachine machine("gameboy", model, {{"boot_rom", boot_rom}});
  machine.insert_file("cartridge", program);
  auto* registers = machine.session().core().service<emu::Debuggable>();
  const auto good = [&] {
    std::uint64_t bc = 0;
    std::uint64_t de = 0;
    std::uint64_t hl = 0;
    for (const auto& each : registers->registers()) {
      bc = each.name == "BC" ? each.value : bc;
      de = each.name == "DE" ? each.value : de;
      hl = each.name == "HL" ? each.value : hl;
    }
    return bc == 0x0305 && de == 0x080D && hl == 0x1522;
  };
  return machine.run_until(good, 1500);
}

std::vector<std::filesystem::path> programs(const std::filesystem::path& folder) {
  std::vector<std::filesystem::path> all;
  if (std::filesystem::exists(folder)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
      if (entry.path().extension() == ".gb") {
        all.push_back(entry.path());
      }
    }
  }
  std::ranges::sort(all);
  return all;
}

// By the end of its name, which console a program of mooneye's is for: none, all, or some.
bool is_for(std::string_view name, std::string_view model) {
  const auto dash = name.rfind('-');
  if (dash == std::string_view::npos) {
    return true;
  }
  const std::string_view consoles = name.substr(dash + 1);
  if (model == "color") {
    return consoles == "C" || consoles == "cgb" || consoles == "cgbABCDE";
  }
  return consoles == "GS" || consoles == "dmgABCmgb" || consoles == (model == "dmg" ? "dmgABC" : "mgb");
}

void run_all(const std::filesystem::path& folder, const std::string& model) {
  const auto all = programs(folder);
  if (all.empty()) {
    SKIP("Local programs are missing: " << folder.string());
  }
  for (const auto& program : all) {
    if (is_for(program.stem().string(), model)) {
      INFO(program.string());
      CHECK(passes(model, program));
    }
  }
}

} // namespace

TEST_CASE("Game Boy: mooneye's programs", "[gameboy]") {
  for (const char* model : {"dmg", "pocket", "color"}) {
    DYNAMIC_SECTION(model) { run_all(kSuites / "mooneye-test-suite/acceptance", model); }
  }
}

TEST_CASE("Game Boy: without the boot ROM, a console as that leaves it", "[gameboy]") {
  const auto folder = kSuites / "mooneye-test-suite";
  for (const auto& [model, name] :
       {std::pair{"dmg", "acceptance/boot_div-dmgABCmgb.gb"}, std::pair{"dmg", "acceptance/boot_hwio-dmgABCmgb.gb"},
        std::pair{"dmg", "acceptance/boot_regs-dmgABC.gb"}, std::pair{"pocket", "acceptance/boot_regs-mgb.gb"},
        std::pair{"color", "misc/boot_div-cgbABCDE.gb"}, std::pair{"color", "misc/boot_hwio-C.gb"},
        std::pair{"color", "misc/boot_regs-cgb.gb"}}) {
    DYNAMIC_SECTION(name) {
      if (!std::filesystem::exists(folder / name)) {
        SKIP("A local program is missing: " << name);
      }
      CHECK(passes(model, folder / name, false));
    }
  }
}

TEST_CASE("Game Boy: mooneye's programs for the Color and for the boards", "[gameboy]") {
  SECTION("the Color") { run_all(kSuites / "mooneye-test-suite/misc", "color"); }
  SECTION("the boards") { run_all(kSuites / "mooneye-test-suite/emulator-only", "dmg"); }
}

TEST_CASE("Game Boy: SameSuite's programs", "[gameboy]") {
  for (const char* part : {"apu", "dma", "interrupt", "ppu"}) {
    DYNAMIC_SECTION(part) {
      for (const auto& program : programs(kSuites / "same-suite" / part)) {
        const std::string name = program.stem().string();
        const auto dash = name.rfind('-');
        // Those for other revisions of the Color's chip.
        if (dash != std::string::npos && name.find('E', dash) == std::string::npos) {
          continue;
        }
        INFO(name);
        CHECK(passes("color", program));
      }
    }
  }
}

TEST_CASE("Game Boy: a cartridge of each board starts", "[gameboy]") {
  struct Game {
    const char* name;
    const char* model;
  };
  // none, MBC1, MBC2, MBC3 with its clock; the Color's, MBC5, MBC7, the camera, HuC1 and HuC3
  for (const Game& game :
       {Game{"alleyway", "dmg"}, Game{"tetris", "dmg"}, Game{"aretha", "dmg"}, Game{"golf", "pocket"},
        Game{"wario2", "light"}, Game{"tetrisdx", "color"}, Game{"commandm", "color"}, Game{"marioglf", "color"},
        Game{"nascchal", "color"}, Game{"gboycamg", "dmg"}, Game{"pockfam", "dmg"}, Game{"robopmon", "color"}}) {
    DYNAMIC_SECTION(game.name) {
      TestMachine machine("gameboy", game.model);
      const auto old = kGames / (std::string(game.name) + ".gb");
      machine.insert_file("cartridge",
                          std::filesystem::exists(old) ? old : kColorGames / (std::string(game.name) + ".gbc"));
      machine.run(900);
      const int lit = machine.lit_pixels();
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 8, 200);
      machine.press({"P1 A"}, 8, 200);
      machine.press({"P1 Start"}, 8, 200);
      CHECK(std::max(lit, machine.lit_pixels()) > 500);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Game Boy: a cartridge's motor is passed on", "[gameboy]") {
  // Needs no firmware: the console starts as the boot ROM leaves it.
  TestMachine machine("gameboy", "dmg", {{"boot_rom", false}});
  std::vector<std::uint8_t> rom(0x8000);
  constexpr std::array<std::uint8_t, 7> kProgram = {0x3E, 0x08,       // LD A,8
                                                    0xEA, 0x00, 0x40, // LD (4000),A
                                                    0x18, 0xFE};      // JR here
  std::ranges::copy(kProgram, rom.begin() + 0x100);
  rom[0x147] = 0x1C; // MBC5 with a motor
  const auto* vibration = machine.session().core().service<emu::Vibration>();
  REQUIRE(vibration != nullptr);
  machine.run(5);
  CHECK(vibration->motors()[0].strong == 0.0f);
  machine.insert("cartridge", rom, "motor.gb");
  machine.run(5);
  CHECK(vibration->motors()[0].strong == 1.0f);
}

TEST_CASE("Game Boy: the same after going back to a state", "[gameboy][determinism]") {
  const auto play = [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Left", "P1 A"};
  };
  SECTION("the first") {
    TestMachine machine("gameboy", "dmg");
    machine.insert_file("cartridge", kGames / "alleyway.gb");
    cores::testing::check_replay(machine, 1200, play);
  }
  SECTION("the Color") {
    TestMachine machine("gameboy", "color");
    machine.insert_file("cartridge", kColorGames / "tetrisdx.gbc");
    cores::testing::check_replay(machine, 1200, play);
  }
}

TEST_CASE("Game Boy: the Color's colours on the first one", "[gameboy]") {
  const auto colors_with = [](const char* palette) {
    TestMachine machine("gameboy", "dmg", {{"boot_rom", false}});
    auto settings = machine.session().settings();
    settings.set("palette", std::string(palette));
    settings.set("slow_lcd", false);
    machine.session().put_settings(settings);
    machine.insert_file("cartridge", std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/gameboy/gameboy.bin");
    std::set<std::uint32_t> seen;
    for (int frame = 0; frame < 340; ++frame) {
      machine.run(1);
      const auto picture = machine.picture();
      seen.insert(picture.begin(), picture.end());
    }
    return seen;
  };
  constexpr std::uint32_t kPanelLightest = 0xFFC6DE8C;
  constexpr std::uint32_t kBackgroundPink = 0xFFFF8484;
  CHECK(colors_with("panel").contains(kPanelLightest));
  const auto red = colors_with("red");
  CHECK_FALSE(red.contains(kPanelLightest));
  CHECK(red.contains(kBackgroundPink));
  CHECK(colors_with("game") == colors_with("dark_green")); // the ROM names no maker that the Color knows
}

TEST_CASE("Game Boy: Super Mario Bros. Deluxe prints its records (local)", "[gameboy][gbprinter]") {
  const auto game = kColorGames / "smbdx.gbc";
  if (!std::filesystem::exists(game)) {
    SKIP("the cartridge isn't there");
  }
  TestMachine machine("gameboy", "color", {{"boot_rom", false}, {"link", std::string("printer")}});
  machine.insert_file("cartridge", game);
  std::vector<std::pair<int, int>> sizes;
  machine.session().set_printer_picture_sink(
      [&](const emu::Printer::PrintedPicture& picture) { sizes.emplace_back(picture.width, picture.height); });
  machine.run(400);
  for (int press = 0; press < 3; ++press) {
    machine.press({"P1 Start"}, 5, 120);
  }
  for (int press = 0; press < 3; ++press) {
    machine.press({"P1 Down"}, 5, 30);
  }
  machine.press({"P1 A"}, 5, 150); // the records
  machine.press({"P1 Right"}, 5, 40);
  machine.press({"P1 A"}, 5, 150); // "Print" comes up
  machine.press({"P1 A"}, 5, 900);
  CHECK(sizes == std::vector{std::pair{160, 144}});
}
