// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/xerox/x820kb.cpp, x820kb.h (BSD-3-Clause, copyright-holders Curt Coder)

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::xerox820 {

// The keyboard of the 820 and the 820-II: an Intel 8748 at 6 MHz with its own ROM, which scans the keys and puts a
// character and a strobe on the machine's parallel port.
class Keyboard {
public:
  static constexpr std::size_t kRomSize = 1024;

  struct Listener {
    // The strobe has changed; data() is the character while it is low.
    virtual void keyboard_strobe(bool level) = 0;

  protected:
    ~Listener() = default;
  };

  [[nodiscard]] static const std::vector<MatrixRow>& rows();

  // `greets`: the 820-II's says that it is there soon after the power comes on, and its monitor takes no key before.
  Keyboard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> rom, std::int64_t cpu_hz, bool greets,
           Listener& listener);
  Keyboard(const Keyboard&) = delete;
  Keyboard& operator=(const Keyboard&) = delete;

  void power_on(std::int64_t now);
  void sample(const emu::InputFrame& input);
  // Up to `time`, in the machine's cycles.
  void run_to(std::int64_t time);
  [[nodiscard]] std::uint8_t data() const { return bus_; }
  [[nodiscard]] bool locked() const { return locked_; }
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }

  void sync_state(emu::StateArchive& archive);

private:
  struct Wiring {
    Keyboard* keyboard;
    std::uint8_t port_in(int port);
    void port_out(int port, std::uint8_t value);
    std::uint8_t bus_in() { return keyboard->bus_; }
    void bus_out(std::uint8_t value) { keyboard->bus_ = value; }
    bool t0() { return true; } // a standard keyboard
    bool t1() { return true; } // the parallel interface
    bool irq() { return true; }
  };

  MatrixKeyboard keys_;
  std::size_t lock_;
  std::vector<std::uint8_t> rom_;
  bool greets_;
  Listener& listener_;
  std::int64_t cpu_hz_;
  std::int64_t cycle_length_; // of a machine cycle, in the machine's cycles times kScale
  std::int64_t time_ = 0;     // times kScale
  std::int64_t greets_at_ = 0; // 0: it has
  std::uint8_t port1_ = 0xFF;
  std::uint8_t bus_ = 0xFF;
  bool locked_ = false; // LOCK stays down until it is pressed again
  bool lock_held_ = false;

  devices::Mcs48<Wiring> cpu_;
};

} // namespace vitrine::cores::xerox820
