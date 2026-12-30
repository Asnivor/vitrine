// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ 0e74339f6b src/mame/apple/cuda.cpp (what is on each pin), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m68hc05/m68hc05.h"
#include "devices/io/adb_gs/adb_gs_device.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Apple's Cuda, which followed the Egret (../egret/) in the Macintoshes from 1993 and in the Pippin: the
// microcontroller that runs the Desktop Bus and an I2C bus, keeps the clock and the parameter RAM, and holds the
// processor in reset until it is ready. It runs Apple's own program. See README.md.
class Cuda {
public:
  static constexpr std::size_t kRomSize = 0x1100;
  static constexpr std::size_t kParameterBytes = 256;

  // `clock` is what the times given to it count. The devices on the Desktop Bus stay the machine's.
  Cuda(std::uint64_t clock, std::vector<std::uint8_t> rom, std::vector<AdbGsDevice*> devices);

  // Everything off, and on again: the clock and the parameter RAM have the battery and stay.
  void power_on(std::uint64_t now);
  void run_to(std::uint64_t now);

  // What the computer's VIA drives. `data` is CB2, high while it is an input.
  void set_via_lines(bool byte_acknowledge, bool in_progress, bool data) {
    byte_acknowledge_ = byte_acknowledge;
    in_progress_ = in_progress;
    via_data_ = data;
  }
  // What the VIA sees.
  [[nodiscard]] bool transfer_request() const { return output(1, kRequestBit, false); }
  [[nodiscard]] bool via_clock() const { return output(1, kViaClockBit, true); }
  [[nodiscard]] bool via_data() const { return output(1, kViaDataBit, true); }
  // True while the processor and its chips are held in reset.
  [[nodiscard]] bool holds_reset() const { return holds_reset_; }

  // The chips on the I2C bus, which see each change as it happens and answer.
  class I2cBus {
  public:
    virtual ~I2cBus() = default;
    // The lines as Cuda drives them; returns the data line with the chips' part in it.
    virtual bool i2c_changed(bool clock, bool data) = 0;
  };
  void set_i2c_bus(I2cBus* bus) { i2c_ = bus; }

  // The clock, in seconds from the start of 1904.
  void set_seconds(std::uint32_t seconds);
  [[nodiscard]] std::uint32_t seconds() const;
  [[nodiscard]] std::array<std::uint8_t, kParameterBytes> parameter_ram() const;
  void set_parameter_ram(std::span<const std::uint8_t> bytes);

  void sync_state(emu::StateArchive& archive);

  // ---- the microcontroller's side ----
  void mcu_cycles(int count);
  std::uint8_t mcu_port_in(int port);
  void mcu_port_out(int port, std::uint8_t value, std::uint8_t direction);

private:
  static constexpr std::uint64_t kCycleRate = 2097152; // 64 for each of the crystal's 32,768 a second
  // Port A.
  static constexpr int kPowerGoodBit = 0x01;
  static constexpr int kPulledUpBit = 0x02;
  static constexpr int kAdbInBit = 0x40;
  static constexpr int kAdbOutBit = 0x80;
  // Port B.
  static constexpr int kSupplyBit = 0x01;
  static constexpr int kRequestBit = 0x02;
  static constexpr int kByteAcknowledgeBit = 0x04;
  static constexpr int kInProgressBit = 0x08;
  static constexpr int kViaClockBit = 0x10;
  static constexpr int kViaDataBit = 0x20;
  static constexpr int kI2cDataBit = 0x40;
  static constexpr int kI2cClockBit = 0x80;
  // Port C.
  static constexpr int kSecurePowerBits = 0x03;
  static constexpr int kInterruptBit = 0x04;
  static constexpr int kResetBit = 0x08;
  // Where the program keeps them in its RAM.
  static constexpr std::size_t kParameterPlace = 0x100 - M68hc05<Cuda>::kRamStart;
  static constexpr std::size_t kSecondsPlace = 0xab - M68hc05<Cuda>::kRamStart;

  [[nodiscard]] bool output(int port, int bit, bool undriven) const {
    return (mcu_.direction(port) & bit) != 0 ? (mcu_.latch(port) & bit) != 0 : undriven;
  }
  [[nodiscard]] std::uint64_t microseconds() const { return cycles_ * 15625 / 32768; }
  [[nodiscard]] bool i2c_clock() const { return output(1, kI2cClockBit, true); }
  [[nodiscard]] bool i2c_data() const { return output(1, kI2cDataBit, true); }
  void update_line();
  void find_event();
  void release();

  std::uint64_t clock_;
  M68hc05<Cuda> mcu_;
  std::vector<AdbGsDevice*> devices_;
  I2cBus* i2c_ = nullptr;
  std::uint64_t cycles_ = 0;
  std::uint64_t next_second_ = kCycleRate;
  std::uint64_t adb_event_ = AdbGsDevice::kNever;
  bool host_low_ = false;
  bool line_low_ = false;
  bool byte_acknowledge_ = true;
  bool in_progress_ = true;
  bool via_data_ = true;
  bool i2c_clock_ = true;
  bool i2c_out_ = true;
  bool i2c_line_ = true;
  bool holds_reset_ = true;
  bool reset_high_ = false;
  // The program clears its RAM as it starts, so what the battery kept waits here until it lets the processor go.
  bool loaded_ = false;
  std::uint32_t kept_seconds_ = 0;
  std::array<std::uint8_t, kParameterBytes> kept_parameters_{};
};

} // namespace vitrine::devices
