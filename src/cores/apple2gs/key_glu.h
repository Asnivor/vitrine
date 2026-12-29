// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2gs.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m740/m50740.h"
#include "devices/io/adb_gs/adb_gs_device.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::apple2gs {

// The keyboard side of the machine: the ADB microcontroller running its own firmware, the bus it drives with the
// keyboard and the mouse on it, and the GLU chip whose registers it and the 65816 share.
class KeyGlu {
public:
  // ROM 03 has the M50741 with its 4 KB of firmware; ROM 00 and 01 the M50740 with 3 KB.
  KeyGlu(bool rom3, std::span<const std::uint8_t> firmware);

  void power_on(std::uint64_t time);
  void run_to(std::uint64_t time);

  // What the 65816 reads at $C000, $C010, $C024-$C027. With `effects` false nothing changes.
  [[nodiscard]] std::uint8_t read_key() const;
  [[nodiscard]] std::uint8_t any_key_down() const;
  std::uint8_t read_mouse(bool effects = true);
  [[nodiscard]] std::uint8_t read_modifiers() const { return registers_[kModifiers]; }
  std::uint8_t read_data(bool effects = true);
  std::uint8_t read_status(bool effects = true);
  void clear_strobe();
  void write_command(std::uint8_t value);
  void write_status(std::uint8_t value);

  [[nodiscard]] bool irq() const;
  // The microcontroller holds the 65816's reset line: at power-on, and for Control-Reset.
  [[nodiscard]] bool holds_reset() const { return (port2_ & kNotReset) == 0; }
  [[nodiscard]] bool open_apple() const { return (port3_ & 0x20) != 0; }
  [[nodiscard]] bool option() const { return (port3_ & 0x10) != 0; }
  // The first line of vertical blanking, on the microcontroller's interrupt pin.
  void set_vertical_blank(bool active) { mcu_.set_int1(active); }

  devices::AdbGsKeyboard& keyboard() { return keyboard_; }
  devices::AdbGsMouse& mouse() { return mouse_; }

  void sync_state(emu::StateArchive& archive);

  // ---- the microcontroller's pins (M50740's Host) ----
  std::uint8_t mcu_port_in(int port);
  void mcu_port_out(int port, std::uint8_t pins, std::uint8_t direction);
  void mcu_cycle();

private:
  // The GLU's registers as the microcontroller numbers them.
  enum Register : std::uint8_t { kKeyData, kCommand, kMouseX, kMouseY, kFlags, kAnyKey, kModifiers, kData };

  // kFlags: what waits to be read.
  static constexpr std::uint8_t kAnyKeyDown = 0x01;
  static constexpr std::uint8_t kKeyStrobe = 0x10;
  static constexpr std::uint8_t kDataFull = 0x20;
  static constexpr std::uint8_t kCommandFull = 0x40;
  static constexpr std::uint8_t kMouseFull = 0x80;

  // $C027.
  static constexpr std::uint8_t kStatusCommandFull = 0x01;
  static constexpr std::uint8_t kStatusMouseY = 0x02; // the next read of $C024 is Y
  static constexpr std::uint8_t kStatusKeyIrq = 0x04;
  static constexpr std::uint8_t kStatusKeyFull = 0x08;
  static constexpr std::uint8_t kStatusDataIrq = 0x10;
  static constexpr std::uint8_t kStatusDataFull = 0x20;
  static constexpr std::uint8_t kStatusMouseIrq = 0x40;
  static constexpr std::uint8_t kStatusMouseFull = 0x80;
  static constexpr std::uint8_t kStatusEnables = kStatusKeyIrq | kStatusDataIrq | kStatusMouseIrq;

  static constexpr std::uint8_t kNotReset = 0x20; // port 2
  static constexpr std::uint8_t kNoGluAccess = 0x10;
  static constexpr std::uint64_t kClocksPerCycle = 16; // XIN is 3.58 MHz, a cycle four of its clocks

  std::uint8_t mcu_read(int reg);
  void mcu_write(int reg, std::uint8_t value);
  void set_host_low(bool low);
  void update_line();

  bool rom3_;
  devices::M50740<KeyGlu> mcu_;
  devices::AdbGsKeyboard keyboard_;
  devices::AdbGsMouse mouse_;
  std::array<devices::AdbGsDevice*, 2> devices_{&keyboard_, &mouse_};
  std::uint64_t time_ = 0;      // the microcontroller has run to here
  std::uint64_t start_ = 0;     // when it comes out of reset
  std::uint64_t adb_event_ = 0; // microseconds
  bool started_ = false;
  bool host_low_ = false, line_low_ = false;
  std::array<std::uint8_t, 8> registers_{};
  std::uint8_t enables_ = 0; // the interrupt enables of $C027
  std::uint8_t glu_bus_ = 0; // port 0
  std::uint8_t port2_ = 0, port3_ = 0;
  bool flags_read_ = false;  // the microcontroller has read kFlags since the last command
  bool status_read_ = false; // the 65816 has read $C027 since the last data byte
  bool mouse_y_next_ = false;
};

} // namespace vitrine::cores::apple2gs
