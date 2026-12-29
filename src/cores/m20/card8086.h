// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20_8086.cpp (BSD-3-Clause, copyright-holders Carl)

#pragma once

#include "devices/cpu/i8086/i8086.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::m20 {

// The APB 1086, the card that runs MS-DOS and CP/M-86: an 8086 at 8 MHz with 16K of ROM. It has the M20's bus, memory
// and devices to itself while the Z8001 waits, and gives them back with a write to a port, which interrupts the Z8001.
//
// Machine gives, besides its memory:
//
//   std::uint16_t input_word(std::uint16_t port, bool special);
//   input_byte, output_word, output_byte                          // these four as the Z8001 has them
//   std::uint8_t acknowledge_for_card();                          // the vector of the interrupt that is being taken
//   void card_time(int cycles);                                   // of the Z8001's clock, have passed
//   void card_stopped();
//
// The memory's bytes are the other way round in a word than the 8086 has them, so it finds what the Z8001 wrote as a
// word as the same word. Its memory's wait states aren't known: two are taken.
template <class Machine>
class Card8086 {
public:
  static constexpr std::size_t kRomSize = 0x4000;
  static constexpr std::uint16_t kStopPort = 0x7FFA;
  static constexpr std::uint16_t kStartPort = 0x7FFC;

  Card8086(Machine& machine, std::vector<std::uint8_t> rom, std::span<std::uint8_t> memory)
      : machine_(machine), rom_(std::move(rom)), memory_(memory), cpu_(*this) {}

  void power_on() {
    cpu_.power_on();
    running_ = false;
    settle_clock();
  }
  void start() {
    cpu_.reset();
    settle_clock();
    second_acknowledge_ = false;
    running_ = true;
  }
  void stop() { running_ = false; }
  [[nodiscard]] bool running() const { return running_; }
  void set_interrupt(bool on) { cpu_.set_intr(on); }
  void step() {
    cpu_.step();
    pass_time();
  }
  [[nodiscard]] std::uint32_t program_counter() const {
    using Cpu = devices::I808x<Card8086, true>;
    return ((static_cast<std::uint32_t>(cpu_.segments[Cpu::kCs]) << 4) + cpu_.ip()) & 0xFFFFF;
  }

  // ---- the 8086's bus ----
  void bus_start(devices::x86::BusCycle kind, std::uint32_t address, bool /*word*/) {
    using devices::x86::BusCycle;
    constexpr int kMemoryWaits = 2;
    const bool memory = kind == BusCycle::kFetch || kind == BusCycle::kMemoryRead || kind == BusCycle::kMemoryWrite;
    waits_ = memory && address < kRomStart ? kMemoryWaits : 0;
  }
  bool ready() {
    if (waits_ == 0) {
      return true;
    }
    --waits_;
    return false;
  }
  std::uint16_t bus_read(devices::x86::BusCycle kind, std::uint32_t address, bool word) {
    using devices::x86::BusCycle;
    if (kind == BusCycle::kInterruptAcknowledge) {
      second_acknowledge_ = !second_acknowledge_;
      if (second_acknowledge_) {
        pass_time();
        vector_ = machine_.acknowledge_for_card();
      }
      return vector_;
    }
    if (kind == BusCycle::kIoRead) {
      if ((address & kPortWindow) != kPorts) {
        return 0xFFFF;
      }
      pass_time();
      const auto port = static_cast<std::uint16_t>(address & 0x0FFF);
      return word ? machine_.input_word(port, false) : machine_.input_byte(other_byte(port), false);
    }
    if (address >= kRomStart) {
      const std::size_t at = address - kRomStart;
      return word ? static_cast<std::uint16_t>(rom_[at] | rom_[at + 1] << 8) : rom_[at];
    }
    const std::ptrdiff_t at = memory_offset(address);
    if (at < 0) {
      return word ? std::uint16_t{0xFFFF} : std::uint16_t{0xFF};
    }
    const auto offset = static_cast<std::size_t>(at);
    return word ? static_cast<std::uint16_t>(memory_[offset] << 8 | memory_[offset + 1]) : memory_[offset ^ 1];
  }
  void bus_write(devices::x86::BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    if (kind == devices::x86::BusCycle::kIoWrite) {
      pass_time();
      write_port(static_cast<std::uint16_t>(address), value, word);
      return;
    }
    const std::ptrdiff_t at = memory_offset(address);
    if (at < 0) {
      return;
    }
    const auto offset = static_cast<std::size_t>(at);
    if (word) {
      memory_[offset] = static_cast<std::uint8_t>(value >> 8);
      memory_[offset + 1] = static_cast<std::uint8_t>(value);
    } else {
      memory_[offset ^ 1] = static_cast<std::uint8_t>(value);
    }
  }
  void tick() {}

  void sync_state(emu::StateArchive& archive) {
    archive.section("card8086", 1, [&] {
      cpu_.sync_state(archive);
      archive.sync("running", running_);
      archive.sync("waits", waits_);
      archive.sync("second_acknowledge", second_acknowledge_);
      archive.sync("vector", vector_);
      archive.sync("last_clock", last_clock_);
      archive.sync("half_cycle", half_cycle_);
    });
  }

private:
  static constexpr std::uint32_t kRomStart = 0xFC000;
  static constexpr std::uint32_t kPortWindow = 0xF000;
  static constexpr std::uint32_t kPorts = 0x4000; // where the Z8001's are
  static constexpr std::uint32_t kBank = 0x4000;  // the picture's size, and where the 8086's memory starts

  // Where an address is in the M20's memory, or -1.
  [[nodiscard]] std::ptrdiff_t memory_offset(std::uint32_t address) const {
    const std::uint32_t bank = address & ~(kBank - 1);
    const std::uint32_t offset = address & (kBank - 1);
    if (bank == 0xE0000 || bank == 0xF4000) { // the picture
      return static_cast<std::ptrdiff_t>(offset);
    }
    if (bank == 0xF0000) {
      return static_cast<std::ptrdiff_t>(kBank + offset);
    }
    return address < memory_.size() - kBank ? static_cast<std::ptrdiff_t>(kBank + address) : -1;
  }
  [[nodiscard]] static std::uint16_t other_byte(std::uint16_t port) { return static_cast<std::uint16_t>(port ^ 1); }
  void write_port(std::uint16_t port, std::uint16_t value, bool word) {
    if ((port & kPortWindow) == kPorts) {
      const auto inner = static_cast<std::uint16_t>(port & 0x0FFF);
      if (word) {
        machine_.output_word(inner, false, value);
      } else {
        machine_.output_byte(other_byte(inner), false, static_cast<std::uint8_t>(value));
      }
    } else if ((port & ~1U) == kStopPort) {
      running_ = false;
      machine_.card_stopped();
    }
  }
  // The Z8001's clock is half the 8086's.
  void pass_time() {
    const std::uint64_t clocks = cpu_.cycles() - last_clock_ + (half_cycle_ ? 1 : 0);
    last_clock_ = cpu_.cycles();
    half_cycle_ = clocks % 2 != 0;
    machine_.card_time(static_cast<int>(clocks / 2));
  }
  void settle_clock() {
    last_clock_ = cpu_.cycles();
    half_cycle_ = false;
  }

  Machine& machine_;
  std::vector<std::uint8_t> rom_;
  std::span<std::uint8_t> memory_;
  bool running_ = false;
  int waits_ = 0;
  bool second_acknowledge_ = false;
  std::uint8_t vector_ = 0xFF;
  std::uint64_t last_clock_ = 0;
  bool half_cycle_ = false;
  devices::I808x<Card8086, true> cpu_;
};

} // namespace vitrine::cores::m20
