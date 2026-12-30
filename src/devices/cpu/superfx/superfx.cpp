// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/gsu/*, ares/sfc/coprocessor/superfx/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/cpu/superfx/superfx.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kNop = 0x01;
constexpr std::uint16_t kSign = 0x8000;
constexpr std::uint8_t kLastRomBank = 0x5F;
constexpr std::uint8_t kFirstRamBank = 0x70;

// The plot options' bits.
constexpr std::uint8_t kPlotNought = 0x01;
constexpr std::uint8_t kDither = 0x02;
constexpr std::uint8_t kUpperNibble = 0x04;
constexpr std::uint8_t kFreezeUpper = 0x08;
constexpr std::uint8_t kAsObjects = 0x10;

constexpr int as_signed(unsigned value) { return static_cast<std::int16_t>(value); }
constexpr int as_signed_byte(unsigned value) { return static_cast<std::int8_t>(value); }

} // namespace

SuperFx::SuperFx(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram)
    : rom_(rom), ram_(ram), rom_mask_(static_cast<std::uint32_t>(std::bit_ceil(rom.size()) - 1)),
      ram_mask_(static_cast<std::uint32_t>(std::bit_floor(ram.size()) - 1)) {
  reset();
}

void SuperFx::reset() {
  left_ = 0;
  registers_.fill(0);
  pointer_set_ = program_set_ = false;
  done();
  pipe_ = kNop;
  zero_ = carry_ = sign_ = overflow_ = running_ = interrupt_ = false;
  unused_flags_ = 0;
  bank_ = rom_bank_ = 0;
  ram_bank_ = false;
  cache_base_ = 0;
  screen_ = height_ = depth_mode_ = color_ = options_ = 0;
  rom_ours_ = ram_ours_ = quiet_ = fast_multiply_ = fast_ = false;
  rom_wait_ = ram_wait_ = 0;
  rom_byte_ = ram_byte_ = 0;
  ram_address_ = last_address_ = 0;
  cache_.fill(0);
  empty_cache();
  dots_ = {};
}

void SuperFx::run(int clocks) {
  constexpr int kIdle = 6;
  left_ += clocks;
  while (left_ > 0) {
    if (!running_) { // what was on its way still arrives
      step(rom_wait_ != 0 || ram_wait_ != 0 ? std::min(left_, kIdle) : left_);
    } else if (must_wait()) {
      step(kIdle);
    } else {
      execute();
    }
  }
}

// ---- time and the memories ----

// A byte that is due while the memory is the console's stays due.
void SuperFx::step(int clocks) {
  left_ -= clocks;
  if (rom_wait_ != 0) {
    rom_wait_ = std::max(rom_wait_ - clocks, rom_ours_ ? 0 : 1);
    if (rom_wait_ == 0) {
      rom_byte_ = read_memory(static_cast<std::uint32_t>(rom_bank_) << 16 | registers_[kRomPointer]);
    }
  }
  if (ram_wait_ != 0) {
    ram_wait_ = std::max(ram_wait_ - clocks, ram_ours_ ? 0 : 1);
    if (ram_wait_ == 0) {
      write_ram((ram_bank_ ? 0x10000U : 0U) | ram_address_, ram_byte_);
    }
  }
}

std::uint8_t SuperFx::read_memory(std::uint32_t address) const {
  const std::uint32_t bank = address >> 16;
  if (bank < 0x40) { // the upper halves of the banks one after the other
    return rom_at((address & 0x3F0000) >> 1 | (address & 0x7FFF));
  }
  if (bank <= kLastRomBank) {
    return rom_at(address);
  }
  return (bank & 0xFE) == kFirstRamBank && !ram_.empty() ? ram_[address & ram_mask_] : std::uint8_t{0};
}

void SuperFx::write_ram(std::uint32_t place, std::uint8_t value) {
  if (!ram_.empty()) {
    ram_[place & ram_mask_] = value;
  }
}

void SuperFx::finish_rom() {
  if (rom_wait_ != 0) {
    step(rom_wait_);
  }
}
void SuperFx::finish_ram() {
  if (ram_wait_ != 0) {
    step(ram_wait_);
  }
}

std::uint8_t SuperFx::buffered_rom() {
  finish_rom();
  return rom_byte_;
}
void SuperFx::begin_rom() { rom_wait_ = access_time(); }

std::uint8_t SuperFx::load(std::uint16_t address) {
  finish_ram();
  return read_memory((ram_bank_ ? 0x710000U : 0x700000U) | address);
}
void SuperFx::store(std::uint16_t address, std::uint8_t value) {
  finish_ram();
  ram_wait_ = access_time();
  ram_address_ = address;
  ram_byte_ = value;
}
void SuperFx::store_word(std::uint16_t address, std::uint16_t value) {
  store(address, static_cast<std::uint8_t>(value));
  store(address ^ 1U, static_cast<std::uint8_t>(value >> 8));
}
std::uint16_t SuperFx::load_word(std::uint16_t address) {
  const unsigned low = load(address);
  return static_cast<std::uint16_t>(low | static_cast<unsigned>(load(address ^ 1U)) << 8);
}

std::uint8_t SuperFx::fetch(std::uint16_t address) {
  const auto offset = static_cast<std::uint16_t>(address - cache_base_);
  if (offset < kCacheSize) {
    if (cached_[offset / kCacheRow]) {
      step(fast_ ? 1 : 2);
      return cache_[offset];
    }
    const std::size_t row = offset / kCacheRow * kCacheRow;
    const auto from = static_cast<std::uint32_t>(bank_) << 16 | ((cache_base_ + row) & 0xFFF0);
    for (std::size_t index = 0; index < kCacheRow; ++index) {
      step(access_time());
      cache_[row + index] = read_memory(static_cast<std::uint32_t>(from + index));
    }
    cached_[offset / kCacheRow] = true;
    return cache_[offset];
  }
  if (bank_ <= kLastRomBank) {
    finish_rom();
  } else {
    finish_ram();
  }
  step(access_time());
  return read_memory(static_cast<std::uint32_t>(bank_) << 16 | address);
}

std::uint8_t SuperFx::next() {
  const std::uint8_t fetched = pipe_;
  pipe_ = fetch(++registers_[kProgram]);
  return fetched;
}

// The console can take the memories away at any time. An instruction that would need one then doesn't begin.
bool SuperFx::fetch_must_wait() const {
  constexpr unsigned kLongest = 2; // bytes behind an instruction's first
  if (bank_ <= kLastRomBank ? rom_ours_ : ram_ours_) {
    return false;
  }
  for (unsigned ahead = 0; ahead <= kLongest; ++ahead) {
    const auto offset = static_cast<std::uint16_t>(registers_[kProgram] + ahead - cache_base_);
    if (offset >= kCacheSize || !cached_[offset / kCacheRow]) {
      return true;
    }
  }
  return false;
}
bool SuperFx::must_wait() const {
  if (rom_ours_ && ram_ours_) {
    return false;
  }
  if (fetch_must_wait()) {
    return true;
  }
  const unsigned row = pipe_ >> 4;
  const unsigned low = pipe_ & 15;
  if (!rom_ours_ && rom_wait_ != 0 && (pipe_ == 0xDF || pipe_ == 0xEF)) {
    return true;
  }
  const bool stores = (row == 3 && low < 12) || (row == 4 && low <= 12) || pipe_ == 0x90 ||
                      ((row == 10 || row == 15) && (alt1_ || alt2_)) || (pipe_ == 0xDF && ram_wait_ != 0);
  return !ram_ours_ && stores;
}

// ---- the registers, for the console ----

std::uint8_t SuperFx::read(unsigned address) {
  constexpr unsigned kCache = 0x100;
  constexpr unsigned kRegisters = 0x20;
  constexpr std::uint8_t kVersion = 4;
  address &= 0x3FF;
  if (address >= kCache && address < kCache + kCacheSize) {
    return cache_[(address - kCache + cache_base_) % kCacheSize];
  }
  if (address < kRegisters) {
    return static_cast<std::uint8_t>(registers_[address / 2] >> (address % 2 * 8));
  }
  switch (address) {
  case 0x30:
    return static_cast<std::uint8_t>((zero_ ? 0x02 : 0) | (carry_ ? 0x04 : 0) | (sign_ ? 0x08 : 0) |
                                     (overflow_ ? 0x10 : 0) | (running_ ? 0x20 : 0) | (rom_wait_ != 0 ? 0x40 : 0));
  case 0x31: {
    const auto value = static_cast<std::uint8_t>(unused_flags_ | (alt1_ ? 0x01 : 0) | (alt2_ ? 0x02 : 0) |
                                                 (with_ ? 0x10 : 0) | (interrupt_ ? 0x80 : 0));
    interrupt_ = false;
    return value;
  }
  case 0x34:
    return bank_;
  case 0x36:
    return rom_bank_;
  case 0x3B:
    return kVersion;
  case 0x3C:
    return ram_bank_ ? 1 : 0;
  case 0x3E:
    return static_cast<std::uint8_t>(cache_base_);
  case 0x3F:
    return static_cast<std::uint8_t>(cache_base_ >> 8);
  default:
    return 0;
  }
}

void SuperFx::write(unsigned address, std::uint8_t value) {
  constexpr unsigned kCache = 0x100;
  constexpr unsigned kRegisters = 0x20;
  constexpr unsigned kStart = 0x1F;
  address &= 0x3FF;
  if (address >= kCache && address < kCache + kCacheSize) {
    const std::size_t place = (address - kCache + cache_base_) % kCacheSize;
    cache_[place] = value;
    if (place % kCacheRow == kCacheRow - 1) {
      cached_[place / kCacheRow] = true;
    }
    return;
  }
  if (address < kRegisters) {
    std::uint16_t& word = registers_[address / 2];
    word = static_cast<std::uint16_t>(address % 2 != 0 ? value << 8 | (word & 0x00FF) : (word & 0xFF00) | value);
    if (address / 2 == kRomPointer) {
      begin_rom();
    }
    running_ = running_ || address == kStart;
    return;
  }
  switch (address) {
  case 0x30: {
    const bool was = running_;
    zero_ = (value & 0x02) != 0;
    carry_ = (value & 0x04) != 0;
    sign_ = (value & 0x08) != 0;
    overflow_ = (value & 0x10) != 0;
    running_ = (value & 0x20) != 0;
    if (was && !running_) {
      cache_base_ = 0;
      empty_cache();
    }
    break;
  }
  case 0x31:
    alt1_ = (value & 0x01) != 0;
    alt2_ = (value & 0x02) != 0;
    with_ = (value & 0x10) != 0;
    interrupt_ = (value & 0x80) != 0 && interrupt_;
    unused_flags_ = value & 0x0C;
    break;
  case 0x34:
    bank_ = value & 0x7F;
    empty_cache();
    break;
  case 0x37:
    quiet_ = (value & 0x80) != 0;
    fast_multiply_ = (value & 0x20) != 0;
    break;
  case 0x38:
    screen_ = value;
    break;
  case 0x39:
    fast_ = (value & 0x01) != 0;
    break;
  case 0x3A:
    height_ = static_cast<std::uint8_t>((value >> 4 & 2) | (value >> 2 & 1));
    rom_ours_ = (value & 0x10) != 0;
    ram_ours_ = (value & 0x08) != 0;
    depth_mode_ = value & 3;
    break;
  default:
    break;
  }
}

// ---- the program ----

void SuperFx::execute() {
  const std::uint8_t opcode = pipe_;
  pipe_ = fetch(registers_[kProgram]);
  program_set_ = false;
  perform(opcode);
  if (std::exchange(pointer_set_, false)) {
    begin_rom();
  }
  if (!std::exchange(program_set_, false)) {
    ++registers_[kProgram];
  }
}

void SuperFx::set(unsigned number, unsigned value) {
  registers_[number] = static_cast<std::uint16_t>(value);
  pointer_set_ = pointer_set_ || number == kRomPointer;
  program_set_ = program_set_ || number == kProgram;
}
void SuperFx::flag(unsigned value) {
  sign_ = (value & kSign) != 0;
  zero_ = (value & 0xFFFF) == 0;
}
void SuperFx::give(unsigned value) {
  set_result(value);
  flag(value);
}
void SuperFx::done() {
  with_ = alt1_ = alt2_ = false;
  from_ = to_ = 0;
}

void SuperFx::perform(std::uint8_t opcode) {
  const unsigned number = opcode & 15;
  switch (opcode >> 4) {
  case 0x0:
    perform_single(opcode);
    return;
  case 0x1: // to, or move
    if (!with_) {
      to_ = static_cast<std::uint8_t>(number);
      return;
    }
    set(number, source());
    break;
  case 0x2: // with
    from_ = to_ = static_cast<std::uint8_t>(number);
    with_ = true;
    return;
  case 0x3:
    if (number >= 12) {
      perform_single(opcode);
      return;
    }
    last_address_ = registers_[number];
    if (alt1_) {
      store(last_address_, static_cast<std::uint8_t>(source()));
    } else {
      store_word(last_address_, source());
    }
    break;
  case 0x4:
    if (number >= 12) {
      perform_single(opcode);
      return;
    }
    last_address_ = registers_[number];
    set_result(alt1_ ? load(last_address_) : load_word(last_address_));
    break;
  case 0x5:
    add(number);
    break;
  case 0x6:
    subtract(number);
    break;
  case 0x7:
    if (number == 0) {
      merge();
    } else {
      const unsigned with = alt2_ ? number : registers_[number];
      give(source() & (alt1_ ? ~with : with) & 0xFFFF);
    }
    break;
  case 0x8:
    multiply(number);
    break;
  case 0x9:
    perform_single(opcode);
    return;
  case 0xA:
    short_word(number);
    break;
  case 0xB: // from, or moves
    if (!with_) {
      from_ = static_cast<std::uint8_t>(number);
      return;
    }
    give(registers_[number]);
    overflow_ = (registers_[to_] & 0x80) != 0;
    break;
  case 0xC:
    if (number == 0) { // hib
      set_result(source() >> 8);
      zero_ = registers_[to_] == 0;
      sign_ = (registers_[to_] & 0x80) != 0;
    } else {
      const unsigned with = alt2_ ? number : registers_[number];
      give(alt1_ ? source() ^ with : source() | with);
    }
    break;
  case 0xD:
    if (number == 15) {
      set_bank();
    } else {
      set(number, registers_[number] + 1U);
      flag(registers_[number]);
    }
    break;
  case 0xE:
    if (number == 15) {
      get_byte();
    } else {
      set(number, registers_[number] - 1U);
      flag(registers_[number]);
    }
    break;
  default:
    long_word(number);
    break;
  }
  done();
}

void SuperFx::perform_single(std::uint8_t opcode) {
  const std::uint16_t value = source();
  switch (opcode) {
  case 0x00:
    stop();
    break;
  case 0x02: // cache
    if (const auto base = static_cast<std::uint16_t>(registers_[kProgram] & 0xFFF0); cache_base_ != base) {
      cache_base_ = base;
      empty_cache();
    }
    break;
  case 0x03: // lsr
    carry_ = (value & 1) != 0;
    give(value >> 1);
    break;
  case 0x04: // rol
    give((static_cast<unsigned>(value) << 1 | (carry_ ? 1U : 0U)) & 0xFFFF);
    carry_ = (value & kSign) != 0;
    break;
  case 0x05:
    branch(true);
    return;
  case 0x06:
  case 0x07:
    branch((sign_ != overflow_) == ((opcode & 1) != 0));
    return;
  case 0x08:
  case 0x09:
    branch(zero_ == ((opcode & 1) != 0));
    return;
  case 0x0A:
  case 0x0B:
    branch(sign_ == ((opcode & 1) != 0));
    return;
  case 0x0C:
  case 0x0D:
    branch(carry_ == ((opcode & 1) != 0));
    return;
  case 0x0E:
  case 0x0F:
    branch(overflow_ == ((opcode & 1) != 0));
    return;
  case 0x3C: { // loop
    constexpr unsigned kCount = 12;
    constexpr unsigned kStart = 13;
    set(kCount, registers_[kCount] - 1U);
    flag(registers_[kCount]);
    if (!zero_) {
      set(kProgram, registers_[kStart]);
    }
    break;
  }
  case 0x3D:
  case 0x3E:
  case 0x3F:
    with_ = false;
    alt1_ = alt1_ || (opcode & 1) != 0;
    alt2_ = alt2_ || (opcode & 2) != 0;
    return;
  case 0x4C:
    if (alt1_) {
      give(read_dot(static_cast<std::uint8_t>(registers_[1]), static_cast<std::uint8_t>(registers_[2])));
    } else {
      plot(static_cast<std::uint8_t>(registers_[1]), static_cast<std::uint8_t>(registers_[2]));
      ++registers_[1];
    }
    break;
  case 0x4D: // swap
    give((static_cast<unsigned>(value) << 8 | value >> 8) & 0xFFFF);
    break;
  case 0x4E: // color, cmode
    if (alt1_) {
      options_ = value & 0x1F;
    } else {
      color_ = made_color(static_cast<std::uint8_t>(value));
    }
    break;
  case 0x4F: // not
    give(~unsigned{value} & 0xFFFF);
    break;
  case 0x90: // sbk
    store_word(last_address_, value);
    break;
  case 0x91:
  case 0x92:
  case 0x93:
  case 0x94: // link
    set(11, registers_[kProgram] + (opcode & 15U));
    break;
  case 0x95: // sex
    give(static_cast<unsigned>(as_signed_byte(value)) & 0xFFFF);
    break;
  case 0x96: // asr, div2
    carry_ = (value & 1) != 0;
    give(static_cast<unsigned>((as_signed(value) >> 1) + (alt1_ && value == 0xFFFF ? 1 : 0)) & 0xFFFF);
    break;
  case 0x97: // ror
    give((carry_ ? kSign : 0U) | value >> 1);
    carry_ = (value & 1) != 0;
    break;
  case 0x9E: // lob
    set_result(value & 0xFF);
    sign_ = (value & 0x80) != 0;
    zero_ = (value & 0xFF) == 0;
    break;
  case 0x9F:
    multiply_long();
    break;
  default:
    if (opcode > 0x90) {
      jump(opcode & 15);
    }
    break;
  }
  done();
}

void SuperFx::stop() {
  interrupt_ = interrupt_ || !quiet_;
  running_ = false;
  pipe_ = kNop;
}

void SuperFx::branch(bool taken) {
  const int distance = as_signed_byte(next());
  if (taken) {
    set(kProgram, static_cast<unsigned>(registers_[kProgram] + distance));
  }
}

void SuperFx::add(unsigned number) {
  const unsigned with = alt2_ ? number : registers_[number];
  const unsigned value = source();
  const unsigned sum = value + with + (alt1_ && carry_ ? 1 : 0);
  overflow_ = (~(value ^ with) & (with ^ sum) & kSign) != 0;
  carry_ = sum > 0xFFFF;
  give(sum & 0xFFFF);
}

void SuperFx::subtract(unsigned number) {
  const bool compares = alt1_ && alt2_;
  const unsigned with = alt2_ && !alt1_ ? number : registers_[number];
  const unsigned value = source();
  const unsigned rest = value - with - (alt1_ && !alt2_ && !carry_ ? 1 : 0);
  overflow_ = ((value ^ with) & (value ^ rest) & kSign) != 0;
  carry_ = rest <= 0xFFFF;
  flag(rest);
  if (!compares) {
    set_result(rest);
  }
}

void SuperFx::multiply(unsigned number) {
  const unsigned with = alt2_ ? number : registers_[number];
  const unsigned value = source();
  give((alt1_ ? (value & 0xFF) * (with & 0xFF) : static_cast<unsigned>(as_signed_byte(value) * as_signed_byte(with))) &
       0xFFFF);
  if (!fast_multiply_) {
    step(fast_ ? 1 : 2);
  }
}

void SuperFx::multiply_long() {
  constexpr unsigned kFactor = 6;
  constexpr unsigned kLow = 4;
  constexpr int kShort = 3;
  constexpr int kLong = 7;
  const auto product = static_cast<std::uint32_t>(as_signed(source()) * as_signed(registers_[kFactor]));
  if (alt1_) {
    set(kLow, product);
  }
  give(product >> 16);
  carry_ = (product & kSign) != 0;
  step((fast_multiply_ ? kShort : kLong) * (fast_ ? 1 : 2));
}

void SuperFx::merge() {
  const unsigned value = (registers_[7] & 0xFF00U) | registers_[8] >> 8;
  set_result(value);
  overflow_ = (value & 0xC0C0) != 0;
  sign_ = (value & 0x8080) != 0;
  carry_ = (value & 0xE0E0) != 0;
  zero_ = (value & 0xF0F0) != 0;
}

void SuperFx::jump(unsigned number) {
  if (!alt1_) {
    set(kProgram, registers_[number]);
    return;
  }
  bank_ = registers_[number] & 0x7F;
  set(kProgram, source());
  cache_base_ = registers_[kProgram] & 0xFFF0;
  empty_cache();
}

void SuperFx::get_byte() {
  const unsigned byte = buffered_rom();
  if (alt1_ && alt2_) {
    set_result(static_cast<unsigned>(as_signed_byte(byte)));
  } else if (alt1_) {
    set_result(byte << 8 | (source() & 0x00FF));
  } else {
    set_result(alt2_ ? (source() & 0xFF00) | byte : byte);
  }
}

void SuperFx::set_bank() {
  if (!alt2_) {
    color_ = made_color(buffered_rom());
  } else if (alt1_) {
    finish_rom();
    rom_bank_ = source() & 0x7F;
  } else {
    finish_ram();
    ram_bank_ = (source() & 1) != 0;
  }
}

void SuperFx::short_word(unsigned number) {
  const std::uint8_t byte = next();
  if (alt1_ || alt2_) {
    last_address_ = static_cast<std::uint16_t>(byte << 1);
  }
  if (alt1_) {
    set(number, load_word(last_address_));
  } else if (alt2_) {
    store_word(last_address_, registers_[number]);
  } else {
    set(number, static_cast<unsigned>(as_signed_byte(byte)));
  }
}

void SuperFx::long_word(unsigned number) {
  const unsigned low = next();
  const auto word = static_cast<std::uint16_t>(low | static_cast<unsigned>(next()) << 8);
  if (alt1_ || alt2_) {
    last_address_ = word;
  }
  if (alt1_) {
    set(number, load_word(word));
  } else if (alt2_) {
    store_word(word, registers_[number]);
  } else {
    set(number, word);
  }
}

// ---- dots ----

std::uint8_t SuperFx::made_color(std::uint8_t value) const {
  if ((options_ & kUpperNibble) != 0) {
    return static_cast<std::uint8_t>((color_ & 0xF0) | value >> 4);
  }
  return (options_ & kFreezeUpper) != 0 ? static_cast<std::uint8_t>((color_ & 0xF0) | (value & 0x0F)) : value;
}

void SuperFx::plot(std::uint8_t x, std::uint8_t y) {
  constexpr std::uint8_t kFull = 0xFF;
  constexpr unsigned kColumns = 32;
  const bool all = depth_mode_ == 3;
  const bool nibble = !all || (options_ & kFreezeUpper) != 0;
  if ((options_ & kPlotNought) == 0 && (nibble ? color_ & 0x0F : color_) == 0) {
    return;
  }
  std::uint8_t color = color_;
  if ((options_ & kDither) != 0 && !all) {
    color = static_cast<std::uint8_t>(((x ^ y) & 1) != 0 ? color >> 4 : color & 0x0F);
  }
  const auto place = static_cast<std::uint16_t>(y * kColumns + x / 8);
  if (place != dots_[0].place) {
    put(dots_[1]);
    dots_[1] = dots_[0];
    dots_[0].set = 0;
    dots_[0].place = place;
  }
  const unsigned bit = 7U - x % 8U;
  dots_[0].colors[bit] = color;
  dots_[0].set |= static_cast<std::uint8_t>(1U << bit);
  if (dots_[0].set == kFull) {
    put(dots_[1]);
    dots_[1] = dots_[0];
    dots_[0].set = 0;
  }
}

// Where a row of eight dots begins in the RAM: the characters go down the columns, or lie as objects do.
std::uint32_t SuperFx::row_place(unsigned x, unsigned y) const {
  constexpr unsigned kObjects = 3;
  const unsigned column = x / 8;
  const unsigned row = y / 8;
  unsigned character = 0;
  if ((options_ & kAsObjects) != 0 || height_ == kObjects) {
    character = (y & 0x80) << 2 | (x & 0x80) << 1 | (y & 0x78) << 1 | (x & 0x78) >> 3;
  } else {
    constexpr std::array<unsigned, 3> kRows = {16, 20, 24};
    character = column * kRows[height_] + row;
  }
  return character * depth() * 8 + (static_cast<std::uint32_t>(screen_) << 10) + y % 8 * 2;
}

namespace {

// Two planes lie together, and each pair behind the one before.
constexpr std::uint32_t plane_place(unsigned plane) { return plane / 2 * 16 + plane % 2; }

} // namespace

std::uint8_t SuperFx::read_dot(std::uint8_t x, std::uint8_t y) {
  put(dots_[1]);
  put(dots_[0]);
  const std::uint32_t row = row_place(x, y);
  const unsigned bit = 7U - x % 8U;
  unsigned color = 0;
  for (unsigned plane = 0; plane < depth(); ++plane) {
    step(access_time());
    color |= (read_memory(0x700000 | (row + plane_place(plane))) >> bit & 1U) << plane;
  }
  return static_cast<std::uint8_t>(color);
}

void SuperFx::put(Dots& dots) {
  constexpr std::uint8_t kFull = 0xFF;
  if (dots.set == 0) {
    return;
  }
  const std::uint32_t row = row_place(dots.place * 8U & 0xFF, dots.place >> 5 & 0xFF);
  for (unsigned plane = 0; plane < depth(); ++plane) {
    const std::uint32_t place = row + plane_place(plane);
    unsigned byte = 0;
    for (unsigned bit = 0; bit < dots.colors.size(); ++bit) {
      byte |= (dots.colors[bit] >> plane & 1U) << bit;
    }
    if (dots.set != kFull) {
      step(access_time());
      byte = (byte & dots.set) | (read_memory(0x700000 | place) & ~unsigned{dots.set});
    }
    step(access_time());
    write_ram(place, static_cast<std::uint8_t>(byte));
  }
  dots.set = 0;
}

// ---- states ----

void SuperFx::sync_state(emu::StateArchive& archive) {
  archive.section("superfx", 1, [&] {
    archive.sync("left", left_);
    archive.sync_array("registers", std::span(registers_));
    archive.sync("from", from_);
    archive.sync("to", to_);
    archive.sync("pipe", pipe_);
    archive.sync("zero", zero_);
    archive.sync("carry", carry_);
    archive.sync("sign", sign_);
    archive.sync("overflow", overflow_);
    archive.sync("running", running_);
    archive.sync("alt1", alt1_);
    archive.sync("alt2", alt2_);
    archive.sync("with", with_);
    archive.sync("interrupt", interrupt_);
    archive.sync("unused_flags", unused_flags_);
    archive.sync("bank", bank_);
    archive.sync("rom_bank", rom_bank_);
    archive.sync("ram_bank", ram_bank_);
    archive.sync("cache_base", cache_base_);
    archive.sync("screen", screen_);
    archive.sync("rom_ours", rom_ours_);
    archive.sync("ram_ours", ram_ours_);
    archive.sync("height", height_);
    archive.sync("depth_mode", depth_mode_);
    archive.sync("color", color_);
    archive.sync("options", options_);
    archive.sync("quiet", quiet_);
    archive.sync("fast_multiply", fast_multiply_);
    archive.sync("fast", fast_);
    archive.sync("rom_wait", rom_wait_);
    archive.sync("rom_byte", rom_byte_);
    archive.sync("ram_wait", ram_wait_);
    archive.sync("ram_address", ram_address_);
    archive.sync("ram_byte", ram_byte_);
    archive.sync("last_address", last_address_);
    archive.sync_array("cache", std::span(cache_));
    archive.sync_array("cached", std::span(cached_));
    for (Dots& dots : dots_) {
      archive.sync("place", dots.place);
      archive.sync("set", dots.set);
      archive.sync_array("colors", std::span(dots.colors));
    }
    from_ &= 15;
    to_ &= 15;
    height_ &= 3;
    depth_mode_ &= 3;
  });
}

} // namespace vitrine::devices
