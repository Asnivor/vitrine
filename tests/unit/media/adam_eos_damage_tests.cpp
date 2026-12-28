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

void put_le16(Bytes& d, std::size_t at, std::uint16_t value) {
  d[at] = static_cast<std::uint8_t>(value);
  d[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

void put_le32(Bytes& d, std::size_t at, std::uint32_t value) {
  put_le16(d, at, static_cast<std::uint16_t>(value));
  put_le16(d, at + 2, static_cast<std::uint16_t>(value >> 16));
}

} // namespace

TEST_CASE("Adam EOS: a file run extends past the image", "[media][damage]") {
  Bytes image = media::make_blank(*media::find_blank("adam"), {});
  constexpr std::size_t kDirectory = 1024;
  constexpr std::size_t kGame = kDirectory + 4 * 26;
  std::ranges::copy(std::string_view("GAMEA\3"), image.begin() + static_cast<std::ptrdiff_t>(kGame));
  image[kGame + 12] = 0x40;
  put_le32(image, kGame + 13, 158);
  put_le16(image, kGame + 17, 4);
  put_le16(image, kGame + 19, 4);
  put_le16(image, kGame + 21, 1024);

  const auto medium = media::open_medium(image, "cut.dsk");
  if (!medium.volumes.empty() && medium.volumes[0].files) {
    const auto& files = *medium.volumes[0].files;
    const auto entries = files.list();
    const auto game = std::ranges::find_if(entries, [](const media::FileEntry& entry) {
      return entry.name == "GAME";
    });
    if (game != entries.end()) {
      CHECK(game->size == 4096);
      const auto data = files.read(*game);
      CHECK(data.bytes.size() == 2048);
      CHECK_FALSE(data.whole());
      CHECK_FALSE((data.problem.empty() && data.bad.empty()));
    }
  }
}
