// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once
#include "devices/cpu/avr8/avr8_disassembler.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {
// ATmega644 peripherals. Time is in oscillator clocks. The three counters are materialised only
// on a register access or when the next flag becomes due, even with no prescaler.
class AvrChip {
public:
  static constexpr int kPinA = 0x20, kPortA = 0x22, kPortB = 0x25, kPortC = 0x28, kPortD = 0x2b, kTifr0 = 0x35,
                       kEecr = 0x3f, kEedr = 0x40, kEear = 0x41, kSpcr = 0x4c, kSpsr = 0x4d, kSpdr = 0x4e, kSmcr = 0x53,
                       kSpmcsr = 0x57, kSp = 0x5d, kSreg = 0x5f, kWdtcsr = 0x60, kTimsk0 = 0x6e, kTcnt1 = 0x84,
                       kTccr2b = 0xb1, kOcr2a = 0xb3;
  std::array<std::uint8_t, 65536> flash_{};
  std::array<std::uint8_t, 0x1100> data_{};
  std::array<std::uint8_t, 2048> eeprom_{};
  std::uint16_t pc_ = 0; // words
  std::int64_t time_ = 0;
  bool sleeping_ = false, entered_ = false;
  void reset();
  void sync_state(emu::StateArchive& archive);
  void timers();
  [[nodiscard]] int pair(int low) const { return data_[low] | data_[low + 1] << 8; }
  void set_pair(int low, int value) {
    data_[low] = static_cast<std::uint8_t>(value);
    data_[low + 1] = static_cast<std::uint8_t>(value >> 8);
  }
  [[nodiscard]] std::uint16_t word(int address) const {
    int offset = (address & 0x7fff) * 2;
    return static_cast<std::uint16_t>(flash_[offset] | flash_[offset + 1] << 8);
  }

protected:
  static constexpr int kCarry = 1, kZero = 2, kNegative = 4, kOverflow = 8, kSign = 16, kHalf = 32, kTransfer = 64,
                       kInterrupt = 128;
  static constexpr std::int64_t kNever = 1LL << 60;
  std::int64_t timer_event_ = kNever, spi_event_ = kNever, watchdog_ = kNever, master_until_ = -1, last_timer_ = 0;
  std::uint8_t latch_ = 0, transmit_ = 0;
  bool defer_ = false, spi_read_ = false;
  int vector_ = 0;
  void io_write(int port, std::uint8_t value);
  std::uint8_t io_read(int port);
  void pending();
  void watchdog_reset();
  void program();

private:
  std::array<std::uint8_t, 256> page_{};
  std::uint32_t seed_ = 1;
};

// One instruction or interrupt entry per step. Link supplies external pins and SPI and observes
// timed writes (Uzebox uses these to reconstruct the entire raster). No board logic in the chip.
template <class Link>
class Avr8 final : public AvrChip {
public:
  explicit Avr8(Link& link) : link_(link) {
    eeprom_.fill(255);
    reset();
  }
  int step();
  bool fetching() const { return !sleeping_ && (vector_ == 0 || defer_ || (data_[kSreg] & kInterrupt) == 0); }
  std::uint8_t read(int address);
  void write(int address, std::uint8_t value);

private:
  Link& link_;
  const AvrInstruction* table_ = avr_instructions().data();
  void advance(int clocks);
  void push(int value);
  int pop();
  void execute(const AvrInstruction& instruction);
};
} // namespace vitrine::devices
#include "devices/cpu/avr8/avr8.inl"
