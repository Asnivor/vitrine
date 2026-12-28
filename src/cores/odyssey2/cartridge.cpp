// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/bus/odyssey2/rom.cpp, rally.cpp, 4in1.cpp, ktaa.cpp and hash/videopac.xml
// Modifications: Copyright (C) 2026 Vitrine contributors.

#include "cores/odyssey2/cartridge.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

namespace vitrine::cores::odyssey2 {
namespace {

// Those whose pin B is tied high, by their CRC-32: nothing in the files themselves says so.
constexpr std::array<std::uint32_t, 45> kForPlus = {
    0x9D2C45DCu, 0x9D72D4E9u, 0x9585D511u, 0x02743352u, 0x1C750349u, 0x9E42E766u, 0xD94D4109u, 0xB5FB1416u,
    0xE5FB4260u, 0x4CEC1404u, 0x3C949A57u, 0x6FABCB7Eu, 0x7C989567u, 0xA8DBED92u, 0x105231F8u, 0x50AF9D45u,
    0xCFCA6F39u, 0xAC5C74E6u, 0x2FCE9245u, 0x1931F5C5u, 0xDEE70B33u, 0x20E2F7BEu, 0xB2F0F0B4u, 0xB932D584u,
    0xBE11157Cu, 0x26B0FF5Bu, 0xB2FFB353u, 0xEE3EE642u, 0x9BC04EBBu, 0xB4735E6Bu, 0xB72B1494u, 0x2391C2FBu,
    0x38269D8Bu, 0x764894A1u, 0xC4134DF8u, 0x68560DC7u, 0xA75C42F8u, 0x0D2D721Du, 0x5987097Eu, 0x0E039F31u,
    0xE8E985D4u, 0x3150A9BFu, 0x3026E732u, 0xE5D2CF23u, 0x06861A9Cu};
constexpr std::uint32_t kPlusTestCartridge = 0xB72B1494u; // 8K with the latch
constexpr std::uint32_t kAliens = 0x4E2CC6D3u;            // Kill the Attacking Aliens: 12K in banks of three

constexpr std::size_t kKilobyte = 1024;

std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
  std::uint32_t crc = ~0u;
  for (const std::uint8_t byte : bytes) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 1) != 0 ? crc >> 1 ^ 0xEDB88320u : crc >> 1;
    }
  }
  return ~crc;
}

// Every program for these begins with six jumps at 400h. The 4-in-1s and the Musician have them there in the file too,
// after 1K of data, where a cartridge of banks has them at 0 or 800h.
bool is_linear(std::span<const std::uint8_t> image) {
  const auto jumps = [&](std::size_t at) {
    constexpr std::size_t kJumps = 6;
    int count = 0;
    for (std::size_t jump = 0; jump < kJumps; ++jump) {
      count += (image[at + 2 * jump] & 0x1F) == 0x04 ? 1 : 0;
    }
    return count;
  };
  return image.size() == 4 * kKilobyte && jumps(kKilobyte) >= 5 && jumps(0) == 0 && jumps(2 * kKilobyte) <= 1;
}

bool has_empty_kilobytes(std::span<const std::uint8_t> image) {
  for (std::size_t page = 0; page < image.size(); page += 4 * kKilobyte) {
    const auto first = image.subspan(page, kKilobyte);
    if (std::ranges::any_of(first, [&](std::uint8_t byte) { return byte != first.front(); })) {
      return false;
    }
  }
  return true;
}

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image) {
  if (image.size() < kKilobyte || image.size() > kLargest || image.size() % kKilobyte != 0) {
    throw std::runtime_error("This isn't a cartridge for the Odyssey 2 or the Videopac: they hold 1K to 16K.");
  }
}

void Cartridge::set_bios(std::span<const std::uint8_t> bios) {
  std::copy_n(bios.begin(), kBios, bios_.begin());
  insert({});
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  constexpr std::size_t kTwelve = 12 * kKilobyte;
  std::ranges::fill(image_, std::uint8_t{0xFF});
  checksum_ = crc32(image);
  for_plus_ = std::ranges::find(kForPlus, checksum_) != kForPlus.end();
  kind_ = Kind::Plain;
  if (checksum_ == kAliens || (image.size() == kLargest && has_empty_kilobytes(image))) {
    kind_ = Kind::Three;
  } else if (image.size() > 8 * kKilobyte || checksum_ == kPlusTestCartridge) {
    kind_ = Kind::Latched;
  } else if (is_linear(image)) {
    kind_ = Kind::Linear;
  }

  if (image.size() == kTwelve) {
    // the latch's last bank is the last of the file
    const std::size_t gap = kind_ == Kind::Latched ? 4 * kKilobyte : 0;
    std::copy_n(image.begin(), gap, image_.begin());
    std::copy(image.begin(), image.end(), image_.begin() + static_cast<std::ptrdiff_t>(gap));
  } else if (!image.empty()) {
    const std::size_t size = std::bit_ceil(image.size());
    for (std::size_t at = 0; at < kLargest; ++at) {
      const std::size_t from = at % size;
      image_[at] = from < image.size() ? image[from] : std::uint8_t{0xFF};
    }
  }

  for (std::size_t bank = 0; bank < kMostBanks; ++bank) {
    if (kind_ == Kind::Linear) {
      build(bank, kBios, kBios + kBank);
    } else if (kind_ == Kind::Three) {
      const std::size_t page = bank % 4;
      const std::size_t first = image.size() == kTwelve ? page * 3 * kKilobyte : (page * 4 + 1) * kKilobyte;
      build(bank, first, first + kBank);
    } else {
      build(bank, bank * kBank, bank * kBank + kKilobyte); // A10 isn't looked at above C00h
    }
  }
  reset();
}

void Cartridge::build(std::size_t bank, std::size_t low, std::size_t high) {
  auto& program = banks_[bank];
  const auto from = [&](std::size_t at) { return image_.begin() + static_cast<std::ptrdiff_t>(at); };
  auto to = std::copy(bios_.begin(), bios_.end(), program.begin());
  to = std::copy_n(from(low), kBank, to);
  std::copy_n(from(high), kKilobyte, to);
}

void Cartridge::reset() {
  control_ = 0xFF;
  latch_ = 0;
  page_ = 0x0F;
}

void Cartridge::write(std::uint8_t address, std::uint8_t value) {
  if (kind_ == Kind::Latched && (address & 0x80) != 0 && (control_ & kSelectRam) == 0) {
    latch_ = value;
  }
}

std::optional<std::uint8_t> Cartridge::read(std::uint8_t address) const {
  constexpr std::uint8_t kData = 0x02;
  if (kind_ != Kind::Linear || (control_ & kData) == 0) {
    return std::nullopt;
  }
  return image_[static_cast<std::size_t>(page_) << 8 | address];
}

std::span<const std::uint8_t> Cartridge::program() const {
  constexpr std::uint8_t kLast = 0x01;
  std::size_t bank = control_ & kBankLines;
  if (kind_ == Kind::Latched) {
    bank = (control_ & kLast) != 0 ? kMostBanks - 1 : latch_ % kMostBanks;
  }
  return banks_[bank];
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("odyssey2.cartridge", 1, [&] {
    archive.sync("control", control_);
    archive.sync("latch", latch_);
    archive.sync("page", page_);
  });
}

} // namespace vitrine::cores::odyssey2
