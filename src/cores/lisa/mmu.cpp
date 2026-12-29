// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/lisammu.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/lisa/mmu.h"

#include <span>

namespace vitrine::cores::lisa {
namespace {

constexpr int kSegmentShift = 17;
constexpr std::uint32_t kSegmentMask = 0x1ffff;
constexpr std::uint32_t kAddressMask = 0xffffff;
constexpr std::uint32_t kThroughSetup = 0x4000;  // the address line that reaches the segments in setup mode
constexpr std::uint32_t kOriginRegister = 0x8;
constexpr int kPageShift = 9;
constexpr std::uint32_t kPages = 0x100;
constexpr std::uint32_t kPlaceMask = 0x1fffff;  // the sum has twelve bits of pages: it wraps

// A segment's kinds. Any other faults.
constexpr int kReadOnlyStack = 4;
constexpr int kReadOnly = 5;
constexpr int kReadWriteStack = 6;
constexpr int kReadWrite = 7;
constexpr int kIoSpace = 9;
constexpr int kSpecialSpace = 15;

} // namespace

void Mmu::reset() {
  setup_ = true;
  context_ = 0;
}

std::size_t Mmu::slot(std::uint32_t address) const {
  return context_ * kSegments + ((address & kAddressMask) >> kSegmentShift);
}

Mmu::Place Mmu::translate(std::uint32_t address, bool supervisor, bool write) const {
  address &= kAddressMask;
  std::size_t entry = address >> kSegmentShift;
  if (setup_) {
    if ((address & kThroughSetup) == 0) {
      return {Space::kSpecial, address};
    }
  } else if (!supervisor) {
    entry += context_ * kSegments;
  }
  const std::uint16_t limit = limits_[entry];
  const std::uint32_t origin = static_cast<std::uint32_t>(origins_[entry] & kRegisterBits) << kPageShift;
  const std::uint32_t place = origin + (address & kSegmentMask);
  const std::uint32_t length = limit & 0xffu;
  const int kind = (limit >> 8) & 15;
  switch (kind) {
  case kReadOnlyStack:
  case kReadWriteStack:
    // a stack's segment is good from its limit up
    if ((write && kind == kReadOnlyStack) || place < origin + ((kPages - 1 - length) << kPageShift)) {
      return {Space::kFault, address};
    }
    return {Space::kRam, place & kPlaceMask};
  case kReadOnly:
  case kReadWrite:
  case kIoSpace:
  case kSpecialSpace:
    if ((write && kind == kReadOnly) || place >= origin + ((kPages - length) << kPageShift)) {
      return {Space::kFault, address};
    }
    return {kind == kIoSpace ? Space::kIo : kind == kSpecialSpace ? Space::kSpecial : Space::kRam, place & kPlaceMask};
  default: return {Space::kFault, address};
  }
}

void Mmu::set_context_bit(int bit, bool on) {
  const auto mask = static_cast<std::uint8_t>(1 << bit);
  context_ = static_cast<std::uint8_t>(on ? context_ | mask : context_ & ~mask);
}

std::uint16_t Mmu::read_register(std::uint32_t address) const {
  const auto& registers = (address & kOriginRegister) != 0 ? origins_ : limits_;
  return registers[slot(address)] & kRegisterBits;
}

void Mmu::write_register(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
  auto& entry = ((address & kOriginRegister) != 0 ? origins_ : limits_)[slot(address)];
  entry = static_cast<std::uint16_t>((entry & ~mask) | (value & mask));
}

void Mmu::sync_state(emu::StateArchive& archive) {
  archive.section("LisaMmu", 1, [&] {
    archive.sync_array("Origins", std::span(origins_));
    archive.sync_array("Limits", std::span(limits_));
    archive.sync("Context", context_);
    archive.sync("Setup", setup_);
  });
}

} // namespace vitrine::cores::lisa
