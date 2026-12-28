// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/abckb/abc800kb.cpp, abc77.cpp (the matrices, the processors' wiring and clocks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::abc800 {

// The keyboard of the ABC 800 family: a matrix of twelve rows scanned by a processor of its own, which sends each key
// as a serial character with its clock. The ABC 800's is an 8048 in the machine; the ABC 77 of the ABC 802 and 806 has
// an 8035, listens as well, and beeps when it is told to.
//
// The processor's own ROM runs. The machine brings the keyboard up to its own clock (run_to), then takes what has come.
class Keyboard {
public:
  enum class Kind : std::uint8_t { Abc800, Abc77 };

  static constexpr std::size_t kRomBytes800 = 0x400;
  static constexpr std::size_t kRomBytes77 = 0x800;

  // `clock_hz` is the machine's clock, which run_to counts.
  Keyboard(emu::ControllerDefinition& controller, Kind kind, std::vector<std::uint8_t> rom, std::int64_t clock_hz);

  void power_on();
  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  void run_to(std::int64_t now);

  // ---- the cable ----
  // The character that has just come in, once.
  [[nodiscard]] std::optional<std::uint8_t> take_character();
  // The periods of the serial clock since the last call.
  [[nodiscard]] int take_clocks();
  [[nodiscard]] bool key_down() const { return !key_down_line_; }
  void send(std::uint8_t character); // to the keyboard
  // The ABC 77's loudspeaker, `now`.
  [[nodiscard]] bool speaker(std::int64_t now) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Keyboard* keyboard;
    std::uint8_t port_in(int port) { return keyboard->read_port(port); }
    void port_out(int port, std::uint8_t value) { keyboard->write_port(port, value); }
    std::uint8_t bus_in() { return kSwitches; }
    void bus_out(std::uint8_t /*value*/) {}
    bool t0() { return true; }
    bool t1() { return keyboard->serial_clock_; }
    bool irq() { return !keyboard->to_keyboard_line_; }
    void prog(bool level) { keyboard->write_strobe(level); }
  };

  // The ABC 77's switches: the program in its ROM, Swedish letters.
  static constexpr std::uint8_t kSwitches = 0xFF;

  [[nodiscard]] std::uint8_t read_port(int port) const;
  void write_port(int port, std::uint8_t value);
  void write_strobe(bool level);
  void latch_row();
  void serial_cycles(int cycles);
  void serial_edge();
  void receive_bit();
  void transmit_bit();

  Kind kind_;
  MatrixKeyboard matrix_;
  std::vector<std::uint8_t> rom_;
  std::int64_t clock_hz_;
  std::int64_t crystal_hz_;
  int half_period_; // of the serial clock, in the processor's machine cycles
  devices::Mcs48<Link> cpu_;

  std::int64_t time_ = 0;   // how far the machine's clock had come
  std::int64_t credit_ = 0; // the time the processor still has, in units of 1 / (clock_hz_ * crystal_hz_)
  std::uint8_t port_1_ = 0xFF;
  std::uint8_t port_2_ = 0xFF;
  bool strobe_ = true;
  int row_ = 0;
  bool key_down_line_ = true; // low while a key is down
  bool from_keyboard_line_ = true;
  bool to_keyboard_line_ = true;

  int serial_cycle_ = 0;
  bool serial_clock_ = false;
  int clocks_ = 0;
  // the machine's end of the line from the keyboard
  int receive_clocks_ = -1; // since the start bit began; -1 between characters
  std::uint16_t receive_shift_ = 0;
  bool received_ = false;
  std::uint8_t character_ = 0;
  // and of the one to it
  int transmit_clocks_ = 0;
  std::uint16_t transmit_shift_ = 0; // the bits still to go, lowest first
  std::int64_t beep_since_ = -1;
};

} // namespace vitrine::cores::abc800
