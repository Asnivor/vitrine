// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/microcraft/dim68k_kbd.cpp (BSD-3-Clause, AJR), for the processor's wiring and for which
// key is where in the matrix
// Modifications: written anew as a part of Vitrine's

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::dim68k {

// The Dimension 68000's keyboard of 84 keys, a Key Tronic one in the IBM PC's layout with an 8048 of its own, which
// runs here with its own program. It scans eleven rows of eight keys (the row on port 1's low half, latched by the
// PROG strobe, the keys read back on port 1), looks codes up in an EPROM beside it, and sends them on a line from port
// 2's bit 5 at 300 baud: eight bits and one of parity, which the computer's DUART doesn't look at.
//
// Time is the machine's clock. run_to() runs the processor; take() gives each byte once its bits have passed.
class Keyboard {
public:
  static constexpr std::size_t kProgramSize = 0x400;
  static constexpr std::size_t kTableSize = 0x1000;

  [[nodiscard]] static const std::vector<MatrixRow>& rows();
  [[nodiscard]] static std::map<std::string, std::string> bindings() { return MatrixKeyboard::bindings(rows()); }

  Keyboard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> program, std::vector<std::uint8_t> table,
           std::int64_t machine_hz);
  Keyboard(const Keyboard&) = delete;
  Keyboard& operator=(const Keyboard&) = delete;

  void reset(std::int64_t clock);
  void sample(const emu::InputFrame& input) { keys_.sample(input); }
  void run_to(std::int64_t clock);
  // The next byte that the line has brought.
  std::optional<std::uint8_t> take();
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Keyboard* keyboard_;
    // Port 2's low half has the board's options, which the program reads once (at &208): bit 3 low for 300 baud by its
    // timer (high: 9,600 by a loop of its own), bit 2 high for the codes of the EPROM and not the program's own table
    // (&257: the computer's ROM wants the EPROM's, CD for RETRN), bit 1 high for keys that repeat (&12E).
    [[nodiscard]] std::uint8_t port_in(int port) const { return port == 1 ? keyboard_->keys_in_ : kOptions; }
    void port_out(int port, std::uint8_t value) {
      if (port == 1) {
        keyboard_->port1_ = value;
      } else {
        keyboard_->port2_ = value;
      }
    }
    [[nodiscard]] std::uint8_t bus_in() const { return keyboard_->table_byte(); }
    void bus_out(std::uint8_t /*value*/) {}
    [[nodiscard]] bool t0() const { return false; }
    [[nodiscard]] bool t1() const { return false; }
    [[nodiscard]] bool irq() const { return false; }
    void prog(bool level) {
      if (level) {
        keyboard_->latch_row();
      }
    }
  };

  static constexpr std::size_t kRows = 11;
  static constexpr std::uint8_t kOptions = 0xF6; // port 2's pins as the program reads them
  static constexpr std::int64_t kCyclesHz = 4'752'000 / 15; // the 8048's machine cycles
  static constexpr std::int64_t kBitCycles = kCyclesHz / 300;
  static constexpr std::uint8_t kLine = 0x20;               // port 2's bit to the computer
  static constexpr std::size_t kQueueSize = 8;

  [[nodiscard]] std::uint8_t table_byte() const;
  void latch_row();
  void watch_line();

  MatrixKeyboard keys_;
  std::vector<std::uint8_t> program_;
  std::vector<std::uint8_t> table_;
  std::int64_t machine_hz_;
  devices::Mcs48<Link> cpu_;

  std::int64_t origin_ = 0; // the machine's clock at the reset
  std::int64_t cycles_ = 0; // the 8048's since then
  std::uint8_t port1_ = 0xFF;
  std::uint8_t port2_ = 0xFF;
  std::uint8_t keys_in_ = 0xFF; // the row's keys, a low bit for one that is down
  bool receiving_ = false;
  std::int64_t start_ = 0;       // of the character on the line
  std::int64_t quiet_until_ = 0; // its stop bit: no start is looked for before
  int bit_ = 0;
  std::uint8_t shift_ = 0;
  std::array<std::uint8_t, kQueueSize> queue_{};
  std::uint32_t first_ = 0;
  std::uint32_t queued_ = 0;
};

} // namespace vitrine::cores::dim68k
