// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::psion2 {

// The Organiser's gate array as the processor finds it: a counter of twelve bits that selects the keyboard's rows and
// counts the seconds while the machine is off, a divider that gives those seconds, and a few latches. Each is set by a
// read or a write of its address, whatever the data.
class ControlChip {
public:
  explicit ControlChip(int tick_cycles) : tick_cycles_(tick_cycles) {}

  // Runs the divider. True: the processor gets a non-maskable interrupt.
  bool advance(int cycles);

  void reset_counter() { counter_ = 0; }
  void clock_counter() { counter_ = (counter_ + 1) & kCounterMask; }
  // The seconds go to the processor, or else to the counter.
  void set_interrupts(bool on) { interrupts_ = on; }

  // The keyboard's rows, seven bits: low is selected.
  [[nodiscard]] std::uint8_t rows() const { return static_cast<std::uint8_t>(counter_ & 0x7F); }
  // The counter's last bit, which switches the machine on, 34 minutes and 8 seconds after a reset at the latest.
  [[nodiscard]] bool overflow() const { return (counter_ & kOverflow) != 0; }

  void power_on();
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kCounterMask = 0xFFF;
  static constexpr std::uint32_t kOverflow = 0x800;

  const int tick_cycles_;
  int divider_ = 0;
  std::uint32_t counter_ = 0;
  bool interrupts_ = false;
};

} // namespace vitrine::cores::psion2
