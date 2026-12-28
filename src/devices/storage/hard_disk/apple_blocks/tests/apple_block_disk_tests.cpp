// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/apple_blocks/block_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::size_t kBlocks = 4;

std::vector<std::uint8_t> two_img(bool protected_disk) {
  constexpr std::uint32_t kLength = 4U * 512U;
  std::vector<std::uint8_t> file(64 + kLength);
  file[0] = '2';
  file[1] = 'I';
  file[2] = 'M';
  file[3] = 'G';
  file[12] = 1; // 2MG ProDOS block order
  if (protected_disk) {
    file[16] = 0;
    file[17] = 0;
    file[18] = 0;
    file[19] = 0x80; // bit 31 in the 32-bit 2MG flags field
  }
  file[20] = static_cast<std::uint8_t>(kBlocks);
  file[24] = 64;
  file[28] = static_cast<std::uint8_t>(kLength);
  file[29] = static_cast<std::uint8_t>(kLength >> 8);
  file[30] = static_cast<std::uint8_t>(kLength >> 16);
  file[31] = static_cast<std::uint8_t>(kLength >> 24);
  for (std::size_t at = 64; at < file.size(); ++at) {
    file[at] = static_cast<std::uint8_t>((at - 64) & 0xFF);
  }
  return file;
}

} // namespace

TEST_CASE("Apple block disk: bare blocks read and write at both ends", "[apple_block_disk]") {
  std::vector<std::uint8_t> bytes(kBlocks * AppleBlockDisk::kBlock);
  for (std::size_t at = 0; at < bytes.size(); ++at) {
    bytes[at] = static_cast<std::uint8_t>(at);
  }
  AppleBlockDisk disk = AppleBlockDisk::load(std::move(bytes), ".hdv");

  CHECK(disk.blocks() == kBlocks);
  CHECK(disk.block(0)[0] == 0);
  CHECK(disk.block(kBlocks - 1)[511] == 0xFF);

  std::array<std::uint8_t, AppleBlockDisk::kBlock> written{};
  written.fill(0xA5);
  disk.write(0, written);
  disk.write(kBlocks - 1, written);
  CHECK(disk.block(0)[511] == 0xA5);
  CHECK(disk.block(kBlocks - 1)[0] == 0xA5);

  REQUIRE(disk.written());
}

TEST_CASE("Apple block disk: 2MG blocks, protection and state replay", "[apple_block_disk]") {
  SECTION("2MG data and write protection") {
    AppleBlockDisk disk = AppleBlockDisk::load(two_img(true), ".2mg");
    CHECK(disk.blocks() == kBlocks);
    CHECK(disk.write_protected());
    CHECK(disk.block(0)[0] == 0);
    CHECK(disk.block(kBlocks - 1)[511] == 0xFF);
  }
  SECTION("a saved write survives reload") {
    AppleBlockDisk first = AppleBlockDisk::load(std::vector<std::uint8_t>(kBlocks * AppleBlockDisk::kBlock), ".hdv");
    std::array<std::uint8_t, AppleBlockDisk::kBlock> data{};
    data.fill(0x3C);
    first.write(2, data);

    std::vector<std::byte> state;
    auto writer = emu::StateArchive::writer(state);
    first.sync_state(writer);
    writer.finish();

    data.fill(0xD7);
    first.write(2, data);
    AppleBlockDisk second = AppleBlockDisk::load(std::vector<std::uint8_t>(kBlocks * AppleBlockDisk::kBlock), ".hdv");
    auto reader = emu::StateArchive::reader(state);
    second.sync_state(reader);
    reader.finish();

    CHECK(second.block(2)[511] == 0x3C);
  }
}

TEST_CASE("Apple bare block disk cuts after every first block byte", "[apple_block_disk][damage]") {
  std::vector<std::uint8_t> image(512);
  for (std::size_t at = 0; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at);
  }

  for (std::size_t length = 0; length < 512; ++length) {
    CHECK_THROWS_AS(AppleBlockDisk::load(std::vector<std::uint8_t>(image.begin(), image.begin() + length), ".hdv"),
                    std::runtime_error);
  }
  AppleBlockDisk disk = AppleBlockDisk::load(image, ".hdv");
  CHECK(disk.blocks() == 1);
  CHECK(disk.block(0)[0] == 0);
  CHECK(disk.block(0)[511] == 0xFF);
}

TEST_CASE("Apple 2MG cuts in every header field", "[apple_block_disk][damage]") {
  std::vector<std::uint8_t> image = two_img(false);
  for (std::size_t length = 0; length < 64; ++length) {
    CHECK_THROWS_AS(AppleBlockDisk::load(std::vector<std::uint8_t>(image.begin(), image.begin() + length), ".2mg"),
                    std::runtime_error);
  }

  AppleBlockDisk disk = AppleBlockDisk::load(image, ".2mg");
  CHECK(disk.blocks() == kBlocks);
  CHECK(disk.block(0)[0] == 0);
  CHECK(disk.block(kBlocks - 1)[511] == 0xFF);
}

TEST_CASE("Apple 2MG largest and impossible offsets are refused", "[apple_block_disk][damage]") {
  std::vector<std::uint8_t> image = two_img(false);
  image[12] = 3;
  CHECK_THROWS_AS(AppleBlockDisk::load(image, ".2mg"), std::runtime_error);

  image = two_img(false);
  image[24] = 0xFF;
  image[25] = 0xFF;
  image[26] = 0xFF;
  image[27] = 0xFF;
  CHECK_THROWS_AS(AppleBlockDisk::load(image, ".2mg"), std::runtime_error);

  image = two_img(false);
  image[28] = 0xFF;
  image[29] = 0xFF;
  image[30] = 0xFF;
  image[31] = 0xFF;
  CHECK_THROWS_AS(AppleBlockDisk::load(image, ".2mg"), std::runtime_error);

  image = two_img(false);
  image[20] = 0xFF;
  image[21] = 0xFF;
  image[22] = 0xFF;
  image[23] = 0xFF;
  image[28] = 0;
  image[29] = 0;
  image[30] = 0;
  image[31] = 0;
  CHECK_THROWS_AS(AppleBlockDisk::load(image, ".2mg"), std::runtime_error);
}

TEST_CASE("Apple block disk data offsets at header and back in it remain bounded", "[apple_block_disk][damage]") {
  std::vector<std::uint8_t> image = two_img(false);
  AppleBlockDisk normal = AppleBlockDisk::load(image, ".2mg");
  CHECK(normal.block(0)[0] == 0);

  image[24] = 63;
  image[28] = 0;
  image[29] = 2;
  image[30] = 0;
  image[31] = 0;
  AppleBlockDisk back = AppleBlockDisk::load(image, ".2mg");
  CHECK(back.blocks() == 1);
  CHECK(back.block(0).size() == 512);
}

TEST_CASE("Apple empty and uniform bare disks are refused or usable", "[apple_block_disk][damage]") {
  CHECK_THROWS_AS(AppleBlockDisk::load(std::vector<std::uint8_t>{}, ".hdv"), std::runtime_error);
  AppleBlockDisk zero = AppleBlockDisk::load(std::vector<std::uint8_t>(512, 0), ".hdv");
  CHECK(zero.blocks() == 1);
  CHECK(zero.block(0).front() == 0);
  CHECK(zero.block(0).back() == 0);
  AppleBlockDisk ones = AppleBlockDisk::load(std::vector<std::uint8_t>(512, 0xFF), ".hdv");
  CHECK(ones.blocks() == 1);
  CHECK(ones.block(0).front() == 0xFF);
  CHECK(ones.block(0).back() == 0xFF);
}

} // namespace vitrine::devices
