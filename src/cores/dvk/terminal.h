// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::dvk {

// The КСМ, the card in a DVK that is its terminal: an 8080 with 16K for the characters, a serial line to the computer
// and another to the keyboard. It behaves as a VT52, by the program in its own ROM.
//
//   0000 ROM, 4K     2000 RAM, 256 bytes     C000 16K: each line of the picture has 128 bytes, of which 80 show;
//                                            the second 8K are the characters, the first what is under them
//   5E 8259     6E 8251, the keyboard     76 8251, the computer     78 8255
class Terminal {
public:
  static constexpr int kClockHz = 1'540'000; // the 15.4 MHz of the dots, a tenth
  static constexpr int kFrameClocks = kClockHz / 50;
  static constexpr int kColumns = 80;
  static constexpr int kRows = 25; // the first is the status line
  static constexpr int kCellWidth = 10;
  static constexpr int kCellHeight = 11;
  static constexpr int kWidth = kColumns * kCellWidth;
  static constexpr int kHeight = kRows * kCellHeight;
  static constexpr std::size_t kProgramSize = 0x1000;
  static constexpr std::size_t kCharactersSize = 0x800;

  Terminal(std::span<const std::uint8_t> program, std::span<const std::uint8_t> characters);
  Terminal(const Terminal&) = delete;
  Terminal& operator=(const Terminal&) = delete;

  void power_on();
  // The clock is the 8080's, from the start.
  void run_to(std::int64_t clock);

  // A character has come from the computer, or a key's code from the keyboard.
  void receive(std::uint8_t value) { line_.receive(value); }
  void receive_key(std::uint8_t code) { keyboard_.receive(code); }
  // A character that has gone to the computer since the last call, or -1.
  int take_sent() { return line_.take_sent(); }

  // The dots, one byte each, 0 or 1; `frame` counts the pictures, for what blinks.
  void draw(std::span<std::uint8_t> dots, int pitch, std::uint64_t frame) const;

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::span<std::uint8_t> picture() { return picture_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Terminal& card;
    std::uint8_t fetch(std::uint16_t address) { return card.peek(address); }
    std::uint8_t read(std::uint16_t address) { return card.peek(address); }
    void write(std::uint16_t address, std::uint8_t value) { card.write(address, value); }
    std::uint8_t input(std::uint8_t port) { return card.input(port); }
    void output(std::uint8_t port, std::uint8_t value) { card.output(port, value); }
    void instruction_start(std::uint16_t /*pc*/, bool /*interrupt*/) {}
    std::uint8_t interrupt_acknowledge() { return card.interrupts_.inta(); }
  };
  struct Switches {
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    // as the machine is sold: 9600 baud, 8 bits, no parity, one stop bit, everything else off
    [[nodiscard]] int ppi_port_b_input() { return 0x01; }
    [[nodiscard]] int ppi_port_c_pins() { return 0x00; }
  };

  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void run_line(int states);
  [[nodiscard]] int line_clock() const;

  static constexpr std::size_t kRamSize = 0x100;
  static constexpr std::size_t kPictureSize = 0x4000;

  std::array<std::uint8_t, kProgramSize> program_{};
  std::array<std::uint8_t, kCharactersSize> characters_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPictureSize> picture_{};

  Link link_{*this};
  devices::I8080<Link> cpu_{link_};
  Switches switches_;
  devices::Ppi8255<Switches> ports_{switches_};
  devices::I8259 interrupts_;
  devices::I8251 line_;
  devices::I8251 keyboard_;
  std::int64_t clock_ = 0;
  std::int64_t line_time_ = 0;     // the line's own clocks
  std::int64_t line_fraction_ = 0; // of one
};

} // namespace vitrine::cores::dvk
