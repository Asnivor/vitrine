// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese, AJR
// Derived from: MAME @ db241df3f0
//               src/mame/heathzenith/z100.cpp (the keyboard's matrix, its 8041A's wiring and the beeper)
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

namespace vitrine::cores::z100 {

// The Z-100's keyboard: an 8041A that scans the keys, talks to the processors and starts the beeper's clicks and bells.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> program);

  void reset();
  // True when Ctrl and Reset have gone down together.
  bool sample(const emu::InputFrame& input);
  // In the processor's clocks.
  void run_to(std::int64_t clock);

  // `status`: port F5, not F4.
  [[nodiscard]] std::uint8_t read(bool status) { return processor_.host_read(status); }
  void write(bool command, std::uint8_t value) { processor_.host_write(command, value); }
  [[nodiscard]] bool interrupt() const { return (processor_.p2_pins() & 0x10) != 0; }
  [[nodiscard]] bool beeping() const { return clock_ < click_until_ || clock_ < bell_until_; }
  // The 8041A has looked at its keys since the last call.
  bool take_scanned();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Keyboard* keyboard;
    [[nodiscard]] std::uint8_t port_in(int port) const { return port == 1 ? keyboard->rows() : std::uint8_t{0xFF}; }
    void port_out(int port, std::uint8_t value) const { keyboard->port_out(port, value); }
    [[nodiscard]] static std::uint8_t bus_in() { return 0xFF; }
    static void bus_out(std::uint8_t) {}
    [[nodiscard]] bool t0() const { return !keyboard->matrix_.pressed(keyboard->control_); }
    [[nodiscard]] bool t1() const { return keyboard->lone_key_up(); }
    [[nodiscard]] static bool irq() { return false; }
  };

  [[nodiscard]] std::uint8_t rows();
  [[nodiscard]] bool lone_key_up() const;
  void port_out(int port, std::uint8_t value);

  MatrixKeyboard matrix_;
  std::size_t control_;
  std::size_t reset_;
  devices::Mcs48<Link> processor_;
  std::int64_t clock_ = 0;
  std::int64_t half_clocks_ = 0; // when its next instruction starts, in halves of the processor's clocks
  std::int64_t click_until_ = 0;
  std::int64_t bell_until_ = 0;
  std::uint8_t port2_ = 0xFF;
  bool scanned_ = false;
  bool reset_down_ = false;
};

} // namespace vitrine::cores::z100
