// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/mega_cd/mega_cd_backup.h"
#include "media/check/check.h"
#include "media/convert/convert.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine;

TEST_CASE("Media: a Mega-CD's saves are listed, taken out, put in, renamed and deleted", "[media][megacdbackup]") {
  const std::vector<std::uint8_t> data(640, 'x');
  const auto medium = media::open_medium(devices::blank_mega_cd_backup(devices::kMegaCdMemory), "sonic.srm");
  REQUIRE(medium.format() != nullptr);
  CHECK(medium.format()->id == "megacdbackup");

  media::ImageEdit edit(medium);
  CHECK(edit.add(0, "", {"soniccd.bin", data, {}, {}}) == "SONICCD");
  CHECK(edit.add(0, "", {"LUNAR", data, "Mega-CD save, guarded", {}}) == "LUNAR");
  CHECK_THROWS(edit.add(0, "", {"SONICCD", data, {}, {}}));
  CHECK_THROWS(edit.add(0, "", {"BIG", std::vector<std::uint8_t>(8000), {}, {}}));
  edit.rename(0, "SONICCD", "SONIC_1");
  const auto changed = media::open_medium(edit.image(), "sonic.brm");
  const auto list = changed.volumes.at(0).files->list();
  REQUIRE(list.size() == 2);
  CHECK(list[0].name == "SONIC_1");
  CHECK(list[1].kind == "Mega-CD save, guarded");
  CHECK(changed.volumes[0].files->read(list[0]).bytes == data);
  CHECK(changed.volumes[0].files->read(list[1]).bytes == data);
  CHECK(media::check_medium(changed).sound());

  const auto* const cartridge = media::find_target("mcdcart");
  REQUIRE(cartridge != nullptr);
  CHECK(media::targets_for(changed).size() == 1);
  const auto larger = media::convert(changed, *cartridge);
  CHECK(larger.image.size() == devices::kMegaCdCartridge);
  media::ImageEdit again(media::open_medium(larger.image, "cart.brm"));
  again.remove(0, "SONIC_1");
  CHECK(media::open_medium(again.image(), "cart.brm").volumes.at(0).files->list().size() == 1);
}
