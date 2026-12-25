// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The boards follow MAME's src/devices/bus/vidbrain/std.cpp, timeshare.cpp, money_minder.cpp, comp_language.cpp and
// info_manager.cpp (BSD-3-Clause, Curt Coder, hap).

#include "cores/videobrain/cartridge.h"

#include "common/sha1.h"

#include <stdexcept>
#include <string_view>

namespace vitrine::cores::videobrain {
namespace {

constexpr std::size_t kPart = 0x800; // one ROM
constexpr std::size_t kTwoParts = 2 * kPart;
constexpr std::size_t kThreeParts = 3 * kPart;
constexpr std::size_t kSevenParts = 7 * kPart;
constexpr std::uint16_t kBase = 0x1000;
constexpr std::uint16_t kUpperHalf = 0x1800;
constexpr std::uint16_t kSecondArea = 0x3000;

// Two that nothing but their contents tells from a plain cartridge.
constexpr std::string_view kTimeshare = "cb8eb48f7bf895b87975f2386451286143087fff";
constexpr std::string_view kMoneyMinder = "afb95754d4710b2989689c877b775706b2a7a43d";

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image) {
  const std::size_t size = image.size();
  if (size != kPart && size != kTwoParts && size != kThreeParts && size != kSevenParts) {
    throw std::runtime_error("Not a VideoBrain cartridge: one has 2K or 4K, the Information Manager 6K, and the "
                             "Computational Language 14K, its parts joined in order.");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  rom_.assign(image.begin(), image.end());
  board_ = Board::Plain;
  if (image.size() == kSevenParts) {
    board_ = Board::ComputationalLanguage;
  } else if (image.size() == kThreeParts) {
    board_ = Board::InformationManager;
  } else if (!image.empty()) {
    const std::string hash = sha1_hex(std::as_bytes(image));
    if (hash == kTimeshare) {
      board_ = Board::Timeshare;
    } else if (hash == kMoneyMinder) {
      board_ = Board::MoneyMinder;
    }
  }
  power_on();
}

void Cartridge::power_on() {
  ram_.fill(0);
  bank_ = 0;
}

bool Cartridge::is_ram(std::uint16_t address) const {
  switch (board_) {
  case Board::Timeshare:
  case Board::InformationManager:
    return address >= kUpperHalf && address < kSecondArea;
  case Board::MoneyMinder:
    return address >= kSecondArea + kPart;
  case Board::ComputationalLanguage:
    return address >= kUpperHalf + kRamSize && address < kSecondArea;
  default:
    return false;
  }
}

std::uint8_t Cartridge::read(std::uint16_t address) const {
  if (rom_.empty()) {
    return 0;
  }
  if (is_ram(address)) {
    return ram_[address % kRamSize];
  }
  if (address < kSecondArea) {
    return rom_[static_cast<std::size_t>(address - kBase) % (board_ == Board::InformationManager ? kPart : kTwoParts) %
                rom_.size()];
  }
  const std::size_t within = address % kPart;
  const std::size_t half = address < kSecondArea + kPart ? 0 : 1;
  if (board_ == Board::InformationManager) {
    return rom_[(half + 1) * kPart + within];
  }
  if (board_ == Board::ComputationalLanguage) {
    // the ROMs C and D, E and G, E and F
    constexpr std::array<std::array<std::uint8_t, 2>, 3> kBanks = {{{2, 3}, {4, 6}, {4, 5}}};
    return rom_[kBanks[bank_][half] * kPart + within];
  }
  return 0;
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  if (is_ram(address)) {
    ram_[address % kRamSize] = value;
  } else if (board_ == Board::ComputationalLanguage && address < kUpperHalf) {
    // The bank's latch takes the bus while the ROM drives it too: what comes of that, by the value and the address.
    constexpr std::array<std::array<std::uint8_t, 4>, 4> kLatched = {
        {{0, 1, 2, 0}, {2, 1, 2, 1}, {0, 2, 2, 0}, {2, 2, 2, 2}}};
    bank_ = kLatched[value & 3u][address & 3u];
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("videobrain_cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("bank", bank_);
  });
}

} // namespace vitrine::cores::videobrain
