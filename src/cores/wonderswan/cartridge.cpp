// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ws/cartridge/{cartridge.cpp,memory.cpp,io.cpp,rtc.cpp,karnak.cpp} and
// mia/medium/wonderswan.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/wonderswan/cartridge.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

namespace vitrine::cores::wonderswan {
namespace {

constexpr std::uint32_t kConsoleHz = 3'072'000;
constexpr std::size_t kBank = 0x10000;

// The WonderWitch's cartridge has a flash with its own system in it.
bool is_wonder_witch(std::span<const std::uint8_t> image) {
  constexpr std::array<std::uint8_t, 5> kName = {'E', 'L', 'I', 'S', 'A'};
  constexpr std::size_t kSystemAt = 0x70000;
  return image.size() == devices::Mbm29dl400::kSize &&
         std::ranges::equal(image.subspan(kSystemAt, kName.size()), kName);
}

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image) {
  if (image.size() < kSmallest || image.size() > kLargest) {
    throw std::runtime_error("a WonderSwan cartridge has 1K to 16M");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  remove();
  check(image);
  // The header is at the end, and so is the ROM in the console's memory.
  const std::size_t size = std::bit_ceil(image.size());
  rom_.assign(size - image.size(), 0xFF);
  rom_.insert(rom_.end(), image.begin(), image.end());

  const auto bytes = header_bytes();
  constexpr std::size_t kColour = 7, kMemory = 11, kFlags = 12, kMapper = 13;
  constexpr std::size_t k1K = 1024;
  header_.colour = (bytes[kColour] & 1) != 0;
  header_.upright = (bytes[kFlags] & 1) != 0;
  header_.wide = (bytes[kFlags] & 4) != 0;
  header_.clock = bytes[kMapper] == 1;
  switch (bytes[kMemory]) {
  case 0x01:
  case 0x02:
    header_.ram = 32 * k1K;
    break;
  case 0x03:
    header_.ram = 128 * k1K;
    break;
  case 0x04:
    header_.ram = 256 * k1K;
    break;
  case 0x05:
    header_.ram = 512 * k1K;
    break;
  case 0x10:
    header_.eeprom = 128;
    break;
  case 0x20:
    header_.eeprom = 2 * k1K;
    break;
  case 0x50:
    header_.eeprom = k1K;
    break;
  default:
    break;
  }
  ram_.assign(header_.ram, 0);
  eeprom_bytes_.assign(header_.eeprom, 0);
  eeprom_.set_data(eeprom_bytes_);
  has_flash_ = is_wonder_witch(image);
  if (has_flash_) {
    flash_.set_data(rom_);
  }
}

void Cartridge::remove() {
  rom_.clear();
  ram_.clear();
  eeprom_bytes_.clear();
  eeprom_.set_data({});
  flash_.set_data({});
  has_flash_ = false;
  header_ = {};
}

void Cartridge::power_on() {
  bus_ = {};
  rom_banks_ = {0xFFFF, 0xFFFF};
  rom_top_ = 0xFF;
  ram_bank_ = 0xFFFF;
  pins_out_ = pins_ = 0;
  flash_open_ = false;
  eeprom_.power_on();
  flash_.power_on();
  wires_ = {};
  calendar_clocks_ = 0;
  karnak_ = {};
  karnak_clocks_ = 0;
  timer_due_ = false;
}

std::span<const std::uint8_t> Cartridge::header_bytes() const {
  return rom_.empty() ? std::span<const std::uint8_t>{} : std::span(rom_).last(kHeader);
}

std::span<std::uint8_t> Cartridge::kept() {
  if (has_flash_) {
    return rom_;
  }
  return ram_.empty() ? std::span(eeprom_bytes_) : std::span(ram_);
}

// ---- memory ----

std::uint8_t Cartridge::read_rom(std::uint32_t address) {
  std::uint32_t place = static_cast<std::uint32_t>(rom_top_) << 20 | (address & 0xFFFFF);
  const std::uint32_t window = address >> 16;
  if (window < 4) {
    place = static_cast<std::uint32_t>(rom_banks_[window - 2]) << 16 | (address & 0xFFFF);
  }
  place &= static_cast<std::uint32_t>(rom_.size() - 1);
  return has_flash_ && flash_.answers() ? flash_.read(place, true) : rom_[place];
}

std::uint8_t Cartridge::read(std::uint32_t address, bool wide) {
  if (address < 2 * kBank) {
    const std::size_t place = ram_bank_ * kBank + (address & 0xFFFF);
    if (flash_open_ && has_flash_) {
      bus_[0] = flash_.read(static_cast<std::uint32_t>(place), false);
    } else if (!flash_open_ && !ram_.empty()) {
      bus_[0] = ram_[place & (ram_.size() - 1)];
    }
    return bus_[0];
  }
  const std::size_t lane = wide ? address & 1 : 0;
  if (rom_.empty()) {
    return bus_[lane];
  }
  if (wide && !header_.wide && lane == 1) { // nothing is on the upper half
    return bus_[1];
  }
  // One with sixteen bits on a bus of eight gives the lower half for both.
  bus_[lane] = read_rom(!wide && header_.wide ? address & ~1U : address);
  return bus_[lane];
}

void Cartridge::write(std::uint32_t address, std::uint8_t value) {
  bus_[0] = value;
  const std::size_t place = ram_bank_ * kBank + (address & 0xFFFF);
  if (flash_open_ && has_flash_) {
    flash_.write(static_cast<std::uint32_t>(place), value);
  } else if (!flash_open_ && !ram_.empty()) {
    ram_[place & (ram_.size() - 1)] = value;
  }
}

// ---- ports ----

std::uint8_t Cartridge::in(unsigned port, std::int64_t now) {
  const auto low = [](unsigned value) { return static_cast<std::uint8_t>(value & 0xFF); };
  const auto high = [](unsigned value) { return static_cast<std::uint8_t>(value >> 8); };
  std::uint8_t value = 0;
  switch (port) {
  case 0xC0:
  case 0xCF:
    value = rom_top_;
    break;
  case 0xC1:
  case 0xD0:
    value = low(ram_bank_);
    break;
  case 0xD1:
    value = high(ram_bank_);
    break;
  case 0xC2:
  case 0xD2:
    value = low(rom_banks_[0]);
    break;
  case 0xD3:
    value = high(rom_banks_[0]);
    break;
  case 0xC3:
  case 0xD4:
    value = low(rom_banks_[1]);
    break;
  case 0xD5:
    value = high(rom_banks_[1]);
    break;
  case 0xC4:
  case 0xC5:
  case 0xC6:
  case 0xC7:
  case 0xC8:
    value = eeprom_.present() ? eeprom_.read(port - 0xC4, now) : std::uint8_t{0xFF};
    break;
  case 0xCA:
    value = static_cast<std::uint8_t>(wires_.command | (wires_.left != 0 ? 0x10 : 0) | (wires_.ready ? 0x80 : 0));
    break;
  case 0xCB:
    value = header_.clock ? calendar_read() : std::uint8_t{0xFF};
    break;
  case 0xCC:
    value = pins_out_;
    break;
  case 0xCD:
    value = pins_;
    break;
  case 0xCE:
    value = flash_open_ ? 1 : 0;
    break;
  case 0xD6:
    value = karnak_.timer;
    break;
  case 0xD7:
  case 0xD8:
    value = 0xFF;
    break;
  case 0xD9: // nine bits of ten, and an end at both sides
    value = karnak_.level >= 0x300   ? std::uint8_t{0}
            : karnak_.level >= 0x200 ? std::uint8_t{0xFF}
                                     : low(karnak_.level >> 1U);
    break;
  default:
    break;
  }
  bus_[0] = value;
  return value;
}

void Cartridge::out(unsigned port, std::uint8_t value, std::int64_t now) {
  const auto put_low = [value](std::uint16_t& bank) { bank = static_cast<std::uint16_t>((bank & 0xFF00) | value); };
  const auto put_high = [value](std::uint16_t& bank) {
    bank = static_cast<std::uint16_t>((bank & 0x00FF) | value << 8);
  };
  bus_[0] = value;
  switch (port) {
  case 0xC0:
  case 0xCF:
    rom_top_ = value;
    break;
  case 0xC1:
  case 0xD0:
    put_low(ram_bank_);
    break;
  case 0xD1:
    put_high(ram_bank_);
    break;
  case 0xC2:
  case 0xD2:
    put_low(rom_banks_[0]);
    break;
  case 0xD3:
    put_high(rom_banks_[0]);
    break;
  case 0xC3:
  case 0xD4:
    put_low(rom_banks_[1]);
    break;
  case 0xD5:
    put_high(rom_banks_[1]);
    break;
  case 0xC4:
  case 0xC5:
  case 0xC6:
  case 0xC7:
  case 0xC8:
    if (eeprom_.present()) {
      eeprom_.write(port - 0xC4, value, now);
    }
    break;
  case 0xCA:
    if (header_.clock) {
      calendar_command(value);
    }
    break;
  case 0xCB:
    if (header_.clock) {
      calendar_write(value);
    }
    break;
  case 0xCC:
    pins_out_ = value;
    break;
  case 0xCD:
    pins_ = value;
    break;
  case 0xCE:
    flash_open_ = (value & 1) != 0;
    break;
  case 0xD6:
    if ((value & 0x80) == 0) { // which also begins the samples anew
      karnak_ = {};
      timer_due_ = false;
    }
    karnak_.timer = value;
    break;
  case 0xD8:
    if ((karnak_.timer & 0x80) != 0) {
      take_nibble(karnak_.second_half ? value & 15U : value >> 4U);
      karnak_.second_half = !karnak_.second_half;
    }
    break;
  default:
    break;
  }
}

// ---- the calendar, behind the 2003 ----
// A byte written before the command is the first of those that follow it.

void Cartridge::calendar_command(std::uint8_t value) {
  wires_.command = value & 0x0F;
  wires_.left = 0;
  wires_.ready = true;
  if ((value & 0x10) == 0) {
    return;
  }
  calendar_.begin(wires_.command);
  wires_.left = static_cast<std::uint8_t>(devices::S3511::length(wires_.command));
  if (wires_.left == 0) {
    return;
  }
  if ((wires_.command & 1) != 0) {
    wires_.data = calendar_.read_byte();
    --wires_.left;
  } else {
    calendar_write(wires_.data);
  }
}

void Cartridge::calendar_write(std::uint8_t value) {
  wires_.data = value;
  if (wires_.left == 0) {
    wires_.ready = false;
  } else if ((wires_.command & 1) == 0) {
    calendar_.write_byte(value);
    --wires_.left;
  }
}

std::uint8_t Cartridge::calendar_read() {
  const std::uint8_t value = wires_.data;
  if (wires_.left == 0) {
    wires_.ready = false;
  } else if ((wires_.command & 1) != 0) {
    wires_.data = calendar_.read_byte();
    --wires_.left;
  }
  return value;
}

// ---- the KARNAK ----

void Cartridge::take_nibble(unsigned nibble) {
  constexpr std::array<std::array<std::uint8_t, 8>, 16> kSteps = {{{0, 0, 1, 2, 3, 5, 7, 10},
                                                                   {0, 1, 2, 3, 4, 6, 8, 13},
                                                                   {0, 1, 2, 4, 5, 7, 10, 15},
                                                                   {0, 1, 3, 4, 6, 9, 13, 19},
                                                                   {0, 2, 3, 5, 8, 11, 15, 23},
                                                                   {0, 2, 4, 7, 10, 14, 19, 29},
                                                                   {0, 3, 5, 8, 12, 16, 22, 33},
                                                                   {1, 4, 7, 10, 15, 20, 29, 43},
                                                                   {1, 4, 8, 13, 18, 25, 35, 53},
                                                                   {1, 6, 10, 16, 22, 31, 43, 64},
                                                                   {2, 7, 12, 19, 27, 37, 51, 76},
                                                                   {2, 9, 16, 24, 34, 46, 64, 96},
                                                                   {3, 11, 19, 29, 41, 57, 79, 117},
                                                                   {4, 13, 24, 36, 50, 69, 96, 143},
                                                                   {4, 16, 29, 44, 62, 85, 118, 175},
                                                                   {6, 20, 36, 54, 76, 104, 144, 214}}};
  constexpr std::array<int, 8> kNext = {-1, -1, 0, 0, 1, 2, 2, 3};
  constexpr int kLevelBits = 0x3FF;
  const std::size_t size = nibble & 7;
  const int by = kSteps[karnak_.step][size];
  karnak_.level = static_cast<std::uint16_t>((karnak_.level + ((nibble & 8) != 0 ? -by : by)) & kLevelBits);
  karnak_.step = static_cast<std::uint8_t>(std::clamp(karnak_.step + kNext[size], 0, 15));
}

void Cartridge::clock() {
  if (header_.clock) {
    calendar_clocks_ += devices::S3511::kClockHz;
    if (calendar_clocks_ >= kConsoleHz) {
      calendar_clocks_ -= kConsoleHz;
      calendar_.clock();
    }
    return;
  }
  constexpr std::uint8_t kEvery = 8; // at 384 kHz
  if ((karnak_.timer & 0x80) == 0 || ++karnak_clocks_ < kEvery) {
    return;
  }
  karnak_clocks_ = 0;
  if (karnak_.left == 0) {
    karnak_.left = static_cast<std::uint16_t>(((karnak_.timer & 0x7F) + 1) * 2);
  }
  --karnak_.left;
  timer_due_ = karnak_.left == 0;
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("wonderswan_cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("eeprom_bytes", std::span(eeprom_bytes_));
    if (has_flash_) {
      archive.sync_array("flash_bytes", std::span(rom_));
    }
    archive.sync_array("bus", std::span(bus_));
    archive.sync_array("rom_banks", std::span(rom_banks_));
    archive.sync("rom_top", rom_top_);
    archive.sync("ram_bank", ram_bank_);
    archive.sync("pins_out", pins_out_);
    archive.sync("pins", pins_);
    archive.sync("flash_open", flash_open_);
    eeprom_.sync_state(archive);
    flash_.sync_state(archive);
    calendar_.sync_state(archive);
    archive.sync("wires_command", wires_.command);
    archive.sync("wires_data", wires_.data);
    archive.sync("wires_ready", wires_.ready);
    archive.sync("wires_left", wires_.left);
    archive.sync("calendar_clocks", calendar_clocks_);
    archive.sync("karnak_timer", karnak_.timer);
    archive.sync("karnak_left", karnak_.left);
    archive.sync("karnak_level", karnak_.level);
    archive.sync("karnak_step", karnak_.step);
    archive.sync("karnak_second_half", karnak_.second_half);
    archive.sync("karnak_clocks", karnak_clocks_);
    archive.sync("timer_due", timer_due_);
  });
}

} // namespace vitrine::cores::wonderswan
