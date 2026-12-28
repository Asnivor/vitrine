// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/abckb/abc99.cpp (BSD-3-Clause, Curt Coder), for the two processors' wiring and for
// which key is where in the matrix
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

namespace vitrine::cores::abc1600 {

// The ABC 99, the ABC 1600's keyboard: two 8035s with their own programs, which run here. One (Z2 on the board) scans
// sixteen lines of eight keys through its bus and sends each key as a character; the other (Z5) is for the mouse, which
// plugs into the keyboard, gives the first its clock (a third of its own 6 MHz) and its reset, and listens to the
// computer. Both drive the one line to the computer: 8,333 bits a second, a start bit, eight bits and a stop bit, with
// a clock of sixteen to the bit that the computer's DART takes. A further line says that a key is held.
//
// Time is the machine's clock. run_to() runs both processors; take() gives each character once its bits have passed.
// The mouse on it, Luxor's R8, has three buttons and a pair of contacts for each of its wheels, which open and close a
// quarter of a turn apart.
class Keyboard {
public:
  static constexpr std::size_t kKeysRomSize = 0x1000;
  static constexpr std::size_t kMouseRomSize = 0x800;

  [[nodiscard]] static const std::vector<MatrixRow>& rows();
  [[nodiscard]] static std::map<std::string, std::string> bindings() {
    auto result = MatrixKeyboard::bindings(rows());
    result["Mouse Left"] = "Mouse Left";
    result["Mouse Middle"] = "Mouse Middle";
    result["Mouse Right"] = "Mouse Right";
    return result;
  }

  Keyboard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> keys_rom,
           std::vector<std::uint8_t> mouse_rom, std::int64_t machine_hz);
  Keyboard(const Keyboard&) = delete;
  Keyboard& operator=(const Keyboard&) = delete;

  void reset(std::int64_t clock);
  void sample(const emu::InputFrame& input);
  void run_to(std::int64_t clock);

  // ---- the cable ----
  // The next character that the line has brought.
  std::optional<std::uint8_t> take();
  // The periods of the serial clock since the last call.
  [[nodiscard]] int take_clocks();
  [[nodiscard]] bool key_down() const { return key_down_; }
  void send(std::uint8_t character); // to the keyboard
  [[nodiscard]] bool speaker() const { return speaker_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }

  void sync_state(emu::StateArchive& archive);

private:
  struct KeysLink {
    Keyboard* keyboard_;
    [[nodiscard]] std::uint8_t port_in(int port) const { return port == 2 ? kSwitches : std::uint8_t{0xFF}; }
    void port_out(int port, std::uint8_t value) {
      if (port == 1) {
        keyboard_->keys_port(value);
      }
    }
    [[nodiscard]] std::uint8_t bus_in() const { return 0xFF; }
    void bus_out(std::uint8_t /*value*/) {}
    [[nodiscard]] std::uint8_t external_in(std::uint8_t /*address*/) const { return keyboard_->line_keys(); }
    void external_out(std::uint8_t address, std::uint8_t /*value*/) {
      if ((address & 0xF0) == kLineLatch) {
        keyboard_->line_ = address & 0x0F;
      }
    }
    [[nodiscard]] bool t0() const { return false; } // low: a mouse processor is there
    [[nodiscard]] bool t1() const { return keyboard_->to_keys_t1_; }
    [[nodiscard]] bool irq() const { return !keyboard_->from_computer_ && !keyboard_->keys_hear_off_; }
  };
  struct MouseLink {
    Keyboard* keyboard_;
    [[nodiscard]] std::uint8_t port_in(int port) const {
      return port == 1
                 ? static_cast<std::uint8_t>(keyboard_->mouse_lines() | (keyboard_->from_computer_ ? kHostLine : 0))
                 : std::uint8_t{0xFF};
    }
    void port_out(int port, std::uint8_t value) {
      if (port == 2) {
        keyboard_->mouse_port(value);
      }
    }
    [[nodiscard]] std::uint8_t bus_in() const { return 0xFF; }
    void bus_out(std::uint8_t /*value*/) {}
    [[nodiscard]] bool t0() const { return false; }
    [[nodiscard]] bool t1() const { return keyboard_->to_mouse_t1_; }
    [[nodiscard]] bool irq() const { return !keyboard_->from_computer_; }
  };

  static constexpr std::uint8_t kSwitches = 0x00;  // port 2's high bits: the language, Swedish
  static constexpr std::uint8_t kLineLatch = 0x30; // the bus addresses that choose a line of keys
  static constexpr std::uint8_t kLeftButton = 0x10; // port 1 of the mouse's processor: the buttons, high at rest
  static constexpr std::uint8_t kMiddleButton = 0x20;
  static constexpr std::uint8_t kRightButton = 0x40;
  static constexpr int kWheelCycles = 400; // of its processor: a step of a wheel at most every millisecond
  static constexpr int kWheelLimit = 512;  // steps that wait
  static constexpr std::uint8_t kHostLine = 0x80;
  static constexpr std::int64_t kMouseCyclesHz = 6'000'000 / 15; // the mouse processor's machine cycles
  static constexpr int kKeysDivider = 3;                         // the keys' processor has a third of that clock
  static constexpr std::size_t kQueueSize = 8;
  static constexpr std::size_t kCursorLine = 16; // the four cursor keys, which close two contacts each

  void keys_port(std::uint8_t value);
  void mouse_port(std::uint8_t value);
  [[nodiscard]] std::uint8_t mouse_lines() const;
  void turn_wheels();
  [[nodiscard]] std::uint8_t line_keys() const;
  void serial_clock();

  MatrixKeyboard keys_;
  std::vector<std::uint8_t> keys_rom_;
  std::vector<std::uint8_t> mouse_rom_;
  std::int64_t machine_hz_;
  devices::Mcs48<KeysLink> keys_cpu_;
  devices::Mcs48<MouseLink> mouse_cpu_;

  std::int64_t origin_ = 0; // the machine's clock at the reset
  std::int64_t cycles_ = 0; // the mouse processor's since then
  std::uint8_t buttons_ = kLeftButton | kMiddleButton | kRightButton;
  std::array<int, 2> wheel_steps_{};           // across and down, still to go
  std::array<std::uint8_t, 2> wheel_phases_{}; // of four
  int wheel_wait_ = 0;
  int divider_ = 0;
  int keys_wait_ = 0;       // machine cycles that the keys' processor's instruction still takes
  bool keys_run_ = true;    // its reset line is high
  bool first_write_ = true; // of the keys' port after a reset, which does not say that a key is down
  std::uint8_t line_ = 0;
  bool from_keys_ = true;      // the two processors' serial outputs, joined on the line
  bool from_mouse_ = true;
  bool from_computer_ = true;
  bool keys_hear_off_ = true;  // the mouse processor keeps the computer's line from the keys'
  bool to_keys_t1_ = false;
  bool to_mouse_t1_ = false;
  bool key_down_ = false;
  bool speaker_ = false;
  // the computer's end of the line from the keyboard
  int clocks_ = 0;
  int receive_clocks_ = -1; // since the start bit began; -1 between characters
  std::uint16_t receive_shift_ = 0;
  std::array<std::uint8_t, kQueueSize> queue_{};
  std::uint32_t first_ = 0;
  std::uint32_t queued_ = 0;
  // and of the one to it
  int transmit_clocks_ = 0;
  std::uint16_t transmit_shift_ = 0; // the bits still to go, lowest first

  std::size_t mouse_left_;
  std::size_t mouse_middle_;
  std::size_t mouse_right_;
  std::size_t mouse_x_;
  std::size_t mouse_y_;
};

} // namespace vitrine::cores::abc1600
