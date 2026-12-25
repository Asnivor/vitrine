// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Commodore's dual drives on the PETs, which run their own ROMs, and the SuperPET, which loads its languages from them.
// They need the local firmware.

#include "cores/pet/media.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

namespace {

constexpr int kColumns = 80;

// Letters as they are on the keys: the business keyboard's shift gives capitals, or signs.
void type(TestMachine& pet, std::string_view text) {
  constexpr std::string_view kSigns = "\"$";
  constexpr std::string_view kKeys = "24";
  for (const char c : text) {
    if (const auto sign = kSigns.find(c); sign != std::string_view::npos) {
      pet.press_shifted("Key Left Shift", "Key " + std::string(1, kKeys[sign]));
    } else if (c >= 'a' && c <= 'z') { // (written so here where a capital is wanted)
      pet.press_shifted("Key Left Shift", "Key " + std::string(1, static_cast<char>(c - 'a' + 'A')));
    } else {
      pet.press({c == '\n' ? "Key Return" : c == ' ' ? "Key Space" : "Key " + std::string(1, c)});
    }
  }
}

// The screen, its letters all as capitals. The SuperPET's 6809 and OS-9 write ASCII, which its other characters show.
std::string screen(TestMachine& pet, bool ascii = false) {
  std::string out;
  for (int cell = 0; cell < 25 * kColumns; ++cell) {
    const int code = pet.peek(static_cast<std::uint16_t>(0x8000 + cell)) & 0x7F;
    if (ascii) {
      out += static_cast<char>(code >= 'a' && code <= 'z' ? code - 0x20 : code);
      continue;
    }
    const int letter = code & 0x3F;
    out += static_cast<char>(letter < 0x20 ? letter + 0x40 : letter);
  }
  return out;
}

bool shows(TestMachine& pet, std::string_view text, int frames, bool ascii = false) {
  const bool seen = pet.run_until([&] { return screen(pet, ascii).find(text) != std::string::npos; }, frames);
  INFO(screen(pet, ascii));
  CHECK(seen);
  return seen;
}

std::vector<std::uint8_t> blank_d64() { return std::vector<std::uint8_t>(174'848); }

} // namespace

TEST_CASE("PET: the 4040 formats a disk, saves on it and lists it, and a state replays it (local)", "[pet][drive]") {
  TestMachine pet("pet", "8032");
  pet.insert("drive_8", blank_d64(), "one.d64");
  pet.insert("drive_8b", blank_d64(), "two.d64");
  pet.run(300);
  type(pet, "HEADER \"VITRINE\",D1,I42\n");
  shows(pet, "ARE YOU SURE", 200);
  type(pet, "Y\n");
  pet.run(1500);
  cores::testing::check_replay(pet, 60, [](int) { return std::vector<std::string>{}; });
  // (a PET keeps only nine keys while BASIC waits for the drive)
  pet.run_until([&] { return screen(pet).find("READY.", screen(pet).find("SURE ?Y")) != std::string::npos; }, 5000);
  type(pet, "10 PRINT 42\nDSAVE \"ANSWER\",D1\n");
  pet.run(1500);
  type(pet, "DIRECTORY D1\n");
  shows(pet, "663 BLOCKS FREE", 1500);
  INFO(screen(pet));
  CHECK(screen(pet).find("\"VITRINE ") != std::string::npos);
  CHECK(screen(pet).find("\"ANSWER\"") != std::string::npos);

  auto* bay = pet.session().core().service<emu::MediaBay>();
  CHECK_FALSE(bay->written(pet.slot("drive_8"), 0).has_value());
  const auto written = bay->written(pet.slot("drive_8b"), 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "d64");
  const auto disk = cores::pet::read_disk(written->image, "two.d64");
  REQUIRE(disk.files.size() == 1);
  CHECK(std::string(disk.files[0].name.begin(), disk.files[0].name.begin() + 6) == "ANSWER");
}

TEST_CASE("PET: the 8050 and the 8250 read their disks (local)", "[pet][drive]") {
  const auto file = kLocalData / "onemodels/superpet/os9-systemdisk.d80";
  if (!std::filesystem::exists(file)) {
    SKIP("the local disk is missing");
  }
  for (const std::string drive : {"Automatic", "8050", "8250"}) {
    CAPTURE(drive);
    TestMachine pet("pet", "8032", {{"drive", drive}});
    pet.insert_file("drive_8", file);
    pet.run(300);
    if (drive == "8250") { // it refuses a disk of one side until it is told
      type(pet, "OPEN 1,8,15,\"I0\"\nPRINT DS$\n");
      shows(pet, "66,ILLEGAL TRACK OR SECTOR", 900);
    } else {
      type(pet, "DIRECTORY\n");
      shows(pet, "1388 BLOCKS FREE", 1500);
      CHECK(screen(pet).find("OS9 DRIVE A") != std::string::npos);
    }
  }
}

TEST_CASE("PET: the SuperPET's 6809 loads a language from disk, and the 6502 has BASIC (local)", "[pet][drive]") {
  TestMachine pet("pet", "superpet");
  shows(pet, "WATERLOO MICROSYSTEMS", 200, true);
  const auto file = kLocalData / "onemodels/superpet/waterloo-language-1.d64";
  if (std::filesystem::exists(file)) {
    pet.insert_file("drive_8b", file);
    pet.run(60);
    type(pet, "BASIC\n");
    shows(pet, "30150 BYTES FREE", 3500, true);
    type(pet, "PRINT 50-8\n");
    shows(pet, "42", 60, true);
  }
  TestMachine basic("pet", "superpet", {{"processor", std::string("6502")}});
  shows(basic, "31743 BYTES FREE", 200);
}

TEST_CASE("PET: Super-OS/9 runs in a map of nothing but RAM (local)", "[pet][drive]") {
  const auto file = kLocalData / "onemodels/superpet/os9-systemdisk.d80";
  if (!std::filesystem::exists(file)) {
    SKIP("the local disk is missing");
  }
  TestMachine pet("pet", "superpet");
  pet.insert_file("drive_8", file);
  pet.run(120);
  type(pet, "DISK/0.OS9\n");
  shows(pet, "TIME ?", 3000, true);
  type(pet, "85/12/25 12:00:00\n");
  shows(pet, "OS9:", 1500, true);
  cores::testing::check_replay(pet, 60, [](int) { return std::vector<std::string>{}; });
  type(pet, "DIR\n");
  shows(pet, "OS9BOOT", 900, true);
}

TEST_CASE("PET: the 8296 starts, with ExecuDesk's programs in ROM too (local)", "[pet]") {
  TestMachine pet("pet", "8296");
  shows(pet, "31743 BYTES FREE", 200);
  TestMachine desk("pet", "8296", {{"roms", std::string("ExecuDesk")}});
  shows(desk, "WORD PROCESSOR", 400);
}
