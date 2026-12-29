// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/hg51b/*, ares/sfc/coprocessor/hitachidsp/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/cpu/hg51b/hg51b.h"

#include "common/mirrored.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kWord = 0xFFFFFF;
constexpr std::uint32_t kSign = 0x800000;
constexpr std::uint16_t kBankMask = 0x7FFF;

constexpr std::int32_t signed_word(std::uint32_t value) { return static_cast<std::int32_t>(value << 8) >> 8; }
constexpr std::uint8_t byte_of(std::uint32_t word, unsigned number) {
  return static_cast<std::uint8_t>(word >> (number * 8));
}
constexpr std::uint32_t with_byte(std::uint32_t word, unsigned number, std::uint8_t value) {
  const unsigned shift = number * 8;
  return ((word & ~(0xFFU << shift)) | static_cast<std::uint32_t>(value) << shift) & kWord;
}
constexpr std::uint16_t half_with_byte(std::uint16_t half, unsigned number, std::uint8_t value) {
  return static_cast<std::uint16_t>(with_byte(half, number, value));
}

constexpr std::array<std::uint32_t, 16> kConstants = {0x000000, 0xFFFFFF, 0x00FF00, 0xFF0000, 0x00FFFF, 0xFFFF00,
                                                      0x800000, 0x7FFFFF, 0x008000, 0x007FFF, 0xFF7FFF, 0xFFFF7F,
                                                      0x010000, 0xFEFFFF, 0x000100, 0x00FEFF};

} // namespace

bool Hg51b::load(std::span<const std::uint8_t> table) {
  if (table.size() != kTableSize) {
    return false;
  }
  for (std::size_t index = 0; index < table_.size(); ++index) {
    const auto bytes = table.subspan(index * 3, 3);
    table_[index] = bytes[0] | static_cast<std::uint32_t>(bytes[1]) << 8 | static_cast<std::uint32_t>(bytes[2]) << 16;
  }
  return true;
}

void Hg51b::power_on() {
  left_ = 0;
  own_.fill(0);
  pages_ = {};
  bank_ = next_bank_ = 0;
  pc_ = 0;
  flags_ = {};
  a_ = data_ = address_ = table_data_ = ram_data_ = ram_address_ = 0;
  product_ = 0;
  general_.fill(0);
  stack_.fill(0);
  locked_up_ = false;
  halted_ = true;
  quiet_ = ended_ = line_ = false;
  one_rom_ = true;
  rom_time_ = ram_time_ = 3;
  sleeps_ = false;
  sleep_left_ = 0;
  vectors_.fill(0);
  page_ = 0;
  page_wanted_ = loads_ = false;
  loaded_ = 0;
  base_ = 0;
  start_bank_ = 0;
  start_pc_ = 0;
  copies_ = false;
  source_ = target_ = 0;
  length_ = copied_ = 0;
  access_left_ = 0;
  access_writes_ = false;
  access_address_ = 0;
}

// ---- the bus ----

Hg51b::Place Hg51b::find(std::uint32_t address) {
  if ((address & 0x408000) == 0x008000 || (address & 0xC00000) == 0xC00000) {
    return {Memory::Rom, (address & 0x3F0000) >> 1 | (address & 0x7FFF)};
  }
  if ((address & 0xF88000) == 0x700000) {
    return {Memory::Ram, (address & 0x070000) >> 1 | (address & 0x7FFF)};
  }
  if ((address & 0x40E000) == 0x006000) {
    return (address & 0x0C00) == 0x0C00 ? Place{Memory::Registers, address & 0x3FF}
                                        : Place{Memory::Own, address & 0xFFF};
  }
  return {Memory::None, 0};
}

std::uint8_t Hg51b::read(std::uint32_t address) const {
  const Place place = find(address);
  switch (place.what) {
  case Memory::Rom:
    return rom_.empty() ? std::uint8_t{0} : rom_[mirrored(place.at, rom_.size())];
  case Memory::Ram:
    return ram_.empty() ? std::uint8_t{0} : ram_[mirrored(place.at, ram_.size())];
  case Memory::Own:
    return own_[place.at];
  case Memory::Registers:
    return read_register(place.at);
  default:
    return 0;
  }
}

void Hg51b::write(std::uint32_t address, std::uint8_t value) {
  const Place place = find(address);
  switch (place.what) {
  case Memory::Ram:
    if (!ram_.empty()) {
      ram_[mirrored(place.at, ram_.size())] = value;
    }
    break;
  case Memory::Own:
    own_[place.at] = value;
    break;
  case Memory::Registers:
    write_register(place.at, value);
    break;
  default:
    break;
  }
}

std::uint8_t Hg51b::console_read(std::uint32_t address, std::uint8_t open) const {
  constexpr std::uint32_t kVectors = 0x00FFC0;
  const Place place = find(address);
  if (place.what == Memory::None) {
    return open;
  }
  if (place.what == Memory::Rom && busy()) { // the chip has the ROM, and gives vectors of its own
    return (address & 0x7FFFC0) == kVectors ? read_register(0x340 | (address & 0x3F)) : open;
  }
  return read(address);
}

void Hg51b::console_write(std::uint32_t address, std::uint8_t value) { write(address, value); }

std::uint8_t Hg51b::peek(std::uint32_t address) const {
  constexpr std::uint8_t kNothing = 0xFF;
  return find(address).what == Memory::None ? kNothing : read(address);
}

std::uint8_t Hg51b::read_register(std::uint32_t number) const {
  switch (number) {
  case 0x340:
  case 0x341:
  case 0x342:
    return byte_of(source_, number - 0x340);
  case 0x343:
  case 0x344:
    return byte_of(length_, number - 0x343);
  case 0x345:
  case 0x346:
  case 0x347:
    return byte_of(target_, number - 0x345);
  case 0x348:
    return page_;
  case 0x349:
  case 0x34A:
  case 0x34B:
    return byte_of(base_, number - 0x349);
  case 0x34C:
    return static_cast<std::uint8_t>((pages_[0].locked ? 1 : 0) | (pages_[1].locked ? 2 : 0));
  case 0x34D:
  case 0x34E:
    return byte_of(start_bank_, number - 0x34D);
  case 0x34F:
    return start_pc_;
  case 0x350:
    return static_cast<std::uint8_t>(ram_time_ | rom_time_ << 4);
  case 0x351:
    return quiet_ ? 1 : 0;
  case 0x352:
    return one_rom_ ? 1 : 0;
  case 0x353:
  case 0x354:
  case 0x355:
  case 0x356:
  case 0x357:
  case 0x359:
  case 0x35B:
  case 0x35C:
  case 0x35D:
  case 0x35E:
  case 0x35F:
    return static_cast<std::uint8_t>((sleeps_ ? 1 : 0) | (ended_ ? 2 : 0) | (busy() || !halted_ ? 0x40 : 0) |
                                     (busy() ? 0x80 : 0));
  default:
    break;
  }
  if (number >= 0x360 && number < 0x380) {
    return vectors_[number - 0x360];
  }
  if (number >= 0x380 && (number & 0x3F) < 0x30) {
    return byte_of(general_[(number & 0x3F) / 3], (number & 0x3F) % 3);
  }
  return 0;
}

void Hg51b::write_register(std::uint32_t number, std::uint8_t value) {
  constexpr std::uint8_t kSleepUnit = 32;
  switch (number) {
  case 0x340:
  case 0x341:
  case 0x342:
    source_ = with_byte(source_, number - 0x340, value);
    return;
  case 0x343:
  case 0x344:
    length_ = half_with_byte(length_, number - 0x343, value);
    return;
  case 0x345:
  case 0x346:
  case 0x347:
    target_ = with_byte(target_, number - 0x345, value);
    if (number == 0x347 && halted_) {
      copies_ = true;
      copied_ = 0;
    }
    return;
  case 0x348:
    page_ = value & 1;
    if (halted_) {
      bank_ = start_bank_;
      page_wanted_ = true;
      begin_page();
    }
    return;
  case 0x349:
  case 0x34A:
  case 0x34B:
    base_ = with_byte(base_, number - 0x349, value);
    return;
  case 0x34C:
    pages_[0].locked = (value & 1) != 0;
    pages_[1].locked = (value & 2) != 0;
    return;
  case 0x34D:
  case 0x34E:
    start_bank_ = half_with_byte(start_bank_, number - 0x34D, value) & kBankMask;
    return;
  case 0x34F:
    start_pc_ = value;
    if (halted_) {
      halted_ = false;
      bank_ = start_bank_;
      pc_ = start_pc_;
    }
    return;
  case 0x350:
    ram_time_ = value & 7;
    rom_time_ = value >> 4 & 7;
    return;
  case 0x351:
    quiet_ = (value & 1) != 0;
    if (quiet_) {
      ended_ = line_ = false;
    }
    return;
  case 0x352:
    one_rom_ = (value & 1) != 0;
    return;
  case 0x353:
    locked_up_ = false;
    halted_ = true;
    return;
  case 0x355:
  case 0x356:
  case 0x357:
  case 0x358:
  case 0x359:
  case 0x35A:
  case 0x35B:
  case 0x35C:
    sleeps_ = true;
    sleep_left_ = static_cast<std::uint8_t>((number - 0x355) * kSleepUnit);
    return;
  case 0x35D:
    sleeps_ = false;
    return;
  case 0x35E:
    ended_ = false; // the line stays
    return;
  default:
    break;
  }
  if (number >= 0x360 && number < 0x380) {
    vectors_[number - 0x360] = value;
  } else if (number >= 0x380 && (number & 0x3F) < 0x30) {
    std::uint32_t& word = general_[(number & 0x3F) / 3];
    word = with_byte(word, (number & 0x3F) % 3, value);
  }
}

int Hg51b::access_time(std::uint32_t address) const {
  const Memory what = find(address).what;
  return what == Memory::Rom ? 1 + rom_time_ : what == Memory::Ram ? 1 + ram_time_ : 0;
}

// ---- time ----

void Hg51b::run(int clocks) {
  left_ += clocks;
  while (left_ > 0) {
    if (locked_up_) {
      step(1);
    } else if (sleeps_) {
      sleep();
    } else if (loads_) {
      step_page();
    } else if (copies_) {
      step_copy();
    } else if (halted_) {
      step(1);
    } else {
      execute();
    }
  }
}

void Hg51b::step(int clocks) {
  left_ -= clocks;
  if (access_left_ == 0) {
    return;
  }
  if (access_left_ > clocks) {
    access_left_ = static_cast<std::uint8_t>(access_left_ - clocks);
    return;
  }
  access_left_ = 0;
  if (access_writes_) {
    write(access_address_, static_cast<std::uint8_t>(data_));
  } else {
    data_ = read(access_address_);
  }
}

void Hg51b::sleep() {
  step(1);
  if (sleep_left_ != 0 && --sleep_left_ == 0) {
    sleeps_ = false;
  }
}

void Hg51b::halt() {
  halted_ = true;
  if (!quiet_) {
    ended_ = line_ = true;
  }
}

void Hg51b::begin_page() {
  loads_ = true;
  loaded_ = 0;
  pages_[page_].address = page_address();
}

// One instruction of a page.
void Hg51b::step_page() {
  Page& page = pages_[page_];
  std::uint32_t address = (page.address + loaded_ * 2U) & kWord;
  step(access_time(address));
  const std::uint8_t low = read(address);
  address = (address + 1) & kWord;
  step(access_time(address));
  page.code[loaded_] = static_cast<std::uint16_t>(low | read(address) << 8);
  if (++loaded_ == kPage) {
    loads_ = page_wanted_ = false;
  }
}

void Hg51b::step_copy() {
  if (copied_ == length_) {
    copies_ = false;
    return;
  }
  const std::uint32_t source = (source_ + copied_) & kWord;
  const std::uint32_t target = (target_ + copied_) & kWord;
  const Memory from = find(source).what;
  if (from == find(target).what && (from == Memory::Rom || from == Memory::Ram)) {
    locked_up_ = true;
    return;
  }
  step(access_time(source));
  const std::uint8_t value = read(source);
  step(access_time(target));
  write(target, value);
  ++copied_;
}

// ---- the program ----

// True if the page that the program is in is there. If not, it is fetched, or everything ends.
bool Hg51b::find_page() {
  const std::uint32_t address = page_address();
  for (int side = 0; side < 2; ++side) {
    if (pages_[page_].address == address) {
      return true;
    }
    page_ ^= 1;
  }
  page_ ^= 1; // rather the one that it isn't in
  if (pages_[page_].locked) {
    page_ ^= 1;
  }
  if (pages_[page_].locked) {
    halt();
  } else {
    begin_page();
  }
  return false;
}

// The second page follows on the first, with the bank that the program has prepared.
void Hg51b::advance() {
  if (++pc_ != 0) {
    return;
  }
  if (page_ == 1) {
    halt();
    return;
  }
  page_ = 1;
  if (pages_[page_].locked) {
    halt();
    return;
  }
  bank_ = next_bank_;
}

void Hg51b::execute() {
  if (!find_page()) {
    return;
  }
  const std::uint16_t code = pages_[page_].code[pc_];
  advance();
  step(1);
  switch (code >> 10) {
  case 0x02:
  case 0x0A:
    branch(code, true, code >> 13 != 0);
    break;
  case 0x03:
  case 0x0B:
    branch(code, flags_.z, code >> 13 != 0);
    break;
  case 0x04:
  case 0x0C:
    branch(code, flags_.c, code >> 13 != 0);
    break;
  case 0x05:
  case 0x0D:
    branch(code, flags_.n, code >> 13 != 0);
    break;
  case 0x06:
  case 0x0E:
    branch(code, flags_.v, code >> 13 != 0);
    break;
  case 0x07: // until the bus is ready
    if (access_left_ != 0) {
      step(access_left_);
    }
    break;
  case 0x09:
    skip(code);
    break;
  case 0x0F: { // back
    const std::uint32_t to = stack_.front();
    std::shift_left(stack_.begin(), stack_.end(), 1);
    stack_.back() = 0;
    bank_ = static_cast<std::uint16_t>(to >> 8);
    pc_ = static_cast<std::uint8_t>(to);
    step(2);
    break;
  }
  case 0x10:
    address_ = (address_ + 1) & kWord;
    break;
  case 0x16:
    if ((code >> 8 & 3) == 1) {
      a_ = with_flags(static_cast<std::uint32_t>(static_cast<std::int8_t>(a_)));
    } else if ((code >> 8 & 3) == 2) {
      a_ = with_flags(static_cast<std::uint32_t>(static_cast<std::int16_t>(a_)));
    }
    break;
  case 0x18:
  case 0x19:
  case 0x1F:
    load_register(code);
    break;
  case 0x1A:
  case 0x1B:
    move_ram(code, false);
    break;
  case 0x1C:
    table_data_ = table_[a_ & 0x3FF];
    break;
  case 0x1D:
    table_data_ = table_[code & 0x3FF];
    break;
  case 0x38:
    if ((code >> 8 & 3) < 2) {
      set(code & 0x7F, (code & 0x100) != 0 ? data_ : a_);
    }
    break;
  case 0x3A:
  case 0x3B:
    move_ram(code, true);
    break;
  case 0x3C:
    std::swap(a_, general_[code & 15]);
    break;
  case 0x3E:
    a_ = ram_data_ = ram_address_ = 0;
    next_bank_ = 0;
    break;
  case 0x3F:
    halt();
    break;
  default:
    if (code >= 0xC000 && code < 0xE000) {
      shift(code);
    } else if ((code >= 0x8000 && code < 0xC000) || (code >= 0x4800 && code < 0x5800)) {
      calculate(code);
    }
    break;
  }
}

void Hg51b::branch(std::uint16_t code, bool taken, bool returns) {
  constexpr std::uint16_t kFar = 0x200;
  if (!taken) {
    return;
  }
  if (returns) {
    std::shift_right(stack_.begin(), stack_.end(), 1);
    stack_.front() = static_cast<std::uint32_t>(bank_) << 8 | pc_;
  }
  if ((code & kFar) != 0) {
    bank_ = next_bank_;
  }
  pc_ = static_cast<std::uint8_t>(code);
  step(2);
}

void Hg51b::skip(std::uint16_t code) {
  const std::array<bool, 4> flags = {flags_.v, flags_.c, flags_.z, flags_.n};
  if (flags[code >> 8 & 3] == ((code & 1) != 0)) {
    advance();
    step(1);
  }
}

void Hg51b::load_register(std::uint16_t code) {
  const auto value = static_cast<std::uint8_t>(code);
  switch (code >> 8) {
  case 0x60:
    a_ = get(code & 0x7F);
    break;
  case 0x61:
    data_ = get(code & 0x7F);
    break;
  case 0x62:
    address_ = get(code & 0x7F);
    break;
  case 0x63:
    next_bank_ = general_[code & 15] & kBankMask;
    break;
  case 0x64:
    a_ = value;
    break;
  case 0x65:
    data_ = value;
    break;
  case 0x66:
    address_ = value;
    break;
  case 0x67:
    next_bank_ = value;
    break;
  case 0x7C:
  case 0x7D:
    next_bank_ = half_with_byte(next_bank_, code >> 8 & 1, value) & kBankMask;
    break;
  default:
    break;
  }
}

// A register, or a byte in the instruction.
std::uint32_t Hg51b::operand(std::uint16_t code) {
  constexpr std::uint16_t kInside = 0x400;
  return (code & kInside) != 0 ? code & 0xFFU : get(code & 0x7F);
}

void Hg51b::calculate(std::uint16_t code) {
  constexpr std::array<unsigned, 4> kShifts = {0, 1, 8, 16};
  const std::uint32_t second = operand(code);
  const std::uint32_t first = a_ << kShifts[code >> 8 & 3] & kWord;
  switch (code >> 11) {
  case 0x09:
    subtract(second, first);
    break;
  case 0x0A:
    subtract(first, second);
    break;
  case 0x10:
    a_ = add(first, second);
    break;
  case 0x11:
    a_ = subtract(second, first);
    break;
  case 0x12:
    a_ = subtract(first, second);
    break;
  case 0x13:
    product_ = static_cast<std::uint64_t>(std::int64_t{signed_word(a_)} * signed_word(second)) & 0xFFFFFFFFFFFF;
    break;
  case 0x14:
    a_ = with_flags(~first ^ second);
    break;
  case 0x15:
    a_ = with_flags(first ^ second);
    break;
  case 0x16:
    a_ = with_flags(first & second);
    break;
  case 0x17:
    a_ = with_flags(first | second);
    break;
  default:
    break;
  }
}

void Hg51b::shift(std::uint16_t code) {
  constexpr unsigned kMost = 24;
  unsigned count = operand(code) & 31;
  count = count > kMost ? 0 : count;
  switch (code >> 11 & 3) {
  case 0:
    a_ = with_flags(a_ >> count);
    break;
  case 1:
    a_ = with_flags(static_cast<std::uint32_t>(signed_word(a_) >> count));
    break;
  case 2:
    a_ = with_flags(a_ >> count | a_ << (kMost - count));
    break;
  default:
    a_ = with_flags(a_ << count);
    break;
  }
}

// One of three bytes between the chip's RAM and the word that goes there.
void Hg51b::move_ram(std::uint16_t code, bool writes) {
  constexpr std::uint16_t kInside = 0x400;
  constexpr std::uint32_t kMirror = 0x400;
  const unsigned byte = code >> 8 & 3;
  if (byte == 3) {
    return;
  }
  std::uint32_t address = ((code & kInside) != 0 ? ram_address_ + (code & 0xFFU) : a_) & 0xFFF;
  address -= address >= kOwnRam ? kMirror : 0;
  if (writes) {
    own_[address] = byte_of(ram_data_, byte);
  } else {
    ram_data_ = with_byte(ram_data_, byte, own_[address]);
  }
}

void Hg51b::begin_access(bool writes, int time) {
  access_writes_ = writes;
  access_address_ = address_;
  access_left_ = static_cast<std::uint8_t>(std::max(time, 1));
}

std::uint32_t Hg51b::get(unsigned number) {
  switch (number) {
  case 0x01:
    return static_cast<std::uint32_t>(product_ >> 24) & kWord;
  case 0x02:
    return static_cast<std::uint32_t>(product_) & kWord;
  case 0x03:
    return data_;
  case 0x08:
    return table_data_;
  case 0x0C:
    return ram_data_;
  case 0x13:
    return address_;
  case 0x1C:
    return ram_address_;
  case 0x20:
    return pc_;
  case 0x28:
    return next_bank_;
  case 0x2E:
    begin_access(false, rom_time_);
    return 0;
  case 0x2F:
    begin_access(false, ram_time_);
    return 0;
  default:
    return number >= 0x60 ? general_[number & 15] : number >= 0x50 ? kConstants[number & 15] : 0;
  }
}

void Hg51b::set(unsigned number, std::uint32_t value) {
  constexpr std::uint64_t kHalf = kWord;
  switch (number) {
  case 0x01:
    product_ = (product_ & kHalf) | std::uint64_t{value} << 24;
    break;
  case 0x02:
    product_ = (product_ & kHalf << 24) | value;
    break;
  case 0x03:
    data_ = value;
    break;
  case 0x08:
    table_data_ = value;
    break;
  case 0x0C:
    ram_data_ = value;
    break;
  case 0x13:
    address_ = value;
    break;
  case 0x1C:
    ram_address_ = value;
    break;
  case 0x20:
    pc_ = static_cast<std::uint8_t>(value);
    break;
  case 0x28:
    next_bank_ = value & kBankMask;
    break;
  case 0x2E:
    begin_access(true, rom_time_);
    break;
  case 0x2F:
    begin_access(true, ram_time_);
    break;
  default:
    if (number >= 0x60) {
      general_[number & 15] = value;
    }
    break;
  }
}

std::uint32_t Hg51b::with_flags(std::uint32_t value) {
  value &= kWord;
  flags_.n = (value & kSign) != 0;
  flags_.z = value == 0;
  return value;
}
std::uint32_t Hg51b::add(std::uint32_t first, std::uint32_t second) {
  const std::uint32_t sum = first + second;
  flags_.c = sum > kWord;
  flags_.v = (~(first ^ second) & (first ^ sum) & kSign) != 0;
  return with_flags(sum);
}
std::uint32_t Hg51b::subtract(std::uint32_t first, std::uint32_t second) {
  const std::uint32_t rest = first - second;
  flags_.c = first >= second;
  flags_.v = (~(first ^ second) & (first ^ rest) & kSign) != 0;
  return with_flags(rest);
}

// ---- states ----

void Hg51b::sync_state(emu::StateArchive& archive) {
  archive.section("hg51b", 1, [&] {
    archive.sync("left", left_);
    archive.sync_array("own", std::span(own_));
    for (Page& page : pages_) {
      archive.sync("address", page.address);
      archive.sync("locked", page.locked);
      archive.sync_array("code", std::span(page.code));
    }
    archive.sync("bank", bank_);
    archive.sync("pc", pc_);
    archive.sync("n", flags_.n);
    archive.sync("z", flags_.z);
    archive.sync("c", flags_.c);
    archive.sync("v", flags_.v);
    archive.sync("a", a_);
    archive.sync("next_bank", next_bank_);
    archive.sync("product", product_);
    archive.sync("data", data_);
    archive.sync("bus_address", address_);
    archive.sync("table_data", table_data_);
    archive.sync("ram_data", ram_data_);
    archive.sync("ram_address", ram_address_);
    archive.sync_array("general", std::span(general_));
    archive.sync_array("stack", std::span(stack_));
    archive.sync("locked_up", locked_up_);
    archive.sync("halted", halted_);
    archive.sync("quiet", quiet_);
    archive.sync("ended", ended_);
    archive.sync("line", line_);
    archive.sync("one_rom", one_rom_);
    archive.sync("rom_time", rom_time_);
    archive.sync("ram_time", ram_time_);
    archive.sync("sleeps", sleeps_);
    archive.sync("sleep_left", sleep_left_);
    archive.sync_array("vectors", std::span(vectors_));
    archive.sync("page", page_);
    archive.sync("page_wanted", page_wanted_);
    archive.sync("loads", loads_);
    archive.sync("loaded", loaded_);
    archive.sync("base", base_);
    archive.sync("start_bank", start_bank_);
    archive.sync("start_pc", start_pc_);
    archive.sync("copies", copies_);
    archive.sync("source", source_);
    archive.sync("target", target_);
    archive.sync("length", length_);
    archive.sync("copied", copied_);
    archive.sync("access_left", access_left_);
    archive.sync("access_writes", access_writes_);
    archive.sync("access_address", access_address_);
    page_ &= 1;
    loaded_ = std::min<std::uint16_t>(loaded_, kPage - 1);
  });
}

} // namespace vitrine::devices
