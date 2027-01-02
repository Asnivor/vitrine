// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::jaguar {

class Board;

// Jerry without its DSP: two timers, the serial output to the DAC, the interrupts to Tom, and the controllers with the
// cartridge's EEPROM on the same port. See docs/jaguar.md.
class Jerry {
public:
  static constexpr int kPorts = 2;
  static constexpr int kSockets = 4; // of a Team Tap; without one a port is its first
  enum class Plugged : std::uint8_t { Pad, Rotary, TeamTap };
  // A rotary controller's knob in a frame: its place at both ends, and when.
  struct Turn {
    std::int32_t from = 0;
    std::int32_t to = 0;
    std::int64_t begins = 0;
    std::int64_t lasts = 1;
  };
  // The controller's rows from the lowest line; in each the button on B1, then those on J8 to J11, then Pause on B0.
  enum Button : std::uint32_t {
    kA = 1U << 0,
    kUp = 1U << 1,
    kDown = 1U << 2,
    kLeft = 1U << 3,
    kRight = 1U << 4,
    kPause = 1U << 5,
    kB = 1U << 6,
    kStar = 1U << 7,
    k7 = 1U << 8,
    k4 = 1U << 9,
    k1 = 1U << 10,
    kC = 1U << 12,
    k0 = 1U << 13,
    k8 = 1U << 14,
    k5 = 1U << 15,
    k2 = 1U << 16,
    kOption = 1U << 18,
    kHash = 1U << 19,
    k9 = 1U << 20,
    k6 = 1U << 21,
    k3 = 1U << 22,
  };
  static constexpr int kRowBits = 6;

  Jerry(Board& board, bool ntsc) : board_(board), ntsc_(ntsc) {}

  void reset(std::int64_t time);

  // From F10000h to F17FFFh.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset, std::int64_t time);
  void write(std::uint32_t offset, std::uint16_t value, std::int64_t time);

  // The serial port's registers, F1A148h to F1A157h.
  [[nodiscard]] std::uint32_t read_serial(std::uint32_t offset, std::int64_t time) const;
  void write_serial(std::uint32_t offset, std::uint32_t value, std::int64_t time);

  // A pair of samples from outside, whose clock the serial port goes by when it hasn't one of its own.
  void receive(std::uint16_t left, std::uint16_t right, std::int64_t time);

  void raise(unsigned which); // 0 the cartridge port, 1 the DSP, 2 and 3 the timers, 4 and 5 the serial ports

  [[nodiscard]] std::int64_t next_event() const;
  void run_to(std::int64_t time);

  void plug(int port, Plugged what) { plugged_[static_cast<std::size_t>(port)] = what; }
  void set_pad(int port, int socket, std::uint32_t buttons) {
    pads_[static_cast<std::size_t>(port * kSockets + socket)] = buttons;
  }
  void set_turn(int port, const Turn& turn) { turns_[static_cast<std::size_t>(port)] = turn; }
  [[nodiscard]] bool take_polled() {
    const bool polled = polled_;
    polled_ = false;
    return polled;
  }
  void set_eeprom_kind(devices::Nmc93c46::Kind kind) {
    eeprom_ = devices::Nmc93c46(devices::Nmc93c46::Organisation::kWords, kind);
  }
  [[nodiscard]] devices::Nmc93c46& eeprom() { return eeprom_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Timer {
    std::uint16_t prescaler = 0;
    std::uint16_t divider = 0;
    std::int64_t ends = 0;
    bool runs = false;
  };

  [[nodiscard]] bool serial_on() const { return (serial_mode_ & 1) != 0; }
  [[nodiscard]] std::int64_t word_pair_ticks() const { return std::int64_t{64} * (serial_clock_ + 1); }
  void write_timer(Timer& timer, bool divider, std::uint16_t value, std::int64_t time);
  [[nodiscard]] std::uint16_t read_sticks(std::int64_t time);
  [[nodiscard]] std::uint16_t read_buttons(std::int64_t time);
  [[nodiscard]] unsigned port_lines(int port, std::int64_t time) const;
  [[nodiscard]] unsigned pad_row(int port, int socket, int row) const;
  void eeprom_clock(bool data);
  void send_pair(std::int64_t time);

  Board& board_;
  const bool ntsc_;
  std::array<Timer, 2> timers_{};
  std::array<std::uint32_t, kPorts * kSockets> pads_{};
  std::array<Plugged, kPorts> plugged_{};
  std::array<Turn, kPorts> turns_{};
  std::int64_t next_pair_ = 0;
  devices::Nmc93c46 eeprom_;
  std::uint16_t left_ = 0;
  std::uint16_t right_ = 0;
  std::uint16_t left_in_ = 0;
  std::uint16_t right_in_ = 0;
  std::uint16_t right_before_ = 0;
  std::uint16_t sticks_ = 0; // what was last written
  std::uint8_t serial_clock_ = 0;
  std::uint8_t serial_mode_ = 0;
  std::uint8_t enabled_ = 0;
  std::uint8_t pending_ = 0;
  bool polled_ = false;
};

} // namespace vitrine::cores::jaguar
