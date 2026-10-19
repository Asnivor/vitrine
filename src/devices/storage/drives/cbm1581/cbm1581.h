// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/cia6526/cia6526.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

class Cbm1581;

namespace cbm1581_detail {
struct Link {
  Cbm1581* d = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
} // namespace cbm1581_detail

// The Commodore 1581, the 3.5-inch drive: a 6502 at 2 MHz with 8K of RAM and its 32K DOS, an 8520 CIA, a WD1772
// controller and a double-sided 80-track mechanism (800K, MFM), run in lockstep with the machine it is plugged into.
//
// - **Memory:** RAM $0000-$1FFF, the CIA at $4000 (its 16 registers repeated to $5FFF), the WD1772 at $6000 (its 4
//   registers repeated to $7FFF), the DOS at $8000-$FFFF.
// - **CIA port A:** PA0 the side (1: side 0), PA1 /READY in, PA2 the motor (0: on), PA3-4 the device number's
//   jumpers, PA5 the power LED, PA6 the activity LED, PA7 /DISK CHANGE in. **Port B: the serial bus**, as the
//   1541's VIA has it: PB0 DATA in, PB1 DATA out, PB2 CLK in, PB3 CLK out, PB4 ATN acknowledge, PB5 the fast serial
//   direction, PB6 write protect (0: protected), PB7 ATN in; ATN going low sets FLAG. An output 1 pulls its line
//   low, an input reads 1 while the line is low, and DATA is also pulled while ATN is asserted and the acknowledge
//   is set.
// - **The controller's** INTRQ and DRQ are polled by the DOS (neither reaches the 6502).
// - **The disk:** a D81's 800K as MFM: 80 cylinders, two sides of ten 512-byte sectors (1-10), the IDs' side byte
//   the head's opposite (VICE's layout; see the D81 reader).
//
// Not modelled: the burst (fast serial) mode, which only a C128 drives; the 8520's binary time-of-day counter
// (the DOS doesn't use it: the CIA is the C64C's 8521).
class Cbm1581 {
public:
  struct Config {
    std::vector<std::uint8_t> rom;  // 32K: $8000-$FFFF
    int device = 8;                 // 8-11 (the jumpers)
  };

  static constexpr int kClockHz = 2'000'000;

  explicit Cbm1581(Config config);

  void power_on();
  // The RESET line (the computer's reset reaches the drive through the bus cable).
  void reset();

  // ---- the serial bus ----
  void set_bus(const IecLines& others);
  [[nodiscard]] bool pulls_clk() const { return clk_out_; }
  // DATA: PB1, or the acknowledge (PB4) while ATN is asserted (not the 1541's XOR: VICE's iecbus wiring for it)
  [[nodiscard]] bool pulls_data() const { return data_out_ || (atna_ && others_.atn); }

  // One 2 MHz cycle.
  void tick();

  // ---- the disk ----
  void insert(std::shared_ptr<FluxDisk> disk);
  void eject();
  [[nodiscard]] const std::shared_ptr<FluxDisk>& disk() const { return drive_.disk; }
  [[nodiscard]] bool led() const { return (port_a_out() & 0x40) != 0; }
  [[nodiscard]] bool motor() const { return drive_.motor_on; }
  [[nodiscard]] int cylinder() const { return drive_.current_cylinder(); }
  [[nodiscard]] std::uint64_t steps_taken() const { return drive_.steps_taken; }

  // ---- tools ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& ar);

private:
  friend struct cbm1581_detail::Link;
  [[nodiscard]] std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t port_a_out() const;
  void drive_pins();

  Config config_;
  cbm1581_detail::Link link_{this};
  M6502<cbm1581_detail::Link> cpu_;
  Cia6526 cia_{Cia6526::Model::Mos8521};
  Wd1772 fdc_;
  FloppyDrive drive_{FloppyDriveProfile::kFloppy35};
  std::array<std::uint8_t, 0x2000> ram_{};

  IecLines others_;
  bool clk_out_ = false, data_out_ = false, atna_ = false;
  bool disk_changed_ = true;  // /DISK CHANGE: low from an eject until the head steps with a disk in
};

} // namespace vitrine::devices
