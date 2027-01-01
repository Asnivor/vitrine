// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/coleco_cartridge.h"
#include "cores/shared/coleco_pad.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::ColecoCartridge;
using cores::ColecoSpinner;
using cores::testing::TestMachine;

const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/coleco/unpacked";
const std::filesystem::path kHomebrew = cores::testing::kLocalData / "consoles/coleco_homebrew/unpacked";

// Each byte is the number of the 8K it is in, but for a cartridge's mark at `mark` and a store to `store`.
std::vector<std::uint8_t> numbered(std::size_t kilobytes, std::size_t mark, unsigned store = 0) {
  std::vector<std::uint8_t> image(kilobytes * 0x400);
  for (std::size_t index = 0; index < image.size(); ++index) {
    image[index] = static_cast<std::uint8_t>(index / 0x2000);
  }
  image[mark] = 0xAA;
  image[mark + 1] = 0x55;
  if (store != 0) {
    image[0x100] = 0x32;
    image[0x101] = static_cast<std::uint8_t>(store & 0xFF);
    image[0x102] = static_cast<std::uint8_t>(store >> 8);
  }
  return image;
}

} // namespace

TEST_CASE("ColecoVision: the Dina plays its own game without a cartridge", "[coleco]") {
  TestMachine own("coleco", "arcade");
  own.run(300);
  CHECK(own.lit_pixels() > 1000);
  int changed = 0;
  for (const char* control : {"P1 Keypad 1", "P1 B1", "P1 Right"}) {
    const auto before = own.picture();
    own.press({control}, 10, 120);
    changed = std::max(changed, own.rows_changed(before));
  }
  CHECK(changed > 40);
  TestMachine game("coleco", "arcade");
  game.insert_file("cartridge", kGames / "dkong.col");
  game.run(300);
  CHECK(game.rows_changed(own.picture()) > 40);
}

TEST_CASE("ColecoVision: the cartridges' boards are told from their contents", "[coleco]") {
  using Board = ColecoCartridge::Board;
  CHECK(ColecoCartridge::board_of(numbered(32, 0)) == Board::Plain);
  CHECK(ColecoCartridge::board_of(numbered(128, 0x1C000)) == Board::MegaCart);
  CHECK(ColecoCartridge::board_of(numbered(1024, 0xF8000)) == Board::ManyInOne);
  CHECK(ColecoCartridge::board_of(numbered(64, 0, 0xFF90)) == Board::Activision);
  CHECK(ColecoCartridge::board_of(numbered(128, 0)) == Board::SuperGame);
  CHECK_THROWS(ColecoCartridge::check({}));
}

TEST_CASE("ColecoVision: each board shows its pages", "[coleco]") {
  ColecoCartridge cartridge;
  CHECK(cartridge.read(0) == 0xFF);
  SECTION("to 32K") {
    cartridge.insert(numbered(16, 0));
    CHECK(cartridge.read(0x2000) == 1);
    CHECK(cartridge.read(0x4000) == 0xFF);
  }
  SECTION("a MegaCart") {
    cartridge.insert(numbered(128, 0x1C000));
    CHECK(cartridge.read(0) == 0xAA);
    CHECK(cartridge.read(0x2000) == 15);
    CHECK(cartridge.read(0x4000) == 0);
    CHECK(cartridge.read(0x7FC3) == 7); // the new bank's byte already
    CHECK(cartridge.read(0x4000) == 6);
    CHECK(cartridge.peek(0x7FC0) == 7); // looking changes nothing
    CHECK(cartridge.read(0x4000) == 6);
    cartridge.reset();
    CHECK(cartridge.read(0x4000) == 0);
  }
  SECTION("many in one") {
    cartridge.insert(numbered(1024, 0xF8000));
    CHECK(cartridge.read(0x2000) == 125);
    CHECK(cartridge.read(0x7FC1) == 127); // the old page's byte still
    CHECK(cartridge.read(0) == 4);
    CHECK(cartridge.read(0x6000) == 7);
  }
  SECTION("Activision's") {
    cartridge.insert(numbered(64, 0, 0xFF90));
    CHECK(cartridge.read(0x4000) == 0xAA);
    cartridge.write(0x7FB0, 0);
    CHECK(cartridge.read(0x4000) == 6);
    CHECK(cartridge.read(0x2000) == 1);
    CHECK(cartridge.read(0x7FFF) == 0xFF);
  }
  SECTION("a Super Game Cartridge") {
    cartridge.insert(numbered(128, 0));
    CHECK(cartridge.read(0x2000) == 0xAA);
    cartridge.write(0x7FFC, 5);
    cartridge.write(0x7FFE, 9);
    cartridge.write(0x7FFE, 0xAA); // there is no such page
    CHECK(cartridge.read(0x2000) == 5);
    CHECK(cartridge.read(0x6000) == 9);
  }
}

TEST_CASE("ColecoVision: what turns makes its steps, one after another", "[coleco]") {
  constexpr int kFrame = 60000;
  ColecoSpinner spinner;
  spinner.turn(-3 * ColecoSpinner::kCounts);
  spinner.begin_frame(0, kFrame, 500);
  int steps = 0;
  bool before = false;
  for (int clock = 0; clock < kFrame; ++clock) {
    spinner.run(clock);
    const bool now = spinner.interrupt(clock);
    steps += now && !before ? 1 : 0;
    before = now;
    if (now) {
      REQUIRE(spinner.on(0x7F, clock) == 0xCF);
    }
  }
  CHECK(steps == 3);
  CHECK(spinner.on(0x7F, kFrame) == 0x7F);
}

TEST_CASE("ColecoVision: the console's own title, and the games' (local)", "[coleco]") {
  for (const char* model : {"coleco", "coleco_pal"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("coleco", model);
      machine.run(120);
      CHECK(machine.lit_pixels() > 500);
    }
  }
}

TEST_CASE("ColecoVision: games of every board show something and take their keys (local)", "[coleco]") {
  for (const std::filesystem::path& game :
       {kGames / "dkong.col", kGames / "turbo.col", kGames / "zaxxon.col", kHomebrew / "mecha9.col",
        kHomebrew / "31in1.col", kHomebrew / "blackonx.col", kHomebrew / "goonies.col", kHomebrew / "uridium.col"}) {
    DYNAMIC_SECTION(game.stem().string()) {
      TestMachine machine("coleco", "coleco");
      machine.insert_file("cartridge", game);
      machine.run(900);
      machine.press({"P1 Keypad 1"}, 10, 120);
      CHECK(machine.lit_pixels() > 50);
    }
  }
}

TEST_CASE("ColecoVision: a game replays after going back to a state (local)", "[coleco][determinism]") {
  TestMachine machine("coleco", "coleco", {{"controllers", std::string("roller")}});
  machine.insert_file("cartridge", kGames / "slither.col");
  machine.run(800);
  machine.press({"P1 Keypad 1"}, 10, 60);
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    return frame % 40 < 20 ? std::vector<std::string>{"P1 Turn Left"}
                           : std::vector<std::string>{"P1 Turn Down", "P1 B1"};
  });
}

TEST_CASE("ColecoVision: a cartridge's EEPROM is kept with the power off", "[coleco]") {
  auto image = numbered(64, 0, 0xFF90);
  const std::array<std::uint8_t, 3> store = {0x32, 0xC0, 0xFF}; // LD (FFC0h),A: this one has an EEPROM
  std::ranges::copy(store, image.begin() + 0x200);
  const std::vector<std::uint8_t> erased(256, 0xFF);

  cores::CartridgeBatteries first("test");
  ColecoCartridge cartridge;
  cartridge.insert(image);
  REQUIRE(cartridge.kept().size() == erased.size());
  first.add("a", cartridge.kept(), erased);
  CHECK(cartridge.kept()[0x23] == 0xFF);
  cartridge.kept()[0x23] = 0x5A;
  const auto file = first.save_ram();

  cores::CartridgeBatteries second("test");
  ColecoCartridge again;
  again.insert(image);
  second.load_save_ram(file);
  second.add("a", again.kept(), erased);
  CHECK(again.kept()[0x23] == 0x5A);
  CHECK(again.kept()[0x24] == 0xFF);

  TestMachine machine("coleco", "coleco");
  machine.insert("cartridge", image, "eeprom.col");
  REQUIRE(machine.session().core().service<emu::SaveRam>() != nullptr);
}
