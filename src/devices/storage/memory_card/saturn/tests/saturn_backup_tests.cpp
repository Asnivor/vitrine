// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/saturn/saturn_backup.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

using Bytes = std::vector<std::uint8_t>;

SaturnSave save(const std::string& name, std::size_t size) {
  SaturnSave out;
  out.name = name;
  out.comment = "A comment";
  out.language = 1;
  out.date = 0x721A81;
  for (std::size_t i = 0; i < size; ++i) {
    out.data.push_back(static_cast<std::uint8_t>(i * 7 + (i >> 8)));
  }
  return out;
}

} // namespace

TEST_CASE("Saturn backup memory: saves of any length go in and come out", "[saturnbackup]") {
  for (const std::size_t size : {kSaturnMemory, kSaturnCartridge}) {
    for (const std::size_t length : {1u, 26u, 27u, 58u, 59u, 4000u, 25000u}) { // about the ends of blocks
      INFO(size << " " << length);
      Bytes memory = blank_saturn_backup(size);
      const auto whole = saturn_free_bytes(memory);
      REQUIRE(add_saturn_save(memory, save("FIRST______1", 100)));
      REQUIRE(add_saturn_save(memory, save("SECOND", length)));
      auto saves = saturn_saves(memory);
      REQUIRE(saves.size() == 2);
      CHECK(saves[0].name == "FIRST______");
      CHECK(saves[1].comment == "A comment");
      CHECK(saves[1].date == 0x721A81);
      CHECK(saves[1].problem.empty());
      CHECK(saves[1].data == save("", length).data);
      delete_saturn_save(memory, saves[0]);
      rename_saturn_save(memory, saves[1], "OTHER");
      saves = saturn_saves(memory);
      REQUIRE(saves.size() == 1);
      CHECK(saves[0].name == "OTHER");
      delete_saturn_save(memory, saves[0]);
      CHECK(saturn_free_bytes(memory) == whole);
      CHECK(add_saturn_save(memory, save("ALL", whole)));
      CHECK(saturn_free_bytes(memory) == 0);
      CHECK_FALSE(add_saturn_save(memory, save("MORE", 1)));
    }
  }
}

TEST_CASE("Saturn backup memory: a damaged save says so", "[saturnbackup]") {
  Bytes memory = blank_saturn_backup(kSaturnMemory);
  REQUIRE(add_saturn_save(memory, save("ONE", 500)));
  memory[2 * 0x40 + 0x22] = 0x7F; // the number of its second block
  CHECK_FALSE(saturn_saves(memory).at(0).problem.empty());
}

TEST_CASE("Saturn backup memory: the files of other programs", "[saturnbackup]") {
  Bytes own = blank_saturn_backup(kSaturnMemory), cartridge = blank_saturn_backup(kSaturnCartridge);
  REQUIRE(add_saturn_save(own, save("OWN", 300)));
  REQUIRE(add_saturn_save(cartridge, save("CART", 40000)));

  CHECK(saturn_backups(own).size() == 1);
  CHECK(saturn_backup_with(own, kSaturnMemory) == own);
  const Bytes spaced = spaced_saturn_backup(cartridge);
  REQUIRE(saturn_backups(spaced).size() == 1);
  CHECK(saturn_backups(spaced)[0].spaced);
  CHECK(saturn_backup_with(spaced, kSaturnCartridge) == cartridge);

  Bytes both = spaced_saturn_backup(own);
  both.insert(both.end(), spaced.begin(), spaced.end());
  const auto parts = saturn_backups(both);
  REQUIRE(parts.size() == 2);
  CHECK(saturn_backup_with(both, kSaturnMemory) == own);
  CHECK(saturn_backup_with(both, kSaturnCartridge) == cartridge);
  Bytes other = blank_saturn_backup(kSaturnCartridge);
  put_saturn_backup(both, parts[1], other);
  CHECK(saturn_backup_with(both, kSaturnCartridge) == other);
  CHECK(saturn_backup_with(both, kSaturnMemory) == own);

  // from one size to another, if they fit
  CHECK(saturn_saves(saturn_backup_with(own, kSaturnCartridge)).at(0).data == save("", 300).data);
  CHECK_THROWS(saturn_backup_with(cartridge, kSaturnMemory));
  CHECK_THROWS(saturn_backup_with(Bytes(0x8000), kSaturnMemory));
  CHECK(saturn_backups(Bytes(own.begin(), own.begin() + 0x100)).empty());

  const Bytes bup = saturn_bup_of(save("SEGARALLY_1", 1234));
  const auto back = saturn_bup(bup);
  REQUIRE(back);
  CHECK(back->name == "SEGARALLY_1");
  CHECK(back->comment == "A comment");
  CHECK(back->data == save("", 1234).data);
  CHECK(saturn_saves(saturn_backup_with(bup, kSaturnMemory)).size() == 1);
  CHECK(saturn_date(0x721A81) == "1994-03-20 23:29:00");
}
