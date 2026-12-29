// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/ti99/internal/genboard.cpp (what the gate array decodes, its memory mapper, its
//   GROM simulator, its keyboard's register and the wait states)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/geneve/gate_array.h"

namespace vitrine::cores::geneve {
namespace {

// Whether `address` is `base` once the bits of `ignored` are left out.
constexpr bool matches(std::uint16_t address, unsigned base, unsigned ignored) {
  return (address & ~ignored & 0xFFFFU) == base;
}

constexpr unsigned kWriteOffset = 0x0400;

} // namespace

void GateArray::reset() {
  pages_.fill(0);
  grom_address_ = 0;
  grom_second_ = false;
  native_ = false;
  direct_ = true;
  two_banks_ = false;
  second_bank_ = false;
  write_low_ = false;
  write_high_ = false;
  extra_waits_ = false;
  keyboard_clock_ = true;
  register_on_ = false;
  code_waiting_ = false;
  code_ = 0;
}

GateArray::Decoded GateArray::decode(std::uint16_t address, bool write, bool look) {
  return native_ ? decode_native(address) : decode_ti(address, write, look);
}

GateArray::Decoded GateArray::decode_page(std::uint16_t address) const {
  constexpr int kStartPage = 0xF8;
  return {Target::kMemory, at_page(direct_ ? kStartPage : pages_[address >> kPageBits], address)};
}

GateArray::Decoded GateArray::decode_native(std::uint16_t address) const {
  if (matches(address, 0xF100, 0x000E)) {
    return {Target::kVideo, 0};
  }
  if (matches(address, 0xF110, 0x0007)) {
    return {Target::kMapper, 0};
  }
  if (matches(address, 0xF118, 0x0007)) {
    return {Target::kKeyboard, 0};
  }
  if (matches(address, 0xF120, 0x000E)) {
    return {Target::kSound, 0};
  }
  if (matches(address, 0xF130, 0x000F)) {
    return {Target::kClock, 0};
  }
  return decode_page(address);
}

GateArray::Decoded GateArray::decode_ti(std::uint16_t address, bool write, bool look) {
  constexpr int kGromAllowed = 3; // the page that C000 has to be, or the GROMs aren't there
  const unsigned offset = write ? kWriteOffset : 0;
  if (matches(address, 0x8800 + offset, 0x03FE)) {
    return {Target::kVideo, 0};
  }
  if (matches(address, 0x8000, 0x0007)) {
    return {Target::kMapper, 0};
  }
  if (matches(address, 0x8008, 0x0007)) {
    return {Target::kKeyboard, 0};
  }
  if (matches(address, 0x8400, 0x01FF)) {
    return {Target::kSound, 0};
  }
  if (matches(address, 0x8010, 0x000F)) {
    return {Target::kClock, 0};
  }
  if (matches(address, 0x8600, 0x01FF) || matches(address, 0x9000 + offset, 0x03FE)) {
    return {Target::kMemory, at_page(kBoxPage + (address >> kPageBits), address)};
  }
  if (matches(address, 0x9800 + offset, 0x03FC)) {
    if (pages_[6] != kGromAllowed) {
      return {Target::kProtected, 0};
    }
    const std::uint32_t physical = (static_cast<std::uint32_t>(kFirstGromPage) << kPageBits) + grom_address_;
    if (!look) {
      next_grom_address();
    }
    return {Target::kMemory, physical};
  }
  if (matches(address, 0x9802 + offset, 0x03FC)) {
    return {Target::kGromAddress, 0};
  }
  if (matches(address, 0x6000, 0x1FFF)) {
    return decode_cartridge(address, write);
  }
  return decode_page(address);
}

GateArray::Decoded GateArray::decode_cartridge(std::uint16_t address, bool write) const {
  if (write && two_banks_) {
    return {Target::kBankSwitch, 0};
  }
  if (write && !((address & 0x1000) == 0 ? write_low_ : write_high_)) {
    return {Target::kProtected, 0};
  }
  if (direct_) {
    return decode_page(address);
  }
  return {Target::kMemory, at_page(kFirstCartridgePage + (two_banks_ && second_bank_ ? 1 : 0), address)};
}

// A GROM's address stays within its 8K.
void GateArray::next_grom_address() {
  constexpr int kWithin = kPageSize - 1;
  grom_address_ = static_cast<std::uint16_t>((grom_address_ & ~kWithin) | ((grom_address_ + 1) & kWithin));
  grom_second_ = false;
}

std::uint8_t GateArray::read_grom_address() {
  const auto high = static_cast<std::uint8_t>(grom_address_ >> 8);
  grom_address_ = static_cast<std::uint16_t>((grom_address_ & 0xFF) * 0x101);
  grom_second_ = false;
  return high;
}

void GateArray::write_grom_address(std::uint8_t value) {
  grom_address_ = static_cast<std::uint16_t>(grom_address_ << 8 | value);
  if (grom_second_) {
    next_grom_address();
  } else {
    grom_second_ = true;
  }
}

void GateArray::write_flag(int flag, bool level) {
  switch (flag) {
  case kKeyboardClock:
    keyboard_clock_ = level;
    break;
  case kKeyboardRegister:
    register_on_ = level;
    if (!level) {
      code_ = 0;
      code_waiting_ = false;
    }
    break;
  case kNative:
    native_ = level;
    break;
  case kDirect:
    direct_ = level;
    break;
  case kOneBank:
    two_banks_ = !level;
    break;
  case kWriteLow:
    write_low_ = level;
    break;
  case kWriteHigh:
    write_high_ = level;
    break;
  case kNoExtraWaits:
    extra_waits_ = !level;
    break;
  default:
    break; // Caps Lock and the unused ones are only kept by the processor
  }
}

void GateArray::take_code(std::uint8_t code) {
  if (register_on_) {
    code_ = code;
    code_waiting_ = true;
  }
}

void GateArray::sync_state(emu::StateArchive& archive) {
  archive.section("gate_array", 1, [&] {
    archive.sync_array("pages", std::span(pages_));
    archive.sync("grom_address", grom_address_);
    archive.sync("grom_second", grom_second_);
    archive.sync("native", native_);
    archive.sync("direct", direct_);
    archive.sync("two_banks", two_banks_);
    archive.sync("second_bank", second_bank_);
    archive.sync("write_low", write_low_);
    archive.sync("write_high", write_high_);
    archive.sync("extra_waits", extra_waits_);
    archive.sync("keyboard_clock", keyboard_clock_);
    archive.sync("register_on", register_on_);
    archive.sync("code_waiting", code_waiting_);
    archive.sync("code", code_);
  });
}

} // namespace vitrine::cores::geneve
