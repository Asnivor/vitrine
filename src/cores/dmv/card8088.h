// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/i8086_unit.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace vitrine::cores::dmv {

// The K230, NCR's 8088 module for the Decision Mate V: a processor at 5 MHz and 4K of ROM on a board in slot 7. The
// Z80 hands the machine over by writing to ports D0 to D7, and the 8088 hands it back the same way: whichever isn't
// running stands still where it was, with its registers kept. The 8088 sees the whole of the memory, a bank of 64K
// after another, and the Z80's ports. This module has no interrupt controller, and no interrupt reaches the 8088.
// Machine gives:
//
//   std::uint8_t card_memory_read(std::uint32_t address) const;   // 0 to 7FFFF
//   void card_memory_write(std::uint32_t address, std::uint8_t value);
//   std::uint8_t card_in(std::uint16_t port), void card_out(std::uint16_t port, std::uint8_t value)
//   bool bus_held() const;                                  // by the DMA controller
//   void run_devices(std::int64_t time);                    // the Z80's cycles, by which the machine counts
//   std::int64_t next_device_event() const;
template <class Machine>
class Card8088 {
public:
  static constexpr std::size_t kRomSize = 0x1000;

  Card8088(Machine& machine, std::vector<std::uint8_t> rom) : machine_(machine), rom_(std::move(rom)), unit_(*this) {}

  // The machine's reset: the 8088 is reset with the Z80, and waits.
  void reset() {
    running_ = false;
    unit_.reset();
  }
  // The Z80's cycle from which the 8088 has the machine, or gives it back.
  void set_running(bool running, std::int64_t time) {
    if (running && !running_) {
      started_cycles_ = time;
      started_clocks_ = unit_.now();
      unit_.settle();
    }
    running_ = running;
  }
  [[nodiscard]] bool running() const { return running_; }

  // One instruction; the time it ended.
  std::int64_t step() {
    unit_.settle();
    unit_.cpu().step();
    return cycles(unit_.now());
  }

  [[nodiscard]] auto& unit() { return unit_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("card8088", 1, [&] {
      archive.sync("running", running_);
      archive.sync("started_cycles", started_cycles_);
      archive.sync("started_clocks", started_clocks_);
      unit_.sync_state(archive);
    });
  }

  // ---- the processor's bus (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool /*word*/) const { return peek(address); }
  void write_memory(std::uint32_t address, std::uint16_t value, bool /*word*/) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address >= kRomBase) {
      return rom_[address & (kRomSize - 1)]; // over and over, up to the top
    }
    return machine_.card_memory_read(address);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < kRomBase) {
      machine_.card_memory_write(address, value);
    }
  }
  std::uint16_t read_io(std::uint16_t port, bool /*word*/) { return machine_.card_in(port); }
  void write_io(std::uint16_t port, std::uint16_t value, bool /*word*/) {
    machine_.card_out(port, static_cast<std::uint8_t>(value & 0xFF));
  }
  std::uint8_t acknowledge_interrupt() { return 0xFF; }
  // Nothing says whether the board adds waits.
  [[nodiscard]] int memory_wait(std::uint32_t /*address*/) const { return 0; }
  [[nodiscard]] int io_wait(std::uint16_t /*port*/) const { return 0; }
  void run_to(std::int64_t now) { machine_.run_devices(cycles(now)); }
  [[nodiscard]] std::int64_t next_event() const { return clocks(machine_.next_device_event()); }
  bool clock_bus_master(bool /*granted*/) { return machine_.bus_held(); }

private:
  static constexpr std::uint32_t kRomBase = 0x80000;

  // Its clock is a third of 15 MHz, and the Z80's a sixth of 24 MHz: five clocks in four of the Z80's cycles.
  [[nodiscard]] std::int64_t cycles(std::int64_t clocks) const {
    return started_cycles_ + (clocks - started_clocks_) * 4 / 5;
  }
  [[nodiscard]] std::int64_t clocks(std::int64_t cycles) const {
    return started_clocks_ + ((cycles - started_cycles_) * 5 + 3) / 4;
  }

  Machine& machine_;
  std::vector<std::uint8_t> rom_;
  bool running_ = false;
  std::int64_t started_cycles_ = 0;
  std::int64_t started_clocks_ = 0;
  I8086Unit<Card8088, false> unit_;
};

} // namespace vitrine::cores::dmv
