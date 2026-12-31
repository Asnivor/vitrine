// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Mega-CD's graphics processor and drive by themselves, and its boot ROMs (local). Its own test ROM is in
// tests/roms/megadrive.

#include "cores/megadrive/cd_drive.h"
#include "cores/megadrive/rotation.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using namespace cores::megadrive;

namespace {

CdDrive::Nibbles checked(CdDrive::Nibbles nibbles) {
  nibbles[9] = static_cast<std::uint8_t>(~std::accumulate(nibbles.begin(), nibbles.end() - 1, 0) & 15);
  return nibbles;
}

bool adds_up(const CdDrive::Nibbles& nibbles) { return checked(nibbles) == nibbles; }

// Twenty sectors of data, each filled with its number.
devices::optical::CdImage small_disc() {
  std::vector<std::uint8_t> bytes(20 * devices::optical::kDataSectorBytes);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = static_cast<std::uint8_t>(index / devices::optical::kDataSectorBytes);
  }
  return devices::optical::CdImage::from_iso(bytes);
}

} // namespace

TEST_CASE("Mega-CD: dots go over or under those that are there", "[megacd]") {
  constexpr std::uint16_t kOld = 0x0120;
  constexpr std::uint16_t kNew = 0x3045;
  constexpr std::uint16_t kAll = 0xFFFF;
  CHECK(put_dots(kOld, kNew, kAll, 0) == 0x3045);
  CHECK(put_dots(kOld, kNew, kAll, 1) == 0x3125); // only where there was none
  CHECK(put_dots(kOld, kNew, kAll, 2) == 0x3145); // only those that aren't empty
  CHECK(put_dots(kOld, kNew, 0x00FF, 0) == 0x0145);
}

TEST_CASE("Mega-CD: a stamp is copied dot by dot", "[megacd]") {
  static std::array<std::uint16_t, Rotation::kWords> memory;
  memory.fill(0);
  // Stamp 1: each dot its column, and one more in the lines below
  for (std::size_t line = 0; line < 16; ++line) {
    for (std::size_t dot = 0; dot < 16; ++dot) {
      const std::size_t word = 0x40 + (dot >> 3) * 0x20 + line * 2 + (dot >> 2 & 1);
      memory[word] = static_cast<std::uint16_t>(memory[word] | ((dot + line) & 15) << (12 - (dot & 3) * 4));
    }
  }
  memory[0x800] = 1; // the map's first
  for (std::size_t line = 0; line < 8; ++line) {
    memory[0x1000 + line * 4 + 1] = static_cast<std::uint16_t>(line << 3);
    memory[0x1000 + line * 4 + 2] = 0x800; // a dot to the right for each
  }
  Rotation rotation(memory);
  rotation.reset();
  rotation.write(1, 0x400);
  rotation.write(2, 0);
  rotation.write(3, 0x4000);
  rotation.write(5, 16);
  rotation.write(6, 8);
  CHECK_FALSE(rotation.active());
  rotation.write(7, 0x800);
  CHECK(rotation.active());
  CHECK((rotation.read(0) & 0x8000) != 0);
  int steps = 1;
  while (!rotation.step(0) && steps < 10000) {
    ++steps;
  }
  CHECK(steps == 8 * (5 + 16 * 2 + 4));
  CHECK(rotation.read(6) == 0);
  CHECK(memory[0x8000] == 0x0123);
  CHECK(memory[0x8001] == 0x4567);
  CHECK(memory[0x8002] == 0x1234); // the second line
  CHECK(memory[0x8010] == 0x89AB); // the next character
}

TEST_CASE("Mega-CD: the drive reads the contents, seeks and plays", "[megacd]") {
  const auto disc = small_disc();
  CdDrive drive;
  drive.power_on();
  drive.command(checked({}));
  CHECK(drive.status()[0] == 11); // no disc
  CHECK(adds_up(drive.status()));
  // After a reset it is stopped, whatever it was before: the BIOS waits for that.
  drive.power_on();
  CHECK(drive.status() == CdDrive::Nibbles{0, 0, 0, 0, 0, 0, 0, 0, 0, 15});

  drive.insert(&disc, false);
  int ticks = 0;
  do {
    static_cast<void>(drive.tick());
    drive.command(checked({}));
  } while (drive.status()[0] != 4 && ++ticks < 1000);
  CHECK(drive.status()[0] == 4);

  drive.command(checked({2, 0, 0, 4}));
  CHECK(drive.status()[1] == 4);
  CHECK(drive.status()[3] == 1); // the first track
  CHECK(drive.status()[5] == 1); // and the last
  CHECK(adds_up(drive.status()));

  drive.command(checked({3, 0, 0, 0, 0, 2, 1, 0})); // from the eleventh sector
  constexpr std::size_t kHeader = 12;
  constexpr std::size_t kData = 16;
  ticks = 0;
  while (!(drive.has_sector() && drive.sector()[kHeader + 2] == 0x10) && ++ticks < 1000) {
    static_cast<void>(drive.tick());
  }
  REQUIRE(drive.has_sector());
  CHECK(drive.sector()[kHeader + 1] == 2);
  CHECK(drive.sector()[kData] == 10);
  CHECK(drive.has_subcode());

  // Before the disc's first sector there are the headers of its gap: the BIOS waits for them to turn the decoder on.
  drive.command(checked({3, 0, 0, 0, 0, 2, 0, 0}));
  ticks = 0;
  do {
    static_cast<void>(drive.tick());
  } while (!drive.has_sector() && ++ticks < 1000);
  REQUIRE(drive.has_sector());
  CHECK(drive.sector()[kHeader + 1] == 1);
  CHECK(drive.sector()[kHeader + 2] == 0x72);

  auto wrong = checked({1});
  wrong[9] ^= 1;
  drive.command(wrong);
  CHECK(drive.status()[0] == 6);
}

TEST_CASE("Mega-CD: the consoles' own screens", "[megacd]") {
  for (const char* model : {"segacd", "megacd", "megacd_jp", "segacd2", "megacd2", "megacd2_jp"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("megadrive", model);
      machine.run(600);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 8, 300); // the drive's panel
      CHECK(machine.rows_changed(before) > 50);
    }
  }
}

TEST_CASE("Mega-CD: discs start (local)", "[megacd]") {
  const auto folder = cores::testing::kLocalData / "consoles/megacd";
  for (const char* disc : {"Final Fight CD (USA).chd", "Flink (USA).chd", "Lunar - The Silver Star (USA) (RE).chd",
                           "Silpheed (USA).chd", "Sonic CD (USA) (RE125).chd"}) {
    if (!std::filesystem::exists(folder / disc))
      SKIP("tests/data/local/consoles/megacd isn't there");
    INFO(disc);
    TestMachine machine("megadrive", "segacd");
    machine.insert_file("cdrom", folder / disc);
    machine.run(900);
    machine.press({"P1 Start"}, 10);
    machine.run(900);
    // The disc's second program is there now, in place of the BIOS's own.
    std::string name;
    for (std::uint16_t address = 0x6000; address < 0x600B; ++address)
      name += static_cast<char>(machine.peek(address, "CD Program RAM"));
    CHECK(name != "MAINBOOTUSR");
    // Silpheed reads for a long time with the picture off.
    CHECK(machine.run_until([&] { return machine.lit_pixels() > 500; }, 1200));
  }
}

TEST_CASE("Mega-CD: a disc of another region is told of", "[megacd]") {
  // By the code at its start, which a header for everywhere doesn't overrule; without it, by the header.
  const auto disc = [](std::uint16_t jump, char region) {
    std::vector<std::uint8_t> bytes(20 * devices::optical::kDataSectorBytes);
    std::ranges::copy(std::string("SEGADISCSYSTEM  "), bytes.begin());
    std::ranges::copy(std::string("SEGA MEGA DRIVE "), bytes.begin() + 0x100);
    std::fill(bytes.begin() + 0x1F0, bytes.begin() + 0x200, std::uint8_t{' '});
    bytes[0x1F0] = static_cast<std::uint8_t>(region);
    bytes[0x20A] = static_cast<std::uint8_t>(jump >> 8);
    bytes[0x20B] = static_cast<std::uint8_t>(jump & 0xFF);
    return bytes;
  };
  const auto told = [](const std::string& model, const std::vector<std::uint8_t>& image) {
    TestMachine machine("megadrive", model);
    machine.insert("cdrom", image, "disc.iso");
    return machine.told();
  };
  struct Case {
    const char* model;
    std::uint16_t jump;
    char region;
    const char* wanted; // nothing where the disc starts
  };
  for (const Case& one : {Case{"megacd", 0x057A, 'U', "American"}, Case{"segacd", 0x057A, 'U', ""},
                          Case{"segacd", 0x0564, 'E', "European"}, Case{"megacd", 0x0564, 'E', ""},
                          Case{"segacd", 0, 'J', "Japanese"}, Case{"megacd_jp", 0, 'J', ""}}) {
    INFO(one.model << " " << one.region);
    const std::string message = told(one.model, disc(one.jump, one.region)); // (skips without the boot ROM)
    CHECK(message.empty() == std::string_view(one.wanted).empty());
    CHECK(message.find(one.wanted) != std::string::npos);
  }
}

TEST_CASE("Mega-CD: the backup RAM comes formatted", "[megacd]") {
  TestMachine machine("megadrive", "segacd");
  std::string name;
  for (std::uint16_t address = 0x1FE0; address < 0x1FEB; ++address)
    name += static_cast<char>(machine.peek(address, "CD Backup RAM"));
  CHECK(name == "SEGA_CD_ROM");
}

TEST_CASE("Mega-CD: its memories come from files, and go back into them", "[megacd][megacdbackup]") {
  TestMachine machine("megadrive", "segacd", {{"cd_ram", true}});
  auto& session = machine.session();
  const auto& bay = *session.core().service<emu::MediaBay>();
  const auto slots = bay.slots();
  const auto at = std::ranges::find(slots, "memory", &emu::MediaSlot::id);
  REQUIRE(at != slots.end());
  const auto memory = static_cast<std::size_t>(at - slots.begin());
  REQUIRE(slots.size() == memory + 2);
  REQUIRE(slots[memory + 1].id == "memory_cartridge");
  CHECK(bay.card(memory)->image == devices::blank_mega_cd_backup(devices::kMegaCdMemory));

  const devices::MegaCdSave save{"SONICCD____", false, std::vector<std::uint8_t>(640, 'x'), {}};
  const auto file =
      *devices::mega_cd_backup_with(devices::blank_mega_cd_backup(devices::kMegaCdMemory), std::vector{save});
  session.insert_media(memory, file, "Sonic CD.SRM");
  session.insert_media(memory + 1, file, "small.brm"); // its saves go on a card of the cartridge's size
  CHECK(bay.card(memory)->image == file);
  CHECK(devices::mega_cd_saves(bay.card(memory + 1)->image).size() == 1);
  CHECK_FALSE(bay.written(memory, 0));
  for (auto* domain : session.core().service<emu::MemoryDomains>()->domains()) {
    if (domain->name() == "CD Backup RAM") {
      domain->poke(64, 'y');
    }
  }
  const auto written = bay.written(memory, 0);
  REQUIRE(written);
  CHECK(written->extension == "srm");
  CHECK_FALSE(written->converted);
  CHECK(devices::mega_cd_saves(written->image).at(0).data[0] == 'y');
  CHECK_THROWS(session.insert_media(memory, std::vector<std::uint8_t>(8192), "empty.brm"));
}

TEST_CASE("Mega-CD: the same after going back to a state", "[megacd][determinism]") {
  TestMachine machine("megadrive", "segacd");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 200 < 6 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Down"};
  });
}
