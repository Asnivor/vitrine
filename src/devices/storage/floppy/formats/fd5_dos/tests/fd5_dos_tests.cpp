// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/fd5_dos/fd5_dos.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string_view>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kBlock = Fd5Volume::kBlock;

// A disk as the FD-5's ROM makes it, with one file in the blocks 30, 32 and 31.
std::vector<std::uint8_t> disk() {
  std::vector<std::uint8_t> d(Fd5Volume::kSide);
  constexpr std::string_view kTable("\x28\0\0\1\0\x10\0\x80\2\0\x0D\0\0\x1D\0\0\x44\0\0\x08\0\0\x0C\0\0\x1E", 26);
  std::ranges::copy(kTable, d.begin() + 0x1C);
  const auto word = [&](std::size_t at, unsigned value) {
    d[at] = static_cast<std::uint8_t>(value);
    d[at + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  for (std::size_t block = 0; block < Fd5Volume::kBlocksOnSide; ++block) {
    word(8 * kBlock + 2 * block, block < 30 ? Fd5Volume::kSystem : Fd5Volume::kFree);
  }
  word(8 * kBlock + 60, 32);
  word(8 * kBlock + 64, 31);
  word(8 * kBlock + 62, Fd5Volume::kEnd);
  const std::size_t entry = 13 * kBlock + 64; // the second: the first is free
  constexpr std::string_view kName("\1\x80game", 6);
  std::ranges::copy(kName, d.begin() + entry);
  word(entry + 0x2F, 30);
  word(entry + 0x32, 3);
  word(entry + 0x35, 2);
  d[entry + 0x3B] = 5;
  return d;
}

std::optional<Fd5Volume> read(const std::vector<std::uint8_t>& d) {
  return read_fd5_volume([&](std::size_t block) {
    const auto from = d.begin() + static_cast<std::ptrdiff_t>(block * kBlock);
    return std::vector<std::uint8_t>(from, from + kBlock);
  });
}

} // namespace

TEST_CASE("FD-5 disks: a file's name, length and chain of blocks", "[fd5dos]") {
  auto d = disk();
  CHECK(is_fd5_disk(d));
  const auto volume = read(d);
  REQUIRE(volume.has_value());
  REQUIRE(volume->files.size() == 1);
  const auto& file = volume->files.front();
  CHECK(file.name == "game");
  CHECK(file.basic());
  CHECK(file.size == 2 * kBlock + 5);
  CHECK(volume->chain(file) == std::vector<std::size_t>{30, 32, 31});
  CHECK(volume->free_blocks() == 607);

  d[8 * kBlock + 62] = 30; // the last block leads to the first again
  d[8 * kBlock + 63] = 0;
  const auto looped = read(d);
  REQUIRE(looped.has_value());
  CHECK(looped->chain(looped->files.front()).size() == Fd5Volume::kBlocksOnSide);
}

TEST_CASE("FD-5 disks: anything else isn't one", "[fd5dos]") {
  CHECK_FALSE(is_fd5_disk({}));
  CHECK_FALSE(is_fd5_disk(std::vector<std::uint8_t>(256)));
  auto d = disk();
  d[0x1C + 5] = 9;
  CHECK_FALSE(read(d).has_value());
}
