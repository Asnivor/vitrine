// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From facts in MAME's driver (src/mame/hitachi/mbs1.cpp and mbs1_mmu.cpp, BSD-3-Clause) and the notes on the S1's
// mapper at haserin09.la.coocan.jp, and from what the ROM does with each register.

#include "cores/bml3/s1_board.h"

#include <algorithm>

namespace vitrine::cores::bml3 {
namespace {

// While the machine is in its system mode, which its BASIC never leaves, the last two pages are fixed.
constexpr std::size_t kFirstFixedPage = 14;
constexpr std::uint8_t kFixedRamPage = 0x84;
constexpr std::uint8_t kFixedRomPage = 0xEF;

constexpr std::uint32_t kPageMask = 0xFFF;
constexpr std::uint32_t kRegistersInPage = 0xE00;
constexpr std::uint32_t kDevicesInPage = 0xF00;
constexpr std::uint32_t kVectorsInPage = 0xFF0;
constexpr std::uint32_t kUpperRam = 0xB4000;
constexpr std::size_t kSystemBase = 0x8000;
constexpr std::size_t kVectorsBase = 0xFFF0;

constexpr std::uint8_t kIsS1 = 0x01;
constexpr std::uint8_t kFast = 0x02;
constexpr std::uint8_t kSecondStick = 0x40;

} // namespace

void S1Board::load(std::span<const std::uint8_t> basic, std::span<const std::uint8_t> system,
                   std::span<const std::uint8_t> vectors) {
  std::copy(basic.begin(), basic.end(), rom.begin());
  std::copy(system.begin(), system.end(), rom.begin() + kSystemBase);
  std::copy(vectors.begin(), vectors.end(), rom.begin() + kVectorsBase);
}

void S1Board::power_on() {
  ram.fill(0);
  upper_ram.fill(0);
  picture.power_on();
  reset();
}

void S1Board::reset() {
  pages_.fill(0);
  picture.reset();
  stick_port_.reset();
  fast_ = false;
}

std::uint32_t S1Board::place_of(std::uint16_t address) const {
  const std::size_t number = address >> 12;
  std::uint8_t page = pages_[number];
  if (number >= kFirstFixedPage) {
    page = number == kFirstFixedPage ? kFixedRamPage : kFixedRomPage;
  }
  return static_cast<std::uint32_t>(page) << 12 | (address & kPageMask);
}

S1Board::Region S1Board::region_of(std::uint32_t place) {
  const std::uint32_t page = place >> 12;
  const std::uint32_t in_page = place & kPageMask;
  if (page >= 0xF0 || page == 0xEF) {
    if (in_page >= kDevicesInPage && in_page < kVectorsInPage && (page & 0x0F) == 0x0F) {
      return Region::Devices;
    }
    if (page >= 0xF0) {
      return Region::Ram;
    }
    return in_page >= kRegistersInPage && in_page < kDevicesInPage ? Region::Registers : Region::Rom;
  }
  if (page >= 0xE0) {
    return Region::Rom;
  }
  if (page >= 0x80 && page < 0x90) {
    return Region::Ram;
  }
  if (page >= 0xB0 && page < 0xB4) {
    return Region::Planes;
  }
  if (page >= 0xB4 && page < 0xBC) {
    return Region::UpperRam;
  }
  if (page == 0xBC) {
    return Region::Text;
  }
  return page == 0xBD ? Region::Patterns : Region::Nothing;
}

std::uint8_t S1Board::peek(std::uint32_t place) const {
  switch (region_of(place)) {
  case Region::Ram:
    return ram[place & 0xFFFF];
  case Region::UpperRam:
    return upper_ram[place - kUpperRam];
  case Region::Rom:
    return rom[place & 0xFFFF];
  case Region::Planes:
    return picture.peek_planes(place - kPlanes);
  case Region::Text:
    return picture.text[place & kPageMask];
  default:
    return 0xFF;
  }
}

void S1Board::poke(std::uint32_t place, std::uint8_t value) {
  switch (region_of(place)) {
  case Region::Ram:
    ram[place & 0xFFFF] = value;
    break;
  case Region::UpperRam:
    upper_ram[place - kUpperRam] = value;
    break;
  case Region::Planes:
    picture.write_planes(place - kPlanes, value);
    break;
  case Region::Text:
    picture.text[place & kPageMask] = value;
    break;
  default:
    break;
  }
}

std::uint8_t S1Board::read_register(int number) {
  if (number < static_cast<int>(pages_.size())) {
    return pages_[static_cast<std::size_t>(number)];
  }
  if (number >= kPictureRegisters && number < kPictureRegisters + 16) {
    return picture.read_register(number - kPictureRegisters);
  }
  if (is_stick_register(number)) {
    const bool second = (stick_port_.a_output() & kSecondStick) != 0;
    stick_port_.input_a = static_cast<std::uint8_t>(~sticks_[second ? 1 : 0]);
    return stick_port_.read_access(number - kSticks);
  }
  return 0xFF;
}

void S1Board::write_register(int number, std::uint8_t value) {
  if (number < static_cast<int>(pages_.size())) {
    pages_[static_cast<std::size_t>(number)] = value;
  } else if (number >= kPictureRegisters && number < kPictureRegisters + 16) {
    picture.write_register(number - kPictureRegisters, value);
  } else if (is_stick_register(number)) {
    stick_port_.write(number - kSticks, value);
  }
}

std::uint8_t S1Board::speed() const { return static_cast<std::uint8_t>(kIsS1 | (fast_ ? kFast : 0)); }
void S1Board::set_speed(std::uint8_t value) { fast_ = (value & kFast) != 0; }

void S1Board::sync_state(emu::StateArchive& archive) {
  archive.section("s1_board", 1, [&] {
    archive.sync_array("ram", std::span(ram));
    archive.sync_array("upper_ram", std::span(upper_ram));
    archive.sync_array("pages", std::span(pages_));
    archive.sync("fast", fast_);
    stick_port_.sync_state(archive);
    picture.sync_state(archive);
  });
}

} // namespace vitrine::cores::bml3
