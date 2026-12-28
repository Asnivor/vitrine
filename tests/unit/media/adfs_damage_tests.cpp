// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace media = vitrine::media;
using Bytes = std::vector<std::uint8_t>;

void put_le24(Bytes& d, std::size_t at, std::uint32_t value) {
  d[at] = static_cast<std::uint8_t>(value);
  d[at + 1] = static_cast<std::uint8_t>(value >> 8);
  d[at + 2] = static_cast<std::uint8_t>(value >> 16);
}

void put_le32(Bytes& d, std::size_t at, std::uint32_t value) {
  d[at] = static_cast<std::uint8_t>(value);
  d[at + 1] = static_cast<std::uint8_t>(value >> 8);
  d[at + 2] = static_cast<std::uint8_t>(value >> 16);
  d[at + 3] = static_cast<std::uint8_t>(value >> 24);
}

} // namespace

TEST_CASE("ADFS: a directory cut short", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("adfs-m"), {});
  image.resize(0x700);

  const auto medium = media::open_medium(image, "short.adf");
  CHECK((medium.volumes.empty() || !medium.volumes[0].files));
}

TEST_CASE("ADFS: a free-space map cut short", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("adfs-m"), {});
  image.resize(256);

  const auto medium = media::open_medium(image, "map.adf");
  CHECK((medium.volumes.empty() || !medium.volumes[0].files));
}

TEST_CASE("ADFS: a file run extends past the image", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("adfs-m"), {});
  constexpr std::size_t kRoot = 0x200;
  constexpr std::size_t kEntry = kRoot + 5;
  std::ranges::fill_n(image.begin() + static_cast<std::ptrdiff_t>(kEntry), 10, std::uint8_t{0x0D});
  std::ranges::copy(std::string_view("CUT"), image.begin() + static_cast<std::ptrdiff_t>(kEntry));
  put_le32(image, kEntry + 18, 4096);
  put_le24(image, kEntry + 22, 1100);
  image[kEntry] |= 0x80;
  image[kEntry + 2] |= 0x80;
  image[kEntry + 25] = 0x07;
  image.resize(1100 * 256 + 1000);

  const auto medium = media::open_medium(image, "cut.adf");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto& files = *medium.volumes[0].files;
    const auto entries = files.list();
    const auto cut = std::ranges::find_if(entries, [](const media::FileEntry& entry) {
      return entry.name == "CUT";
    });
    if (cut != entries.end()) {
      CHECK(cut->size == 4096);
      const auto data = files.read(*cut);
      CHECK(data.bytes.size() == 1000);
      CHECK_FALSE(data.whole());
      CHECK_FALSE((data.problem.empty() && data.bad.empty()));
    }
  }
}

TEST_CASE("ADFS: every folder slot has maximum length and place", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("adfs-m"), {});
  constexpr std::size_t kRoot = 0x200;
  for (std::size_t slot = 0; slot < 47; ++slot) {
    const std::size_t at = kRoot + 5 + slot * 26;
    std::ranges::fill_n(image.begin() + static_cast<std::ptrdiff_t>(at), 26, std::uint8_t{0xFF});
    put_le32(image, at + 18, 0xFFFFFFFF);
    put_le24(image, at + 22, 0xFFFFFF);
  }

  const auto medium = media::open_medium(image, "largest.adf");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto& files = *medium.volumes[0].files;
    const auto entries = files.list();
    CHECK(entries.size() == 47);
    for (const auto& entry : entries) {
      const auto data = files.read(entry);
      CHECK(data.bytes.empty());
      CHECK_FALSE(data.whole());
    }
  }
}

TEST_CASE("ADFS: a folder names itself as a child", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("adfs-m"), {});
  constexpr std::size_t kRoot = 0x200;
  constexpr std::size_t kEntry = kRoot + 5;
  std::ranges::fill_n(image.begin() + static_cast<std::ptrdiff_t>(kEntry), 26, std::uint8_t{0x0D});
  std::ranges::copy(std::string_view("SELF"), image.begin() + static_cast<std::ptrdiff_t>(kEntry));
  put_le32(image, kEntry + 18, 0x500);
  put_le24(image, kEntry + 22, 2);
  image[kEntry] |= 0x80;
  image[kEntry + 3] |= 0x80;
  image[kEntry + 25] = 0x0B;

  const auto medium = media::open_medium(image, "self.adf");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto& files = *medium.volumes[0].files;
    const auto entries = files.list();
    const auto self = std::ranges::find_if(entries, [](const media::FileEntry& entry) {
      return entry.folder;
    });
    if (self != entries.end()) {
      CHECK(self->where == 2);
      const auto children = files.list(&*self);
      CHECK(children.size() <= 47);
      for (const auto& child : children) {
        (void)files.read(child);
      }
    }
  }
}

TEST_CASE("ADFS: sector geometry fields are zero", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("adfs-m"), {});
  put_le24(image, 0xFC, 0);
  image[0x1FE] = 0;

  const auto medium = media::open_medium(image, "zero-geometry.adf");
  CHECK((medium.volumes.empty() || !medium.volumes[0].files));
}
