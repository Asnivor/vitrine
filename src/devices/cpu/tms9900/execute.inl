// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once
#include <bit>

namespace vitrine::devices {

template <class Link>
std::uint16_t Tms9900<Link>::read(int address) {
  return link_.read(static_cast<std::uint16_t>(address & 0xfffe), false);
}

template <class Link>
void Tms9900<Link>::write(int address, int value) {
  link_.write(static_cast<std::uint16_t>(address & 0xfffe), static_cast<std::uint16_t>(value));
}

template <class Link>
std::uint16_t Tms9900<Link>::fetch() {
  const auto value = link_.read(program_counter_, true);
  program_counter_ += 2;
  return value;
}

template <class Link>
int Tms9900<Link>::workspace(int number) const {
  return workspace_pointer_ + number * 2;
}

// Tables A and B on p.29. Autoincrement is the only addressing
// surcharge which depends on the operand width.
template <class Link>
int Tms9900<Link>::operand(int field, bool byte) {
  const int number = field & 15;
  const int address = workspace(number);
  switch ((field >> 4) & 3) {
  case kIndirect:
    clocks_ += 4;
    return read(address);
  case kIndexed: {
    clocks_ += 8;
    const int index = number == 0 ? 0 : read(address);
    return static_cast<std::uint16_t>(index + fetch());
  }
  case kAutoIncrement: {
    clocks_ += byte ? 6 : 8;
    const int pointer = read(address);
    write(address, pointer + (byte ? 1 : 2));
    return pointer;
  }
  default:
    return address;
  }
}

template <class Link>
void Tms9900<Link>::context(int vector, int extended_address) {
  const auto previous = workspace_pointer_;
  workspace_pointer_ = read(vector) & 0xfffe;
  write(workspace(15), status_);
  write(workspace(14), program_counter_);
  write(workspace(13), previous);
  if (extended_address >= 0) {
    // XOP passes the effective source address to the handler in R11.
    write(workspace(11), extended_address);
    status_ |= kStatusXop;
  }
  program_counter_ = read(vector + 2) & 0xfffe;
  idle_ = false;
  inhibit_ = true;
}

template <class Link>
int Tms9900<Link>::reset() {
  status_ = 0;
  context(0);
  return 26;
}

template <class Link>
int Tms9900<Link>::step(int interrupt_level) {
  constexpr int kLoadVector = 0xfffc;
  if (interrupt_level < 0 || (!inhibit_ && interrupt_level <= (status_ & kInterruptMask))) {
    context(interrupt_level < 0 ? kLoadVector : interrupt_level * 4);
    status_ = static_cast<std::uint16_t>((status_ & ~kInterruptMask) | (interrupt_level > 0 ? interrupt_level - 1 : 0));
    return 22;
  }
  inhibit_ = false;
  if (idle_) {
    return 2;
  }
  clocks_ = 0;
  auto instruction = fetch();
  // Table 3: X replaces the next opcode fetch. Extension words still
  // come from PC. Iterate so nested X does not recurse on the host.
  for (int depth = 0; decode(instruction) == kX; ++depth) {
    if (depth == 256) {
      return clocks_;
    }
    instruction = read(operand(instruction, false));
    clocks_ += 4;
  }
  const int base = execute(instruction);
  return clocks_ + base;
}

template <class Link>
int Tms9900<Link>::execute(std::uint16_t instruction) {
  const auto opcode = decode(instruction);
  const int address = workspace(instruction & 15);
  if (opcode >= kSzc) {
    return dual(opcode, instruction);
  }
  if (opcode >= kCoc) {
    const int field = (instruction >> 6) & 15;
    const bool byte = (opcode == kLdcr || opcode == kStcr) && field > 0 && field <= 8;
    return general(opcode, operand(instruction, byte), field);
  }
  const int displacement = static_cast<std::int8_t>(instruction);
  if (opcode >= kSbo) {
    // R12 holds a byte address. The CRU has 4096 individually addressed bits.
    const int bit = ((read(workspace(12)) >> 1) + displacement) & 0xfff;
    if (opcode == kTb) {
      flag(kStatusEqual, link_.cru_read(bit));
    } else {
      link_.cru_write(bit, opcode == kSbo);
    }
    return 12;
  }
  if (opcode >= kJmp) {
    if (!jump(opcode)) {
      return 8;
    }
    program_counter_ = static_cast<std::uint16_t>(program_counter_ + 2 * displacement);
    return 10;
  }
  if (opcode >= kSra) {
    return shift(opcode, address, (instruction >> 4) & 15);
  }
  if (opcode >= kBlwp) {
    return single(opcode, operand(instruction, false));
  }
  switch (opcode) {
  case kIllegal:
    return 6;
  case kStwp:
    write(address, workspace_pointer_);
    return 8;
  case kStst:
    write(address, status_);
    return 8;
  case kLwpi:
    workspace_pointer_ = fetch() & 0xfffe;
    return 10;
  case kLimi:
    status_ = static_cast<std::uint16_t>((status_ & ~kInterruptMask) | (fetch() & kInterruptMask));
    return 16;
  case kRtwp:
    status_ = read(workspace(15));
    program_counter_ = read(workspace(14)) & 0xfffe;
    workspace_pointer_ = read(workspace(13)) & 0xfffe;
    return 14;
  case kIdle:
  case kRset:
  case kCkon:
  case kCkof:
  case kLrex:
    idle_ = opcode == kIdle;
    if (opcode == kRset) {
      status_ &= 0xfff0;
    }
    link_.external(opcode);
    return 12;
  default:
    break;
  }
  const int immediate = fetch();
  int result = immediate;
  if (opcode != kLi) {
    const int value = read(address);
    switch (opcode) {
    case kCi:
      compare(value, immediate);
      return 14;
    case kAi:
      result = arithmetic(value, immediate, false);
      break;
    case kAndi:
      result = value & immediate;
      break;
    case kOri:
      result = value | immediate;
      break;
    default:
      break;
    }
  }
  compare(result);
  write(address, result);
  return opcode == kLi ? 12 : 14;
}

template <class Link>
int Tms9900<Link>::single(Opcode opcode, int address) {
  if (opcode == kBlwp) {
    context(address);
    return 26;
  }
  // B and BL also read the target word (manual table 3, M column).
  const int value = read(address);
  int result = value;
  switch (opcode) {
  case kBl:
    write(workspace(11), program_counter_);
    [[fallthrough]];
  case kB:
    program_counter_ = static_cast<std::uint16_t>(address & 0xfffe);
    return opcode == kBl ? 12 : 8;
  case kClr:
    write(address, 0);
    return 10;
  case kSeto:
    write(address, 0xffff);
    return 10;
  case kSwpb:
    write(address, (value << 8) | (value >> 8));
    return 10;
  case kAbs:
    // ABS sets the comparison flags from the original operand.
    compare(value);
    flag(kStatusCarry, false);
    flag(kStatusOverflow, value == 0x8000);
    if (value < 0x8000) {
      return 12;
    }
    write(address, -value);
    return 14;
  case kNeg:
    result = arithmetic(0, value, true);
    break;
  case kInv:
    result = ~value;
    break;
  case kInc:
  case kInct:
  case kDec:
  case kDect:
    result = arithmetic(value, (opcode == kInc || opcode == kDec) ? 1 : 2, opcode >= kDec);
    break;
  default:
    return 6;
  }
  compare(result);
  write(address, result);
  return opcode == kNeg ? 12 : 10;
}

template <class Link>
int Tms9900<Link>::shift(Opcode opcode, int address, int count) {
  if (count == 0) {
    clocks_ += 8;
    count = read(workspace(0)) & 15;
    if (count == 0) {
      count = 16;
    }
  }
  int value = read(address);
  bool overflow = false;
  for (int i = 0; i < count; ++i) {
    const int previous = value;
    if (opcode == kSla) {
      flag(kStatusCarry, (value & 0x8000) != 0);
      value = (value << 1) & 0xffff;
      overflow |= ((value ^ previous) & 0x8000) != 0;
    } else {
      flag(kStatusCarry, (value & 1) != 0);
      value >>= 1;
      if (opcode == kSra) {
        value |= previous & 0x8000;
      }
      if (opcode == kSrc) {
        value |= (previous & 1) << 15;
      }
    }
  }
  if (opcode == kSla) {
    flag(kStatusOverflow, overflow);
  }
  compare(value);
  write(address, value);
  return 12 + 2 * count;
}

namespace tms9900_detail {
// Even byte addresses select the most significant half of a bus word.
inline int select_byte(int word, int address) { return (address & 1) == 0 ? word >> 8 : word & 0xff; }
inline int merge_byte(int word, int address, int value) {
  return (address & 1) == 0 ? (word & 0xff) | (value << 8) : (word & 0xff00) | (value & 0xff);
}
} // namespace tms9900_detail

template <class Link>
int Tms9900<Link>::general(Opcode opcode, int address, int field) {
  const int source = read(address);
  constexpr int kXopVector = 0x40;
  if (opcode == kXop) {
    context(kXopVector + 4 * field, address);
    return 36;
  }
  if (opcode == kLdcr || opcode == kStcr) {
    const int count = field == 0 ? 16 : field;
    const bool byte = count <= 8;
    const int base = read(workspace(12)) >> 1;
    int value = 0;
    if (opcode == kLdcr) {
      value = byte ? tms9900_detail::select_byte(source, address) : source;
    }
    // CRU transfers run from least to most significant bit.
    for (int i = 0; i < count; ++i) {
      const int bit = (base + i) & 0xfff;
      if (opcode == kLdcr) {
        link_.cru_write(bit, (value & (1 << i)) != 0);
      } else if (link_.cru_read(bit)) {
        value |= 1 << i;
      }
    }
    compare(value, 0, byte);
    if (opcode == kLdcr) {
      return 20 + 2 * count;
    }
    write(address, byte ? tms9900_detail::merge_byte(source, address, value) : value);
    if (byte) {
      return count == 8 ? 44 : 42;
    }
    return count == 16 ? 60 : 58;
  }
  const int destination = workspace(field);
  const int value = read(destination);
  switch (opcode) {
  case kCoc:
    flag(kStatusEqual, (source & value) == source);
    break;
  case kCzc:
    flag(kStatusEqual, (source & value) == 0);
    break;
  case kXor:
    compare(source ^ value);
    write(destination, source ^ value);
    break;
  case kMpy: {
    const auto product = static_cast<std::uint32_t>(source) * value;
    write(destination, product >> 16);
    write(destination + 2, product & 0xffff);
    return 52;
  }
  case kDiv: {
    flag(kStatusOverflow, value >= source);
    if (value >= source) {
      return 16;
    }
    const auto dividend = (static_cast<std::uint32_t>(value) << 16) | read(destination + 2);
    const auto quotient = dividend / source;
    write(destination, static_cast<int>(quotient));
    write(destination + 2, static_cast<int>(dividend % source));
    // Table 3 gives only the range and partial quotient dependency.
    // Estimate two extra clocks per successful subtraction.
    return 92 + 2 * std::popcount(quotient);
  }
  default:
    break;
  }
  return 14;
}

template <class Link>
int Tms9900<Link>::dual(Opcode opcode, std::uint16_t instruction) {
  const bool byte = (instruction & 0x1000) != 0; // B field
  const int source_address = operand(instruction, byte);
  const int source_word = read(source_address);
  const int source = byte ? tms9900_detail::select_byte(source_word, source_address) : source_word;
  const int destination = operand(instruction >> 6, byte);
  // MOV does the same destination read as MOVB (table 3, four accesses).
  const int word = read(destination);
  const int value = byte ? tms9900_detail::select_byte(word, destination) : word;
  int result = source;
  switch (opcode) {
  case kSzc:
  case kSzcb:
    result = value & ~source;
    break;
  case kS:
  case kSb:
    result = arithmetic(value, source, true, byte);
    break;
  case kC:
  case kCb:
    compare(source, value, byte);
    return 14;
  case kA:
  case kAb:
    result = arithmetic(value, source, false, byte);
    break;
  case kSoc:
  case kSocb:
    result = value | source;
    break;
  default:
    break; // MOV, MOVB
  }
  compare(result, 0, byte);
  write(destination, byte ? tms9900_detail::merge_byte(word, destination, result) : result);
  return 14;
}

} // namespace vitrine::devices
