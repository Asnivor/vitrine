// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/psx/psx_card.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using devices::PsxCardFile;

namespace {

using Data = std::vector<std::uint8_t>;

Data program(std::size_t blocks) {
  Data save(blocks * 0x2000, 0x77);
  constexpr std::string_view kTitle = "SC\x11\x01";
  constexpr std::string_view kPocket = "MCX0";
  std::ranges::copy(kTitle, save.begin());
  std::ranges::copy(kPocket, save.begin() + 0x52);
  return save;
}

Data behind(std::size_t header, std::string_view beginning, const Data& rest) {
  Data file(header);
  std::ranges::copy(beginning, file.begin());
  file.insert(file.end(), rest.begin(), rest.end());
  return file;
}

std::string name_of(const Data& card) {
  return reinterpret_cast<const char*>(card.data() + 0x8A);
}

bool sums_agree(const Data& card) {
  for (std::size_t frame = 0; frame < 36; ++frame) {
    std::uint8_t sum = 0;
    for (std::size_t i = 0; i < 0x80; ++i) {
      sum = static_cast<std::uint8_t>(sum ^ card[frame * 0x80 + i]);
    }
    if (sum != 0) {
      return false;
    }
  }
  return true;
}

} // namespace

TEST_CASE("PlayStation memory card: a file goes to the first blocks", "[psxcard]") {
  const Data save = program(3);
  CHECK(devices::psx_card_file(save, save.size()) == PsxCardFile::Save);
  CHECK(devices::is_pocketstation_program(save));
  const Data card = devices::psx_card_with(save, "games/Pocket Worm (2015).bin");
  REQUIRE(card.size() == devices::kPsxCardSize);
  CHECK(sums_agree(card));
  CHECK(name_of(card) == "BISLPSP00000POCKETWO");
  CHECK(card[0x80] == 0x51);
  CHECK(card[0x86] == 0); // 6000h bytes
  CHECK(card[0x85] == 0x60);
  CHECK(card[0x88] == 1);
  CHECK(card[0x100] == 0x52);
  CHECK(card[0x180] == 0x53);
  CHECK(card[0x188] == 0xFF);
  CHECK(card[0x200] == 0xA0);
  CHECK(std::equal(save.begin(), save.end(), card.begin() + 0x2000));
  CHECK(name_of(devices::psx_card_with(save, "BISLPS-01951SYS")) == "BISLPS-01951SYS");
}

TEST_CASE("PlayStation memory card: the headers that others put in front", "[psxcard]") {
  const Data card = devices::psx_card_with(program(1), "x");
  CHECK(devices::psx_card_file(card, card.size()) == PsxCardFile::Card);
  CHECK(devices::psx_card_with(card, "") == card);

  const Data dexdrive = behind(0xF40, "123-456-STD", card);
  CHECK(devices::psx_card_file(dexdrive, dexdrive.size()) == PsxCardFile::DexDrive);
  CHECK(devices::psx_card_with(dexdrive, "") == card);
  const Data station = behind(0x40, "VgsM", card);
  CHECK(devices::psx_card_file(station, station.size()) == PsxCardFile::GameStation);
  CHECK(devices::psx_card_with(station, "") == card);

  Data entry(card.begin() + 0x80, card.begin() + 0x100);
  const Data save = program(1);
  entry.insert(entry.end(), save.begin(), save.end());
  CHECK(devices::psx_card_file(entry, entry.size()) == PsxCardFile::Entry);
  CHECK(devices::psx_card_with(entry, "") == card);
  const Data replay = behind(0x36, "BISLPSP00000X", save);
  CHECK(devices::psx_card_file(replay, replay.size()) == PsxCardFile::ActionReplay);
  CHECK(devices::psx_card_with(replay, "") == card);
}

TEST_CASE("PlayStation memory card: other files are turned away", "[psxcard]") {
  CHECK(sums_agree(devices::blank_psx_card()));
  CHECK(devices::psx_card_file(devices::blank_psx_card(), devices::kPsxCardSize) == PsxCardFile::Card);
  for (const std::size_t size : {0U, 1U, 0x53U, 0x80U, 0x81U, 0x2000U, 0x2036U, 0x2080U, 0x20000U}) {
    const Data zeros(size);
    CHECK(devices::psx_card_file(zeros, size) == PsxCardFile::None);
    CHECK(devices::psx_card_with(zeros, "x").empty());
  }
  const Data cut = behind(0x20, "123-456-STD", {});
  CHECK(devices::psx_card_file(cut, cut.size()) == PsxCardFile::None);
}
