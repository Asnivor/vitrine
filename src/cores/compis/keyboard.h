// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/adamnet/kb.cpp (what the processor is wired to, and the keys' places)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::compis {

// The Compis's keyboard: an 8748 that scans it, beeps, and talks to the computer over a serial line each way.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> rom);
  Keyboard(const Keyboard&) = delete;
  Keyboard& operator=(const Keyboard&) = delete;

  void reset();
  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // One instruction of the processor's; its machine cycles.
  int step() { return processor_.step(); }
  // The line to the computer and the one from it: high when idle.
  [[nodiscard]] bool line() const { return (bus_ & 0x80) != 0; }
  void set_input(bool high) { input_ = high; }
  [[nodiscard]] bool speaker() const { return (bus_ & 0x20) != 0; }
  // Whether it has looked at its keys since the last call.
  [[nodiscard]] bool take_scanned();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Keyboard* keyboard;
    std::uint8_t port_in(int port) const { return keyboard->read_port(port); }
    void port_out(int, std::uint8_t) const {}
    std::uint8_t bus_in() const { return keyboard->bus_; }
    void bus_out(std::uint8_t value) const { keyboard->bus_ = value; }
    bool t0() const { return false; }
    bool t1() const { return false; }
    bool irq() const { return !keyboard->input_; }
  };

  [[nodiscard]] std::uint8_t read_port(int port);

  std::vector<std::uint8_t> rom_;
  MatrixKeyboard matrix_;
  std::uint8_t bus_ = 0xFF;
  bool input_ = true;
  bool scanned_ = false;
  devices::Mcs48<Link> processor_;
};

} // namespace vitrine::cores::compis
