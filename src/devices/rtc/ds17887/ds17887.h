// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/rtc/mc146818/mc146818.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Dallas's DS17887 (README.md): the MC146818's clock and RAM with 64 more bytes in bank 0, and in bank 1 (register
// A's DV0) the extended registers: the model byte, a serial number and its CRC, the century, and an 8K extended RAM
// reached through an address and a data register. The SAM Coupé's "Dallas clock". Deterministic: it starts from a
// fixed moment and counts the machine's microseconds.
class Ds17887 {
public:
  static constexpr int kExtendedRamSize = 8192;
  static constexpr std::uint8_t kModel = 0x78;

  Ds17887();

  void set_address(std::uint8_t value) { addr_ = static_cast<std::uint8_t>(value & 0x7F); }
  std::uint8_t read();
  void write(std::uint8_t value);

  // One microsecond.
  void tick() { rtc_.tick(); }

  // The clock's start (24-hour), with the century as two BCD digits.
  void set_time(int century, int year, int month, int day_of_month, int day_of_week, int hours, int minutes,
                int seconds);

  void sync_state(emu::StateArchive& ar);

private:
  enum : std::uint8_t { kRegA = 0x0A, kBankBase = 0x40 };
  // bank 1's extended registers
  enum : std::uint8_t {
    kModelReg = 0x40, kSerial = 0x41, kCrc = 0x47, kCentury = 0x48, kDateAlarm = 0x49, kControlA = 0x4A,
    kControlB = 0x4B, kRamAddrLo = 0x50, kRamAddrHi = 0x51, kRamData = 0x53
  };

  [[nodiscard]] bool bank1() const { return (reg_a_ & 0x10) != 0; }
  [[nodiscard]] std::uint8_t crc() const;
  std::uint8_t ram_data(bool write, std::uint8_t value);

  Mc146818 rtc_;
  std::uint8_t addr_ = 0;
  std::uint8_t reg_a_ = 0x20;  // (as written: its DV0 picks the bank)
  std::array<std::uint8_t, 64> bank0_upper_{};
  std::array<std::uint8_t, 6> serial_{0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
  std::uint8_t century_ = 0x19, date_alarm_ = 0, control_a_ = 0, control_b_ = 0;
  std::uint16_t ram_addr_ = 0;
  std::array<std::uint8_t, kExtendedRamSize> ram_{};
};

} // namespace vitrine::devices
