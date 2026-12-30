// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/upd96050/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/cpu/upd7725/upd7725.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

struct Sizes {
  std::size_t program;
  std::size_t tables;
  std::size_t ram;
};
constexpr Sizes sizes(Upd7725::Kind kind) {
  return kind == Upd7725::Kind::Upd96050 ? Sizes{0x4000, 0x800, 0x800} : Sizes{0x800, 0x400, 0x100};
}

// The status register's bits.
constexpr std::uint16_t kByteWide = 0x0400; // the port has eight bits
constexpr std::uint16_t kSecond = 0x1000;   // the next byte is the upper one
constexpr std::uint16_t kRequest = 0x8000;  // the port waits for the other side
constexpr std::uint16_t kReadOnly = 0x907C;
constexpr std::uint16_t kExisting = 0xFF83;
constexpr std::uint16_t kSign = 0x8000;
constexpr std::uint16_t kUpperHalf = 0x2000; // of the uPD96050's program

} // namespace

Upd7725::Upd7725(Kind kind)
    : kind_(kind), program_(sizes(kind).program), tables_(sizes(kind).tables), ram_(sizes(kind).ram) {
  reset();
}

bool Upd7725::load(std::span<const std::uint8_t> image) {
  const std::size_t tables = tables_.size() * 2;
  const bool wide = image.size() == program_.size() * 4 + tables;
  if (!wide && image.size() != program_.size() * 3 + tables) {
    return false;
  }
  const std::size_t step = wide ? 4 : 3;
  for (std::size_t index = 0; index < program_.size(); ++index) {
    const auto bytes = image.subspan(index * step, 3);
    program_[index] = wide ? static_cast<std::uint32_t>(bytes[0] << 16 | bytes[1] << 8 | bytes[2])
                           : static_cast<std::uint32_t>(bytes[2] << 16 | bytes[1] << 8 | bytes[0]);
  }
  image = image.subspan(program_.size() * step);
  for (std::size_t index = 0; index < tables_.size(); ++index) {
    const std::uint8_t first = image[index * 2];
    const std::uint8_t second = image[index * 2 + 1];
    tables_[index] = static_cast<std::uint16_t>(wide ? first << 8 | second : second << 8 | first);
  }
  return true;
}

void Upd7725::load(std::span<const std::uint32_t> program, std::span<const std::uint16_t> tables) {
  std::ranges::fill(program_, 0U);
  std::ranges::fill(tables_, std::uint16_t{0});
  std::ranges::copy(program.first(std::min(program.size(), program_.size())), program_.begin());
  std::ranges::copy(tables.first(std::min(tables.size(), tables_.size())), tables_.begin());
}

// The RAM stays as it is.
void Upd7725::reset() {
  stack_.fill(0);
  depth_ = 0;
  pc_ = table_ = data_ = 0;
  k_ = l_ = 0;
  product_high_ = product_low_ = 0;
  a_ = b_ = {};
  temporary_ = temporary_b_ = serial_in_ = serial_out_ = port_ = status_ = 0;
}

// ---- the world outside ----

bool Upd7725::next_byte() {
  if ((status_ & kByteWide) != 0) {
    status_ &= static_cast<std::uint16_t>(~kRequest);
    return false;
  }
  const bool upper = (status_ & kSecond) != 0;
  status_ ^= kSecond;
  if (upper) {
    status_ &= static_cast<std::uint16_t>(~kRequest);
  }
  return upper;
}

std::uint8_t Upd7725::read_data() { return static_cast<std::uint8_t>(next_byte() ? port_ >> 8 : port_); }

void Upd7725::write_data(std::uint8_t value) {
  port_ = static_cast<std::uint16_t>(next_byte() ? value << 8 | (port_ & 0x00FF) : (port_ & 0xFF00) | value);
}

std::uint8_t Upd7725::read_ram(unsigned address) const {
  return static_cast<std::uint8_t>(ram_[address / 2 % ram_.size()] >> (address % 2 * 8));
}

void Upd7725::write_ram(unsigned address, std::uint8_t value) {
  std::uint16_t& word = ram_[address / 2 % ram_.size()];
  word = static_cast<std::uint16_t>(address % 2 != 0 ? value << 8 | (word & 0x00FF) : (word & 0xFF00) | value);
}

// ---- the program ----

void Upd7725::execute() {
  constexpr std::uint32_t kReturn = 1;
  constexpr std::uint32_t kJump = 2;
  constexpr std::uint32_t kLoad = 3;
  const std::uint32_t opcode = program_[pc_];
  const std::size_t last = program_.size() - 1;
  pc_ = static_cast<std::uint16_t>((pc_ + 1U) & last);
  switch (opcode >> 22) {
  case kJump:
    jump(opcode);
    break;
  case kLoad:
    load_register(opcode & 15, static_cast<std::uint16_t>(opcode >> 6));
    break;
  default:
    operate(opcode);
    if (opcode >> 22 == kReturn) {
      depth_ = (depth_ - 1U) & 15U;
      pc_ = static_cast<std::uint16_t>(stack_[depth_] & last);
    }
    break;
  }
  const std::int32_t product = std::int32_t{k_} * l_; // a sign and 30 bits
  product_high_ = static_cast<std::uint16_t>(product >> 15);
  product_low_ = static_cast<std::uint16_t>(static_cast<std::uint32_t>(product) << 1);
}

std::uint16_t Upd7725::source(unsigned from) {
  switch (from) {
  case 0:
    return temporary_b_;
  case 1:
    return a_.value;
  case 2:
    return b_.value;
  case 3:
    return temporary_;
  case 4:
    return data_;
  case 5:
    return table_;
  case 6:
    return tables_[table_];
  case 7:
    return a_.sign1 ? 0x7FFF : 0x8000; // the largest or the smallest number, always by A's sign
  case 8:
    status_ |= kRequest;
    return port_;
  case 9:
    return port_;
  case 10:
    return status_;
  case 11:
  case 12:
    return serial_in_;
  case 13:
    return static_cast<std::uint16_t>(k_);
  case 14:
    return static_cast<std::uint16_t>(l_);
  default:
    return ram_[data_];
  }
}

void Upd7725::operate(std::uint32_t opcode) {
  constexpr unsigned kToData = 4;
  constexpr unsigned kToTable = 5;
  const unsigned to = opcode & 15;
  const std::uint16_t moved = source(opcode >> 4 & 15);
  if (const unsigned operation = opcode >> 16 & 15; operation != 0) {
    std::uint16_t with = moved;
    switch (opcode >> 20 & 3) {
    case 0:
      with = ram_[data_];
      break;
    case 2:
      with = product_high_;
      break;
    case 3:
      with = product_low_;
      break;
    default:
      break;
    }
    const bool second = (opcode >> 15 & 1) != 0;
    calculate(operation, with, second ? b_ : a_, second ? a_.carry : b_.carry);
  }
  load_register(to, moved);

  if (to != kToData) {
    const auto low = static_cast<std::uint16_t>(data_ & 0x000F);
    const auto high = static_cast<std::uint16_t>(data_ & 0x00F0);
    switch (opcode >> 13 & 3) {
    case 1:
      data_ = static_cast<std::uint16_t>(high | ((low + 1U) & 15));
      break;
    case 2:
      data_ = static_cast<std::uint16_t>(high | ((low - 1U) & 15));
      break;
    case 3:
      data_ = high;
      break;
    default:
      break;
    }
    data_ = static_cast<std::uint16_t>((data_ ^ (opcode >> 9 & 15) << 4) & (ram_.size() - 1));
  }
  if (to != kToTable && (opcode >> 8 & 1) != 0) {
    table_ = static_cast<std::uint16_t>((table_ - 1U) & (tables_.size() - 1));
  }
}

void Upd7725::calculate(unsigned operation, std::uint16_t with, Accumulator& to, bool carry) {
  constexpr unsigned kSubtract = 4;
  constexpr unsigned kDecrement = 8;
  constexpr unsigned kIncrement = 9;
  constexpr unsigned kShiftRight = 11;
  constexpr unsigned kShiftLeft = 12;
  const std::uint16_t old = to.value;
  const unsigned more = carry ? 1 : 0;
  unsigned wide = 0;
  if (operation == kDecrement || operation == kIncrement) {
    with = 1;
  }
  switch (operation) {
  case 1:
    wide = old | with;
    break;
  case 2:
    wide = old & with;
    break;
  case 3:
    wide = old ^ with;
    break;
  case kSubtract:
  case kDecrement:
    wide = old - with;
    break;
  case 5:
  case kIncrement:
    wide = old + with;
    break;
  case 6:
    wide = old - with - more;
    break;
  case 7:
    wide = old + with + more;
    break;
  case 10:
    wide = ~unsigned{old};
    break;
  case kShiftRight:
    wide = old >> 1 | (old & kSign);
    break;
  case kShiftLeft:
    wide = old << 1 | more;
    break;
  case 13:
    wide = old << 2 | 3;
    break;
  case 14:
    wide = old << 4 | 15;
    break;
  default:
    wide = old << 8 | old >> 8;
    break;
  }
  const auto result = static_cast<std::uint16_t>(wide);
  to.value = result;
  to.zero = result == 0;
  to.sign0 = (result & kSign) != 0;
  if (!to.overflow1) {
    to.sign1 = to.sign0;
  }
  if (operation >= kSubtract && operation <= kIncrement) {
    const auto carries = static_cast<std::uint16_t>(old ^ with ^ result);
    const auto overflow = static_cast<std::uint16_t>((old ^ result) & (with ^ ((operation & 1) != 0 ? result : old)));
    to.overflow0 = (overflow & kSign) != 0;
    to.overflow1 = to.overflow0 && to.overflow1 ? to.sign0 == to.sign1 : to.overflow0 || to.overflow1;
    to.carry = ((carries ^ overflow) & kSign) != 0;
  } else {
    to.overflow0 = to.overflow1 = false;
    to.carry = operation == kShiftRight ? (old & 1) != 0 : operation == kShiftLeft && (old & kSign) != 0;
  }
}

// The conditions: each flag of A and of B, off or on, and then the data pointer, the serial port and the other side.
bool Upd7725::condition(unsigned branch) const {
  constexpr unsigned kFlags = 0x080;
  constexpr unsigned kPointer = 0x0B0;
  constexpr unsigned kSerial = 0x0B4;
  constexpr unsigned kPort = 0x0BC;
  const bool wanted = (branch & 2) != 0;
  if (branch >= kFlags && branch < kPointer && (branch & 1) == 0) {
    const Accumulator& of = (branch & 4) != 0 ? b_ : a_;
    const std::array<bool, 6> flags = {of.carry, of.zero, of.overflow0, of.overflow1, of.sign0, of.sign1};
    return flags[(branch - kFlags) >> 3] == wanted;
  }
  if (branch >= kPointer && branch < kSerial) {
    return ((data_ & 15) == (wanted ? 15 : 0)) == ((branch & 1) == 0);
  }
  if (branch >= kSerial && branch < kPort && (branch & 1) == 0) {
    return !wanted; // nothing is on the serial port
  }
  return (branch == kPort || branch == kPort + 2) && ((status_ & kRequest) != 0) == wanted;
}

void Upd7725::jump(std::uint32_t opcode) {
  constexpr unsigned kToSerial = 0x000;
  constexpr unsigned kAlways = 0x100;
  constexpr unsigned kCall = 0x140;
  const unsigned branch = opcode >> 13 & 0x1FF;
  const std::size_t last = program_.size() - 1;
  const auto place = (pc_ & kUpperHalf) | (opcode & 3) << 11 | (opcode >> 2 & 0x7FF);
  const auto go = [&](std::size_t to) { pc_ = static_cast<std::uint16_t>(to & last); };
  if (branch == kToSerial) {
    go(serial_out_);
  } else if ((branch & ~1U) == kAlways || (branch & ~1U) == kCall) {
    if ((branch & ~1U) == kCall) {
      stack_[depth_] = pc_;
      depth_ = (depth_ + 1U) & 15U;
    }
    go((branch & 1) != 0 ? place | kUpperHalf : place & ~std::uint32_t{kUpperHalf});
  } else if (condition(branch)) {
    go(place);
  }
}

void Upd7725::set_status(std::uint16_t value) {
  status_ = static_cast<std::uint16_t>((status_ & kReadOnly) | (value & kExisting & ~kReadOnly));
  if ((status_ & kByteWide) != 0) {
    status_ &= static_cast<std::uint16_t>(~kSecond);
  }
}

void Upd7725::load_register(unsigned to, std::uint16_t value) {
  constexpr std::uint16_t kSecondHalf = 0x40;
  switch (to) {
  case 1:
    a_.value = value;
    break;
  case 2:
    b_.value = value;
    break;
  case 3:
    temporary_ = value;
    break;
  case 4:
    data_ = static_cast<std::uint16_t>(value & (ram_.size() - 1));
    break;
  case 5:
    table_ = static_cast<std::uint16_t>(value & (tables_.size() - 1));
    break;
  case 6:
    port_ = value;
    status_ |= kRequest;
    break;
  case 7:
    set_status(value);
    break;
  case 8:
  case 9:
    serial_out_ = value;
    break;
  case 10:
    k_ = static_cast<std::int16_t>(value);
    break;
  case 11:
    k_ = static_cast<std::int16_t>(value);
    l_ = static_cast<std::int16_t>(tables_[table_]);
    break;
  case 12:
    l_ = static_cast<std::int16_t>(value);
    k_ = static_cast<std::int16_t>(ram_[data_ | kSecondHalf]);
    break;
  case 13:
    l_ = static_cast<std::int16_t>(value);
    break;
  case 14:
    temporary_b_ = value;
    break;
  case 15:
    ram_[data_] = value;
    break;
  default:
    break;
  }
}

// ---- states ----

void Upd7725::Accumulator::sync_state(emu::StateArchive& archive) {
  archive.sync("value", value);
  archive.sync("overflow0", overflow0);
  archive.sync("overflow1", overflow1);
  archive.sync("zero", zero);
  archive.sync("carry", carry);
  archive.sync("sign0", sign0);
  archive.sync("sign1", sign1);
}

void Upd7725::sync_state(emu::StateArchive& archive) {
  archive.section("upd7725", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("stack", std::span(stack_));
    archive.sync("depth", depth_);
    archive.sync("pc", pc_);
    archive.sync("table", table_);
    archive.sync("data", data_);
    archive.sync("k", k_);
    archive.sync("l", l_);
    archive.sync("product_high", product_high_);
    archive.sync("product_low", product_low_);
    a_.sync_state(archive);
    b_.sync_state(archive);
    archive.sync("temporary", temporary_);
    archive.sync("temporary_b", temporary_b_);
    archive.sync("serial_in", serial_in_);
    archive.sync("serial_out", serial_out_);
    archive.sync("port", port_);
    archive.sync("status", status_);
    depth_ &= 15;
    pc_ = static_cast<std::uint16_t>(pc_ & (program_.size() - 1));
    table_ = static_cast<std::uint16_t>(table_ & (tables_.size() - 1));
    data_ = static_cast<std::uint16_t>(data_ & (ram_.size() - 1));
  });
}

} // namespace vitrine::devices
