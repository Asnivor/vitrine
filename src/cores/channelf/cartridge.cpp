// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Fabio Priuli
// Derived from: MAME src/devices/bus/chanf/rom.cpp (the order of the address lines of the 2102, the banks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   One class for every board, told from the image; the light of Saba's chess, after BizHawk's Channel F core.

#include "cores/channelf/cartridge.h"

#include "common/sha1.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vitrine::cores::channelf {
namespace {

constexpr std::uint16_t kRomBase = 0x0800;
constexpr std::uint16_t kRamBase = 0x2800;
constexpr std::uint16_t kRamEnd = 0x3000;
constexpr std::uint16_t kBankLatch = 0x3000;
constexpr std::uint16_t kLightOff = 0x3800;
constexpr std::uint16_t kLightOn = 0x8000;
constexpr std::size_t kUnit = 0x400;
constexpr std::size_t kMostRom = 0x10000 - kRomBase;
constexpr std::size_t kBank = 0x2000;
constexpr std::size_t kHalfBank = 0x1000;
constexpr std::size_t kMostBanked = 0x40000;

// The two boards with a 2102 are told by their contents alone.
constexpr std::array<std::string_view, 2> kMazes = {"a7b70fb6f24bb1dd79f2cbb1e57b3edb04332e04",
                                                    "b53ba16c6d91e2f62e020d18445217b91907a83b"};
constexpr std::array<std::string_view, 3> kHangmen = {"19166d49dec273cae1f2dbac983b130d282ed231",
                                                      "62509545b8eef641c432705ff82cd8264c3e1d82",
                                                      "35f3fb741b643c4b8e8fdbff4ed0ea24402c4528"};

// The first of the two ports of a 2102.
constexpr std::uint8_t kWriteBit = 0x01;
constexpr std::uint8_t kDataIn = 0x08;
constexpr std::uint8_t kDataOut = 0x80;

constexpr std::size_t bit(std::uint8_t value, int from, int to) {
  return static_cast<std::size_t>((value >> from) & 1) << to;
}

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image) {
  constexpr std::string_view kHeader = "CHANNEL F";
  if (image.size() > kHeader.size() &&
      std::equal(kHeader.begin(), kHeader.end(), image.begin(), [](char a, std::uint8_t b) { return a == b; })) {
    throw std::runtime_error("This Channel F cartridge is in a file with a header, which isn't read: use the plain dump.");
  }
  const bool plain = image.size() <= kMostRom;
  if (image.empty() || (!plain && (image.size() > kMostBanked || image.size() % kBank != 0))) {
    throw std::runtime_error("Not a Channel F cartridge: one has up to 62K, or up to 256K in banks of 8K.");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  rom_.assign(image.begin(), image.end());
  board_ = Board::Plain;
  if (image.size() > kMostRom) {
    board_ = Board::Banked;
  } else if (!image.empty()) {
    const std::string hash = sha1_hex(std::as_bytes(image));
    if (std::ranges::find(kMazes, hash) != kMazes.end()) {
      board_ = Board::Maze;
    } else if (std::ranges::find(kHangmen, hash) != kHangmen.end()) {
      board_ = Board::Hangman;
    } else {
      // Fairchild's own never write to memory, so the RAM is there for every other: today's programs count on it.
      board_ = Board::Memory;
    }
  }
  power_on();
}

void Cartridge::power_on() {
  ram_.fill(0);
  bank_ = 0;
  latches_ = {};
  light_ = false;
}

std::uint8_t Cartridge::read(std::uint16_t address) const {
  if (has_timer() && address >= kRamBase && address < kRamEnd) {
    return ram_[address - kRamBase];
  }
  if (address < kRomBase) {
    return 0xFF;
  }
  std::size_t place = address - kRomBase;
  if (board_ == Board::Banked) {
    if (place >= kBank) {
      return 0xFF;
    }
    place += (bank_ & 0x1F) * kBank + ((bank_ & 0x20) != 0 ? kHalfBank : 0);
  }
  return place < rom_.size() ? rom_[place] : 0xFF;
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  if (!has_timer()) {
    return;
  }
  if (address >= kRamBase && address < kRamEnd) {
    ram_[address - kRamBase] = value;
  } else if (address == kBankLatch) {
    bank_ = value;
  } else if (address == kLightOff) {
    light_ = false;
  } else if (address == kLightOn) {
    light_ = true;
  }
}

std::uint8_t Cartridge::first_port() const {
  constexpr std::uint8_t kMazePort = 0x24;
  constexpr std::uint8_t kHangmanPort = 0x20;
  return board_ == Board::Maze ? kMazePort : kHangmanPort;
}

bool Cartridge::has_port(std::uint8_t port) const {
  return (board_ == Board::Maze || board_ == Board::Hangman) && (port & 0xFE) == first_port();
}

// The ten address lines come from both ports, in the order that was easiest to lay out.
std::size_t Cartridge::bit_address() const {
  const auto [low, high] = latches_;
  return bit(low, 2, 2) | bit(low, 1, 3) | bit(high, 0, 0) | bit(high, 4, 1) | bit(high, 1, 4) | bit(high, 2, 5) |
         bit(high, 3, 6) | bit(high, 5, 7) | bit(high, 6, 8) | bit(high, 7, 9);
}

std::uint8_t Cartridge::input(std::uint8_t port) const {
  if (!has_port(port)) {
    return 0;
  }
  if ((port & 1) != 0) {
    return latches_[1];
  }
  const std::uint8_t latch = latches_[0];
  if ((latch & kWriteBit) != 0) {
    return latch;
  }
  const bool set = ram_[bit_address()] != 0;
  return static_cast<std::uint8_t>((latch & ~kDataOut) | (set ? kDataOut : 0));
}

void Cartridge::output(std::uint8_t port, std::uint8_t value) {
  if (!has_port(port)) {
    return;
  }
  latches_[port & 1] = value;
  if ((port & 1) == 0 && (value & kWriteBit) != 0) {
    ram_[bit_address()] = (value & kDataIn) != 0 ? 1 : 0;
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("bank", bank_);
    archive.sync_array("latches", std::span(latches_));
    archive.sync("light", light_);
  });
}

} // namespace vitrine::cores::channelf
