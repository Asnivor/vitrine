// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/check.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

Bytes numbers(std::size_t size, std::uint8_t seed) {
  Bytes d(size);
  for (std::size_t i = 0; i < size; ++i) {
    d[i] = static_cast<std::uint8_t>(i * 7 + i / 251 + seed);
  }
  return d;
}

media::CheckReport check(const Bytes& image, std::string_view name) {
  const auto medium = media::open_medium(image, std::string(name));
  return media::check_medium(medium);
}

void check_file(const media::Medium& medium, std::string_view path, const Bytes& expected) {
  const auto file = media::find_file(*medium.volumes[0].files, path);
  REQUIRE(file);
  const auto read = medium.volumes[0].files->read(*file);
  REQUIRE(read.whole());
  CHECK(read.bytes == expected);
}

void exercise(bool d_format) {
  const std::string name = d_format ? "disk.adf" : "disk.adl";
  Bytes image = media::make_blank(*media::find_blank(d_format ? "adfs-d" : "adfs-l"), {});
  media::ImageEdit edit(media::open_medium(image, name));
  REQUIRE(edit.medium().volumes[0].files);
  CHECK(edit.medium().volumes[0].files->can_change());
  CHECK(edit.medium().volumes[0].files->has_folders());

  const Bytes one = numbers(300, 1);
  const Bytes two = numbers(700, 2);
  const auto one_name =
      edit.add(0, "", {"one", one, d_format ? "Text" : "load &2000, run &3000", d_format ? "1990-01-01 00:00:00" : ""});
  image = edit.image();
  CHECK(check(image, name).volumes[0].faults.empty());
  check_file(media::open_medium(image, name), one_name, one);

  (void)edit.add(0, "", {"two", two, d_format ? "Data" : "load &4000, run &5000", {}});
  image = edit.image();
  const auto report = check(image, name);
  CHECK(report.volumes[0].faults.empty());
  check_file(media::open_medium(image, name), "two", two);

  edit.remove(0, "one");
  image = edit.image();
  CHECK(check(image, name).volumes[0].faults.empty());
  check_file(media::open_medium(image, name), "two", two);

  const Bytes large = numbers(70000, 3);
  (void)edit.add(0, "", {"larger", large, d_format ? "Text" : "load &6000, run &7000", {}});
  image = edit.image();
  CHECK(check(image, name).volumes[0].faults.empty());
  check_file(media::open_medium(image, name), "larger", large);

  const auto renamed = edit.rename(0, "two", "renamed");
  image = edit.image();
  CHECK(renamed == "renamed");
  CHECK(check(image, name).volumes[0].faults.empty());
  check_file(media::open_medium(image, name), "renamed", two);

  const auto folder = edit.make_folder(0, "", "work");
  (void)edit.add(0, folder, {"inside", {1, 2, 3}, d_format ? "Text" : "", {}});
  image = edit.image();
  CHECK(check(image, name).volumes[0].faults.empty());
  check_file(media::open_medium(image, name), "work/inside", Bytes{1, 2, 3});

  CHECK_THROWS(edit.remove(0, "work"));
  edit.remove(0, "work/inside");
  edit.remove(0, "work");
  image = edit.image();
  CHECK(check(image, name).volumes[0].faults.empty());

  int more = 0;
  try {
    for (; more < 1000; ++more) {
      (void)edit.add(
          0, "", {std::string("f") + std::to_string(more), numbers(20000, static_cast<std::uint8_t>(more)), {}, {}});
    }
  } catch (const std::runtime_error&) {
  }
  CHECK(more > 0);
  CHECK(more < 1000);
  image = edit.image();
  CHECK(check(image, name).volumes[0].faults.empty());
  const auto medium = media::open_medium(image, name);
  const auto free = medium.volumes[0].files->free_bytes();
  REQUIRE(free);
  CHECK(*free < 40000);
}

} // namespace

TEST_CASE("ADFS edit: old L and D maps", "[media][adfs-edit]") {
  exercise(false);
  exercise(true);
}
