// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/apple_blocks/block_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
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

} // namespace vitrine::devices
