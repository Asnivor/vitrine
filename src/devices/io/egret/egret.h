// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/egret.cpp and egret.h, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m68hc05/m68hc05.h"
#include "devices/io/adb_gs/adb_gs_device.h"
#include "devices/sound/dfac/dfac.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Apple's Egret, the microcontroller of the Macintosh LC, LC II and others that runs the Desktop Bus, keeps the clock and
// the parameter RAM, sets the sound's volume and holds the processor in reset until it is ready. It runs Apple's own
// program, and its keyboard and mouse are on the wire. See README.md.
class Egret {
public:
  static constexpr std::size_t kRomSize = 0x1100;
  static constexpr std::size_t kParameterBytes = 256;

  // `clock` is what the times given to it count.
  Egret(std::uint64_t clock, std::vector<std::uint8_t> rom, Dfac& dfac);

  // Everything off, and on again: the clock and the parameter RAM have the battery and stay.
  void power_on(std::uint64_t now);
  void run_to(std::uint64_t now);

  // What the computer's VIA drives. `data` is CB2, high while it is an input.
  void set_via_lines(bool via_full, bool system_session, bool data) {
    via_full_ = via_full;
    system_session_ = system_session;
    via_data_ = data;
  }
  // What the VIA sees.
  [[nodiscard]] bool transceiver_session() const { return output(1, kSessionBit, false); }
  [[nodiscard]] bool via_clock() const { return output(1, kViaClockBit, true); }
  [[nodiscard]] bool via_data() const { return output(1, kViaDataBit, true); }
  // True while the processor and its chips are held in reset.
  [[nodiscard]] bool holds_reset() const { return holds_reset_; }

  [[nodiscard]] AdbGsKeyboard& keyboard() { return keyboard_; }
  [[nodiscard]] AdbGsMouse& mouse() { return mouse_; }

  // The clock, in seconds from the start of 1904.
  void set_seconds(std::uint32_t seconds);
  [[nodiscard]] std::uint32_t seconds() const;
  [[nodiscard]] std::array<std::uint8_t, kParameterBytes> parameter_ram() const;
  void set_parameter_ram(std::span<const std::uint8_t> bytes);

  [[nodiscard]] const M68hc05<Egret>& processor() const { return mcu_; }

  void sync_state(emu::StateArchive& archive);

  // ---- the microcontroller's side ----
  void mcu_cycles(int count);
  std::uint8_t mcu_port_in(int port);
  void mcu_port_out(int port, std::uint8_t value, std::uint8_t direction);

private:
  static constexpr std::uint64_t kCycleRate = 2097152; // 64 for each of the crystal's 32,768 a second
  // Port A.
  static constexpr int kDfacLatchBit = 0x10;
  static constexpr int kAdbInBit = 0x40;
  static constexpr int kAdbOutBit = 0x80;
  // Port B.
  static constexpr int kPowerGoodBit = 0x01;
  static constexpr int kSessionBit = 0x02;
  static constexpr int kViaFullBit = 0x04;
  static constexpr int kSystemSessionBit = 0x08;
  static constexpr int kViaClockBit = 0x10;
  static constexpr int kViaDataBit = 0x20;
  static constexpr int kDfacDataBit = 0x40;
  static constexpr int kDfacClockBit = 0x80;
  // Port C.
  static constexpr int kResetBit = 0x08;
  // Where the program keeps them in its RAM.
  static constexpr std::size_t kParameterPlace = 0x100 - M68hc05<Egret>::kRamStart;
  static constexpr std::size_t kSecondsPlace = 0xab - M68hc05<Egret>::kRamStart;

  [[nodiscard]] bool output(int port, int bit, bool undriven) const {
    return (mcu_.direction(port) & bit) != 0 ? (mcu_.latch(port) & bit) != 0 : undriven;
  }
  [[nodiscard]] std::uint64_t microseconds() const { return cycles_ * 15625 / 32768; }
  void update_line();
  void release();

  std::uint64_t clock_;
  Dfac& dfac_;
  M68hc05<Egret> mcu_;
  AdbGsKeyboard keyboard_;
  AdbGsMouse mouse_;
  std::array<AdbGsDevice*, 2> devices_{&keyboard_, &mouse_};
  std::uint64_t cycles_ = 0;
  std::uint64_t next_second_ = kCycleRate;
  std::uint64_t adb_event_ = AdbGsDevice::kNever;
  bool host_low_ = false;
  bool line_low_ = false;
  bool via_full_ = true;
  bool system_session_ = true;
  bool via_data_ = true;
  bool holds_reset_ = true;
  bool reset_high_ = false;
  // The program clears its RAM as it starts, so what the battery kept waits here until it lets the processor go.
  bool loaded_ = false;
  std::uint32_t kept_seconds_ = 0;
  std::array<std::uint8_t, kParameterBytes> kept_parameters_{};
};

} // namespace vitrine::devices
