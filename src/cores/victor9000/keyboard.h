// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/act/victor9k_kb.cpp (the matrix and the 8021's wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::victor9000 {

// The Victor 9000's keyboard: an Intel 8021 that scans the keys and sends each one's number, a bit at a time, along a
// line with a clock of its own.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> program);

  void reset();
  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  // A microsecond.
  void tick();

  // Its lines to the machine, true when high, and the machine's back.
  [[nodiscard]] bool ready_line() const { return (port2_ & 0x02) != 0; }
  [[nodiscard]] bool data_line() const { return (port2_ & 0x08) != 0; }
  void set_acknowledge(bool high) { acknowledge_ = high; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  // The 8021's pins. It is an 8048 with less in it, and its program uses nothing that differs.
  struct Link {
    Keyboard* keyboard;
    [[nodiscard]] std::uint8_t port_in(int port) const { return port == 1 ? keyboard->columns() : std::uint8_t{0xFF}; }
    void port_out(int port, std::uint8_t value) const { keyboard->port_out(port, value); }
    [[nodiscard]] static std::uint8_t bus_in() { return 0xFF; }
    static void bus_out(std::uint8_t) {}
    [[nodiscard]] static bool t0() { return true; }
    [[nodiscard]] bool t1() const { return !keyboard->acknowledge_; }
    [[nodiscard]] static bool irq() { return false; }
  };

  [[nodiscard]] std::uint8_t columns() const;
  void port_out(int port, std::uint8_t value);

  MatrixKeyboard matrix_;
  devices::Mcs48<Link> processor_;
  int time_ = 0; // to its next instruction, in thousandths of a microsecond
  std::uint8_t port1_ = 0xFF;
  std::uint8_t port2_ = 0xFF;
  std::uint8_t row_ = 0;
  bool last_row_ = false; // the thirteenth, which has a line of its own
  bool acknowledge_ = false;
};

} // namespace vitrine::cores::victor9000
