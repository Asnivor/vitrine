// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/{necdsp,obc1,sharprtc,superfx}/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/boards.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::snes {

namespace {

constexpr int nec_speed(Chip chip) {
  return chip == Chip::St010 ? 11'000'000 : chip == Chip::St011 ? 15'000'000 : 7'600'000;
}

} // namespace

// ---- NEC's processors ----

NecBoard::NecBoard(Chip chip, std::uint32_t line, int crystal)
    : dsp_(chip == Chip::St010 || chip == Chip::St011 ? devices::Upd7725::Kind::Upd96050
                                                      : devices::Upd7725::Kind::Upd7725),
      line_(line), divider_(nec_speed(chip), crystal) {}

void NecBoard::power_on() {
  dsp_.reset();
  divider_.reset();
}

std::uint8_t NecBoard::read(std::uint32_t address, std::uint8_t /*open*/) {
  if (is_ram(address)) {
    return dsp_.read_ram(address & 0xFFF);
  }
  return (address & line_) != 0 ? dsp_.status() : dsp_.read_data();
}

void NecBoard::write(std::uint32_t address, std::uint8_t value) {
  if (is_ram(address)) {
    dsp_.write_ram(address & 0xFFF, value);
  } else if ((address & line_) == 0) {
    dsp_.write_data(value);
  }
}

void NecBoard::sync_state(emu::StateArchive& archive) {
  dsp_.sync_state(archive);
  divider_.sync_state(archive);
}

// A battery keeps the RAM of the larger ones.
std::span<std::uint8_t> NecBoard::kept() {
  if (dsp_.kind() != devices::Upd7725::Kind::Upd96050) {
    return {};
  }
  const auto words = dsp_.ram();
  return {reinterpret_cast<std::uint8_t*>(words.data()), words.size() * 2}; // NOLINT(*-reinterpret-cast): bytes
}

// ---- the OBC1 ----

void Obc1Board::power_on() {
  constexpr std::uint16_t kTables = 0x1800;
  table_ = static_cast<std::uint16_t>((ram_[kTable] & 1) != 0 ? kTables : kTables + 0x400);
  object_ = ram_[kObject] & 0x7F;
}

unsigned Obc1Board::place(unsigned address) const {
  if (address >= kFirst && address < kRest) {
    return table_ + object_ * 4U + (address - kFirst);
  }
  return address == kRest ? table_ + 0x200U + object_ / 4U : address;
}

std::uint8_t Obc1Board::read(std::uint32_t address, std::uint8_t /*open*/) { return ram_[place(address & 0x1FFF)]; }

void Obc1Board::write(std::uint32_t address, std::uint8_t value) {
  const unsigned number = address & 0x1FFF;
  std::uint8_t& byte = ram_[place(number)];
  if (number == kRest) {
    const unsigned shift = object_ % 4U * 2;
    byte = static_cast<std::uint8_t>((byte & ~(3U << shift)) | (value & 3U) << shift);
    return;
  }
  byte = value;
  if (number == kTable || number == kObject) {
    power_on();
  }
}

void Obc1Board::sync_state(emu::StateArchive& archive) {
  archive.section("obc1", 1, [&] {
    archive.sync("table", table_);
    archive.sync("object", object_);
    table_ = table_ == 0x1800 ? 0x1800 : 0x1C00;
    object_ &= 0x7F;
  });
}

// ---- the Super FX ----

SuperFxBoard::Found SuperFxBoard::find(std::uint32_t address) {
  const std::uint32_t bank = address >> 16 & 0x7F;
  const std::uint32_t low = address & 0xFFFF;
  if (bank < 0x40) {
    if (low >= 0x8000) {
      return {Place::Rom, bank << 15 | (low & 0x7FFF)};
    }
    if (low >= 0x6000) {
      return {Place::Ram, low & 0x1FFF};
    }
    return {low >= 0x3000 && low < 0x3500 ? Place::Registers : Place::Nothing, low};
  }
  if (bank < 0x60) {
    return {Place::Rom, address & 0x1FFFFF};
  }
  return {bank == 0x70 || bank == 0x71 ? Place::Ram : Place::Nothing, address & 0x1FFFF};
}

void SuperFxBoard::power_on() {
  fx_.reset();
  divider_.reset();
}

std::uint8_t SuperFxBoard::read(std::uint32_t address, std::uint8_t open) {
  // While the ROM is the chip's the console finds these there, so that its interrupts go to its own RAM.
  constexpr std::array<std::uint8_t, 16> kVectors = {0x00, 0x01, 0x00, 0x01, 0x04, 0x01, 0x00, 0x01,
                                                     0x00, 0x01, 0x08, 0x01, 0x00, 0x01, 0x0C, 0x01};
  const Found found = find(address);
  switch (found.what) {
  case Place::Registers:
    return fx_.read(found.at);
  case Place::Rom:
    return fx_.has_rom() ? kVectors[address & 15] : fx_.rom_at(found.at);
  case Place::Ram:
    return fx_.has_ram() || ram_.empty() ? open : ram_[found.at % ram_.size()];
  default:
    return open;
  }
}

std::uint8_t SuperFxBoard::peek(std::uint32_t address) const {
  const Found found = find(address);
  if (found.what == Place::Rom) {
    return fx_.rom_at(found.at);
  }
  return found.what == Place::Ram && !ram_.empty() ? ram_[found.at % ram_.size()] : std::uint8_t{0xFF};
}

void SuperFxBoard::write(std::uint32_t address, std::uint8_t value) {
  const Found found = find(address);
  if (found.what == Place::Registers) {
    fx_.write(found.at, value);
  } else if (found.what == Place::Ram && !ram_.empty()) {
    ram_[found.at % ram_.size()] = value;
  }
}

void SuperFxBoard::sync_state(emu::StateArchive& archive) {
  fx_.sync_state(archive);
  divider_.sync_state(archive);
}

// ---- Sharp's clock ----

// ---- S-DD1 ----

namespace {

enum class Region : std::uint8_t { Nothing, Registers, Ram, Rom, LowRom };

// Both chips see the same parts of the console's space.
Region region(std::uint32_t address) {
  constexpr std::uint32_t kUpperBanks = 0x400000;
  constexpr std::uint32_t kFast = 0x800000;
  if ((address & kUpperBanks) != 0) {
    return (address & kFast) != 0 ? Region::Rom : Region::Nothing;
  }
  const std::uint32_t low = address & 0xFFFF;
  return low >= 0x8000   ? Region::LowRom
         : low >= 0x6000 ? Region::Ram
         : low >= 0x4800 ? Region::Registers
                         : Region::Nothing;
}

} // namespace

std::uint8_t Sdd1Board::read(std::uint32_t address, std::uint8_t open) {
  switch (region(address)) {
  case Region::Registers:
    return (address & 0xFFF0) == 0x4800 ? chip_.read_register(address & 15) : open;
  case Region::Rom:
  case Region::LowRom:
    return chip_.read(address);
  default:
    return open;
  }
}
void Sdd1Board::write(std::uint32_t address, std::uint8_t value) {
  if (region(address) == Region::Registers && (address & 0xFFF0) == 0x4800) {
    chip_.write_register(address & 15, value);
  }
}
std::uint8_t Sdd1Board::peek(std::uint32_t address) const {
  const Region where = region(address);
  return where == Region::Rom || where == Region::LowRom ? chip_.peek(address) : std::uint8_t{0xFF};
}

// ---- SPC7110 ----

Spc7110Board::Spc7110Board(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram,
                           std::span<std::uint8_t> clock, int crystal)
    : third_(rom.size() == kWithThird ? rom.last(kProgram) : std::span<const std::uint8_t>()),
      chip_(rom.first(std::min(rom.size(), kProgram)),
            rom.subspan(std::min(rom.size(), kProgram))
                .first(rom.size() - std::min(rom.size(), kProgram) - third_.size()),
            ram),
      divider_(devices::Rtc4513::kSpeed, crystal) {
  if (!clock.empty()) {
    clock_.emplace(clock);
  }
}

void Spc7110Board::power_on() {
  chip_.reset();
  divider_.reset();
  if (clock_) {
    clock_->power_on();
  }
}

void Spc7110Board::run(int clocks) {
  chip_.run(clocks);
  if (clock_) {
    clock_->run(divider_.take(clocks));
  }
}

std::uint8_t Spc7110Board::read(std::uint32_t address, std::uint8_t open) {
  const std::uint32_t bank = address >> 16;
  if (bank == 0x50 || bank == 0x58) { // two of the registers, for DMA
    return chip_.read_register(bank == 0x50 ? 0 : 8);
  }
  if (region(address) == Region::Registers) {
    const std::uint32_t low = address & 0xFFFF;
    if (low < 0x4840) {
      return chip_.read_register(low & 0x3F);
    }
    return clock_ && low <= 0x4842 ? clock_->read(low & 3, open) : open;
  }
  if (region(address) == Region::Nothing && (bank & 0xF0) != 0x40) {
    return open;
  }
  return peek(address);
}

void Spc7110Board::write(std::uint32_t address, std::uint8_t value) {
  const std::uint32_t low = address & 0xFFFF;
  if (region(address) == Region::Ram) {
    chip_.write_ram((address >> 16 & 0x3F) * 0x2000 + low % 0x2000, value);
  } else if (region(address) == Region::Registers && low < 0x4840) {
    chip_.write_register(low & 0x3F, value);
  } else if (region(address) == Region::Registers && clock_ && low <= 0x4842) {
    clock_->write(low & 3, value);
  }
}

std::uint8_t Spc7110Board::peek(std::uint32_t address) const {
  constexpr std::uint8_t kNothing = 0xFF;
  switch (region(address)) {
  case Region::Rom:
  case Region::LowRom:
    return chip_.read_rom(address & 0x3FFFFF);
  case Region::Ram:
    return chip_.read_ram((address >> 16 & 0x3F) * 0x2000 + (address & 0x1FFF));
  default:
    return address >> 20 == 4 && !third_.empty() ? third_[address % third_.size()] : kNothing;
  }
}

void Spc7110Board::sync_state(emu::StateArchive& archive) {
  chip_.sync_state(archive);
  if (clock_) {
    clock_->sync_state(archive);
  }
  divider_.sync_state(archive);
}

// ---- Sharp's clock ----

void SharpClock::power_on() {
  mode_ = Mode::Read;
  index_ = -1;
  if (std::ranges::all_of(digits_, [](std::uint8_t digit) { return digit == 0; })) { // from an empty battery
    constexpr std::array<std::uint8_t, kKept> kStart = {0, 0, 0, 0, 0, 0, 1, 0, 1, 5, 9, 9, 0};
    std::ranges::copy(kStart, digits_.begin());
  }
}

void SharpClock::put_two(Digit at, int value) {
  digits_[at] = static_cast<std::uint8_t>(value % 10);
  digits_[at + 1U] = static_cast<std::uint8_t>(value / 10);
}

void SharpClock::run(int clocks) {
  clocks_ += clocks;
  for (; clocks_ >= crystal_; clocks_ -= crystal_) {
    tick();
  }
}

void SharpClock::tick() {
  constexpr int kSixty = 60;
  constexpr int kHours = 24;
  if (two(kSecond) + 1 < kSixty) {
    put_two(kSecond, two(kSecond) + 1);
    return;
  }
  put_two(kSecond, 0);
  if (two(kMinute) + 1 < kSixty) {
    put_two(kMinute, two(kMinute) + 1);
    return;
  }
  put_two(kMinute, 0);
  if (two(kHour) + 1 < kHours) {
    put_two(kHour, two(kHour) + 1);
    return;
  }
  put_two(kHour, 0);
  next_day();
}

namespace {

constexpr int kMonths = 12;

int days_in(int year, int month) {
  constexpr std::array<int, kMonths> kDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  return kDays[static_cast<std::size_t>(std::clamp(month, 1, kMonths) - 1)] + (month == 2 && leap ? 1 : 0);
}

} // namespace

void SharpClock::next_day() {
  digits_[kWeekday] = static_cast<std::uint8_t>((digits_[kWeekday] + 1) % 7);
  if (two(kDay) < days_in(year(), digits_[kMonth])) {
    put_two(kDay, two(kDay) + 1);
    return;
  }
  put_two(kDay, 1);
  if (digits_[kMonth] < kMonths) {
    ++digits_[kMonth];
    return;
  }
  digits_[kMonth] = 1;
  const int next = year() + 1 - 1000;
  digits_[kYear] = static_cast<std::uint8_t>(next % 10);
  digits_[10] = static_cast<std::uint8_t>(next / 10 % 10);
  digits_[11] = static_cast<std::uint8_t>(next / 100 & 15);
}

// By counting from the first of January 1000, which was a Wednesday in this calendar.
void SharpClock::find_weekday() {
  int days = 3;
  for (int y = 1000; y < year(); ++y) {
    days += days_in(y, 2) == 29 ? 366 : 365;
  }
  for (int month = 1; month < digits_[kMonth]; ++month) {
    days += days_in(year(), month);
  }
  digits_[kWeekday] = static_cast<std::uint8_t>((days + std::max(two(kDay), 1) - 1) % 7);
}

std::uint8_t SharpClock::read(std::uint32_t address, std::uint8_t open) {
  constexpr std::uint8_t kMark = 15; // before the digits and after them
  if ((address & 1) != 0) {
    return open;
  }
  if (mode_ != Mode::Read) {
    return 0;
  }
  if (index_ < 0) {
    index_ = 0;
    return kMark;
  }
  if (index_ > kWeekday) {
    index_ = -1;
    return kMark;
  }
  return digits_[static_cast<std::size_t>(index_++)];
}

void SharpClock::write(std::uint32_t address, std::uint8_t value) {
  constexpr unsigned kToRead = 0x0D;
  constexpr unsigned kToCommand = 0x0E;
  constexpr unsigned kNothing = 0x0F;
  constexpr unsigned kClear = 4;
  const unsigned digit = value & 15;
  if ((address & 1) == 0 || digit == kNothing) {
    return;
  }
  if (digit == kToRead) {
    mode_ = Mode::Read;
    index_ = -1;
  } else if (digit == kToCommand) {
    mode_ = Mode::Command;
  } else if (mode_ == Mode::Command) {
    mode_ = digit == 0 ? Mode::Write : Mode::Ready;
    index_ = digit == 0 ? 0 : -1;
    if (digit == kClear) {
      std::ranges::fill(digits_, std::uint8_t{0});
    }
  } else if (mode_ == Mode::Write && index_ >= 0 && index_ < kWeekday) {
    digits_[static_cast<std::size_t>(index_++)] = static_cast<std::uint8_t>(digit);
    if (index_ == kWeekday) {
      find_weekday();
    }
  }
}

void SharpClock::sync_state(emu::StateArchive& archive) {
  archive.section("sharp_clock", 1, [&] {
    archive.sync("clocks", clocks_);
    archive.sync("mode", mode_);
    archive.sync("index", index_);
    index_ = std::clamp<std::int8_t>(index_, -1, kWeekday + 1);
  });
}

} // namespace vitrine::cores::snes
