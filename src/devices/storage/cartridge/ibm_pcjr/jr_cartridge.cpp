// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/ibm_pcjr/jr_cartridge.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::string_view kTitle = "PCjr Cartridge image file";
constexpr std::size_t kHeaderBytes = 512;
constexpr std::size_t kShortHeaderBytes = 128;
constexpr std::size_t kSegment = 0x1CE;

constexpr std::uint32_t kFirstCartridge = 0xE0000;
constexpr std::uint32_t kSecondHalf = 0xE8000;
constexpr std::uint32_t kSecondCartridge = 0xD0000;
constexpr std::uint32_t kFirstAddress = 0xD0000;
constexpr std::uint32_t kEndAddress = 0x100000;

constexpr std::size_t kRomBytes = 0x2000;
constexpr std::size_t kSelectBytes = 0x8000;
constexpr std::size_t kLargest = 0x10000;
// Two ROMs of 8 KB, each through 32 KB, as they are dumped: the first once and the second four times.
constexpr std::size_t kTwoRomBytes = 0xA000;

std::vector<std::uint8_t> repeat(std::span<const std::uint8_t> rom, std::size_t bytes) {
  std::vector<std::uint8_t> result(bytes);
  for (std::size_t i = 0; i < bytes; ++i) {
    result[i] = rom[i % rom.size()];
  }
  return result;
}

} // namespace

bool is_jr_cartridge(std::span<const std::uint8_t> image) {
  return image.size() > kHeaderBytes && std::equal(kTitle.begin(), kTitle.end(), image.begin());
}

JrCartridge load_jr_cartridge(std::span<const std::uint8_t> image) {
  const bool titled = is_jr_cartridge(image);
  std::uint32_t address = 0;
  if (titled) {
    address = static_cast<std::uint32_t>(image[kSegment] | image[kSegment + 1] << 8) << 4;
    image = image.subspan(kHeaderBytes);
  } else if (image.size() % kRomBytes == kHeaderBytes || image.size() % kRomBytes == kShortHeaderBytes) {
    image = image.subspan(image.size() % kRomBytes);
  }
  if (image.empty() || image.size() % kRomBytes != 0 || image.size() > kLargest) {
    throw std::runtime_error("Not a PCjr cartridge: its ROMs come in 8 KB, to 64 KB.");
  }
  if (image.size() == kTwoRomBytes) {
    std::vector<std::uint8_t> bytes = repeat(image.first(kRomBytes), kSelectBytes);
    const std::vector<std::uint8_t> second = repeat(image.subspan(kRomBytes, kRomBytes), kSelectBytes);
    bytes.insert(bytes.end(), second.begin(), second.end());
    return {kFirstCartridge, std::move(bytes)};
  }
  const std::size_t bytes = image.size() <= kSelectBytes ? kSelectBytes : kLargest;
  if (address < kFirstAddress || address + bytes > kEndAddress) {
    // Without an address: a ROM that begins with no program is another's second half, of 32 or 64 KB. Cartridge BASIC,
    // the one of 32 KB, is where the BIOS looks for it.
    const bool program = image[0] == 0x55 && image[1] == 0xAA;
    if (bytes == kLargest) {
      address = program ? kFirstCartridge : kSecondCartridge;
    } else {
      address = program && image.size() < kSelectBytes ? kFirstCartridge : kSecondHalf;
    }
  }
  return {address, repeat(image, bytes)};
}

} // namespace vitrine::devices
