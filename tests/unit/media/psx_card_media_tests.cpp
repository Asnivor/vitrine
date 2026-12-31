// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/psx/psx_card.h"
#include "media/check/check.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"
#include "media/preview/picture.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
namespace devices = vitrine::devices;
using Bytes = std::vector<std::uint8_t>;
using devices::PsxCardFile;

Bytes save(std::size_t blocks, std::uint8_t with) {
  Bytes bytes(blocks * devices::kPsxBlock, with);
  constexpr std::string_view kStart = "SC\x11\x01Title ";
  std::ranges::copy(kStart, bytes.begin());
  bytes[10] = with;
  bytes[11] = 0;
  return bytes;
}

media::NewFile file(std::string name, Bytes bytes) { return {std::move(name), std::move(bytes), {}, {}}; }

std::vector<std::string> names(const media::Medium& medium) {
  std::vector<std::string> out;
  for (const auto& entry : medium.volumes.at(0).files->list()) {
    out.push_back(entry.name);
  }
  return out;
}

} // namespace

TEST_CASE("PlayStation card in the media tool: files go on, get names and come off", "[media][edit][psxcard]") {
  const Bytes blank = media::make_blank(*media::find_blank("psx-card"), {});
  for (const auto kind : {PsxCardFile::Card, PsxCardFile::DexDrive, PsxCardFile::GameStation}) {
    media::ImageEdit edit(media::open_medium(devices::psx_card_file_of(kind, blank), "card"));
    REQUIRE(edit.can_change(0));
    CHECK(edit.medium().volumes[0].files->free_bytes() == 15 * devices::kPsxBlock);
    CHECK(edit.add(0, "", file("BASLUS-00594MGS", save(1, 'a'))) == "BASLUS-00594MGS");
    // one with a name of its own round it, and one that has none
    CHECK(
        edit.add(0, "", file("x.mcs", devices::psx_save_file_of(PsxCardFile::Entry, "BESLES-01234AB", save(3, 'b')))) ==
        "BESLES-01234AB");
    CHECK(edit.add(0, "", file("My game.bin", save(1, 'c'))) == "BISLPS-00000MYGAME");
    CHECK_THROWS_AS(edit.add(0, "", file("BASLUS-00594MGS", save(1, 'd'))), std::runtime_error);
    CHECK_THROWS_AS(edit.add(0, "", file("read.me", Bytes(100))), std::runtime_error);
    CHECK_THROWS_AS(edit.add(0, "", file("BASLUS-00001", save(11, 'e'))), std::runtime_error);
    edit.remove(0, "BASLUS-00594MGS");
    CHECK(edit.rename(0, "BESLES-01234AB", "BESLES-01234CD") == "BESLES-01234CD");
    CHECK(edit.undo_name() != "");

    const auto image = edit.image();
    CHECK(devices::psx_card_file(image, image.size()) == kind);
    const auto again = media::open_medium(image, "card");
    CHECK(names(again) == std::vector<std::string>{"BESLES-01234CD", "BISLPS-00000MYGAME"});
    const auto& files = *again.volumes[0].files;
    CHECK(files.list()[0].comment == "Title b");
    CHECK(files.read(files.list()[0]).bytes == save(3, 'b'));
  }
}

TEST_CASE("PlayStation card in the media tool: every kind to every other", "[media][convert][psxcard]") {
  Bytes card = devices::blank_psx_card();
  REQUIRE(devices::add_psx_save(card, "BASLUS-00594MGS", save(2, 'a')));
  for (const auto from : {PsxCardFile::Card, PsxCardFile::DexDrive, PsxCardFile::GameStation}) {
    const auto medium = media::open_medium(devices::psx_card_file_of(from, card), "card");
    const auto targets = media::targets_for(medium);
    CHECK(targets.size() == 2);
    for (const auto* target : targets) {
      const auto to = media::convert(medium, *target);
      CHECK(to.losses.empty());
      CHECK(devices::psx_card_with(to.image, "") == card);
    }
    CHECK_THROWS_AS(media::convert(medium, *media::find_target("mcs")), std::runtime_error);
    CHECK_THROWS_AS(media::convert(medium, *media::find_target("edsk")), std::runtime_error);
  }
  const auto single =
      media::open_medium(devices::psx_save_file_of(PsxCardFile::Entry, "BASLUS-00594MGS", save(2, 'a')), "x.mcs");
  REQUIRE(single.format() != nullptr);
  CHECK(single.format()->id == "psxsave");
  CHECK(names(single) == std::vector<std::string>{"BASLUS-00594MGS"});
  for (const auto* target : media::targets_for(single)) {
    CHECK(devices::psx_card_with(media::convert(single, *target).image, "") == card);
  }

  // the PSP's is read, and can be converted, but not changed
  Bytes signed_card(0x80);
  constexpr std::string_view kMark("\0PMV", 4);
  std::ranges::copy(kMark, signed_card.begin());
  signed_card.insert(signed_card.end(), card.begin(), card.end());
  const auto portable = media::open_medium(signed_card, "SCEVMC0.VMP");
  CHECK(names(portable) == std::vector<std::string>{"BASLUS-00594MGS"});
  CHECK_THROWS_AS(media::ImageEdit(portable), std::runtime_error);
  CHECK(media::convert(portable, *media::find_target("mcr")).image == card);
}

TEST_CASE("PlayStation card in the media tool: a directory put right, and an icon", "[media][check][psxcard]") {
  Bytes card = devices::blank_psx_card();
  REQUIRE(devices::add_psx_save(card, "BASLUS-00594MGS", save(1, 'a')));
  CHECK(media::check_medium(media::open_medium(card, "card.mcr")).sound());
  card[5 * 0x80] = 0x52;  // a middle without a file
  card[0x80 + 0x30] ^= 1; // a wrong sum
  const auto medium = media::open_medium(card, "card.mcr");
  CHECK(media::check_medium(medium).volumes.at(0).faults.size() == 2);
  const auto repaired = media::repair_medium(medium);
  CHECK(repaired.left.sound());
  CHECK(media::open_medium(repaired.image, "card.mcr").volumes.at(0).files->free_bytes() == 14 * devices::kPsxBlock);

  Bytes icon = save(1, 0);
  icon[0x60 + 2] = 0x1F; // colour 1: red
  icon[0x80] = 0x10;     // the second dot
  const auto kinds = media::pictures(icon, {});
  REQUIRE(kinds.size() == 1);
  const auto picture = kinds[0].draw();
  CHECK(picture.width == 16);
  CHECK(picture.rgba[0] == 0xFF000000u);
  CHECK(picture.rgba[1] == 0xFF0000FFu);
}
