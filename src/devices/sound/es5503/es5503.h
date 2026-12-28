// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/sound/es5503.cpp, es5503.h (version 3.1)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Ensoniq 5503 DOC (Digital Oscillator Chip): 32 wavetable oscillators, each with its own rate, volume, table and
// output channel, reading 8-bit samples from a memory of up to 128 KB.
//
// The chip serves one oscillator every slot of eight clocks, then spends two slots on refreshing its memory, so a round
// takes (oscillators + 2) slots and that is the rate each oscillator runs at. Time here is the number of the slot:
// run_to() runs every slot before it, and the machine calls it before each access and at the end of a frame.
class Es5503 {
public:
  static constexpr int kOscillators = 32;
  static constexpr int kClocksPerSlot = 8;
  // A channel's level: a full-scale oscillator at volume 255 gives 128 << kLevelShift or so.
  static constexpr int kLevelShift = 16;

  // `clock` is the chip's input clock in hertz (its dynamic registers are lost after a time measured in it).
  // `channels` is how many of the eight output channels are told apart: 1, 2, 4 or 8.
  Es5503(std::uint32_t clock, int channels);

  // The wave memory: a power of two of at most 128 KB, repeated through the chip's address space.
  void set_memory(std::span<const std::uint8_t> memory) { memory_ = memory; }

  void power_on();
  void reset();

  // Runs the slots before `slot`. At the end of each round, sink(slot, levels) gets the round's channel levels, as a
  // std::span<const std::int32_t>; they hold until the next.
  template <class Sink>
  void run_to(std::uint64_t slot, Sink&& sink) {
    while (slot_ < slot) {
      if (run_slot()) {
        sink(slot_ - 1, std::span<const std::int32_t>(output_.data(), static_cast<std::size_t>(channels_)));
      }
    }
  }

  // The registers, as they stand at the slot run_to() reached.
  std::uint8_t read(std::uint8_t address);
  [[nodiscard]] std::uint8_t peek(std::uint8_t address) const;
  void write(std::uint8_t address, std::uint8_t value);

  [[nodiscard]] bool irq() const { return irq_active_; }
  // False while no oscillator has its interrupt enabled, so that a machine need not look for one at every slot.
  [[nodiscard]] bool may_interrupt() const { return irq_active_ || may_interrupt_; }
  [[nodiscard]] int enabled_oscillators() const { return enabled_; }
  // The last byte read from the wave memory, which its data bus still shows.
  [[nodiscard]] std::uint8_t bus() const { return bus_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { FreeRun = 0, OneShot = 1, Sync = 2, Swap = 3 };
  static constexpr std::uint8_t kHalt = 0x01;
  static constexpr std::uint8_t kInterruptEnable = 0x08;
  static constexpr std::uint8_t kIdleScan = 21; // where the scan counter rests in the two refresh slots

  struct Oscillator {
    std::uint16_t frequency = 0xFFFF;
    std::uint8_t control = 0xFF;
    std::uint8_t volume = 0xFF;
    std::uint8_t data = 0xFF;
    std::uint32_t table = 0x1FF00;
    std::uint8_t table_size = 7;
    std::uint8_t resolution = 7;
    std::uint32_t accumulator = 0xFFFFFF;
    bool interrupt_pending = true;
    bool was_halted = true;     // the halt bit at the last visit
    std::uint64_t refreshed = 0; // the slot its registers were last refreshed in

    [[nodiscard]] Mode mode() const { return static_cast<Mode>((control >> 1) & 3); }
    [[nodiscard]] bool halted() const { return (control & kHalt) != 0; }
  };

  // One slot; true if it ended a round.
  bool run_slot();
  void visit(int number);
  void play(int number, Oscillator& oscillator, std::uint8_t sample);
  // At the end of its table, or on a zero sample. True if the oscillator raised its end condition.
  bool advance(int number, Oscillator& oscillator, Oscillator& partner, std::uint8_t sample);
  void end_round();
  void find_interrupts();
  void lose_stale_registers(int number);
  [[nodiscard]] std::uint8_t sample_at(std::uint32_t address) const;

  std::uint32_t clock_;
  int channels_;
  std::span<const std::uint8_t> memory_;
  std::array<Oscillator, kOscillators> oscillators_{};
  std::uint8_t enabled_ = 1;
  std::uint8_t interrupt_oscillator_ = 0;
  bool irq_active_ = false;
  bool may_interrupt_ = true;
  std::uint64_t interrupt_slot_ = 0;
  std::uint64_t slot_ = 0;
  std::uint8_t scan_ = kIdleScan;
  std::uint8_t idle_ = 1; // 1 or 2 in the refresh slots
  bool scan_off_ = true;  // nothing is served from a reset until the oscillator count is written
  std::uint8_t bus_ = 0;
  std::array<std::int32_t, 8> mix_{}, output_{};
};

} // namespace vitrine::devices
