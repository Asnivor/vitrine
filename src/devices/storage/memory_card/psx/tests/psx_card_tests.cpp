// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/psx/psx_card.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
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
  for (const std::size_t size : {0U, 1U, 0x53U, 0x80U, 0x81U, 0x2000U, 0x2036U, 0x2080U, 0x4000U, 0x20000U, 0x20080U}) {
    const Data zeros(size);
    CHECK(devices::psx_card_file(zeros, size) == PsxCardFile::None);
    CHECK(devices::psx_card_with(zeros, "x").empty());
  }
  const Data cut = behind(0x20, "123-456-STD", {});
  CHECK(devices::psx_card_file(cut, cut.size()) == PsxCardFile::None);
}

TEST_CASE("PlayStation memory card: the signed kinds, and a card without its free end", "[psxcard]") {
  using namespace std::string_view_literals;
  const Data card = devices::psx_card_with(program(2), "x");
  const Data portable = behind(0x80, "\0PMV\x80"sv, card);
  CHECK(devices::psx_card_file(portable, portable.size()) == PsxCardFile::Portable);
  CHECK(devices::psx_card_with(portable, "") == card);
  CHECK(devices::psx_card_file_of(PsxCardFile::Portable, card).empty());

  Data ps3 = behind(0x84, "\0VSP\0"sv, program(2));
  constexpr std::string_view kName = "BASLUS-00594MGS";
  std::ranges::copy(kName, ps3.begin() + 0x64);
  CHECK(devices::psx_card_file(ps3, ps3.size()) == PsxCardFile::None); // no kind of save yet
  ps3[0x3C] = 1;
  CHECK(devices::psx_card_file(ps3, ps3.size()) == PsxCardFile::Ps3Save);
  const Data from = devices::psx_card_with(ps3, "other.psv");
  CHECK(name_of(from) == kName);
  CHECK(devices::psx_save_file_of(PsxCardFile::Ps3Save, kName, program(1)).empty());

  Data cut = card;
  cut.resize(3 * devices::kPsxBlock);
  CHECK(devices::psx_card_file(cut, cut.size()) == PsxCardFile::Card);
  const Data whole = devices::psx_card_with(cut, "");
  CHECK(devices::psx_saves(whole).size() == 1);
  CHECK(whole.size() == devices::kPsxCardSize);
}

TEST_CASE("PlayStation memory card: files put on, renamed and deleted", "[psxcard]") {
  Data card = devices::blank_psx_card();
  CHECK(devices::psx_free_blocks(card) == 15);
  CHECK(devices::psx_saves(card).empty());
  const auto filled = [](std::size_t size, std::uint8_t with) { return Data(size, with); };
  REQUIRE(devices::add_psx_save(card, "ONE", filled(0x2000, 1)));
  REQUIRE(devices::add_psx_save(card, "TWO", filled(0x4000, 2)));
  REQUIRE(devices::add_psx_save(card, "THREE", filled(0x2000, 3)));
  CHECK(devices::psx_free_blocks(card) == 11);
  devices::delete_psx_save(card, devices::psx_saves(card)[0]);
  CHECK(card[0x80] == 0xA1);
  REQUIRE(devices::add_psx_save(card, "FOUR", filled(0x5001, 4))); // block 1, then 5 and 6
  CHECK(sums_agree(card));

  auto saves = devices::psx_saves(card);
  REQUIRE(saves.size() == 3);
  CHECK(saves[0].name == "FOUR");
  CHECK(saves[0].blocks == Data{1, 5, 6});
  CHECK(saves[1].blocks == Data{2, 3});
  Data four = filled(0x5001, 4);
  four.resize(0x6000);
  CHECK(devices::psx_save_data(card, saves[0]) == four);
  CHECK(devices::psx_save_data(card, saves[2]) == filled(0x2000, 3));

  devices::rename_psx_save(card, saves[1], "A NAME OF MORE THAN TWENTY");
  CHECK(sums_agree(card));
  saves = devices::psx_saves(card);
  CHECK(saves[1].name == "A NAME OF MORE THAN ");
  CHECK_FALSE(devices::add_psx_save(card, "LARGE", filled(10 * 0x2000, 5)));
  CHECK(devices::psx_saves(card).size() == 3);

  // chains that lead astray
  card[2 * 0x80 + 8] = 1; // TWO's first block to itself
  CHECK_FALSE(devices::psx_saves(card)[1].problem.empty());
  card[2 * 0x80 + 8] = 13; // to one that is free
  CHECK_FALSE(devices::psx_saves(card)[1].problem.empty());
}

TEST_CASE("PlayStation memory card: written as the kinds it can be read from", "[psxcard]") {
  const Data card = devices::psx_card_with(program(3), "x");
  for (const auto kind : {PsxCardFile::Card, PsxCardFile::DexDrive, PsxCardFile::GameStation}) {
    const Data file = devices::psx_card_file_of(kind, card);
    CHECK(devices::psx_card_file(file, file.size()) == kind);
    CHECK(devices::psx_card_with(file, "") == card);
  }
  Data drive = devices::psx_card_file_of(PsxCardFile::DexDrive, card);
  CHECK(drive[0x15] == 'M');
  CHECK(drive[0x16] == 0x51);
  CHECK(drive[0x26] == 1);
  drive[0x140] = 'n'; // a comment on the first file
  const Data other = devices::psx_card_file_of(PsxCardFile::DexDrive, devices::blank_psx_card(), drive);
  CHECK(other[0x140] == 'n');
  CHECK(other[0x16] == 0xA0);

  Data save = program(2);
  const Data title = {0x82, 0x6C, 0x82, 0x85, 0x81, 0x40, 0x81, 0x7C, 0x81,
                      0x40, 0x82, 0x50, 0x81, 0x93, '!',  0x83, 0x41, 0};
  std::ranges::copy(title, save.begin() + 4);
  CHECK(devices::psx_save_title(save) == "Me - 1%!?");
  for (const auto kind : {PsxCardFile::Entry, PsxCardFile::ActionReplay, PsxCardFile::Save}) {
    const Data file = devices::psx_save_file_of(kind, "BASLUS-00594MGS", save);
    CHECK(devices::psx_card_file(file, file.size()) == kind);
    const auto loose = devices::psx_loose_save(file, "saves/BASLUS-00594MGS");
    REQUIRE(loose);
    CHECK(loose->name == "BASLUS-00594MGS");
    CHECK(loose->data == save);
  }
}
