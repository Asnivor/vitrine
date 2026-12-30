// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/bit_serial_line.h"
#include "cores/shared/terminal_keyboard.h"
#include "devices/cpu/mm57109/mm57109.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/terminal/ascii_terminal/ascii_terminal.h"
#include "emu/controller.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores {

// Netronics' Full BASIC on its Math board: 6K of ROM from address 0, and a National MM57109 calculator chip that does
// the arithmetic. BASIC talks to a terminal, through the Giant Board's serial lines.
//
// The board as BASIC uses it: OUT 5 gives the chip an instruction, with the reset line in bit 6; INP 2 reads the digit
// that the chip has put out, its error flag and whether it is ready; EF2 says that there is a digit, or an error.
class FullBasic {
public:
  static constexpr std::size_t kRomSize = 6 * 1024;
  static constexpr std::uint16_t kRamBase = 0x2000; // where the board has memory start
  static constexpr int kBaud = 300;

  FullBasic(std::int64_t clock_hz, std::span<const std::uint8_t> rom, emu::ControllerDefinition& controller);

  void power_on(std::int64_t clock);

  [[nodiscard]] std::uint8_t rom(std::uint16_t address) const { return address < kRomSize ? rom_[address] : 0xFF; }
  [[nodiscard]] std::span<std::uint8_t> rom_bytes() { return rom_; }

  // ---- the ports and lines, at a moment of the machine's clock ----
  void write(std::uint8_t value, std::int64_t clock);
  std::uint8_t read(std::int64_t clock);
  [[nodiscard]] bool flag(std::int64_t clock);        // EF2 pulled low
  [[nodiscard]] bool serial_flag(std::int64_t clock); // EF4 pulled low
  void q_changed(bool level, std::int64_t clock); // which is the line to the terminal, upside down

  // ---- the terminal ----
  void sample(const emu::InputFrame& input);
  void send(std::uint8_t character) { terminal_.send(character); }
  // The terminal's part of a frame that began at `frame_start`.
  void end_frame(std::int64_t clock, std::int64_t frame_start, devices::StereoSynth& synth);
  void set_volume(int volume) { bell_.set_volume(volume); }

  static constexpr int kBorderX = 24;
  static constexpr int kBorderY = 9;
  static constexpr int kStrip = 34; // below the terminal's picture, for the board's displays
  static constexpr int kWidth = devices::AsciiTerminal::kWidth + 2 * kBorderX;
  static constexpr int kTerminalHeight = devices::AsciiTerminal::kHeight + 2 * kBorderY;
  static constexpr int kHeight = kTerminalHeight + kStrip;
  [[nodiscard]] std::uint32_t* pixels() { return picture_.data(); }
  [[nodiscard]] emu::VideoView view(bool with_strip) const;

  [[nodiscard]] const devices::AsciiTerminal& terminal() const { return terminal_; }
  [[nodiscard]] const TerminalKeyboard& keyboard() const { return keyboard_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The terminal as the line wants it. Its user waits for each character's echo, as BASIC can only do one thing at a
  // time: it misses what arrives while it sends.
  struct LineEnd {
    FullBasic& board_;
    std::int64_t clock_;
    [[nodiscard]] bool take_sent(std::uint8_t& value);
    void receive(std::uint8_t value);
  };

  void run_chip(std::int64_t clock);
  void run_line(std::int64_t clock);

  std::int64_t clock_hz_;
  std::array<std::uint8_t, kRomSize> rom_{};
  devices::Mm57109 chip_;
  std::int64_t chip_cycles_ = 0;

  BitSerialLine line_;
  std::int64_t send_after_ = 0;
  devices::AsciiTerminal terminal_{devices::AsciiTerminal::Type::kAdm3a};
  devices::TerminalBell bell_;
  TerminalKeyboard keyboard_;
  std::int32_t blink_ = 0;
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores
