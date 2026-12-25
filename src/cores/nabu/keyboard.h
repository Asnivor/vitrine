// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/cpu/m6801/m6801.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::nabu {

// The NABU's keyboard, a box of its own on a cable: a 6803 with 2K of ROM that scans the keys, the joysticks plugged
// into its back and, through an ADC0809, their paddles, and sends what changes as characters at 6992 baud. Its crystal
// is 3.58 MHz as the computer's is, so its processor's cycle is four of the computer's; they are taken to run together.
//
//   &5000, &5100  the two joysticks: left, down, right, up from bit 0 and fire at bit 7, low when closed
//   &7000         starts the ADC, whose end interrupts     &9000  takes the interrupt back
//   &B000-&B700   chooses the ADC's input                  &D000  what it measured
//   &F800         the ROM
//   port 1        the key's place in bits 0-5 (bit 6: the keys Ctrl, Caps and Shift), and bit 7: it is down
//
// Wiring: MAME src/mame/misc/nabupc_kbd.cpp (BSD-3-Clause, Brian Johnson).
class Keyboard {
public:
  static constexpr std::size_t kRomSize = 0x800;
  static constexpr int kClocksPerCycle = 4;

  Keyboard(emu::ControllerDefinition& controller, std::span<const std::uint8_t> rom);

  // Its power comes with the computer's, at this moment of the computer's clock.
  void power_on(std::int64_t now);
  void sample(const emu::InputFrame& input);
  // Runs it to this moment of the computer's clock.
  void run_to(std::int64_t now);
  // A character that has come down the cable since this was last called.
  [[nodiscard]] std::optional<std::uint8_t> take_character();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] bool caps() const { return caps_; }
  // Whether the keys have been looked at since this was last asked.
  [[nodiscard]] bool take_polled() { return std::exchange(polled_, false); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  // ---- the 6803's surroundings ----
  struct Bus {
    Keyboard& keyboard;
    std::uint8_t read(std::uint16_t address) { return keyboard.read(address); }
    void write(std::uint16_t address, std::uint8_t value) { keyboard.write(address, value); }
    void instruction_start(std::uint16_t /*pc*/) {}
    void interrupt_taken(std::uint16_t /*vector*/) {}
    std::uint8_t port_in(int port) { return keyboard.port_in(port); }
    void port_out(int port, std::uint8_t value, std::uint8_t /*ddr*/) {
      if (port == 0) {
        keyboard.key_place_ = value & 0x7F;
      }
    }
    void io_write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
    void serial_tx_event(bool high, std::int64_t time) { keyboard.line_changed(high, time); }
    bool serial_rx_at(std::int64_t /*time*/) { return true; }
  };

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t port_in(int port);
  void line_changed(bool high, std::int64_t time);
  void sample_line(std::int64_t until);

  static constexpr std::size_t kSticks = 2;
  static constexpr std::size_t kContacts = 5;

  std::array<std::uint8_t, kRomSize> rom_{};
  MatrixKeyboard keys_;
  std::array<std::array<std::size_t, kContacts>, kSticks> stick_buttons_{};
  std::array<std::size_t, kSticks * 2> paddle_axes_{};
  std::size_t caps_key_ = 0;

  Bus bus_{*this};
  devices::M6801<Bus> cpu_{bus_};
  std::int64_t start_ = 0; // cpu_'s cycles when the machine's clock was 0

  std::array<std::uint32_t, 8> rows_{};
  std::uint32_t modifiers_ = 0;
  std::array<std::uint8_t, kSticks> sticks_{0xFF, 0xFF};
  std::array<std::uint8_t, kSticks * 2> paddles_{};
  bool caps_ = false; // the key stays down until it is pressed again
  bool caps_held_ = false;
  bool polled_ = false;

  std::uint8_t key_place_ = 0;
  std::uint8_t adc_input_ = 0;
  std::uint8_t adc_result_ = 0;
  std::int64_t adc_ends_ = 0; // 0: it rests

  // The character on the line, taken a bit at a time in the middle of each.
  bool line_ = true;
  bool receiving_ = false;
  int bits_ = 0;
  std::uint8_t shift_ = 0;
  std::int64_t next_bit_ = 0;
  std::int32_t character_ = -1;
};

} // namespace vitrine::cores::nabu
