// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/cia6526/cia6526.h"
#include "devices/io/via6522/via6522.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/drives/cbm1541/gcr_head.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

class Cbm1571;

namespace cbm1571_detail {
struct Link {
  Cbm1571* d = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
} // namespace cbm1571_detail

// The Commodore 1571, the double-sided 5.25-inch drive: a 1541 grown a second head, a 2 MHz mode, a 6526 CIA for
// the C128's fast serial bus and a WD1770 for MFM disks, around a 32K DOS. On a C64 it starts as a 1541 (one side,
// 1 MHz); the DOS's "U0>M1" turns on its own mode (both sides of a D71, at 2 MHz).
//
// - **Memory:** RAM $0000-$07FF, VIA1 at $1800, VIA2 at $1C00 (each repeated to the next), the WD1770 at $2000
//   (its 4 registers repeated to $3FFF), the CIA at $4000 (repeated to $7FFF), the DOS at $8000-$FFFF.
// - **VIA1 port B and CA1: the serial bus**, as the 1541's (PB0 DATA in, PB1 DATA out, PB2 CLK in, PB3 CLK out,
//   PB4 ATN acknowledge, PB5-6 the device jumpers, PB7 and CA1 ATN in; DATA also pulled while ATN and the
//   acknowledge differ). **Port A:** PA0 the track 1 sensor (0: the head is there), PA1 the fast serial
//   direction, PA2 the side (1: the second head), PA5 the clock (1: 2 MHz), PA7 BYTE READY (0: a byte is in or out,
//   until PA is read or VIA2's port A is).
// - **VIA2: the mechanism**, as the 1541's; the read/write electronics are the 1541's (CbmGcrHead), clocked
//   from the same 16 MHz whatever the processor's speed.
// - **The CIA** shifts bytes over the fast serial bus (its SP on DATA, CNT on SRQ); a C64 never drives SRQ, so
//   only a fast-serial host drives these inputs. **The WD1770** reads MFM disks (CP/M's, IBM's); it sees no disk yet (a D71 is
//   GCR), so the DOS finds none there.
// - Interrupts: both VIAs and the CIA (the controller is polled).
//
// It is clocked at 2 MHz throughout: at 1 MHz the processor and its chips take every other tick.
class Cbm1571 {
public:
  struct Config {
    std::vector<std::uint8_t> rom;  // 32K: $8000-$FFFF
    int device = 8;                 // 8-11 (the jumpers)
  };

  static constexpr int kClockHz = 2'000'000;

  explicit Cbm1571(Config config);

  void power_on();
  // The RESET line (the computer's reset reaches the drive through the bus cable).
  void reset();

  // ---- the serial bus ----
  void set_bus(const IecLines& others) { others_ = others; }
  [[nodiscard]] bool pulls_clk() const { return clk_out_; }
  [[nodiscard]] bool pulls_data() const { return data_out_ || (atna_ != others_.atn); }

  // Fast serial uses the CIA's serial clock on SRQ and serial data on DATA.
  void serial_input(bool cnt, bool sp) { cia_.serial_input(cnt, sp); }
  [[nodiscard]] bool serial_cnt() const { return cia_.serial_cnt(); }
  [[nodiscard]] bool serial_sp() const { return cia_.serial_sp(); }

  // One tick of the 2 MHz clock.
  void tick();

  // ---- the disk ----
  void insert(std::shared_ptr<GcrDisk> disk) { head_.insert(std::move(disk)); }
  void eject() { head_.eject(); }
  [[nodiscard]] const std::shared_ptr<GcrDisk>& disk() const { return head_.disk(); }
  [[nodiscard]] bool led() const { return (via2_.b.or_ & via2_.b.ddr & 0x08) != 0; }
  [[nodiscard]] bool motor() const { return (via2_.b.or_ & via2_.b.ddr & 0x04) != 0; }
  [[nodiscard]] int half_track() const { return head_.half_track(); }  // 0 is track 1
  [[nodiscard]] int side() const { return head_.side(); }
  [[nodiscard]] bool fast() const { return fast_; }  // the 2 MHz mode
  [[nodiscard]] bool writing() const { return head_.writing(); }
  [[nodiscard]] int take_steps() { return head_.take_steps(); }
  [[nodiscard]] bool take_bump() { return head_.take_bump(); }

  // ---- tools ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& ar);

private:
  friend struct cbm1571_detail::Link;
  [[nodiscard]] std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  void drive_pins();
  void cycle();  // one cycle of the processor and its chips

  Config config_;
  cbm1571_detail::Link link_{this};
  M6502<cbm1571_detail::Link> cpu_;
  Via6522 via1_, via2_;
  Cia6526 cia_{Cia6526::Model::Mos6526};
  Wd1772 fdc_;
  FloppyDrive mfm_drive_{FloppyDriveProfile::kFloppy525};
  std::array<std::uint8_t, 0x800> ram_{};
  CbmGcrHead head_;

  IecLines others_;
  bool clk_out_ = false, data_out_ = false, atna_ = false;
  bool irq1_ = false, irq2_ = false;
  bool fast_ = false;      // PA5: 2 MHz
  bool odd_tick_ = false;  // at 1 MHz, the tick the processor sits out
  // PA7's BYTE READY: latched as a byte completes, cleared as the DOS polls it or reads the byte from VIA2's port A
  // (at 2 MHz the DOS polls it in a loop longer than the head's pulse)
  bool byte_latch_ = false, byte_was_ready_ = false;
};

} // namespace vitrine::devices
