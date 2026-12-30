// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/cpu/r3000/r3000.h"

#include <algorithm>

namespace vitrine::devices {

R3000::R3000() {
  control_[kPrid] = 2;
  control_[kStatus] = 0x00400000; // BEV selects the bootstrap vectors.
}

void R3000::enter(std::uint32_t address) {
  // A debugger or program loader has replaced code behind the cache.
  tags_.fill(0);
  pending_ = 0;
  set_pc(address);
}

void R3000::set_pc(std::uint32_t address) {
  pc_ = address;
  next_pc_ = address + 4;
  delay_ = false;
  taken_ = false;
}

void R3000::interrupt(bool level) {
  // The console interrupt controller drives IP2. IP0 and IP1 are software interrupts.
  control_[kCause] = (control_[kCause] & ~0x400u) | (level ? 0x400u : 0u);
}

void R3000::trap(Exception reason, bool debug) {
  auto& status = control_[kStatus];
  auto& cause = control_[kCause];
  cause = (cause & 0xff00) | (reason << 2) | ((word_ << 2) & 0x30000000);
  control_[kEpc] = current_;
  if (in_delay_) {
    // Restart at the branch even when its condition was false (psx-spx, CAUSE.BD).
    cause |= 0x80000000;
    control_[kEpc] = branch_pc_;
    if (was_taken_) {
      cause |= 0x40000000;
      control_[kTar] = pc_;
    }
  }
  status = (status & ~63u) | ((status << 2) & 63);
  set_pc(((status & 0x00400000) != 0 ? 0xbfc00100u : 0x80000000u) + (debug ? 0x40u : 0x80u));
}

bool R3000::breakpoint(std::uint32_t address, bool instruction, bool store) {
  auto& debug = control_[kDcic];
  const unsigned mode = (control_[kStatus] & 2) != 0 ? 0x40000000 : 0x20000000;
  const unsigned enables = mode | 0x00800000 | (instruction ? 0x01000000 : store ? 0x0a000000 : 0x06000000);
  if ((debug & enables) != enables) {
    return false;
  }
  const auto difference = address ^ control_[instruction ? kBpc : kBda];
  if ((difference & control_[instruction ? kBpcm : kBdam]) != 0) {
    return false;
  }
  debug |= instruction ? 3u : store ? 21u : 13u;
  if ((debug & 0x80000000) == 0) { // TR clear records the match without redirecting execution.
    return false;
  }
  trap(kBreak, true);
  return true;
}

void R3000::write_control(unsigned index, std::uint32_t value) {
  switch (index) {
  case kBpc:
  case kBda:
  case kBdam:
  case kBpcm:
    control_[index] = value;
    break;
  case kDcic:
    control_[index] = value & 0xff80f03f;
    break;
  case kStatus:
    control_[index] = value & 0xf27fff3f;
    break;
  case kCause:
    control_[index] = (control_[index] & ~0x300u) | (value & 0x300);
    break;
  }
}

void R3000::write(unsigned index, std::uint32_t value) {
  if (index != 0) {
    regs_[index] = value;
  }
}

void R3000::load(unsigned index, std::uint32_t value) {
  // Consecutive loads targeting the same register suppress the first writeback.
  if (index == retiring_) {
    write(index, retiring_value_);
  }
  pending_ = index;
  pending_value_ = value;
}

void R3000::branch(bool take, std::uint32_t target) {
  branch_pc_ = current_;
  delay_ = true;
  taken_ = take;
  if (take) {
    next_pc_ = target;
  }
}

void R3000::arithmetic(unsigned index, std::uint32_t left, std::uint32_t right, bool subtract) {
  const auto result = subtract ? left - right : left + right;
  const auto signs = subtract ? left ^ right : ~(left ^ right);
  if ((signs & (left ^ result) & 0x80000000) != 0) {
    trap(kOverflow);
  } else {
    write(index, result);
  }
}

void R3000::multiply(std::uint32_t left, std::uint32_t right, bool sign) {
  // psx-spx Multiply/divide. Only the significant bits of rs determine latency.
  const auto magnitude = sign && (left >> 31) != 0 ? ~left : left;
  hilo_ready_ = clock_ + (magnitude < 0x800 ? 6u : magnitude < 0x100000 ? 9u : 13u);
  std::uint64_t product = static_cast<std::uint64_t>(left) * right;
  if (sign) {
    const std::int64_t source = static_cast<std::int32_t>(left);
    product = static_cast<std::uint64_t>(source * static_cast<std::int32_t>(right));
  }
  hi_ = static_cast<std::uint32_t>(product >> 32);
  lo_ = static_cast<std::uint32_t>(product);
}

void R3000::divide(std::uint32_t left, std::uint32_t right, bool sign) {
  hilo_ready_ = clock_ + 36;
  if (right == 0) {
    hi_ = left;
    lo_ = sign && (left >> 31) != 0 ? 1u : 0xffffffffu;
  } else if (sign) {
    // Widen before dividing so INT_MIN / -1 wraps to 80000000h on every host.
    const std::int64_t dividend = static_cast<std::int32_t>(left);
    const auto divisor = static_cast<std::int32_t>(right);
    lo_ = static_cast<std::uint32_t>(dividend / divisor);
    hi_ = static_cast<std::uint32_t>(dividend % divisor);
  } else {
    lo_ = left / right;
    hi_ = left % right;
  }
}

void R3000::special(std::uint32_t left, std::uint32_t right, unsigned dest, unsigned shift) {
  const auto signed_left = static_cast<std::int32_t>(left);
  const auto signed_right = static_cast<std::int32_t>(right);
  switch (word_ & 63) {
  case 0x00: // SLL
    write(dest, right << shift);
    break;
  case 0x02: // SRL
    write(dest, right >> shift);
    break;
  case 0x03: // SRA
    write(dest, static_cast<std::uint32_t>(signed_right >> shift));
    break;
  case 0x04: // SLLV
    write(dest, right << (left & 31));
    break;
  case 0x06: // SRLV
    write(dest, right >> (left & 31));
    break;
  case 0x07: // SRAV
    write(dest, static_cast<std::uint32_t>(signed_right >> (left & 31)));
    break;
  case 0x08: // JR
    branch(true, left);
    break;
  case 0x09: // JALR
    write(dest, current_ + 8);
    branch(true, left);
    break;
  case 0x0c: // SYSCALL
    trap(kSyscall);
    break;
  case 0x0d: // BREAK
    trap(kBreak);
    break;
  case 0x10: // MFHI
    clock_ = std::max(clock_, hilo_ready_);
    write(dest, hi_);
    break;
  case 0x11: // MTHI
    hi_ = left;
    break;
  case 0x12: // MFLO
    clock_ = std::max(clock_, hilo_ready_);
    write(dest, lo_);
    break;
  case 0x13: // MTLO
    lo_ = left;
    break;
  case 0x18: // MULT
    multiply(left, right, true);
    break;
  case 0x19: // MULTU
    multiply(left, right, false);
    break;
  case 0x1a: // DIV
    divide(left, right, true);
    break;
  case 0x1b: // DIVU
    divide(left, right, false);
    break;
  case 0x20: // ADD
    arithmetic(dest, left, right, false);
    break;
  case 0x21: // ADDU
    write(dest, left + right);
    break;
  case 0x22: // SUB
    arithmetic(dest, left, right, true);
    break;
  case 0x23: // SUBU
    write(dest, left - right);
    break;
  case 0x24: // AND
    write(dest, left & right);
    break;
  case 0x25: // OR
    write(dest, left | right);
    break;
  case 0x26: // XOR
    write(dest, left ^ right);
    break;
  case 0x27: // NOR
    write(dest, ~(left | right));
    break;
  case 0x2a: // SLT
    write(dest, signed_left < signed_right);
    break;
  case 0x2b: // SLTU
    write(dest, left < right);
    break;
  default:
    trap(kReserved);
    break;
  }
}

void R3000::sync_state(emu::StateArchive& archive) {
  archive.section("R3000", 1, [&] {
    archive.sync_array("regs", std::span(regs_));
    archive.sync_array("control", std::span(control_));
    archive.sync_array("tags", std::span(tags_));
    archive.sync_array("cache", std::span(cache_));
    archive.sync("hi", hi_);
    archive.sync("lo", lo_);
    archive.sync("clock", clock_);
    archive.sync("hilo_ready", hilo_ready_);
    archive.sync("cop2_ready", cop2_ready_);
    archive.sync("pc", pc_);
    archive.sync("next_pc", next_pc_);
    archive.sync("branch_pc", branch_pc_);
    archive.sync("delay", delay_);
    archive.sync("taken", taken_);
    archive.sync("pending", pending_);
    archive.sync("pending_value", pending_value_);
  });
}

} // namespace vitrine::devices
