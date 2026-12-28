// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/sa1/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/soc/sa1/sa1.h"

#include "common/mirrored.h"

#include <algorithm>
#include <bit>

namespace vitrine::devices {

namespace {

constexpr int kStep = 2; // the console's clocks in one of the chip's cycles
constexpr std::int32_t kLineClocks = 1364;
constexpr std::int32_t kStraightClocks = 2048;
constexpr std::int32_t kStraightLines = 512;
constexpr std::uint32_t kMegabyte = 0x100000;
constexpr std::uint32_t kWindow = 0x2000;
constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::uint8_t kNothing = 0xFF;

constexpr bool bit_of(unsigned value, unsigned number) { return (value >> number & 1) != 0; }
void set_byte(std::uint16_t& word, unsigned upper, std::uint8_t value) {
  word = static_cast<std::uint16_t>(upper != 0 ? value << 8 | (word & 0x00FF) : (word & 0xFF00) | value);
}
void set_byte_of_three(std::uint32_t& word, unsigned number, std::uint8_t value) {
  const unsigned shift = number * 8;
  word = (word & ~(0xFFU << shift)) | static_cast<std::uint32_t>(value) << shift;
}
// The planes of a row in a character: two lie together, and each pair behind the one before.
constexpr std::uint32_t plane_place(unsigned plane) { return plane / 2 * 16 + plane % 2; }

} // namespace

Sa1::Sa1(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram, bool pal)
    : rom_(rom), ram_(ram), ram_mask_(static_cast<std::uint32_t>(std::bit_floor(ram.size()) - 1)),
      lines_in_picture_(pal ? 312 : 262), cpu_(*this) {
  reset();
}

void Sa1::reset() {
  cpu_.power_on();
  left_ = 0;
  console_ = 0;
  open_ = 0;
  own_.fill(0);
  next_opcode_ = 0;
  last_opcode_ = 0;
  held_ = true;
  sleeps_ = false;
  to_chip_message_ = to_console_message_ = 0;
  reset_vector_ = nmi_vector_ = irq_vector_ = console_nmi_vector_ = console_irq_vector_ = 0;
  own_nmi_vector_ = own_irq_vector_ = false;
  from_chip_ = converted_ = from_console_ = timer_ = copied_ = nmi_cause_ = {};
  to_console_ = false;
  straight_ = by_line_ = by_dot_ = false;
  dot_wanted_ = line_wanted_ = dot_held_ = line_held_ = 0;
  clock_ = line_ = 0;
  for (std::size_t number = 0; number < blocks_.size(); ++number) {
    blocks_[number] = {static_cast<std::uint8_t>(number), false};
  }
  console_window_ = window_ = 0;
  window_dots_ = console_writes_ = chip_writes_ = false;
  guarded_ = 15;
  console_own_writes_ = chip_own_writes_ = 0;
  two_bits_ = false;
  copies_ = converts_ = converts_ram_ = to_ram_ = false;
  from_ = width_ = depth_ = 0;
  source_ = target_ = 0;
  count_ = 0;
  converting_ = false;
  row_ = 0;
  dots_.fill(0);
  adds_up_ = divides_ = overflow_ = false;
  factor_ = second_ = 0;
  result_ = 0;
  goes_on_ = false;
  length_ = 16;
  bits_at_ = 0;
  bit_ = 0;
}

// ---- time ----

void Sa1::run(int clocks, std::uint32_t console) {
  console_ = console;
  left_ += clocks;
  while (left_ > 0) {
    if (held_ || sleeps_) {
      step();
    } else {
      cpu_.execute();
    }
  }
}

void Sa1::step() {
  left_ -= kStep;
  step_timer();
}

void Sa1::step_timer() {
  clock_ += kStep;
  if (clock_ >= (straight_ ? kStraightClocks : kLineClocks)) {
    clock_ = 0;
    ++line_;
    if (line_ >= (straight_ ? kStraightLines : lines_in_picture_)) {
      line_ = 0;
    }
  }
  if (!by_line_ && !by_dot_) {
    return;
  }
  if ((!by_line_ || line_ == line_wanted_) && clock_ == (by_dot_ ? dot_wanted_ * 4 : 0)) {
    timer_.flag = true;
    set_line();
  }
}

Sa1::Memory Sa1::find(std::uint32_t address) {
  if ((address & 0x408000) == 0x008000 || (address & 0xC00000) == 0xC00000) {
    return Memory::Rom;
  }
  if ((address & 0x40E000) == 0x006000 || (address & 0xE00000) == 0x400000) {
    return Memory::Ram;
  }
  if ((address & 0xF00000) == 0x600000) {
    return Memory::Dots;
  }
  if ((address & 0x40FE00) == 0x002200) {
    return Memory::Registers;
  }
  return (address & 0x40F800) == 0x000000 || (address & 0x40F800) == 0x003000 ? Memory::Own : Memory::None;
}

bool Sa1::console_has(Memory memory) const {
  switch (memory) {
  case Memory::Rom:
    return (console_ & 0x408000) == 0x008000 || (console_ & 0xC00000) == 0xC00000;
  case Memory::Ram:
  case Memory::Dots:
    return (console_ & 0x40E000) == 0x006000 || (console_ & 0xF00000) == 0x400000;
  case Memory::Own:
    return (console_ & 0x40F800) == 0x003000;
  default:
    return false;
  }
}

// The time that an access takes: more if the console uses the same memory.
void Sa1::wait_for(Memory memory) {
  int count = memory == Memory::Ram || memory == Memory::Dots ? 2 : 1;
  if (console_has(memory)) {
    count += memory == Memory::Rom ? 1 : 2;
  }
  for (; count > 0; --count) {
    step();
  }
}

// ---- for the 65C816 ----

void Sa1::internal(std::uint32_t /*address*/) { step(); }

std::uint8_t Sa1::read(std::uint32_t address, W65816Read kind) {
  constexpr std::uint32_t kAny = 0x1000000;
  const Memory memory = find(address);
  if (kind == W65816Read::Vector) {
    next_opcode_ = kAny; // whatever comes then
    const std::uint32_t number = address & 0x0F;
    const bool upper = (number & 1) != 0;
    step();
    std::uint16_t vector = irq_vector_;
    if ((number & 0x0E) == 0x0C) {
      vector = reset_vector_;
    } else if ((number & 0x0E) == 0x0A) {
      vector = nmi_vector_;
    } else if ((number & 0x0E) != 0x0E) {
      return open_ = read_rom(rom_place(address)); // of the software's interrupts
    }
    return open_ = static_cast<std::uint8_t>(upper ? vector >> 8 : vector);
  }
  if (kind == W65816Read::Opcode) {
    // The ROM gives two bytes at a time: after a jump, and after a branch to an odd address, there is a wait.
    constexpr std::uint8_t kMoveDown = 0x54;
    constexpr std::uint8_t kMoveUp = 0x44;
    const bool branched = (last_opcode_ & 0x1F) == 0x10 || last_opcode_ == 0x80;
    const bool moves = last_opcode_ == kMoveDown || last_opcode_ == kMoveUp;
    if (memory == Memory::Rom && next_opcode_ != kAny && next_opcode_ != address && !moves &&
        (!branched || (address & 1) != 0)) {
      wait_for(memory);
    }
  }
  wait_for(memory);
  if (memory == Memory::Registers) {
    open_ = read_own_register(address & 0x1FF);
  } else if (memory == Memory::Rom) {
    open_ = read_rom(rom_place(address));
  } else if (memory == Memory::Own) {
    open_ = own_[address % kOwnRam];
  } else if (memory == Memory::Dots) {
    open_ = read_dot(address & 0xFFFFF);
  } else if (memory == Memory::Ram) {
    open_ = (address & 0x400000) != 0 ? read_ram(address) : read_window(address);
  }
  if (kind == W65816Read::Opcode) {
    last_opcode_ = open_;
  }
  if (kind == W65816Read::Opcode || kind == W65816Read::Program) {
    next_opcode_ = (address & 0xFF0000) | ((address + 1) & 0xFFFF);
  }
  return open_;
}

void Sa1::write(std::uint32_t address, std::uint8_t value) {
  const Memory memory = find(address);
  open_ = value;
  wait_for(memory);
  if (memory == Memory::Registers) {
    write_own_register(address & 0x1FF, value);
  } else if (memory == Memory::Own) {
    if (bit_of(chip_own_writes_, address >> 8 & 7)) {
      own_[address % kOwnRam] = value;
    }
  } else if (memory == Memory::Dots) {
    write_dot(address & 0xFFFFF, value);
  } else if (memory == Memory::Ram) {
    if ((address & 0x400000) == 0) {
      write_window(address, value);
    } else if (!is_protected(address)) {
      write_ram(address, value);
    }
  }
}

// ---- the console's side ----

std::uint32_t Sa1::console_ram_place(std::uint32_t address) const {
  return (address & 0x400000) != 0 ? address & 0xFFFFF : console_window_ * kWindow + address % kWindow;
}

std::uint8_t Sa1::console_read(std::uint32_t address, std::uint8_t open) {
  constexpr unsigned kFlags = 0x100;
  switch (find(address)) {
  case Memory::Rom: {
    const std::uint32_t place = rom_place(address);
    if (place >= 0x7FEA && place <= 0x7FEF) {
      const unsigned shift = place % 2 * 8;
      if (own_nmi_vector_ && place <= 0x7FEB) {
        return static_cast<std::uint8_t>(console_nmi_vector_ >> shift);
      }
      if (own_irq_vector_ && place >= 0x7FEE) {
        return static_cast<std::uint8_t>(console_irq_vector_ >> shift);
      }
    }
    return read_rom(place);
  }
  case Memory::Ram: {
    if ((address & 0x700000) == 0x500000) {
      return open;
    }
    const std::uint32_t place = console_ram_place(address);
    return converting_ ? read_converted(place) : read_ram(place);
  }
  case Memory::Own:
    return (address & 0x3000) != 0 ? own_[address % kOwnRam] : open;
  case Memory::Registers:
    if ((address & 0x1FF) == kFlags) {
      return static_cast<std::uint8_t>(to_console_message_ | (own_nmi_vector_ ? 0x10 : 0) |
                                       (converted_.flag ? 0x20 : 0) | (own_irq_vector_ ? 0x40 : 0) |
                                       (from_chip_.flag ? 0x80 : 0));
    }
    return open;
  default:
    return open;
  }
}

void Sa1::console_write(std::uint32_t address, std::uint8_t value) {
  switch (find(address)) {
  case Memory::Ram:
    if ((address & 0x700000) != 0x500000) {
      if (const std::uint32_t place = console_ram_place(address); !is_protected(place)) {
        write_ram(place, value);
      }
    }
    break;
  case Memory::Own:
    if ((address & 0x3000) != 0 && bit_of(console_own_writes_, address >> 8 & 7)) {
      own_[address % kOwnRam] = value;
    }
    break;
  case Memory::Registers:
    write_console_register(address & 0x1FF, value);
    break;
  default:
    break;
  }
}

std::uint8_t Sa1::peek(std::uint32_t address) const {
  switch (find(address)) {
  case Memory::Rom:
    return read_rom(rom_place(address));
  case Memory::Ram:
    return read_ram(console_ram_place(address));
  case Memory::Own:
    return own_[address % kOwnRam];
  default:
    return kNothing;
  }
}

// ---- the memories ----

// The upper halves of the lower banks one after the other, and the upper banks as they are.
std::uint32_t Sa1::rom_place(std::uint32_t address) {
  return (address & 0x408000) == 0x008000 ? (address & 0x800000) >> 2 | (address & 0x3F0000) >> 1 | (address & 0x007FFF)
                                          : address;
}

std::uint8_t Sa1::read_rom(std::uint32_t address) const {
  const bool low = address < 0x400000;
  address &= 0x3FFFFF;
  const Block& block = blocks_[address / kMegabyte];
  if (!low || block.everywhere) {
    address = block.number * kMegabyte + address % kMegabyte;
  }
  return rom_.empty() ? kNothing : rom_[mirrored(address, rom_.size())];
}

void Sa1::write_ram(std::uint32_t place, std::uint8_t value) {
  if (!ram_.empty()) {
    ram_[place & ram_mask_] = value;
  }
}

// The first part, unless one of the two processors has the leave to write.
bool Sa1::is_protected(std::uint32_t place) const {
  constexpr std::uint32_t kLeast = 0x100;
  return !console_writes_ && !chip_writes_ && (place & 0x3FFFF) < kLeast << guarded_;
}

// A byte for each dot, though there are two or four in a byte of the RAM.
std::uint8_t Sa1::read_dot(std::uint32_t place) const {
  if (two_bits_) {
    return read_ram(place / 4) >> (place % 4 * 2) & 3;
  }
  return read_ram(place / 2) >> (place % 2 * 4) & 15;
}
void Sa1::write_dot(std::uint32_t place, std::uint8_t value) {
  const std::uint32_t byte = place / (two_bits_ ? 4 : 2);
  const unsigned shift = two_bits_ ? place % 4 * 2 : place % 2 * 4;
  const unsigned mask = (two_bits_ ? 3U : 15U) << shift;
  write_ram(byte, static_cast<std::uint8_t>((read_ram(byte) & ~mask) | (static_cast<unsigned>(value) << shift & mask)));
}

// The chip's window at 6000h to 7FFFh, on the RAM or on its dots.
std::uint8_t Sa1::read_window(std::uint32_t address) const {
  return window_dots_ ? read_dot(window_ * kWindow + address % kWindow)
                      : read_ram((window_ & 0x1FU) * kWindow + address % kWindow);
}
void Sa1::write_window(std::uint32_t address, std::uint8_t value) {
  if (window_dots_) {
    write_dot(window_ * kWindow + address % kWindow, value);
  } else if (const std::uint32_t place = (window_ & 0x1FU) * kWindow + address % kWindow; !is_protected(place)) {
    write_ram(place, value);
  }
}

// ---- the registers ----

void Sa1::pulse_nmi() {
  if (nmi_cause_.active()) {
    cpu_.set_nmi(true);
    cpu_.set_nmi(false);
  }
}

// The console's orders to the chip.
void Sa1::control(std::uint8_t value) {
  const bool held = bit_of(value, 5);
  if (held_ && !held) {
    cpu_.reset();
    chip_own_writes_ = 0;
  }
  to_chip_message_ = value & 15;
  held_ = held;
  sleeps_ = bit_of(value, 6);
  if (bit_of(value, 4)) {
    nmi_cause_.flag = true;
    pulse_nmi();
  }
  from_console_.flag = from_console_.flag || bit_of(value, 7);
  set_line();
}

void Sa1::write_console_register(unsigned number, std::uint8_t value) {
  switch (number) {
  case 0x00:
    control(value);
    break;
  case 0x01:
    converted_.enabled = bit_of(value, 5);
    from_chip_.enabled = bit_of(value, 7);
    set_console_line();
    break;
  case 0x02:
    converted_.clear(bit_of(value, 5));
    from_chip_.clear(bit_of(value, 7));
    set_console_line();
    break;
  case 0x03:
  case 0x04:
    set_byte(reset_vector_, number - 0x03, value);
    break;
  case 0x05:
  case 0x06:
    set_byte(nmi_vector_, number - 0x05, value);
    break;
  case 0x07:
  case 0x08:
    set_byte(irq_vector_, number - 0x07, value);
    break;
  case 0x20:
  case 0x21:
  case 0x22:
  case 0x23:
    blocks_[number - 0x20] = {static_cast<std::uint8_t>(value & 7), bit_of(value, 7)};
    break;
  case 0x24:
    console_window_ = value & 0x1F;
    break;
  case 0x26:
    console_writes_ = bit_of(value, 7);
    break;
  case 0x28:
    guarded_ = value & 15;
    break;
  case 0x29:
    console_own_writes_ = value;
    break;
  default:
    write_shared_register(number, value);
    break;
  }
}

void Sa1::write_shared_register(unsigned number, std::uint8_t value) {
  switch (number) {
  case 0x31:
    depth_ = static_cast<std::uint8_t>(std::min(value & 3, 2));
    width_ = static_cast<std::uint8_t>(std::min(value >> 2 & 7, 5));
    converting_ = converting_ && !bit_of(value, 7);
    break;
  case 0x32:
  case 0x33:
  case 0x34:
    set_byte_of_three(source_, number - 0x32, value);
    break;
  case 0x35:
    set_byte_of_three(target_, 0, value);
    break;
  case 0x36:
    set_byte_of_three(target_, 1, value);
    if (copies_ && !converts_ && !to_ram_) {
      copy();
    } else if (copies_ && converts_ && converts_ram_) {
      begin_conversion();
    }
    break;
  case 0x37:
    set_byte_of_three(target_, 2, value);
    if (copies_ && !converts_ && to_ram_) {
      copy();
    }
    break;
  default:
    break;
  }
}

std::uint8_t Sa1::read_own_register(unsigned number) {
  switch (number) {
  case 0x101:
    return static_cast<std::uint8_t>(to_chip_message_ | (nmi_cause_.flag ? 0x10 : 0) | (copied_.flag ? 0x20 : 0) |
                                     (timer_.flag ? 0x40 : 0) | (from_console_.flag ? 0x80 : 0));
  case 0x102:
    dot_held_ = static_cast<std::uint16_t>(clock_ / 4);
    line_held_ = static_cast<std::uint16_t>(line_);
    return static_cast<std::uint8_t>(dot_held_);
  case 0x103:
    return static_cast<std::uint8_t>(dot_held_ >> 8);
  case 0x104:
    return static_cast<std::uint8_t>(line_held_);
  case 0x105:
    return static_cast<std::uint8_t>(line_held_ >> 8);
  case 0x106:
  case 0x107:
  case 0x108:
  case 0x109:
  case 0x10A:
    return static_cast<std::uint8_t>(result_ >> ((number - 0x106) * 8));
  case 0x10B:
    return overflow_ ? 0x80 : 0;
  case 0x10C:
    return static_cast<std::uint8_t>(bits());
  case 0x10D: {
    const auto value = static_cast<std::uint8_t>(bits() >> 8);
    if (goes_on_) {
      next_bits();
    }
    return value;
  }
  default:
    return kNothing;
  }
}

void Sa1::write_own_register(unsigned number, std::uint8_t value) {
  switch (number) {
  case 0x09:
    to_console_message_ = value & 15;
    own_nmi_vector_ = bit_of(value, 4);
    own_irq_vector_ = bit_of(value, 6);
    from_chip_.flag = from_chip_.flag || bit_of(value, 7);
    set_console_line();
    break;
  case 0x0A: {
    const bool was = nmi_cause_.enabled;
    nmi_cause_.enabled = bit_of(value, 4);
    copied_.enabled = bit_of(value, 5);
    timer_.enabled = bit_of(value, 6);
    from_console_.enabled = bit_of(value, 7);
    if (!was) {
      pulse_nmi();
    }
    set_line();
    break;
  }
  case 0x0B:
    nmi_cause_.clear(bit_of(value, 4));
    copied_.clear(bit_of(value, 5));
    timer_.clear(bit_of(value, 6));
    from_console_.clear(bit_of(value, 7));
    set_line();
    break;
  case 0x0C:
  case 0x0D:
    set_byte(console_nmi_vector_, number - 0x0C, value);
    break;
  case 0x0E:
  case 0x0F:
    set_byte(console_irq_vector_, number - 0x0E, value);
    break;
  case 0x10:
    by_dot_ = bit_of(value, 0);
    by_line_ = bit_of(value, 1);
    straight_ = bit_of(value, 7);
    break;
  case 0x11:
    clock_ = line_ = 0;
    break;
  case 0x12:
  case 0x13:
    set_byte(dot_wanted_, number - 0x12, value);
    break;
  case 0x14:
  case 0x15:
    set_byte(line_wanted_, number - 0x14, value);
    break;
  case 0x25:
    window_ = value & 0x7F;
    window_dots_ = bit_of(value, 7);
    break;
  case 0x27:
    chip_writes_ = bit_of(value, 7);
    break;
  case 0x2A:
    chip_own_writes_ = value;
    break;
  case 0x30:
    from_ = value & 3;
    to_ram_ = bit_of(value, 2);
    converts_ram_ = bit_of(value, 4);
    converts_ = bit_of(value, 5);
    copies_ = bit_of(value, 7);
    row_ = copies_ ? row_ : std::uint8_t{0};
    break;
  case 0x38:
  case 0x39:
    set_byte(count_, number - 0x38, value);
    break;
  case 0x3F:
    two_bits_ = bit_of(value, 7);
    break;
  case 0x50:
    divides_ = bit_of(value, 0);
    adds_up_ = bit_of(value, 1);
    result_ = adds_up_ ? 0 : result_;
    break;
  case 0x51:
  case 0x52:
    set_byte(factor_, number - 0x51, value);
    break;
  case 0x53:
    set_byte(second_, 0, value);
    break;
  case 0x54:
    set_byte(second_, 1, value);
    calculate();
    break;
  case 0x58:
    length_ = (value & 15) == 0 ? std::uint8_t{16} : static_cast<std::uint8_t>(value & 15);
    goes_on_ = bit_of(value, 7);
    if (!goes_on_) {
      next_bits();
    }
    break;
  case 0x59:
  case 0x5A:
  case 0x5B:
    set_byte_of_three(bits_at_, number - 0x59, value);
    bit_ = number == 0x5B ? std::uint8_t{0} : bit_;
    break;
  default:
    if (number >= 0x40 && number < 0x50) {
      dots_[number - 0x40] = value;
      if (number % 8 == 7 && copies_ && converts_ && !converts_ram_) {
        convert_row();
      }
      break;
    }
    write_shared_register(number, value);
    break;
  }
}

// A product, a quotient or a sum of products, when the second number is complete.
void Sa1::calculate() {
  constexpr std::uint64_t kBits = 0xFFFFFFFFFF;
  const int first = static_cast<std::int16_t>(factor_);
  const int second = static_cast<std::int16_t>(second_);
  if (adds_up_) {
    const std::uint64_t sum = result_ + static_cast<std::uint64_t>(std::int64_t{first} * second);
    overflow_ = (sum >> 40 & 1) != 0;
    result_ = sum & kBits;
  } else if (!divides_) {
    result_ = static_cast<std::uint32_t>(first * second);
  } else {
    result_ = 0;
    if (const int divisor = second_; divisor != 0) {
      const int rest = (first % divisor + divisor) % divisor; // never less than none
      const auto quotient = static_cast<std::uint16_t>((first - rest) / divisor);
      result_ = static_cast<std::uint32_t>(rest) << 16 | quotient;
    }
    factor_ = 0;
  }
  second_ = 0;
}

// The next sixteen bits, from any memory.
std::uint32_t Sa1::bits() const {
  std::uint32_t value = 0;
  for (std::uint32_t byte = 0; byte < 3; ++byte) {
    const std::uint32_t address = (bits_at_ + byte) & kAddressMask;
    std::uint8_t read = kNothing;
    switch (find(address)) {
    case Memory::Rom:
      read = read_rom(rom_place(address));
      break;
    case Memory::Ram:
      read = read_ram(address);
      break;
    case Memory::Own:
      read = own_[address % kOwnRam];
      break;
    default:
      break;
    }
    value |= static_cast<std::uint32_t>(read) << (byte * 8);
  }
  return value >> bit_;
}
void Sa1::next_bits() {
  const unsigned place = bit_ + length_;
  bits_at_ = (bits_at_ + place / 8) & kAddressMask;
  bit_ = place % 8;
}

// ---- copies ----

// The program stands still in the meantime.
void Sa1::copy() {
  constexpr std::uint8_t kFromRom = 0;
  constexpr std::uint8_t kFromRam = 1;
  constexpr std::uint8_t kFromOwn = 2;
  for (; count_ != 0; --count_) {
    const std::uint32_t from = source_;
    const std::uint32_t to = target_;
    source_ = (source_ + 1) & kAddressMask;
    target_ = (target_ + 1) & kAddressMask;
    if ((to_ram_ && from_ == kFromRam) || (!to_ram_ && from_ == kFromOwn) || from_ > kFromOwn) {
      continue;
    }
    if (from_ != kFromRom || to_ram_) {
      wait_for(Memory::Ram);
      if (from_ != kFromRom && console_has(Memory::Own)) {
        step();
      }
    } else {
      wait_for(Memory::Own);
      if (console_has(Memory::Rom)) {
        step();
      }
    }
    const std::uint8_t byte = from_ == kFromRom   ? read_rom(rom_place(from))
                              : from_ == kFromRam ? read_ram(from)
                                                  : own_[from % kOwnRam];
    if (to_ram_) {
      write_ram(to, byte);
    } else {
      own_[to % kOwnRam] = byte;
    }
  }
  copied_.flag = true;
  set_line();
}

// The console copies from the RAM, and gets characters where a bitmap is.
void Sa1::begin_conversion() {
  converting_ = true;
  converted_.flag = true;
  set_console_line();
}

std::uint8_t Sa1::read_converted(std::uint32_t place) {
  const std::uint32_t size = 64U >> depth_; // of a character
  const std::uint32_t within = place & (size - 1);
  if (within == 0) {
    const unsigned planes = 8U >> depth_;
    const std::uint32_t row_size = (8U << width_) >> depth_;
    const std::uint32_t character = ((place - source_) & ram_mask_) / size;
    std::uint32_t at = source_ + (character >> width_) * 8 * row_size + (character & ((1U << width_) - 1)) * planes;
    for (unsigned y = 0; y < 8; ++y) {
      std::uint64_t dots = 0; // the first in the lowest bits
      for (unsigned byte = 0; byte < planes; ++byte) {
        dots |= static_cast<std::uint64_t>(read_ram(at + byte)) << (byte * 8);
      }
      at += row_size;
      for (unsigned plane = 0; plane < planes; ++plane) {
        unsigned byte = 0;
        for (unsigned x = 0; x < 8; ++x) {
          byte = byte << 1 | static_cast<unsigned>(dots >> (x * planes + plane) & 1);
        }
        own_[(target_ + y * 2 + plane_place(plane)) % kOwnRam] = static_cast<std::uint8_t>(byte);
      }
    }
  }
  return own_[(target_ + within) % kOwnRam];
}

// Eight dots that the program has written, for a row of one of two characters.
void Sa1::convert_row() {
  const unsigned planes = 8U >> depth_;
  const std::size_t first = (row_ & 1U) * 8;
  std::uint32_t at = target_ % kOwnRam & ~((128U >> depth_) - 1);
  at += (row_ & 8U) * planes + (row_ & 7U) * 2;
  for (unsigned plane = 0; plane < planes; ++plane) {
    unsigned byte = 0;
    for (std::size_t x = 0; x < 8; ++x) {
      byte = byte << 1 | (dots_[first + x] >> plane & 1U);
    }
    own_[(at + plane_place(plane)) % kOwnRam] = static_cast<std::uint8_t>(byte);
  }
  row_ = (row_ + 1) & 15;
}

// ---- states ----

void Sa1::Cause::sync_state(emu::StateArchive& archive) {
  archive.sync("flag", flag);
  archive.sync("enabled", enabled);
}

void Sa1::sync_state(emu::StateArchive& archive) {
  archive.section("sa1", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("left", left_);
    archive.sync("console", console_);
    archive.sync("open", open_);
    archive.sync_array("own", std::span(own_));
    archive.sync("next_opcode", next_opcode_);
    archive.sync("last_opcode", last_opcode_);
    archive.sync("held", held_);
    archive.sync("sleeps", sleeps_);
    archive.sync("to_chip_message", to_chip_message_);
    archive.sync("to_console_message", to_console_message_);
    archive.sync("reset_vector", reset_vector_);
    archive.sync("nmi_vector", nmi_vector_);
    archive.sync("irq_vector", irq_vector_);
    archive.sync("console_nmi_vector", console_nmi_vector_);
    archive.sync("console_irq_vector", console_irq_vector_);
    archive.sync("own_nmi_vector", own_nmi_vector_);
    archive.sync("own_irq_vector", own_irq_vector_);
    for (Cause* const cause : {&from_chip_, &converted_, &from_console_, &timer_, &copied_, &nmi_cause_}) {
      cause->sync_state(archive);
    }
    archive.sync("to_console", to_console_);
    archive.sync("straight", straight_);
    archive.sync("by_line", by_line_);
    archive.sync("by_dot", by_dot_);
    archive.sync("dot_wanted", dot_wanted_);
    archive.sync("line_wanted", line_wanted_);
    archive.sync("clock", clock_);
    archive.sync("line", line_);
    archive.sync("dot_held", dot_held_);
    archive.sync("line_held", line_held_);
    for (Block& block : blocks_) {
      archive.sync("number", block.number);
      archive.sync("everywhere", block.everywhere);
    }
    archive.sync("console_window", console_window_);
    archive.sync("window", window_);
    archive.sync("window_dots", window_dots_);
    archive.sync("console_writes", console_writes_);
    archive.sync("chip_writes", chip_writes_);
    archive.sync("guarded", guarded_);
    archive.sync("console_own_writes", console_own_writes_);
    archive.sync("chip_own_writes", chip_own_writes_);
    archive.sync("two_bits", two_bits_);
    archive.sync("copies", copies_);
    archive.sync("converts", converts_);
    archive.sync("converts_ram", converts_ram_);
    archive.sync("to_ram", to_ram_);
    archive.sync("from", from_);
    archive.sync("width", width_);
    archive.sync("depth", depth_);
    archive.sync("source", source_);
    archive.sync("target", target_);
    archive.sync("count", count_);
    archive.sync("converting", converting_);
    archive.sync("row", row_);
    archive.sync_array("dots", std::span(dots_));
    archive.sync("adds_up", adds_up_);
    archive.sync("divides", divides_);
    archive.sync("factor", factor_);
    archive.sync("second", second_);
    archive.sync("result", result_);
    archive.sync("overflow", overflow_);
    archive.sync("goes_on", goes_on_);
    archive.sync("length", length_);
    archive.sync("bits_at", bits_at_);
    archive.sync("bit", bit_);
    guarded_ &= 15;
    width_ = std::min<std::uint8_t>(width_, 5);
    depth_ = std::min<std::uint8_t>(depth_, 2);
    row_ &= 15;
    bit_ &= 7;
  });
}

} // namespace vitrine::devices
