// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/harddisk/image/hard_disk_image.h"
#include "devices/storage/harddisk/image/image_store.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

using vitrine::devices::HardDiskImage;
using vitrine::devices::ImageStore;

namespace {

std::vector<std::uint8_t> numbered(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
  }
  return bytes;
}

void check(ImageStore& store, const std::vector<std::uint8_t>& original) {
  auto expected = original;
  const std::vector<std::uint8_t> written(5000, 0xA5); // over two page boundaries
  store.write(4000, written);
  std::copy(written.begin(), written.end(), expected.begin() + 4000);

  std::vector<std::uint8_t> all(original.size());
  store.read(0, all);
  CHECK(all == expected);
  CHECK(store.has_writes());
  CHECK(store.writes() == 1);

  // What was written, put on the original, is the image as it is now, and nothing lies past its end.
  auto patched = original;
  store.each_written([&](std::uint64_t offset, std::span<const std::uint8_t> bytes) {
    REQUIRE(offset + bytes.size() <= patched.size());
    std::copy(bytes.begin(), bytes.end(), patched.begin() + static_cast<std::ptrdiff_t>(offset));
  });
  CHECK(patched == expected);

  std::vector<std::uint8_t> past(16, 0xFF);
  store.read(original.size() - 8, past);
  CHECK(std::vector(past.begin() + 8, past.end()) == std::vector<std::uint8_t>(8, 0));
}

} // namespace

TEST_CASE("Image store: writes lie over the original, in memory", "[harddisk]") {
  const auto original = numbered(10'000); // the last page is a part of one
  ImageStore store(original);
  check(store, original);
  CHECK_FALSE(store.from_file());
}

TEST_CASE("Image store: a file is read as it is needed and never written", "[harddisk]") {
  const auto original = numbered(10'000);
  const auto path = std::filesystem::temp_directory_path() / "vitrine-image-store-test.img";
  std::ofstream(path, std::ios::binary)
      .write(reinterpret_cast<const char*>(original.data()), static_cast<std::streamsize>(original.size()));
  {
    ImageStore store(path);
    CHECK(store.from_file());
    check(store, original);
  }
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> after((std::istreambuf_iterator<char>(file)), {});
  CHECK(std::equal(after.begin(), after.end(), original.begin(), original.end(),
                   [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; }));
  file.close();
  std::filesystem::remove(path);
  CHECK_THROWS(ImageStore(path));
}

TEST_CASE("Hard disk image: 256-byte pieces return original bytes until overwritten", "[harddisk]") {
  std::vector<std::uint8_t> original(1024);
  for (std::size_t i = 0; i < original.size(); ++i) {
    original[i] = static_cast<std::uint8_t>(i + 1);
  }
  HardDiskImage image(original);

  std::array<std::uint8_t, HardDiskImage::kPiece> piece{};
  CHECK(image.read(1, piece));
  CHECK(std::ranges::equal(piece, std::span(original).subspan(256, 256)));

  std::array<std::uint8_t, HardDiskImage::kPiece> replacement{};
  replacement.fill(0xD2);
  CHECK(image.write(1, replacement));
  CHECK(image.read(1, piece));
  CHECK(piece == replacement);

  CHECK_FALSE(image.write(4, replacement)); // piece 4 would end at byte 1280
  CHECK_FALSE(image.read(4, piece));
  CHECK(image.has_writes());
}

TEST_CASE("Hard disk image: two pieces make one 512-byte SCSI block", "[harddisk]") {
  std::vector<std::uint8_t> original(1024);
  for (std::size_t i = 0; i < original.size(); ++i) {
    original[i] = static_cast<std::uint8_t>(i);
  }
  HardDiskImage image(original);

  std::array<std::uint8_t, HardDiskImage::kBlock> block{};
  image.read_block(1, block);
  CHECK(block[0] == 0); // block 1 starts at byte 512
  CHECK(block[255] == 255);
  CHECK(block[256] == 0);
  CHECK(block[511] == 255);

  block.fill(0x6B);
  image.write_block(1, block);
  std::array<std::uint8_t, HardDiskImage::kPiece> piece{};
  std::array<std::uint8_t, HardDiskImage::kPiece> expected_piece{};
  expected_piece.fill(0x6B);
  CHECK(image.read(2, piece));
  CHECK(piece == expected_piece);
  CHECK(image.read(3, piece));
  CHECK(piece == expected_piece);
}

TEST_CASE("Hard disk image: contents patches both written pieces and no original bytes", "[harddisk]") {
  const std::vector<std::uint8_t> original(1024, 0x11);
  HardDiskImage image(original);
  std::array<std::uint8_t, HardDiskImage::kPiece> first{};
  first.fill(0x22);
  std::array<std::uint8_t, HardDiskImage::kPiece> third{};
  third.fill(0x33);
  REQUIRE(image.write(0, first));
  REQUIRE(image.write(2, third));

  const auto contents = image.contents();
  CHECK(contents.size() == 1024);
  CHECK(std::vector<std::uint8_t>(contents.begin(), contents.begin() + 256) == std::vector<std::uint8_t>(256, 0x22));
  CHECK(std::vector<std::uint8_t>(contents.begin() + 256, contents.begin() + 512) ==
        std::vector<std::uint8_t>(256, 0x11));
  CHECK(std::vector<std::uint8_t>(contents.begin() + 512, contents.begin() + 768) ==
        std::vector<std::uint8_t>(256, 0x33));
  CHECK(std::vector<std::uint8_t>(contents.begin() + 768, contents.end()) == std::vector<std::uint8_t>(256, 0x11));
}

TEST_CASE("Hard disk image: savestate resumes with the written pieces restored", "[harddisk]") {
  const std::vector<std::uint8_t> original(2048, 0x10);
  HardDiskImage first(original);
  HardDiskImage restored(original);

  std::array<std::uint8_t, HardDiskImage::kPiece> first_piece{};
  first_piece.fill(0x40);
  std::array<std::uint8_t, HardDiskImage::kPiece> second_piece{};
  second_piece.fill(0x50);
  REQUIRE(first.write(1, first_piece));

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    first.sync_writes(archive);
  }
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    restored.sync_writes(archive);
  }

  REQUIRE(first.write(3, second_piece));
  REQUIRE(restored.write(3, second_piece));
  CHECK(first.contents() == restored.contents());
  CHECK(restored.contents()[256] == 0x40);
  CHECK(restored.contents()[768] == 0x50);
}

TEST_CASE("Image store: read at the image end pads all bytes beyond the end with zero", "[harddisk]") {
  const auto original = numbered(8192);
  ImageStore store(original);

  std::vector<std::uint8_t> answer(16);
  store.read(8184, answer);
  for (std::size_t i = 0; i < 8; ++i) {
    CHECK(answer[i] == original[8184 + i]);
  }
  for (std::size_t i = 8; i < answer.size(); ++i) {
    CHECK(answer[i] == 0);
  }
}
