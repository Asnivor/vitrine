// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The ports and the interval timer of the MOS 6530 (RRIOT) and 6532 (RIOT). Their RAM, and the 6530's ROM, are plain
// memory that the machine keeps in its own map: only the sixteen or thirty-two I/O addresses come here.
//
// Two eight-bit ports with a direction register each, and an eight-bit timer behind a divider of 1, 8, 64 or 1024. It
// counts down once the cycle after it is written and then once every period; when it passes zero it raises its flag
// and counts every cycle, so that a program can tell how long ago that was, until reading it (or writing it again)
// takes the flag away and the divider back in.
//
// Source: the MOS MCS6530 and MCS6532 datasheets; that the divider comes back with the read is Stella's measurement
// of the 6532 (M6532.cxx), as behaviour.
class Mos6530 {
public:
  enum class Part {
    Rriot6530, // the timer's interrupt leaves by PB7, if the machine wires it so
    Riot6532,  // with an IRQ pin of its own, and an edge detector on PA7
  };

  explicit Mos6530(Part part) : part_(part) {}

  void reset();
  // One cycle of phi 2, before the CPU's access in it.
  void tick();

  [[nodiscard]] std::uint8_t read(std::uint8_t address);
  // What read() would give, without its effects.
  [[nodiscard]] std::uint8_t peek(std::uint8_t address) const;
  void write(std::uint8_t address, std::uint8_t value);

  // What the machine drives the pins with (a line nobody drives is high).
  void set_port_a(std::uint8_t pins);
  void set_port_b(std::uint8_t pins) { pins_b_ = pins; }
  // What is on the pins: the latch where the port is an output, high where it isn't.
  [[nodiscard]] std::uint8_t port_a() const { return static_cast<std::uint8_t>(latch_a_ | ~direction_a_); }
  [[nodiscard]] std::uint8_t port_b() const { return static_cast<std::uint8_t>(latch_b_ | ~direction_b_); }
  [[nodiscard]] std::uint8_t direction_a() const { return direction_a_; }
  [[nodiscard]] std::uint8_t direction_b() const { return direction_b_; }

  // The interrupt output, true when it is asserted (low).
  [[nodiscard]] bool irq() const { return (timer_irq_ && timer_flag_) || (edge_irq_ && edge_flag_); }

  void sync_state(emu::StateArchive& archive, const char* name);

private:
  [[nodiscard]] std::uint8_t read_port(std::uint8_t address) const;
  [[nodiscard]] std::uint8_t flags() const {
    return static_cast<std::uint8_t>((timer_flag_ ? 0x80 : 0) | (edge_flag_ ? 0x40 : 0));
  }
  void update_edge();

  const Part part_;
  std::uint8_t latch_a_ = 0;
  std::uint8_t latch_b_ = 0;
  std::uint8_t direction_a_ = 0; // a set bit is an output
  std::uint8_t direction_b_ = 0;
  std::uint8_t pins_a_ = 0xFF;
  std::uint8_t pins_b_ = 0xFF;

  std::uint8_t timer_ = 0xFF;
  std::uint16_t period_ = 1024;
  std::uint16_t phase_ = 0; // cycles into the period
  bool timer_flag_ = false;
  bool timer_irq_ = false;
  bool wrapped_now_ = false; // the timer passed zero in this very cycle

  bool pa7_ = true;
  bool edge_rising_ = false;
  bool edge_flag_ = false;
  bool edge_irq_ = false;
};

} // namespace vitrine::devices
