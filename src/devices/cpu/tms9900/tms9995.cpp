// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0 src/devices/cpu/tms9900/tms9995.cpp (the interrupts, the decrementer and the flags)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/tms9900/tms9995.h"

#include <string_view>

namespace vitrine::devices {

std::uint8_t Tms9995State::peek_on_chip(std::uint16_t address) const {
  if ((address & 0xFFFE) == kDecrementer) {
    return static_cast<std::uint8_t>((address & 1) != 0 ? count_ & 0xFF : count_ >> 8);
  }
  return memory_[address & 0xFF];
}

void Tms9995State::poke_on_chip(std::uint16_t address, std::uint8_t value) {
  if ((address & 0xFFFE) == kDecrementer) {
    // TI: write it as a word; what a byte leaves in the other half isn't defined.
    write_decrementer(static_cast<std::uint16_t>((address & 1) != 0 ? (count_ & 0xFF00) | value
                                                                    : (count_ & 0xFF) | (value << 8)));
    return;
  }
  memory_[address & 0xFF] = value;
}

void Tms9995State::set_interrupt1(bool asserted) {
  if (asserted && !line1_) {
    flags_ |= kLevel1;
  }
  line1_ = asserted;
}

void Tms9995State::set_interrupt4(bool asserted) {
  const bool edge = asserted && !line4_;
  line4_ = asserted;
  if (!edge) {
    return;
  }
  if ((flags_ & kEventCounter) != 0) {
    count_down();
  } else {
    flags_ |= kLevel4;
  }
}

void Tms9995State::clear_pins() {
  flags_ = 0;
  divider_ = 0;
  line1_ = false;
  line4_ = false;
}

void Tms9995State::count_down() {
  if (start_ == 0) {
    return; // off
  }
  --count_;
  if (count_ == 0) {
    count_ = start_;
    if ((flags_ & kDecrementerOn) != 0) {
      flags_ |= kLevel3;
    }
  }
}

void Tms9995State::run_decrementer(int cycles) {
  if ((flags_ & (kEventCounter | kDecrementerOn)) != kDecrementerOn) {
    return;
  }
  constexpr int kCyclesPerCount = 4;
  int ticks = divider_ + cycles;
  for (; ticks >= kCyclesPerCount; ticks -= kCyclesPerCount) {
    count_down();
  }
  divider_ = static_cast<std::uint8_t>(ticks);
}

int Tms9995State::pending_level() const {
  const int mask = status_ & kInterruptMask;
  if (mask >= 1 && (line1_ || (flags_ & kLevel1) != 0)) {
    return 1;
  }
  if (mask >= 3 && (flags_ & kLevel3) != 0) {
    return 3;
  }
  const bool level4 = (line4_ && (flags_ & kEventCounter) == 0) || (flags_ & kLevel4) != 0;
  return mask >= 4 && level4 ? 4 : 0;
}

void Tms9995State::acknowledge(int level) {
  const std::uint16_t taken = level == 1 ? kLevel1 : level == 3 ? kLevel3 : kLevel4;
  flags_ = static_cast<std::uint16_t>(flags_ & ~taken);
}

bool Tms9995State::read_flag(int bit) const {
  return bit == kInvalidBit ? invalid_ : ((flags_ >> (bit - kFlagBits)) & 1) != 0;
}

void Tms9995State::write_flag(int bit, bool level) {
  if (bit == kInvalidBit) {
    invalid_ = level;
    return;
  }
  const auto mask = static_cast<std::uint16_t>((1u << (bit - kFlagBits)) & ~static_cast<unsigned>(kReadOnly));
  flags_ = static_cast<std::uint16_t>(level ? flags_ | mask : flags_ & ~mask);
}

std::string Tms9995State::disassemble(std::uint16_t address, std::uint16_t instruction, std::uint16_t first,
                                      std::uint16_t second, int& length) {
  // The four new ones have the operands of STST and CLR.
  const auto as = [&](std::uint16_t like, std::string_view mnemonic) {
    const std::string text = Tms9900State::disassemble(address, like, first, second, length);
    return std::string(mnemonic) + text.substr(text.find(' '));
  };
  switch (instruction & 0xFFF0) {
  case kLst: return as(static_cast<std::uint16_t>(kStst | (instruction & 15)), "LST");
  case kLwp: return as(static_cast<std::uint16_t>(kStst | (instruction & 15)), "LWP");
  default: break;
  }
  const auto operand = static_cast<std::uint16_t>(kClr | (instruction & 0x3F));
  switch (instruction & 0xFFC0) {
  case kDivs: return as(operand, "DIVS");
  case kMpys: return as(operand, "MPYS");
  default: return Tms9900State::disassemble(address, instruction, first, second, length);
  }
}

void Tms9995State::sync_state(emu::StateArchive& archive) {
  Tms9900State::sync_state(archive);
  archive.section("tms9995", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("count", count_);
    archive.sync("start", start_);
    archive.sync("flags", flags_);
    archive.sync("divider", divider_);
    archive.sync("invalid", invalid_);
    archive.sync("line1", line1_);
    archive.sync("line4", line4_);
  });
}

} // namespace vitrine::devices
