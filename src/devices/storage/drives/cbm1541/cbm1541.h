// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/via6522/via6522.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::devices {

// The Commodore serial (IEC) bus's three lines as one device sees them: each true while pulled low (asserted).
struct IecLines {
  bool atn = false, clk = false, data = false;
};

class Cbm1541;

namespace cbm1541_detail {
struct Link {
  Cbm1541* d = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
} // namespace cbm1541_detail

// The Commodore 1541 disk drive, a computer of its own: a 6502 at 1 MHz with 2K of RAM and its 16K DOS ROM, two
// 6522 VIAs, and the drive mechanism, run a cycle at a time in lockstep with the machine it is plugged into.
//
// - **VIA1 ($1800): the serial bus.** PB0 DATA in, PB1 DATA out, PB2 CLK in, PB3 CLK out, PB4 ATN acknowledge,
//   PB5-6 the device number jumpers (open: 8), PB7 and CA1 ATN in. The bus is open collector through inverters:
//   an output 1 pulls its line low, an input reads 1 while the line is low. DATA is also pulled while ATN in and
//   the acknowledge differ (the 7486 that answers ATN in hardware).
// - **VIA2 ($1C00): the mechanism.** PA the byte read from (or written to) the disk; PB0-1 the stepper's phases,
//   PB2 the motor, PB3 the LED, PB4 write protect (0: protected), PB5-6 the bit rate (the speed zone), PB7 SYNC
//   (0 while ten or more 1 bits pass); CA1 BYTE READY, CA2 its enable onto the 6502's SO pin (the DOS waits
//   with BVC), CB2 read (1) or write (0).
// - **The head** reads the half-track it is over at the bit rate VIA2 selects (16 MHz / (4 x (16 - zone))): the
//   bits shift through a 10-bit register, a run of ten 1s is SYNC, and after a sync every eighth bit completes
//   a byte. Writing, the byte in PA goes out a bit at a time.
class Cbm1541 {
public:
  struct Config {
    std::vector<std::uint8_t> rom;  // 16K: $C000-$FFFF
    int device = 8;                 // 8-11 (the jumpers)
  };

  explicit Cbm1541(Config config);

  void power_on();
  // The RESET line (the C64's reset reaches the drive through the bus cable's RESET).
  void reset();

  // ---- the serial bus ----
  // The lines as the rest of the bus pulls them; the drive's own pulls are added to read them.
  void set_bus(const IecLines& others) { others_ = others; }
  // What the drive pulls: CLK and DATA (as the lines' ATN stands).
  [[nodiscard]] bool pulls_clk() const { return clk_out_; }
  [[nodiscard]] bool pulls_data() const;

  // One 1 MHz cycle.
  void tick();

  // ---- the disk ----
  void insert(std::shared_ptr<GcrDisk> disk);
  void eject();
  [[nodiscard]] const std::shared_ptr<GcrDisk>& disk() const { return disk_; }
  [[nodiscard]] bool led() const { return (via2_.b.or_ & via2_.b.ddr & 0x08) != 0; }
  [[nodiscard]] bool motor() const { return (via2_.b.or_ & via2_.b.ddr & 0x04) != 0; }
  [[nodiscard]] int half_track() const { return half_track_; }  // 0 is track 1
  [[nodiscard]] bool writing() const { return writing_; }
  // the head moved this many half-tracks since the last call (for the drive's sounds), signed
  [[nodiscard]] int take_steps() {
    const int s = steps_;
    steps_ = 0;
    return s;
  }
  // the head hit the stop at track 1 (the bump of a DOS's head knock) since the last call
  [[nodiscard]] bool take_bump() {
    const bool b = bumped_;
    bumped_ = false;
    return b;
  }

  // ---- tools ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& ar);

private:
  friend struct cbm1541_detail::Link;
  [[nodiscard]] std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  void drive_pins();
  void step_head();
  void rotate();
  [[nodiscard]] GcrDisk::Track* track();

  Config config_;
  cbm1541_detail::Link link_{this};
  M6502<cbm1541_detail::Link> cpu_;
  Via6522 via1_, via2_;
  std::array<std::uint8_t, 0x800> ram_{};
  std::shared_ptr<GcrDisk> disk_;

  IecLines others_;
  bool clk_out_ = false, data_out_ = false, atna_ = false;
  bool irq1_ = false, irq2_ = false;

  // the mechanism
  int half_track_ = 34;  // track 18
  int last_phase_ = 0;
  int steps_ = 0;
  bool bumped_ = false;
  std::uint32_t bit_pos_ = 0;   // the head's place on the track
  int clock_ = 0;               // 16 MHz ticks toward the next bit cell
  std::uint16_t shift_ = 0;     // the read shift register (10 bits)
  int bit_count_ = 0;           // bits since the last byte (or sync)
  std::uint8_t write_shift_ = 0;
  bool sync_ = false;
  int byte_ready_ = 0;          // cycles BYTE READY stays low
  bool writing_ = false;
  std::uint8_t read_byte_ = 0xFF;
};

} // namespace vitrine::devices
