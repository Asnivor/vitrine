// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ADAMnet Digital Data Pack image (devices/bus/adamnet/ddp_image): the two tracks' block layout, HE headers,
// checksums and the phase-encoded waveform the DDP's 6801 reads.

#include "devices/bus/adamnet/ddp_image.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kLeadingBytes = 2753;
constexpr std::size_t kBlockBytes = 2004;
constexpr int kBlocks = 131;

// One bit cell of the phase-encoded waveform: a 1 toggles at the cell boundary and again 992 ticks in; a 0 holds
// its level across the cell and toggles at the boundary.
std::uint8_t bit_at(const DdpImage& img, int ch, std::size_t cell) {
  const std::int64_t t = static_cast<std::int64_t>(cell) * DdpImage::kCellTicks;
  return img.read_bit(ch, t) != img.read_bit(ch, t + DdpImage::kOneMidTicks) ? 1 : 0;
}

std::uint8_t byte_at(const DdpImage& img, int ch, std::size_t byte_index) {
  std::uint8_t v = 0;
  for (int i = 0; i < 8; ++i) {
    v = static_cast<std::uint8_t>((v << 1) | bit_at(img, ch, byte_index * 8 + static_cast<std::size_t>(i)));
  }
  return v;
}

std::size_t block_byte(int block, int offset) {
  return kLeadingBytes + static_cast<std::size_t>(block) * kBlockBytes + static_cast<std::size_t>(offset);
}

} // namespace

TEST_CASE("DDP image: the phase-encoded waveform holds the two tracks' HE blocks and checksums", "[adamnet]") {
  std::vector<std::uint8_t> raw(0x40000, 0);
  // Markers in the two tracks' block layouts (adam_cas's offsets).
  raw[0x20000] = 0x03; // channel 0, block 0 (only byte set, so the block's sum is 3)
  raw[0x20400] = 0x5A; // channel 0, block 1
  raw[0x2FC00] = 0x11; // channel 0, block 63
  raw[0x30000] = 0x22; // channel 0, block 64
  raw[0x3FC00] = 0x33; // channel 0, block 127
  raw[0x3F400] = 0x44; // channel 0, block 128 (and block 125: the two track layouts share the tail)
  raw[0x3F800] = 0x55; // channel 0, block 129 (and block 126)
  raw[0x10000] = 0xA1; // channel 1, block 0
  raw[0x10C00] = 0xA2; // channel 1, block 3
  raw[0x00000] = 0xB1; // channel 1, block 64 (the second half starts at offset 0)
  raw[0x0F800] = 0xB2; // channel 1, block 126
  raw[0x0F400] = 0xC1; // channel 1, block 128
  raw[0x0FC00] = 0xC2; // channel 1, block 130

  DdpImage img(raw);
  CHECK(img.raw().size() == 0x40000);
  CHECK(img.raw() == raw);
  const std::int64_t bytes =
      static_cast<std::int64_t>(kLeadingBytes) + kBlocks * static_cast<std::int64_t>(kBlockBytes);
  CHECK(img.length_ticks(0) == bytes * 8 * DdpImage::kCellTicks);
  CHECK(img.length_ticks(1) == bytes * 8 * DdpImage::kCellTicks);
  CHECK_FALSE(img.read_bit(0, -1));
  CHECK_FALSE(img.read_bit(0, img.length_ticks(0)));

  // The leading zeros alternate at cell boundaries: a 0 holds across its cell.
  for (std::size_t cell = 0; cell < 32; ++cell) {
    CHECK(bit_at(img, 0, cell) == 0);
  }

  // The first block's header on both channels, and its fixed bytes around the data.
  for (int ch = 0; ch < 2; ++ch) {
    const std::size_t b = block_byte(0, 0);
    const std::uint8_t header[10] = {0x16, 0x48, 0x45, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x80, 0xF4};
    for (int i = 0; i < 10; ++i) {
      CHECK(byte_at(img, ch, b + static_cast<std::size_t>(i)) == header[i]);
    }
    for (int i = 10; i < 31; ++i) {
      CHECK(byte_at(img, ch, b + static_cast<std::size_t>(i)) == 0x00);
    }
    CHECK(byte_at(img, ch, b + 31) == 0x16);
  }
  // The sync run and trailing bytes of block 0.
  const std::size_t b0 = block_byte(0, 0);
  CHECK(byte_at(img, 0, b0 + 32) == 0x03);
  CHECK(byte_at(img, 1, b0 + 32) == 0xA1);
  CHECK(byte_at(img, 0, b0 + 32 + 1024) == 0x00); // 21 zeros after the data
  CHECK(byte_at(img, 0, b0 + 32 + 1024 + 21) == 0x16);
  CHECK(byte_at(img, 0, b0 + 32 + 1024 + 22) == 0x00); // checksum high
  CHECK(byte_at(img, 0, b0 + 32 + 1024 + 23) == 0x03); // checksum low
  CHECK(byte_at(img, 1, b0 + 32 + 1024 + 22) == 0x00);
  CHECK(byte_at(img, 1, b0 + 32 + 1024 + 23) == 0xA1);
  CHECK(byte_at(img, 0, b0 + 32 + 1024 + 24) == 0xAA); // the 922-byte sync run
  CHECK(byte_at(img, 0, b0 + 32 + 1024 + 24 + 921) == 0xAA);
  CHECK(byte_at(img, 0, b0 + 32 + 1024 + 24 + 922) == 0x00);
  CHECK(byte_at(img, 0, b0 + 32 + 1024 + 24 + 923) == 0x00);

  // The block number and its complement in every block header, and the data mapped from the right track region.
  CHECK(byte_at(img, 0, block_byte(1, 4)) == 1);
  CHECK(byte_at(img, 0, block_byte(1, 5)) == 0xFF);
  CHECK(byte_at(img, 0, block_byte(1, 6)) == 0xFE);
  CHECK(byte_at(img, 0, block_byte(1, 32)) == 0x5A);
  CHECK(byte_at(img, 0, block_byte(63, 32)) == 0x11);
  CHECK(byte_at(img, 0, block_byte(64, 32)) == 0x22);
  CHECK(byte_at(img, 0, block_byte(127, 32)) == 0x33);
  CHECK(byte_at(img, 0, block_byte(128, 4)) == 128);
  CHECK(byte_at(img, 0, block_byte(128, 5)) == 0xFF);
  CHECK(byte_at(img, 0, block_byte(128, 6)) == 0x7F);
  CHECK(byte_at(img, 0, block_byte(128, 32)) == 0x44);
  CHECK(byte_at(img, 0, block_byte(130, 32)) == 0x33);
  CHECK(byte_at(img, 1, block_byte(3, 32)) == 0xA2);
  CHECK(byte_at(img, 1, block_byte(64, 32)) == 0xB1);
  CHECK(byte_at(img, 1, block_byte(126, 32)) == 0xB2);
  CHECK(byte_at(img, 1, block_byte(128, 32)) == 0xC1);
  CHECK(byte_at(img, 1, block_byte(130, 32)) == 0xC2);

  // A short image is padded to the 256K layout.
  const std::vector<std::uint8_t> tiny = {0x12, 0x34};
  DdpImage padded(tiny);
  CHECK(padded.raw().size() == 0x40000);
  CHECK(padded.raw()[0] == 0x12);
  CHECK(padded.raw()[1] == 0x34);
  CHECK(padded.raw()[2] == 0x00);
  DdpImage empty;
  CHECK(empty.empty());
  CHECK(empty.length_ticks(0) == 0);
  CHECK_FALSE(empty.read_bit(0, 0));
}
