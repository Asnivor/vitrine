// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/lisafdc.cpp (the memory maps and the speed's scale), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "devices/storage/floppy/drives/sony35/sony35.h"
#include "devices/storage/floppy/drives/twiggy/twiggy.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Lisa's disk controller: a 6504 with a ROM of its own, and 1 KB of battery-backed memory which it shares with
// the 68000 and takes its orders from. See README.md for the boards.
//
// It runs lazily: run_to() brings it up to a time on the machine's clock.
class LisaDiskController {
public:
  enum class Board : std::uint8_t {
    kIwm,       // the Lisa 2/10's and the Macintosh XL's: an IWM
    kLisaLite,  // the Lisa 2's and 2/5's: a sequencer of discrete parts, and an adapter for the Sony drive
    kTwiggy,    // the Lisa 1's: the same sequencer, and two Twiggy drives
  };
  static constexpr int kTwiggyDrives = 2;
  static constexpr std::size_t kRamBytes = 1024;
  static constexpr std::size_t kRomBytes = 4096;
  static constexpr std::size_t kSequencerBytes = 256;
  // What the drives' times count.
  static constexpr std::uint32_t kDriveClock = 8'000'000;

  // `sequencer` is the PROM 341-0172 of the boards that have no IWM.
  LisaDiskController(Board board, std::vector<std::uint8_t> rom, std::vector<std::uint8_t> sequencer,
                     std::uint32_t machine_clock);
  LisaDiskController(const LisaDiskController&) = delete;
  LisaDiskController& operator=(const LisaDiskController&) = delete;

  // The one drive, or none.
  void connect(Sony35Drive* drive);
  // The Twiggy board's drives, 0 the upper.
  void connect(int number, TwiggyDrive* drive);

  void reset();
  void run_to(std::uint64_t machine_time);
  // The drives' time, as far as it has run.
  [[nodiscard]] std::uint64_t drive_time() const { return cycles_ * kUnitsPerCycle; }
  // Brings the head up to drive_time(), before a disk is changed (run_to() mustn't come between).
  void sync_drive();

  // The shared memory, from the 68000's side. run_to() first.
  [[nodiscard]] std::uint8_t read(std::size_t address) const { return ram_[address % kRamBytes]; }
  void write(std::size_t address, std::uint8_t value) { ram_[address % kRamBytes] = value; }
  [[nodiscard]] std::span<std::uint8_t, kRamBytes> ram() { return ram_; }

  // FDIR: the interrupt to the 68000. DSKDIAG: the controller has passed its own tests.
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  [[nodiscard]] bool ready() const { return ready_; }
  // DIS: the controller has the shared memory to itself, and the 68000 gets no answer from it.
  [[nodiscard]] bool locked() const { return locked_; }
  [[nodiscard]] std::uint16_t pc() const { return cpu_.instruction_pc(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kCpuClock = 2'000'000;
  static constexpr std::uint64_t kUnitsPerCycle = kDriveClock / kCpuClock;
  static constexpr int kSequencerTicks = 2;  // a cycle of the 6504
  static constexpr std::uint64_t kUnitsPerTick = kUnitsPerCycle / kSequencerTicks;
  static constexpr int kTicksPerCell = 8;

  struct Bus {
    LisaDiskController* board;
    std::uint8_t read(std::uint16_t address) { return board->bus_read(address); }
    void write(std::uint16_t address, std::uint8_t value) { board->bus_write(address, value); }
  };

  std::uint8_t bus_read(std::uint16_t address);
  void bus_write(std::uint16_t address, std::uint8_t value);
  // The lines that are set and cleared by the address alone, sixteen addresses for eight of them.
  void set_line(int line, bool on);
  void set_speed(std::uint8_t pulse);

  std::uint8_t sequencer_access(int address, bool writing, std::uint8_t value);
  void sequencer_tick(std::uint64_t time);
  void set_phase(int phase, bool on);
  void set_side(bool line);
  // The drive that the sequencer's data go to and come from; null for none.
  [[nodiscard]] IwmDrive* selected();
  void rest_lines();

  Board board_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> sequencer_;
  std::uint64_t cycles_multiplier_;
  std::uint64_t cycles_divider_;
  std::array<std::uint8_t, kRamBytes> ram_{};
  Bus bus_{this};
  M6502<Bus> cpu_{bus_, M6502Variant::Nmos6502};
  Iwm iwm_;
  Sony35Drive* drive_ = nullptr;
  std::array<TwiggyDrive*, kTwiggyDrives> twiggy_{};

  std::uint64_t cycles_ = 0;
  bool interrupt_ = false;
  bool ready_ = false;
  bool locked_ = false;
  bool pulse_enabled_ = false;

  // The sequencer.
  std::uint8_t state_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t data_bus_ = 0;
  bool q6_ = false;
  bool q7_ = false;
  std::uint8_t phases_ = 0;
  std::uint8_t speed_shift_ = 0;
  bool write_level_ = false;
  int write_ticks_ = 0;
  std::uint64_t next_flux_ = 0;  // found ahead; not state
  bool flux_known_ = false;
};

} // namespace vitrine::devices
