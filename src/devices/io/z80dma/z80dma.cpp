// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Couriersud
// Derived from: MAME @ db241df3f0 src/devices/machine/z80dma.cpp (register decode and transfer counters)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/z80dma/z80dma.h"

namespace vitrine::devices {
namespace {

enum Register {
  kMode,
  kPortA,
  kPortB,
  kSearch,
  kOperation,
  kReady,
  kLowA,
  kHighA,
  kLengthLow,
  kLengthHigh,
  kTimingA,
  kTimingB,
  kMask,
  kMatch,
  kLowB,
  kHighB,
  kInterrupt,
  kPulse,
  kVector,
  kReadMask,
  kPrescaler // the Next's
};

enum Command {
  kDisable = 0x83,
  kEnable = 0x87,
  kClearStatus = 0x8B,
  kResetInterrupt = 0xA3,
  kReadSequence = 0xA7,
  kEnableInterrupt = 0xAB,
  kDisableInterrupt = 0xAF,
  kForceReady = 0xB3,
  kSetReadMask = 0xBB,
  kReadStatus = 0xBF,
  kReset = 0xC3,
  kResetA = 0xC7,
  kResetB = 0xCB,
  kLoad = 0xCF,
  kContinue = 0xD3
};

constexpr int kSourceA = 4;
constexpr int kIo = 8;
constexpr int kInterruptEnable = 0x20;
constexpr int kStatusAffectsVector = 0x20; // in the interrupt control byte
constexpr int kNoMatch = 0x10;             // in the status
constexpr int kPrescalerFollows = 0x20; // in port B's timing byte
constexpr int kAllReadable = 0x7F;

void advance(std::uint16_t& address, int port) {
  if ((port & 0x20) == 0) { // fixed address takes precedence over increment
    address = static_cast<std::uint16_t>(address + ((port & 0x10) != 0 ? 1 : -1));
  }
}

} // namespace

void Z80Dma::reset() {
  const bool next_mode = next_mode_;
  const bool exact_length = exact_length_;
  *this = Z80Dma{};
  next_mode_ = next_mode;
  exact_length_ = exact_length;
  if (next_mode_) {
    registers_[kReadMask] = kAllReadable;
  }
}

// The reset command leaves the addresses and the block's length as they were: the Luxor disk card sends it after them.
void Z80Dma::reset_modes() {
  const auto before = registers_;
  reset();
  for (const int kept : {kLowA, kHighA, kLengthLow, kLengthHigh, kLowB, kHighB}) {
    registers_[kept] = before[kept];
  }
}

// Each set option bit consumes one more byte in ascending register order.
void Z80Dma::follow(int index, int mask, int bits) {
  count_ = index_ = 0;
  for (int i = 0; i < bits; ++i) {
    if ((mask & (1 << i)) != 0) {
      next_[count_++] = index + i;
    }
  }
}

void Z80Dma::load() {
  address_a_ = static_cast<std::uint16_t>(registers_[kLowA] | (registers_[kHighA] << 8));
  address_b_ = static_cast<std::uint16_t>(registers_[kLowB] | (registers_[kHighB] << 8));
  transferred_ = 0;
  status_ = 0x38;
}

void Z80Dma::write(std::uint8_t value) {
  if (index_ < count_) {
    const int reg = next_[index_++];
    registers_[reg] = value;
    if (reg == kInterrupt) {
      follow(kPulse, value >> 3, 2);
    } else if (reg == kTimingB && next_mode_ && (value & kPrescalerFollows) != 0) {
      follow(kPrescaler, 1, 1);
    }
    return;
  }
  // WR1 and WR2 overlap the WR0 pattern and must be decoded first.
  if ((value & 0x87) == 0 || (value & 0x87) == 4) {
    const bool port_a = (value & 4) != 0;
    registers_[port_a ? kPortA : kPortB] = value;
    follow(port_a ? kTimingA : kTimingB, value >> 6, 1);
  } else if ((value & 0x80) == 0) {
    // the Next only transfers: it has no search
    registers_[kMode] = next_mode_ ? static_cast<std::uint8_t>((value & ~3) | 1) : value;
    follow(kLowA, value >> 3, 4);
  } else if ((value & 0x83) == 0x80) {
    registers_[kSearch] = value;
    follow(kMask, value >> 3, 2);
    if ((value & 0x40) != 0) {
      enabled_ = true;
    }
  } else if ((value & 0x83) == 0x81) {
    registers_[kOperation] = value;
    follow(kLowB, value >> 2, 3);
  } else if ((value & 0xC7) == 0x82) {
    registers_[kReady] = value;
  } else {
    switch (value) {
    case kReset:
      reset_modes();
      break;
    case kResetA:
    case kResetB:
      registers_[value == kResetA ? kTimingA : kTimingB] = 0;
      if (value == kResetB) {
        registers_[kPrescaler] = 0;
      }
      break;
    case kLoad:
      forced_ = false;
      load();
      break;
    case kContinue:
      transferred_ = 0;
      status_ = 0x38;
      break;
    case kDisable:
    case kEnable:
      enabled_ = value == kEnable;
      if (enabled_ && next_mode_) {
        transferred_ = 0;
      }
      break;
    case kForceReady:
      forced_ = true;
      break;
    case kReadStatus:
      registers_[kReadMask] = 1;
      break;
    case kSetReadMask:
      follow(kReadMask, 1, 1);
      break;
    case kReadSequence:
      read_index_ = 0;
      break;
    case kEnableInterrupt:
      registers_[kSearch] |= kInterruptEnable;
      break;
    case kResetInterrupt:
    case kDisableInterrupt:
      registers_[kSearch] &= 0xDF;
      pending_ = false;
      break;
    case kClearStatus:
      status_ = 0x38;
      break;
    }
  }
}

std::uint8_t Z80Dma::read() {
  const int values[] = {status_,         transferred_, transferred_ >> 8, address_a_,
                        address_a_ >> 8, address_b_,   address_b_ >> 8};
  for (int i = 0; i < 7; ++i) {
    const int index = read_index_;
    read_index_ = (read_index_ + 1) % 7;
    if ((registers_[kReadMask] & (1 << index)) != 0) {
      return static_cast<std::uint8_t>(values[index]);
    }
  }
  return status_;
}

bool Z80Dma::ready(bool pin) const { return enabled_ && (forced_ || pin == ((registers_[kReady] & 8) != 0)); }

void Z80Dma::watch_ready(bool pin) {
  constexpr int kInterruptOnReady = 0x40;
  const bool active = pin == ((registers_[kReady] & 8) != 0);
  if (active && !ready_seen_ && (registers_[kSearch] & kInterruptEnable) != 0 &&
      (registers_[kInterrupt] & kInterruptOnReady) != 0) {
    pending_ = true;
  }
  ready_seen_ = active && (registers_[kSearch] & kInterruptEnable) != 0;
}

bool Z80Dma::source_io() const {
  return (registers_[(registers_[kMode] & kSourceA) != 0 ? kPortA : kPortB] & kIo) != 0;
}

bool Z80Dma::destination_io() const {
  return (registers_[(registers_[kMode] & kSourceA) != 0 ? kPortB : kPortA] & kIo) != 0;
}

std::uint16_t Z80Dma::source() const { return (registers_[kMode] & kSourceA) != 0 ? address_a_ : address_b_; }
std::uint16_t Z80Dma::destination() const { return (registers_[kMode] & kSourceA) != 0 ? address_b_ : address_a_; }
bool Z80Dma::transfers() const { return (registers_[kMode] & 1) != 0; }

int Z80Dma::prescaler() const { return registers_[kPrescaler]; }
bool Z80Dma::burst() const { return (registers_[kOperation] & 0x60) == 0x40; }

// Counts a byte. A length of 0 still moves one.
bool Z80Dma::block_done(int length) {
  const int before = transferred_++;
  return exact_length_ ? before + 1 >= length : before == length;
}

int Z80Dma::complete(std::uint8_t data) {
  advance(address_a_, registers_[kPortA]);
  advance(address_b_, registers_[kPortB]);
  const bool match = (registers_[kMode] & 2) != 0 && ((data ^ registers_[kMatch]) & ~registers_[kMask]) == 0;
  if (match) {
    status_ &= 0xEF;
  }
  // WR0 holds N-1, including FFFF for a full address space.
  const int length = registers_[kLengthLow] | (registers_[kLengthHigh] << 8);
  if (block_done(length)) {
    status_ &= 0xDF;
    enabled_ = (registers_[kReady] & 0x20) != 0;
    pending_ = (registers_[kSearch] & kInterruptEnable) != 0 && (registers_[kInterrupt] & 2) != 0;
    if (enabled_) {
      load();
    }
  }
  return 8 - (registers_[kTimingA] & 3) - (registers_[kTimingB] & 3);
}

std::uint8_t Z80Dma::acknowledge() {
  pending_ = false;
  std::uint8_t vector = registers_[kVector];
  if ((registers_[kInterrupt] & kStatusAffectsVector) != 0) {
    // two of its bits say why: here it is always the end of the block, perhaps with a match in it
    vector = static_cast<std::uint8_t>((vector & 0xF9) | 0x04 | ((status_ & kNoMatch) == 0 ? 0x02 : 0));
  }
  return vector;
}

void Z80Dma::sync_state(emu::StateArchive& archive) {
  archive.section("z80dma", 2, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("next", std::span(next_));
    archive.sync("count", count_);
    archive.sync("index", index_);
    archive.sync("read_index", read_index_);
    archive.sync("address_a", address_a_);
    archive.sync("address_b", address_b_);
    archive.sync("transferred", transferred_);
    archive.sync("enabled", enabled_);
    archive.sync("forced", forced_);
    archive.sync("pending", pending_);
    archive.sync("status", status_);
    if (archive.section_version() >= 2) {
      archive.sync("ready_seen", ready_seen_);
    }
  });
}

} // namespace vitrine::devices
