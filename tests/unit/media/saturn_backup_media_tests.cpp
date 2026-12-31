// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "media/check/check.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::vector<std::uint8_t> bup(const std::string& name, std::size_t size) {
  devices::SaturnSave save;
  save.name = name;
  save.comment = "\xB6\xC5"; // kana
  save.date = 0x721A81;
  save.data.assign(size, 'x');
  return devices::saturn_bup_of(save);
}

} // namespace

TEST_CASE("Media: a Saturn's saves are listed, taken out, put in, renamed and deleted", "[media][saturnbackup]") {
  auto own = devices::spaced_saturn_backup(devices::blank_saturn_backup(devices::kSaturnMemory));
  const auto cartridge = devices::spaced_saturn_backup(devices::blank_saturn_backup(devices::kSaturnCartridge));
  own.insert(own.end(), cartridge.begin(), cartridge.end());
  const auto medium = media::open_medium(own, "both.sav");
  REQUIRE(medium.format() != nullptr);
  CHECK(medium.format()->id == "satbackup");
  REQUIRE(medium.volumes.size() == 2);

  media::ImageEdit edit(medium);
  edit.add(0, "", {"whatever.bup", bup("SEGARALLY_1", 3000), {}, {}});
  edit.add(1, "", {"whatever.bup", bup("BIG", 60000), {}, {}});
  CHECK_THROWS(edit.add(0, "", {"BIG.BUP", bup("BIG", 60000), {}, {}}));
  CHECK_THROWS(edit.add(0, "", {"again.bup", bup("SEGARALLY_1", 10), {}, {}}));
  edit.rename(1, "BIG.bup", "BIGGER.bup");

  const auto changed = media::open_medium(edit.image(), "both.sav");
  const auto first = changed.volumes.at(0).files->list(), second = changed.volumes.at(1).files->list();
  REQUIRE(first.size() == 1);
  CHECK(first[0].name == "SEGARALLY_1.bup");
  CHECK(first[0].comment == "\xEF\xBD\xB6\xEF\xBE\x85");
  CHECK(first[0].date == "1994-03-20 23:29:00");
  CHECK(changed.volumes[0].files->read(first[0]).bytes == bup("SEGARALLY_1", 3000));
  REQUIRE(second.size() == 1);
  CHECK(second[0].name == "BIGGER.bup");
  CHECK(media::check_medium(changed).sound());

  media::ImageEdit again(changed);
  again.remove(0, "SEGARALLY_1.bup");
  CHECK(media::open_medium(again.image(), "both.sav").volumes.at(0).files->list().empty());

  // to other programs' files
  const auto* const own_target = media::find_target("bkr");
  const auto* const cart_target = media::find_target("bcr");
  REQUIRE(own_target != nullptr);
  REQUIRE(cart_target != nullptr);
  const auto converted = media::convert(changed, *own_target);
  CHECK(converted.image.size() == devices::kSaturnMemory);
  CHECK(converted.losses.size() == 1);
  CHECK(media::open_medium(converted.image, "x.bkr").volumes.at(0).files->list().size() == 1);
  const auto single = media::open_medium(bup("ONE", 99), "one.bup");
  CHECK(single.format()->id == "satsave");
  CHECK(media::convert(single, *cart_target).image.size() == devices::kSaturnCartridge);
}
