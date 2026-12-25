// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/i8086_unit.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::qx10 {

// The QX-16's 8088. It has the machine's memory and ports to itself while it runs, and the Z80 is held. Machine gives:
//
//   std::span<std::uint8_t> memory();                       // up to 512K, from address 0
//   std::span<std::uint8_t> picture_memory();               // the video emulation board's, at B0000 and at B8000
//   std::uint8_t card_in(std::uint16_t port), void card_out(std::uint16_t port, std::uint8_t value)
//   std::uint8_t interrupt_byte();
//   bool bus_held() const;                                  // by the DMA controller
//   void run_devices(std::int64_t time);                    // the Z80's cycles, by which the machine counts
//   std::int64_t next_device_event() const;
template <class Machine>
class Card8088 {
public:
  static constexpr std::size_t kRomSize = 0x4000;

  Card8088(Machine& machine, std::vector<std::uint8_t> rom) : machine_(machine), rom_(std::move(rom)), unit_(*this) {}

  void power_on() {
    unit_.cpu().power_on();
    running_ = false;
  }
  // The Z80 has written the port that hands the machine over.
  void start(std::int64_t time) {
    if (!running_) {
      running_ = true;
      started_cycles_ = time;
      started_clocks_ = unit_.now();
      unit_.reset();
    }
  }
  void stop() { running_ = false; }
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
      return rom_[address & (kRomSize - 1)]; // four times over, so that a reset finds its jump
    }
    const std::span<const std::uint8_t> memory = area(address);
    return address < memory.size() ? memory[address] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    const auto memory = area(address);
    if (address < memory.size()) {
      memory[address] = value;
    }
  }
  std::uint16_t read_io(std::uint16_t port, bool /*word*/) { return machine_.card_in(port); }
  void write_io(std::uint16_t port, std::uint16_t value, bool /*word*/) {
    machine_.card_out(port, static_cast<std::uint8_t>(value & 0xFF));
  }
  std::uint8_t acknowledge_interrupt() { return machine_.interrupt_byte(); }
  // Nothing says whether the board adds waits.
  [[nodiscard]] int memory_wait(std::uint32_t /*address*/) const { return 0; }
  [[nodiscard]] int io_wait(std::uint16_t /*port*/) const { return 0; }
  void run_to(std::int64_t now) { machine_.run_devices(cycles(now)); }
  [[nodiscard]] std::int64_t next_event() const { return clocks(machine_.next_device_event()); }
  bool clock_bus_master(bool /*granted*/) { return machine_.bus_held(); }

private:
  static constexpr std::uint32_t kRomBase = 0xF0000;
  static constexpr std::uint32_t kMonochromeBase = 0xB0000;
  static constexpr std::uint32_t kColourBase = 0xB8000;

  // The memory an address is in; `address` becomes the place in it.
  [[nodiscard]] std::span<std::uint8_t> area(std::uint32_t& address) const {
    if (address >= kMonochromeBase && address < kMonochromeBase + 0x10000) {
      const bool monochrome = address < kColourBase;
      const auto memory = machine_.picture_memory();
      address = (address - (monochrome ? kMonochromeBase : kColourBase)) % static_cast<std::uint32_t>(memory.size());
      return memory;
    }
    return machine_.memory();
  }

  // Its clock is a third of the crystal, 5.3248 MHz, and the Z80's a quarter.
  [[nodiscard]] std::int64_t cycles(std::int64_t clocks) const {
    return started_cycles_ + (clocks - started_clocks_) * 3 / 4;
  }
  [[nodiscard]] std::int64_t clocks(std::int64_t cycles) const {
    return started_clocks_ + ((cycles - started_cycles_) * 4 + 2) / 3;
  }

  Machine& machine_;
  std::vector<std::uint8_t> rom_;
  bool running_ = false;
  std::int64_t started_cycles_ = 0;
  std::int64_t started_clocks_ = 0;
  I8086Unit<Card8088, false> unit_;
};

} // namespace vitrine::cores::qx10
