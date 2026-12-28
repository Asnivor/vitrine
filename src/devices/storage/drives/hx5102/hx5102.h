// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/hexbus/hx5102.cpp (the memory map, the serial bus's bits, the wait circuit and the
//   one-shots)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/bus/hexbus/hexbus.h"
#include "devices/bus/hexbus/tp0370.h"
#include "devices/cpu/tms9900/tms9995.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

class Hx5102;

namespace hx5102_detail {
struct Link {
  Hx5102* drive_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool cru_read(int bit);
  void cru_write(int bit, bool level);
  void external(int /*opcode*/) {}
};
} // namespace hx5102_detail

// Texas Instruments' HX5102, the Hexbus disk drive: a computer of its own with a TMS9995 at 12 MHz, 16K of ROM, 4K of
// RAM, an Intel 8272A and the Hexbus chip. It holds one 5.25-inch drive and takes a second. Its processor steps the
// heads itself, and stands still between the bytes of a sector.
class Hx5102 {
public:
  static constexpr std::size_t kDrives = 2;
  static constexpr std::size_t kRomBytes = 0x4000;
  static constexpr int kClockHz = 3'000'000;

  // `device` is its number on the bus.
  Hx5102(std::vector<std::uint8_t> rom, Hexbus& bus, std::size_t device);

  void power_on();
  // An instruction, or a wait. Returns its cycles.
  int step();

  [[nodiscard]] FloppyDrive& drive(std::size_t number) { return drives_[number]; }
  [[nodiscard]] const FloppyDrive& drive(std::size_t number) const { return drives_[number]; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::uint16_t program_counter() const { return cpu_.program_counter_; }

  void sync_state(emu::StateArchive& archive);

private:
  friend struct hx5102_detail::Link;

  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool cru_read(int bit) const;
  void cru_write(int bit, bool level);
  void select_drive();
  void run_devices(int cycles);
  [[nodiscard]] bool output(int bit) const { return (outputs_ >> bit & 1) != 0; }
  [[nodiscard]] bool waits() const;

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x1000> ram_{};
  hx5102_detail::Link link_{this};
  Tms9995<hx5102_detail::Link> cpu_{link_};
  Tp0370 bus_chip_;
  Upd765 controller_;
  std::array<FloppyDrive, kDrives> drives_;
  FloppyDrive no_drive_;
  std::uint16_t outputs_ = 0; // two latches on the serial bus
  int motor_left_ = 0;        // what is left of the one-shots, in cycles
  int watch_left_ = 0;
  bool holding_ = false; // the program asked to stand still until the controller has a byte or is done
};

} // namespace vitrine::devices
