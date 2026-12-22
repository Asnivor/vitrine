// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The Intel 8259A programmable interrupt controller: eight request inputs, a priority resolver and the interrupt
// acknowledge sequence; up to eight more behind each input. Written from Intel's data sheet and AP-59.
//
// The CPU's acknowledge is a run of INTA pulses, three for an 8080 or 8085 and two for an 8086. For every pulse the
// machine calls inta() on the master and passes what cascade() then says to the slaves:
//
//   std::uint8_t value = master.inta();
//   if (master.cascade() == 2) { value = slave.inta(); }
//
// A slave's INT goes to the master's input like any other request. The chip has no clock: everything follows its inputs.
class I8259 {
public:
  // The SP/EN pin: a slave answers the acknowledge its master passes on. It only matters for SFNM and the ID.
  explicit I8259(bool master = true) : master_(master) {}

  void reset();

  // A0 picks the register: 0 is ICW1, OCW2 and OCW3 or IRR/ISR/poll; 1 is ICW2-4 and the mask.
  void write(int a0, std::uint8_t value);
  std::uint8_t read(int a0);

  // IR0-IR7.
  void set_request(int line, bool high);

  // The INT pin.
  [[nodiscard]] bool interrupt() const { return acknowledge_pulse_ == 0 && highest_request() >= 0; }

  // One INTA pulse; the byte this chip puts on the bus (FF where it leaves the bus alone).
  std::uint8_t inta();
  // After an INTA pulse to a master: the slave on CAS2-CAS0 that must be given the pulse too, or -1.
  [[nodiscard]] int cascade() const { return cascade_; }

  // For the debugger.
  [[nodiscard]] std::uint8_t requests() const;
  [[nodiscard]] std::uint8_t in_service() const { return in_service_; }
  [[nodiscard]] std::uint8_t mask() const { return mask_; }
  [[nodiscard]] std::uint8_t vector_base() const { return vector_; }

  void sync_state(emu::StateArchive& archive);

private:
  // An input's rank: 0 is served first. The one after lowest_ is the highest.
  [[nodiscard]] int priority(int level) const { return (level - lowest_ - 1) & 7; }
  [[nodiscard]] int highest_request() const;
  [[nodiscard]] int highest_in_service(std::uint8_t levels) const;
  [[nodiscard]] int resolve();
  void end_of_interrupt(int level, bool rotate);
  void write_command(std::uint8_t value);

  bool master_;
  std::uint8_t lines_ = 0;        // IR7-IR0
  std::uint8_t edges_ = 0;        // the edge latches: a rise not yet served
  std::uint8_t in_service_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t vector_ = 0;       // ICW2: the 8086 vector, or the high byte of the 8080 address
  std::uint8_t vector_low_ = 0;   // ICW1: A7-A5 of the 8080 address
  std::uint8_t cascade_lines_ = 0; // ICW3: a master's inputs with a slave; a slave's own number
  int lowest_ = 7;                // the input served last
  int expected_word_ = 0;         // the ICW that A0=1 writes next, or 0
  bool needs_word4_ = false;
  bool single_ = false;
  bool level_triggered_ = false;
  bool interval4_ = false;        // the 8080's vectors are 4 bytes apart, not 8
  bool word8086_ = false;
  bool automatic_end_ = false;
  bool rotate_automatic_ = false;
  bool special_nested_ = false;
  bool special_mask_ = false;
  bool read_in_service_ = false;
  bool polling_ = false;
  int acknowledge_pulse_ = 0;     // pulses so far in this acknowledge
  int acknowledged_ = 7;          // the input it is for
  int cascade_ = -1;
};

} // namespace vitrine::devices
