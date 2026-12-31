// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

MegaCdSave save(const std::string& name, std::size_t size, bool guarded) {
  MegaCdSave out{name, guarded, {}, {}};
  for (std::size_t i = 0; i < size; ++i) {
    out.data.push_back(static_cast<std::uint8_t>(i * 13 + (i >> 7)));
  }
  return out;
}

} // namespace

TEST_CASE("Mega-CD backup RAM: saves go in and come out", "[megacdbackup]") {
  for (const std::size_t size : {kMegaCdMemory, kMegaCdCartridge}) {
    const auto blank = blank_mega_cd_backup(size);
    CHECK(is_mega_cd_backup(blank));
    CHECK(mega_cd_saves(blank).empty());
    CHECK(mega_cd_free_bytes(blank) == size - 3 * 64);
    const std::vector saves = {save("SONICCD____", 11 * 64, false), save("LUNAR______", 20 * 32, true),
                               save("THIRD______", 64, true)};
    const auto memory = mega_cd_backup_with(blank, saves);
    REQUIRE(memory);
    const auto back = mega_cd_saves(*memory);
    REQUIRE(back.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
      INFO(i);
      CHECK(back[i].name == saves[i].name);
      CHECK(back[i].guarded == saves[i].guarded);
      CHECK(back[i].problem.empty());
      CHECK(back[i].data == saves[i].data);
    }
    // the free blocks are right for a fourth entry in the second block of the directory
    CHECK(mega_cd_free_bytes(*memory) == size - 64 * (2 + 2 + 11 + 20 + 2));
    const auto full = save("ALL", mega_cd_free_bytes(blank), false);
    CHECK(mega_cd_backup_with(blank, std::vector{full}));
    CHECK_FALSE(mega_cd_backup_with(blank, std::vector{save("ALL", full.data.size() + 1, false)}));
  }
}

TEST_CASE("Mega-CD backup RAM: the codes put errors right, or say that they can't", "[megacdbackup]") {
  auto memory = *mega_cd_backup_with(blank_mega_cd_backup(kMegaCdMemory), std::vector{save("LUNAR______", 320, true)});
  memory[64 + 5] ^= 0xFF;       // a byte of the first block
  memory[0x1FC0 - 64 + 9] ^= 1; // and a bit of the directory
  auto back = mega_cd_saves(memory);
  REQUIRE(back.size() == 1);
  CHECK(back[0].problem.empty());
  CHECK(back[0].data == save("", 320, true).data);
  for (std::size_t i = 0; i < 40; ++i) {
    memory[64 + i] ^= 0x5A;
  }
  CHECK_FALSE(mega_cd_saves(memory).at(0).problem.empty());
}

TEST_CASE("Mega-CD backup RAM: files of other sizes", "[megacdbackup]") {
  const auto own =
      *mega_cd_backup_with(blank_mega_cd_backup(kMegaCdMemory), std::vector{save("ONE________", 640, true)});
  CHECK(mega_cd_backup_of(own, kMegaCdMemory) == own);
  const auto larger = mega_cd_backup_of(own, kMegaCdCartridge);
  CHECK(mega_cd_saves(larger).at(0).data == save("", 640, true).data);
  CHECK(mega_cd_backup_of(larger, kMegaCdMemory) == own);
  const auto big = *mega_cd_backup_with(larger, std::vector{save("BIG", 50000, false)});
  CHECK_THROWS(mega_cd_backup_of(big, kMegaCdMemory));
  CHECK_THROWS(mega_cd_backup_of(std::vector<std::uint8_t>(kMegaCdMemory), kMegaCdMemory));
  CHECK(mega_cd_name("Sonic-CD") == "SONIC_CD___");
}
