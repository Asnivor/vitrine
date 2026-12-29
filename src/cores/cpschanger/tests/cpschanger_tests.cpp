// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CPS Changer's files, its Kabuki, and games (local). Its own test boards are in tests/roms/cpschanger.

#include "cores/cpschanger/cartridge.h"
#include "cores/cpschanger/kabuki.h"
#include "cores/cpschanger/rom_set.h"
#include "cores/shared/tests/test_machine.h"
#include "host/media/media_files.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using namespace vitrine::cores::cpschanger;
using cores::testing::TestMachine;
using Bytes = std::vector<std::uint8_t>;

namespace {

// A set of ROMs with its parent's in one archive, which the slot makes one file of. Skips the test when it isn't here.
void insert_set(TestMachine& machine, const std::string& name) {
  const auto path = cores::testing::kLocalData / "consoles/cpschanger/unpacked" / (name + ".zip");
  if (!std::filesystem::exists(path)) {
    SKIP("Local software is missing: " << path.string());
  }
  auto& bay = *machine.session().core().service<emu::MediaBay>();
  auto files = host::read_media_files(path, bay, machine.slot("cartridge"));
  REQUIRE(files.size() == 1);
  machine.insert("cartridge", std::move(files[0].data), files[0].name);
}

// Each part is full of its own number, from 1.
Bytes make_cps(Game game, std::initializer_list<std::size_t> sizes) {
  Bytes image(CpsFile::kHeadSize);
  std::ranges::copy(CpsFile::kMagic, image.begin());
  image[5] = static_cast<std::uint8_t>(game);
  std::size_t at = 16;
  std::uint8_t part = 0;
  for (const std::size_t size : sizes) {
    image[at] = static_cast<std::uint8_t>(size & 0xFF);
    image[at + 1] = static_cast<std::uint8_t>(size >> 8 & 0xFF);
    at += 4;
    image.insert(image.end(), size, ++part);
  }
  return image;
}

} // namespace

TEST_CASE("CPS Changer: a file says what is on the board", "[cpschanger]") {
  const Bytes image = make_cps(Game::FinalFight, {8, 0x8000, 3, 64});
  const CpsFile file = CpsFile::parse(image);
  CHECK(file.game == Game::FinalFight);
  CHECK(file.program.size() == 8);
  CHECK(file.sound_program.size() == 0x8000);
  CHECK(file.sound_program[0] == 2);
  CHECK(file.samples.size() == 3);
  CHECK(file.graphics.size() == 64);

  Bytes wrong = image;
  wrong[0] = 'X';
  CHECK_THROWS_AS(CpsFile::parse(wrong), std::runtime_error);
  wrong = image;
  wrong[5] = 200; // there is no such game
  CHECK_THROWS_AS(CpsFile::parse(wrong), std::runtime_error);
  wrong = image;
  wrong.pop_back();
  CHECK_THROWS_AS(CpsFile::parse(wrong), std::runtime_error);
}

TEST_CASE("CPS Changer: every number in a file has its facts", "[cpschanger]") {
  for (int game = 0; game < static_cast<int>(Game::Count); ++game) {
    const GameFacts& facts = facts_of(static_cast<Game>(game));
    CHECK((facts.key == nullptr || facts.qsound));
  }
  std::set<const devices::Cps1Video::Registers*> chips;
  for (int chip = 0; chip < static_cast<int>(Chip::Count); ++chip) {
    chips.insert(&registers_of(static_cast<Chip>(chip)));
  }
  CHECK(chips.size() == static_cast<std::size_t>(Chip::Count));
  std::set<const devices::Cps1Video::Map*> maps;
  for (int pal = 0; pal < static_cast<int>(Pal::Count); ++pal) {
    maps.insert(&map_of(static_cast<Pal>(pal)));
  }
  CHECK(maps.size() == static_cast<std::size_t>(Pal::Count));
}

TEST_CASE("CPS Changer: a Kabuki reads one ROM in two ways", "[cpschanger]") {
  // At each address the 256 bytes are 256 others, for what is run and for what is read.
  Bytes opcodes(0x8000);
  Bytes data(0x8000);
  for (const KabukiKey* const key : {&kWarriorsOfFateKey, &kSlamMastersKey}) {
    std::array<std::set<int>, 4> seen;
    for (int value = 0; value < 0x100; ++value) {
      const Bytes rom(0x8000, static_cast<std::uint8_t>(value));
      decode_kabuki(rom, *key, opcodes, data);
      seen[0].insert(opcodes[0]);
      seen[1].insert(data[0]);
      seen[2].insert(opcodes[0x7FFF]);
      seen[3].insert(data[0x7FFF]);
    }
    for (const auto& values : seen) {
      CHECK(values.size() == 0x100);
    }
    CHECK(opcodes != data);
  }
}

TEST_CASE("CPS Changer: an archive without a whole game is none", "[cpschanger]") {
  const std::vector<emu::NamedFile> files = {{"one.bin", Bytes(16)}, {"two.bin", Bytes(32)}};
  CHECK_FALSE(cps_from_set(files).has_value());
  CHECK_FALSE(cps_from_set({}).has_value());
}

TEST_CASE("CPS Changer: games start and take their controls", "[cpschanger]") {
  for (const char* const name : {"wofch", "sfzch", "sfach", "sfzbch", "ffightj", "kodj", "captcommj", "knightsj",
                                 "sf2ceja", "sf2hfj", "cworld2j", "mbomberj", "mbombrdj"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("cpschanger", "");
      insert_set(machine, name);
      machine.run(1200);
      CHECK(machine.run_until([&] { return machine.lit_pixels() > 500; }, 900)); // dark between two scenes
      const auto before = machine.picture();
      machine.press({"P1 Select"}, 8, 30); // a coin, which the two of the console don't want
      machine.press({"P1 Start"}, 8, 200);
      machine.press({"P1 Y"}, 8, 200);
      CHECK(machine.rows_changed(before) > 30);
    }
  }
}

TEST_CASE("CPS Changer: the same after going back to a state", "[cpschanger][determinism]") {
  for (const char* const name : {"ffightj", "wofch"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("cpschanger", "");
      insert_set(machine, name);
      cores::testing::check_replay(machine, 1600, [](int frame) {
        return frame % 90 < 8   ? std::vector<std::string>{"P1 Select"}
               : frame % 60 < 8 ? std::vector<std::string>{"P1 Start"}
                                : std::vector<std::string>{"P1 Right", "P1 Y"};
      });
    }
  }
}
