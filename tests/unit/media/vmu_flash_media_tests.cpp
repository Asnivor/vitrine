// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/vmu/vmu_flash.h"
#include "media/check/check.h"
#include "media/convert/convert.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::vector<std::uint8_t> dci(const std::string& name, std::uint8_t blocks) {
  devices::VmuSave save;
  save.entry[0] = 0x33;
  std::ranges::copy(name, save.entry.begin() + 4);
  save.entry[0x10] = 0x19;
  save.entry[0x11] = 0x99;
  save.entry[0x12] = 0x09;
  save.entry[0x13] = 0x09;
  save.entry[0x18] = blocks;
  save.data.assign(blocks * devices::kVmuBlock, 'x');
  return devices::vmu_dci_of(save);
}

} // namespace

TEST_CASE("Media: a Visual Memory's files are listed, taken out, put in, renamed and deleted", "[media][vmu_flash]") {
  for (const auto kind : {devices::VmuFile::Flash, devices::VmuFile::TurnedFlash}) {
    const auto medium = media::open_medium(devices::vmu_flash_as(kind, devices::blank_vmu_flash()), "card.bin");
    REQUIRE(medium.format() != nullptr);
    CHECK(medium.format()->id == "vmuflash");
    media::ImageEdit edit(medium);
    CHECK(edit.add(0, "", {"x.dci", dci("SONICADV_SYS", 10), {}, {}}) == "SONICADV_SYS.dci");
    CHECK_THROWS(edit.add(0, "", {"y.dci", dci("SONICADV_SYS", 10), {}, {}}));
    CHECK_THROWS(edit.add(0, "", {"y.dci", dci("BIG", 191), {}, {}}));
    edit.add(0, "", {"y.dci", dci("SECOND", 190), {}, {}});
    CHECK_THROWS(edit.rename(0, "SECOND.dci", "sonicadv_sys"));
    edit.rename(0, "SECOND.dci", "third.dci");
    const auto image = edit.image();
    CHECK(devices::vmu_file(image, image.size()) == kind);
    const auto changed = media::open_medium(image, "card.bin");
    const auto list = changed.volumes.at(0).files->list();
    REQUIRE(list.size() == 2);
    CHECK(list[0].date == "1999-09-09 00:00:00");
    CHECK(list[1].name == "THIRD.dci");
    const auto file = changed.volumes[0].files->read(list[0]).bytes, added = dci("SONICADV_SYS", 10);
    constexpr std::size_t kEntry = 32; // which says where on the card it is
    CHECK(std::ranges::equal(std::span(file).subspan(kEntry), std::span(added).subspan(kEntry)));
    CHECK(media::check_medium(changed).sound());
    CHECK(media::targets_for(changed).size() == 1);
  }
  const auto one = media::open_medium(dci("SAVE", 2), "save.dci");
  CHECK(one.format()->id == "dci");
  const auto* const whole = media::find_target("dcm");
  REQUIRE(whole != nullptr);
  const auto card = media::convert(one, *whole);
  CHECK(media::open_medium(card.image, "x.dcm").volumes.at(0).files->list().size() == 1);
  CHECK(media::convert(one, *media::find_target("vmsfile")).image.size() == 1024);
}
