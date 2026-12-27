// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// An ST2 file is a block of 256 bytes with "RCA2", then the number of blocks with itself, and from 64 on the page of
// each block that follows; as MAME reads it (src/mame/rca/studio2.cpp, BSD-3-Clause, Curt Coder).

#include "cores/studio2/cartridge.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::studio2 {
namespace {

constexpr std::size_t kPage = 0x100;
constexpr std::size_t kKilobyte = 0x400;
constexpr std::string_view kSt2Mark = "RCA2";
constexpr std::size_t kSt2Count = 4;
constexpr std::size_t kSt2Pages = 64;
constexpr std::size_t kSt2MostPages = 64;

bool is_st2(std::span<const std::uint8_t> image) {
  return image.size() >= kPage && std::equal(kSt2Mark.begin(), kSt2Mark.end(), image.begin(),
                                             [](char mark, std::uint8_t byte) { return byte == mark; });
}
std::size_t st2_pages(std::span<const std::uint8_t> image) {
  return std::min<std::size_t>(
      {static_cast<std::size_t>(std::max<int>(image[kSt2Count], 1) - 1), image.size() / kPage - 1, kSt2MostPages});
}
// Where a cartridge can put ROM: the console's own is below, and its memory at 0800.
bool is_free(std::size_t page) { return (page >= 0x04 && page < 0x08) || (page >= 0x0C && page < 0x10); }

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image, Socket socket) {
  if (is_st2(image)) {
    if (socket != Socket::Rca) {
      throw std::runtime_error("This is a cartridge for the RCA Studio II, which the Visicom can't run.");
    }
    const auto pages = image.subspan(kSt2Pages, st2_pages(image));
    if (std::ranges::none_of(pages, is_free)) {
      throw std::runtime_error("This ST2 file holds nothing that a cartridge could.");
    }
    return;
  }
  if (image.empty() || image.size() > 2 * kKilobyte) {
    throw std::runtime_error("This isn't a cartridge for the Studio II or its relations: they hold 2K at most.");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> image, Socket socket) {
  rom_.fill(0xFF);
  pages_.reset();
  const auto put = [this](std::span<const std::uint8_t> bytes, std::size_t address) {
    std::copy(bytes.begin(), bytes.end(), rom_.begin() + static_cast<std::ptrdiff_t>(address));
  };
  const auto claim = [this](std::size_t first_page, std::size_t count) {
    for (std::size_t page = first_page; page < first_page + count; ++page) {
      pages_.set(page);
    }
  };
  if (image.empty()) {
    return;
  }
  constexpr std::size_t kGames = 0x0400;
  constexpr std::size_t kUpper = 0x0C00;
  if (socket == Socket::Toshiba) {
    constexpr std::size_t kStart = 0x0800;
    put(image, kStart);
    claim(kStart / kPage, 2 * kKilobyte / kPage);
    return;
  }
  claim(kGames / kPage, kKilobyte / kPage); // the console's games are switched off, whatever is in their place
  if (is_st2(image)) {
    for (std::size_t block = 0; block < st2_pages(image); ++block) {
      const std::size_t page = image[kSt2Pages + block];
      if (is_free(page)) {
        put(image.subspan((block + 1) * kPage, kPage), page * kPage);
        claim(page, 1);
      }
    }
    return;
  }
  put(image.first(std::min(image.size(), kKilobyte)), kGames);
  if (image.size() > kKilobyte) {
    put(image.subspan(kKilobyte), kUpper);
    claim(kUpper / kPage, kKilobyte / kPage);
  }
}

} // namespace vitrine::cores::studio2
