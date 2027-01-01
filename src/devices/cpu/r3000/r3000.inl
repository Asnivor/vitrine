// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <algorithm>

namespace vitrine::devices {

inline void R3000::interrupt(bool level) {
  // The console interrupt controller drives IP2. IP0 and IP1 are software interrupts.
  control_[kCause] = (control_[kCause] & ~0x400u) | (level ? 0x400u : 0u);
}

inline void R3000::write(unsigned index, std::uint32_t value) {
  if (index != 0) {
    regs_[index] = value;
  }
}

inline void R3000::load(unsigned index, std::uint32_t value) {
  // Consecutive loads targeting the same register suppress the first writeback.
  if (index == retiring_) {
    write(index, retiring_value_);
  }
  pending_ = index;
  pending_value_ = value;
}

inline void R3000::branch(bool take, std::uint32_t target) {
  branch_pc_ = current_;
  delay_ = true;
  taken_ = take;
  if (take) {
    next_pc_ = target;
  }
}

inline bool R3000::breakpoint(std::uint32_t address, bool instruction, bool store) {
  // DCIC.DE, and the bits for the program, for data and for reads or writes of it
  const std::uint32_t enabled = instruction ? 0x01800000 : store ? 0x0a800000 : 0x06800000;
  // Spyro keeps the unit on for its protection, so that the address is compared here as well.
  return (control_[kDcic] & enabled) == enabled &&
         ((address ^ control_[instruction ? kBpc : kBda]) & control_[instruction ? kBpcm : kBdam]) == 0 &&
         match_breakpoint(address, instruction, store);
}

template <class Bus>
inline std::uint32_t R3000::fetch(Bus& bus) {
  if (current_ >= 0xa0000000 || (cache_control_ & 0x800) == 0) {
    return bus.fetch(current_, false, clock_);
  }

  // KUSEG and KSEG0 share physical tags (psx-spx Memory Map, i-Cache). A tag's low bits say which words are in.
  const unsigned line = (current_ >> 4) & 255;
  const unsigned offset = (current_ >> 2) & 3;
  const auto wanted = (current_ & 0x1ffff000) | 1u << offset;
  if ((tags_[line] & (0x1ffff000 | 1u << offset)) != wanted) {
    refill(bus);
  }
  return cache_[line * 4 + offset];
}

template <class Bus>
void R3000::refill(Bus& bus) {
  const unsigned line = (current_ >> 4) & 255;
  const unsigned offset = (current_ >> 2) & 3;
  const auto tag = current_ & 0x1ffff000;
  const bool partial = (tags_[line] & 0x1ffff000) == tag && (tags_[line] & 15) != 0;
  const unsigned first = partial ? 0 : offset;
  const unsigned end = !partial && first == 0 && (cache_control_ & 0x300) == 0 ? 2 : 4;
  lines_[line] = 0;
  tags_[line] = tag;
  for (unsigned i = first; i < end; ++i) {
    cache_[line * 4 + i] = bus.fetch((current_ & ~15u) + i * 4, i != first, clock_);
    tags_[line] |= 1u << i;
  }
}

template <class Bus, class Cop2>
void R3000::memory(Bus& bus, Cop2& cop2, unsigned op, unsigned rt, std::uint32_t address, std::uint32_t value) {
  constexpr unsigned kLb = 0x20, kLh = 0x21, kLwl = 0x22, kLw = 0x23, kLbu = 0x24, kLhu = 0x25, kLwr = 0x26;
  constexpr unsigned kSb = 0x28, kSh = 0x29, kSwl = 0x2a, kSwr = 0x2e, kLwc2 = 0x32, kSwc2 = 0x3a;
  const bool store = (op & 8) != 0;
  const bool merge = op == kLwl || op == kLwr || op == kSwl || op == kSwr;
  const unsigned width = op == kLb || op == kLbu || op == kSb ? 1 : op == kLh || op == kLhu || op == kSh ? 2 : 4;
  if ((!merge && (address & (width - 1)) != 0) || ((control_[kStatus] & 2) != 0 && address >= 0x80000000)) {
    control_[kBadAddress] = address;
    trap(store ? kStoreAddress : kLoadAddress);
    return;
  }
  if (breakpoint(address, false, store)) {
    return;
  }
  if (op == kLwc2 || op == kSwc2) {
    clock_ = std::max(clock_, cop2_ready_);
  }

  const unsigned shift = (address & 3) * 8;
  const auto aligned = address & ~3u;
  constexpr std::uint32_t kBcc = 0xfffe0130;
  if (store) {
    if (op == kSwc2) {
      value = cop2.read(rt);
    }
    if (address == kBcc) {
      cache_control_ = value & ~0x440u;
      return;
    }
    if ((control_[kStatus] & 0x10000) != 0 && address < 0xa0000000) {
      // The BIOS flushes tags and clears instruction SRAM in separate passes.
      lines_[(address >> 4) & 255] = 0;
      if ((cache_control_ & 4) != 0) {
        tags_[(address >> 4) & 255] = (address & 0x1ffff000) | (value & 15);
      } else if ((cache_control_ & 0x800) != 0) {
        cache_[(address >> 2) & 1023] = value;
      }
      return;
    }
    // Pass byte enables to the bus. A read/modify/write could acknowledge an I/O register.
    if (op == kSwl) {
      bus.write(aligned, value >> (24 - shift), 0xffffffffu >> (24 - shift), clock_);
    } else if (op == kSwr) {
      bus.write(aligned, value << shift, 0xffffffffu << shift, clock_);
    } else {
      const auto mask = width == 4 ? 0xffffffffu : width == 2 ? 0xffffu : 0xffu;
      bus.write(aligned, value << shift, mask << shift, clock_);
    }
    return;
  }

  const auto data = address == kBcc ? cache_control_ : bus.read(merge ? aligned : address, width, clock_);
  // Adjacent LWL/LWR bypass the ordinary load delay for the merge operand alone.
  const auto previous = rt != 0 && rt == retiring_ ? pending_value_ : value;
  switch (op) {
  case kLb:
    load(rt, static_cast<std::uint32_t>(static_cast<std::int8_t>(data)));
    break;
  case kLh:
    load(rt, static_cast<std::uint32_t>(static_cast<std::int16_t>(data)));
    break;
  case kLwl:
    load(rt, (previous & (0x00ffffffu >> shift)) | (data << (24 - shift)));
    break;
  case kLwr:
    load(rt, (previous & (0xffffff00u << (24 - shift))) | (data >> shift));
    break;
  case kLwc2:
    cop2.write(rt, data);
    break;
  case kLw:
  case kLbu:
  case kLhu:
    load(rt, data);
    break;
  }
}

template <class Bus, class Cop2> void R3000::step(Bus& bus, Cop2& cop2) {
  current_ = pc_;
  in_delay_ = delay_;
  was_taken_ = taken_;
  delay_ = false;
  taken_ = false;
  pc_ = next_pc_;
  next_pc_ += 4;
  ++clock_;

  // Capture both operands before retiring the previous load. An ALU write then
  // naturally wins over that load. A second load can undo retirement in load().
  const auto status = control_[kStatus];
  const bool bad_pc = (current_ & 3) != 0 || ((status & 2) != 0 && current_ >= 0x80000000);
  bool fetch_error = false;
  if constexpr (requires { bus.fetch_error(current_); }) {
    fetch_error = bus.fetch_error(current_);
  }
  word_ = bad_pc || fetch_error ? 0 : fetch(bus);
  const unsigned op = word_ >> 26;
  const unsigned rs = (word_ >> 21) & 31;
  const unsigned rt = (word_ >> 16) & 31;
  const unsigned rd = (word_ >> 11) & 31;
  const auto left = regs_[rs];
  const auto right = regs_[rt];
  retiring_ = pending_;
  retiring_value_ = regs_[retiring_];
  write(retiring_, pending_value_);
  pending_ = 0;

  if (bad_pc) {
    control_[kBadAddress] = current_;
    trap(kLoadAddress);
    return;
  }
  if (fetch_error) {
    trap(kInstructionBus);
    return;
  }
  if (breakpoint(current_, true, false)) {
    return;
  }
  if ((status & 1) != 0 && (status & control_[kCause] & 0xff00) != 0) {
    // A coprocessor's command has already gone out to it, and is carried out. The BIOS looks for one at EPC and goes on
    // behind it, so without this it would be lost (psx-spx, "Interrupts vs GTE Commands").
    if (op == 18 && rs >= 16 && (status & 0x40000000) != 0) {
      clock_ = std::max(clock_, cop2_ready_);
      cop2_ready_ = clock_ + cop2.command(word_);
    }
    trap(kInterrupt);
    return;
  }

  const auto immediate = word_ & 0xffff;
  const auto displacement = static_cast<std::uint32_t>(static_cast<std::int16_t>(immediate));
  const auto target = current_ + 4 + displacement * 4;
  const auto source = static_cast<std::int32_t>(left);
  if ((op >= 16 && op <= 19) || (op & 0x34) == 0x30) {
    const unsigned unit = op & 3;
    // Kernel COP0 register moves bypass CU0. SWC0 still checks it (cpu/cop).
    if ((op != 16 || (status & 2) != 0) && (status & (0x10000000u << unit)) == 0) {
      trap(kUnavailable);
      return;
    }
    if (unit == 1 || unit == 3 || (unit == 0 && op != 16)) {
      return;
    }
  }
  switch (op) {
  case 0:
    special(left, right, rd, (word_ >> 6) & 31);
    break;
  case 1: // REGIMM links even on a failed condition.
    if (rt == 16 || rt == 17) {
      write(31, current_ + 8);
    }
    branch((rt & 1) != 0 ? source >= 0 : source < 0, target);
    break;
  case 2: // J
  case 3: // JAL
    if (op == 3) {
      write(31, current_ + 8);
    }
    branch(true, ((current_ + 4) & 0xf0000000) | ((word_ & 0x03ffffff) << 2));
    break;
  case 4: // BEQ
    branch(left == right, target);
    break;
  case 5: // BNE
    branch(left != right, target);
    break;
  case 6: // BLEZ
    branch(source <= 0, target);
    break;
  case 7: // BGTZ
    branch(source > 0, target);
    break;
  case 8: // ADDI
    arithmetic(rt, left, displacement, false);
    break;
  case 9: // ADDIU
    write(rt, left + displacement);
    break;
  case 10: // SLTI
    write(rt, source < static_cast<std::int32_t>(displacement));
    break;
  case 11: // SLTIU also sign extends the immediate.
    write(rt, left < displacement);
    break;
  case 12: // ANDI
    write(rt, left & immediate);
    break;
  case 13: // ORI
    write(rt, left | immediate);
    break;
  case 14: // XORI
    write(rt, left ^ immediate);
    break;
  case 15: // LUI
    write(rt, immediate << 16);
    break;
  case 16: // COP0
    if (rs == 0) {
      load(rt, control_[rd]);
    } else if (rs == 4) {
      write_control(rd, right);
    } else if (rs >= 16 && (word_ & 63) == 16) {
      control_[kStatus] = (status & ~15u) | ((status >> 2) & 15); // RFE pops KU and IE.
    } else if (rs >= 16 && (word_ & 63) == 0) {
      // The unassigned zero function completes without trapping (cpu/cop).
      break;
    } else {
      trap(kReserved);
    }
    break;
  case 18: // COP2, control registers follow the data registers.
    clock_ = std::max(clock_, cop2_ready_);
    if (rs >= 16) {
      cop2_ready_ = clock_ + cop2.command(word_);
    } else if (rs == 0 || rs == 2) {
      load(rt, cop2.read(rd + rs * 16));
    } else if (rs == 4 || rs == 6) {
      cop2.write(rd + (rs - 4) * 16, right);
    } else {
      trap(kReserved);
    }
    break;
  case 0x20:
  case 0x21:
  case 0x22:
  case 0x23:
  case 0x24:
  case 0x25:
  case 0x26:
  case 0x28:
  case 0x29:
  case 0x2a:
  case 0x2b:
  case 0x2e:
  case 0x32:
  case 0x3a:
    memory(bus, cop2, op, rt, left + displacement, right);
    break;
  default:
    trap(kReserved);
    break;
  }
}

} // namespace vitrine::devices
