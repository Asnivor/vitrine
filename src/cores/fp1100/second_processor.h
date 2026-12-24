// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/fp1100/keyboard.h"
#include "cores/fp1100/tape_interface.h"
#include "cores/fp1100/video.h"
#include "cores/shared/cassette.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "devices/cpu/upd7801/upd7801.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::fp1100 {

// The uPD7801G-101 and what hangs on it: the picture, the keyboard, the cassette, the printer and the bell. The main
// processor sends it bytes and an interrupt, and gets the same back.
class SecondProcessor {
public:
  static constexpr int kClockHz = Video::kClockHz / 8; // its states

  static constexpr std::size_t kInnerRomSize = 0x1000;
  static constexpr std::size_t kRomSize = 0x1000;
  static constexpr std::size_t kCharacterRomSize = 0xF80; // the last &80 are its own RAM

  SecondProcessor(Video& video, MatrixKeyboard& keyboard, Cassette& cassette, ParallelPrinter& printer,
                  const std::int64_t& clock, std::uint8_t switches)
      : video_(video), keyboard_(keyboard), cassette_(cassette), printer_(printer), clock_(clock), switches_(switches) {
  }

  [[nodiscard]] std::span<std::uint8_t, kInnerRomSize> inner_rom() { return inner_rom_; }
  [[nodiscard]] std::span<std::uint8_t, kRomSize> rom() { return rom_; }
  [[nodiscard]] std::span<std::uint8_t, kCharacterRomSize> character_rom() { return character_rom_; }

  void power_on();
  void reset();

  // One instruction; returns its states.
  int execute() { return cpu_.execute(); }
  // The picture has gone on: it is let into the picture's memory once the line's sync is over.
  void picture_moved() {
    if (waiting_ && !video_.hsync()) {
      waiting_ = false;
      cpu_.set_wait(false);
    }
  }
  // The keys that interrupt, once a frame.
  void scan_keys();
  // One period of the cassette interface's clock.
  void tape_tick();
  // Runs the tape on while the ROM does nothing but wait for it. Only for the ROM whose loops it knows.
  void hurry_tape();
  [[nodiscard]] bool can_hurry_tape() const;

  // ---- the main processor's side ----
  void send(std::uint8_t value) { received_ = value; }
  [[nodiscard]] std::uint8_t sent() const { return sent_; }
  void interrupt(bool level) { cpu_.set_int2(level); }
  [[nodiscard]] bool interrupts_main() const { return (port_c_ & kInterruptMain) != 0; }

  [[nodiscard]] bool bell() const { return (key_select_ & kBell) != 0 && tape_.tone(); }
  [[nodiscard]] std::vector<std::string> lit_keys() const;
  // The keyboard was looked at since this was last asked.
  [[nodiscard]] bool take_polled() {
    const bool polled = polled_;
    polled_ = false;
    return polled;
  }

  // Its memory without what looking does; for the memory domain.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;

  void sync_state(emu::StateArchive& archive);

private:
  using Cpu = devices::Upd7801<SecondProcessor>;
  friend Cpu;

  // &E400
  static constexpr std::uint8_t kKeyLine = 0x0F;
  static constexpr std::uint8_t kBell = 0x10;
  static constexpr std::uint8_t kReadKeys = 0x20;
  // port C
  static constexpr std::uint8_t kPrinterFine = 0x02;
  static constexpr std::uint8_t kSerialClock = 0x04;
  static constexpr std::uint8_t kInterruptMain = 0x08;
  static constexpr std::uint8_t kTapeRelay = 0x20;
  static constexpr std::uint8_t kPrinterStrobe = 0x40;
  static constexpr std::uint8_t kSerialData = 0x80;

  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(Cpu::Port port);
  void write_port(Cpu::Port port, std::uint8_t value);
  void serial_out(bool level) { serial_out_ = level; }

  void run_tape_on() {
    cassette_.deck().advance(clock_, Video::kClockHz / TapeInterface::kClockHz);
    tape_tick();
  }
  void touch_picture() {
    if (video_.hsync()) {
      waiting_ = true;
      cpu_.set_wait(true);
    }
  }

  Video& video_;
  MatrixKeyboard& keyboard_;
  Cassette& cassette_;
  ParallelPrinter& printer_;
  const std::int64_t& clock_; // the machine's, in dots
  const std::uint8_t switches_;
  Cpu cpu_{*this};
  TapeInterface tape_;

  std::array<std::uint8_t, kInnerRomSize> inner_rom_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kCharacterRomSize> character_rom_{};
  std::array<std::uint8_t, 0x80> ram_{};

  std::uint8_t received_ = 0;
  std::uint8_t sent_ = 0;
  std::uint8_t key_select_ = 0;
  std::uint8_t port_c_ = 0;
  std::uint8_t lights_ = 0;        // by bit: CAPS, KANA
  std::uint16_t interrupting_ = 0; // the lines whose interrupting key was down
  bool waiting_ = false;
  bool serial_out_ = false;
  bool polled_ = false;
  bool seen_clock_ = false;    // the serial clock as hurry_tape() last knew it
  std::uint8_t unhurried_ = 0; // ticks the ROM still needs to see its last change
};

} // namespace vitrine::cores::fp1100
