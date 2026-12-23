// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The maps are documented by GPMD85Emulator (ChipMemory*.cpp and SystemPIO.cpp, MIT, Copyright (c) Roman Bórik and
// Martin Bórik) and MAME's driver (src/mame/tesla/pmd85_m.cpp, BSD-3-Clause, Krzysztof Strzecha).

#include "cores/pmd85/memory.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::pmd85 {
namespace {

constexpr std::size_t kSpace = 0x10000;
constexpr std::size_t kExpandedSize = 0x40000;
constexpr std::size_t kQuarter = 0x4000;
constexpr std::size_t kPicture = 0xC000;
constexpr std::size_t kStartPicture = 0x4000;
constexpr std::size_t kSecondPicture = 0x1C000;
constexpr std::size_t kRom = 0x8000;
constexpr std::size_t kRomMirror = 0x2000; // a 4K ROM doesn't see this address line
constexpr std::size_t kNewRom = 0xE000;    // the PMD 85-3's
constexpr std::size_t kNewRomSize = 0x2000;
constexpr std::size_t kSmallRom = 0x1000;

// Port C's lines.
constexpr std::uint8_t kRomIn = 0x10;
constexpr std::uint8_t kRomEverywhere = 0x20;

// The expansion's register.
constexpr std::uint8_t kBankBits = 0x0F;
constexpr std::uint8_t kSecondPictureShown = 0x40;

} // namespace

Memory::Memory(MemoryMap map, std::vector<std::uint8_t> rom, bool expanded)
    : map_(map), expanded_(expanded && (map == MemoryMap::k2A || map == MemoryMap::k3)), rom_(std::move(rom)),
      ram_(expanded_ ? kExpandedSize : kSpace) {
  lay_out();
}

void Memory::power_on() { std::ranges::fill(ram_, std::uint8_t{0}); }

void Memory::reset() {
  started_ = false;
  rom_in_ = true;
  bank_ = 0;
  lay_out();
}

void Memory::set_lines(std::uint8_t port_c) {
  const bool started = map_ != MemoryMap::k3 || (port_c & kRomEverywhere) == 0;
  const bool rom_in = (map_ != MemoryMap::k2A && map_ != MemoryMap::k3) || (port_c & kRomIn) != 0;
  if (started != started_ || rom_in != rom_in_) {
    started_ = started;
    rom_in_ = rom_in;
    lay_out();
  }
}

void Memory::write_bank(std::uint8_t value) {
  bank_ = value & 0x7F;
  lay_out();
}

void Memory::show_rom(std::size_t address, std::size_t size) {
  for (std::size_t offset = 0; offset < std::min(size, rom_.size()); offset += kPageSize) {
    read_pages_[(address + offset) / kPageSize] = rom_.data() + offset;
  }
}

void Memory::lay_out() {
  for (std::size_t page = 0; page < kPages; ++page) {
    write_pages_[page] = ram_.data() + page * kPageSize;
  }
  picture_ = kPicture;
  if (expanded_) {
    const std::size_t quarter = (bank_ >> 4) & 3u;
    for (std::size_t offset = 0; offset < kQuarter; offset += kPageSize) {
      write_pages_[(quarter * kQuarter + offset) / kPageSize] = ram_.data() + (bank_ & kBankBits) * kQuarter + offset;
    }
    picture_ = (bank_ & kSecondPictureShown) != 0 ? kSecondPicture : kPicture;
  }
  const bool small_ram = map_ == MemoryMap::k48K || map_ == MemoryMap::kMato;
  if (small_ram) {
    std::fill_n(write_pages_.begin() + kRom / kPageSize, kQuarter / kPageSize, nullptr);
    if (!started_) {
      for (std::size_t offset = 0; offset < kQuarter; offset += kPageSize) {
        write_pages_[offset / kPageSize] = nullptr;
        write_pages_[(kStartPicture + offset) / kPageSize] = ram_.data() + kPicture + offset;
      }
    }
  }
  std::ranges::copy(write_pages_, read_pages_.begin());

  if (map_ == MemoryMap::k3) {
    if (!started_) {
      for (std::size_t address = 0; address < kSpace; address += kNewRomSize) {
        show_rom(address, kNewRomSize);
      }
    } else if (rom_in_) {
      show_rom(kNewRom, kNewRomSize);
    }
    return;
  }
  const bool mirrored = rom_.size() == kSmallRom;
  for (const std::size_t base : {std::size_t{0}, kRom}) {
    if (base == 0 ? !started_ : rom_in_ || !started_) {
      show_rom(base, kQuarter);
      if (mirrored) {
        show_rom(base + kRomMirror, kSmallRom);
      }
    }
  }
}

void Memory::sync_state(emu::StateArchive& archive) {
  archive.section("memory", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("started", started_);
    archive.sync("rom_in", rom_in_);
    archive.sync("bank", bank_);
  });
  if (archive.is_reading()) {
    lay_out();
  }
}

} // namespace vitrine::cores::pmd85
