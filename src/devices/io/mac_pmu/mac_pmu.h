// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macprtb.cpp (the wiring of the power manager), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m740/m50740.h"
#include "devices/io/adb_gs/adb_gs_device.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The power manager of the Macintosh Portable and PowerBook 100: a Mitsubishi M50753 that runs the Desktop Bus, keeps
// the clock and the parameter RAM, switches the power of the other chips, and holds the processor in reset while the
// computer sleeps. It runs Apple's own program, and its keyboard and mouse are on the wire. See README.md.
class MacPmu {
public:
  static constexpr std::size_t kRomSize = 0x1800;
  static constexpr std::size_t kRamSize = M50753Part::kRam;

  // `clock` is what the times given to it count.
  MacPmu(std::uint64_t clock, std::vector<std::uint8_t> rom);

  // The battery put in: the program starts, with its RAM as it was.
  void power_on(std::uint64_t now);
  void run_to(std::uint64_t now);
  // The 60.15 Hz signal, which it counts the time by, and which starts its clock again in sleep.
  void tick();

  // What the computer's VIA drives: the eight data lines, those that it doesn't high, and the request.
  void set_via_lines(std::uint8_t data, bool request) {
    via_data_ = data;
    request_ = request;
  }
  // What the VIA sees.
  [[nodiscard]] std::uint8_t data() const { return data_; }
  [[nodiscard]] bool acknowledge() const { return (control_ & kAcknowledgeBit) != 0; }
  [[nodiscard]] bool second() const { return (control_ & kSecondBit) != 0; }
  [[nodiscard]] bool interrupt_line() const { return (control_ & kInterruptBit) != 0; }
  // True while the processor and its chips are held in reset, as in sleep.
  [[nodiscard]] bool holds_reset() const { return (control_ & kResetBit) == 0; }
  [[nodiscard]] bool display_on() const { return (bus_ & kDisplayBit) != 0; }

  [[nodiscard]] AdbGsMouse& mouse() { return mouse_; }
  void set_key(std::uint8_t code, bool down);

  // The time, in seconds from the start of 1904, that the clock is set to once the program has started.
  void set_seconds(std::uint32_t seconds) {
    start_seconds_ = seconds;
    set_clock_ = true;
  }
  [[nodiscard]] std::uint32_t seconds() const;
  // Its RAM, which the battery keeps: the clock, the parameter RAM and the program's own.
  [[nodiscard]] std::span<std::uint8_t> ram() { return mcu_.ram(); }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return mcu_.ram(); }
  [[nodiscard]] std::uint16_t pc() const { return mcu_.pc(); }

  void sync_state(emu::StateArchive& archive);

  // ---- the microcontroller's side ----
  void mcu_cycle();
  std::uint8_t mcu_port_in(int port);
  void mcu_port_out(int port, std::uint8_t pins, std::uint8_t direction);
  static std::uint8_t mcu_input_pins() { return kNoDiskMode; }
  static std::uint8_t mcu_analogue(int /*channel*/) { return 0xff; } // a full battery

private:
  static constexpr std::uint64_t kCycleRate = 983040; // a quarter of 3.93216 MHz
  // The ports.
  enum Port : int { kPower = 0, kStatus = 1, kData = 2, kControl = 3, kBus = 4 };
  static constexpr int kSystemPowerBit = 0x80; // kPower: low once the program has started
  static constexpr int kAnyKeyBit = 0x02;      // kStatus
  static constexpr int kStopBit = 0x04;        // a pulse stops the clock until the next tick
  static constexpr int kChargerBit = 0x08;
  static constexpr int kResetBit = 0x02; // kControl
  static constexpr int kSecondBit = 0x10;
  static constexpr int kInterruptBit = 0x20;
  static constexpr int kAcknowledgeBit = 0x40;
  static constexpr int kRequestBit = 0x80;
  static constexpr int kBusOutBit = 0x01; // kBus
  static constexpr int kBusInBit = 0x02;
  static constexpr int kDisplayBit = 0x04;
  static constexpr std::uint8_t kNoDiskMode = 0x20;  // the input port: low would make a PowerBook 100 a SCSI disk
  static constexpr std::size_t kSecondsPlace = 0x25; // where the program keeps the time in its RAM

  [[nodiscard]] std::uint64_t microseconds() const { return cycles_ * 15625 / 15360; }
  void serve_devices();
  void update_line();

  std::uint64_t clock_;
  std::vector<std::uint8_t> rom_;
  M50753<MacPmu> mcu_;
  AdbGsKeyboard keyboard_;
  AdbGsMouse mouse_;
  std::array<AdbGsDevice*, 2> devices_{&keyboard_, &mouse_};
  std::uint64_t cycles_ = 0;
  std::uint64_t adb_event_ = AdbGsDevice::kNever;
  std::array<std::uint8_t, 16> keys_{}; // a bit for each that is down
  bool host_low_ = false;
  bool line_low_ = false;
  std::uint8_t via_data_ = 0xff;
  bool request_ = true;
  std::uint8_t power_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t data_ = 0xff;
  std::uint8_t control_ = 0;
  std::uint8_t bus_ = 0;
  bool stopped_ = false;
  bool set_clock_ = false;
  std::uint32_t start_seconds_ = 0;
};

} // namespace vitrine::devices
