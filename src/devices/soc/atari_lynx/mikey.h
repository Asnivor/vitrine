// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/mikey.h, src/mikey.cpp, src/mikey_inline.h, src/lcd_screen.h,
// src/lcd_screen_inline.h, src/audio_inline.h Modifications: Copyright (C) 2026 Vitrine contributors

// Mikey, the Atari Lynx's other chip, without the processor in it: eight timers, four sound channels that are timers as
// well, the picture's way from the memory to the panel, the serial line, the interrupts, and the lines to the
// cartridge.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

class LynxCartridge;
class StereoSynth;

class Mikey {
public:
  static constexpr int kWidth = 160;
  static constexpr int kHeight = 102;
  static constexpr std::size_t kRamSize = 0x10000;
  static constexpr std::size_t kPens = 16;
  using Picture =
      std::array<std::uint16_t, static_cast<std::size_t>(kWidth) * kHeight>; // green, blue, red: 4 bits each

  enum Register : std::uint8_t { // some that others have to know, by their lower byte
    kUnitsEnd = 0x40,            // the timers and the sound channels, which answer in turn
    kIntrst = 0x80,
    kSysctl1 = 0x87,
    kIodir = 0x8A,
    kIodat = 0x8B,
    kSdoneack = 0x90,
    kCpusleep = 0x91,
    kDispctl = 0x92
  };

  // `second`: the Lynx II's, which has stereo sound.
  Mikey(std::span<const std::uint8_t, kRamSize> ram, LynxCartridge& cartridge, StereoSynth& synth, bool second)
      : ram_(ram), cartridge_(&cartridge), synth_(&synth), second_(second) {}

  void power_on();
  void set_volume(int percent);

  // ---- her registers at FD00h, by their lower byte ----
  // How long the processor has to wait until a register answers.
  [[nodiscard]] unsigned wait(std::uint8_t address) const;
  [[nodiscard]] std::uint8_t read(std::uint8_t address);
  [[nodiscard]] std::uint8_t peek(std::uint8_t address) const;
  void write(std::uint8_t address, std::uint8_t value);

  // `ticks` of 1/16 us pass; the first is the `at`th of the frame, for the sound.
  void run(unsigned ticks, std::uint32_t at);
  // What the display's transfers have taken from Suzy, and the memory's refresh from everybody, since the last call.
  [[nodiscard]] unsigned take_stolen();
  [[nodiscard]] unsigned take_refresh();

  [[nodiscard]] bool interrupts() const { return (pending_ & mask_) != 0; }
  void suzy_finished() { suzy_done_ = true; }
  [[nodiscard]] bool may_sleep() const { return !suzy_done_ && !interrupts(); }
  [[nodiscard]] bool powered() const { return (sysctl1_ & 0x02) != 0; } // a program can switch the console off

  [[nodiscard]] const Picture& picture() const { return picture_; }
  [[nodiscard]] bool take_picture_done();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kTimers = 8;
  static constexpr std::size_t kChannels = 4;
  static constexpr std::size_t kUnits = kTimers + kChannels;
  static constexpr std::size_t kSources = 7; // 1 MHz and its halves; the eighth choice is the unit before
  static constexpr std::size_t kBurst = 16;  // dots

  // A timer, or a sound channel.
  struct Unit {
    std::uint8_t backup = 0;
    std::uint8_t control = 0;
    std::uint8_t counter = 0;
    std::uint8_t status = 0;
    std::uint32_t pending = 0; // from the unit before
  };
  struct Voice {
    std::int8_t volume = 0;
    std::int8_t output = 0;
    std::uint8_t feedback = 0;
    std::uint16_t shift = 0; // 12 bits
  };

  [[nodiscard]] static bool linked(const Unit& unit) { return (unit.control & 7) == kSources; }

  // ---- the timers ----
  void run_timers(unsigned ticks, std::uint32_t at);
  void clock_source(std::size_t source);
  void clock(std::size_t unit);
  void serve(std::size_t unit);
  bool borrow(std::size_t unit);
  void write_control(std::size_t unit, std::uint8_t value);
  void write_status(std::size_t unit, std::uint8_t value);
  void write_timer(std::uint8_t address, std::uint8_t value);
  void write_voice(std::uint8_t address, std::uint8_t value);
  void find_sources();
  void set_busy(std::size_t unit) { busy_ |= 1U << unit; }

  // ---- the sound ----
  void shift(std::size_t channel);
  void mix();

  // ---- the display ----
  void run_display(unsigned ticks);
  void end_line();
  void begin_visible_line(int line);
  void fetch_burst();
  void draw_dot();
  void clear_lines(int from);
  [[nodiscard]] unsigned line_start() const;
  [[nodiscard]] bool rest_held_low() const { return (iodir_ & 0x08) != 0 && (iodat_ & 0x08) == 0; }

  // ---- the serial line (mikey_uart.cpp); what is sent comes back, as the line is shared ----
  void clock_uart(bool turbo);
  void begin_byte(std::uint8_t value);
  void end_byte();
  void receive(bool level);
  void push_received(bool parity_error, bool framing_error);
  void show_received();
  void level_uart_interrupt();
  [[nodiscard]] bool parity_of(std::uint8_t value) const;
  [[nodiscard]] std::uint8_t uart_status() const;
  std::uint8_t read_uart();
  void write_uart(std::uint8_t value);
  void write_uart_control(std::uint8_t value);

  [[nodiscard]] std::uint8_t read_lines() const;
  void write_mixer(std::uint8_t address, std::uint8_t value);
  void update_cartridge();

  std::span<const std::uint8_t, kRamSize> ram_;
  LynxCartridge* cartridge_;
  StereoSynth* synth_;
  bool second_;

  std::array<Unit, kUnits> units_{};
  std::array<Voice, kChannels> voices_{};
  std::array<std::uint32_t, kSources> clocked_{}; // the units on each source
  std::uint32_t busy_ = 0;                        // units with something to do when their turn comes
  std::uint32_t phase_ = 0; // of 1024: the sources' divider, and in its lowest four bits whose turn it is
  unsigned left_ = 0;       // of the ticks that are being run

  std::uint8_t pending_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t sysctl1_ = 0;
  std::uint8_t iodir_ = 0;
  std::uint8_t iodat_ = 0;
  std::uint8_t dispctl_ = 0;
  std::uint8_t mtest0_ = 0;
  std::uint16_t dispadr_ = 0;
  bool suzy_done_ = true;
  std::array<std::uint8_t, kPens> green_{};
  std::array<std::uint8_t, kPens> blue_red_{};

  std::array<std::uint8_t, kChannels> attenuation_{};
  std::uint8_t panning_ = 0;
  std::uint8_t muted_ = 0;
  int volume_ = 0;
  int left_level_ = 0; // as last given to the synth
  int right_level_ = 0;
  std::uint32_t at_ = 0;

  Picture picture_{};
  bool picture_done_ = false;
  bool in_blank_ = false;
  bool rest_ = false;
  bool rest_released_ = true;
  std::uint16_t display_at_ = 0; // in the memory
  std::uint32_t line_ticks_ = 0; // since the line's start
  std::int32_t line_ = 0;
  std::uint32_t bursts_ = 0;
  std::uint32_t dots_ = 0;
  std::uint32_t next_burst_ = 0;
  std::uint32_t next_dot_ = 0;
  std::array<std::uint8_t, 2 * kBurst> queue_{};
  std::uint32_t queue_in_ = 0;
  std::uint32_t queue_out_ = 0;
  unsigned refresh_ticks_ = 0;
  unsigned refresh_owed_ = 0;
  unsigned stolen_ = 0;

  struct Uart {
    std::uint8_t control = 0;
    bool ready = true; // for the next byte to send
    bool empty = true;
    bool parity_error = false;
    bool overrun = false;
    bool framing_error = false;
    bool got_break = false;
    bool parity = false; // as it came
    bool received = false;
    std::uint8_t data = 0;
    std::uint8_t divider = 0;

    bool sending = false;
    bool waiting = false; // a second byte
    bool chained = false;
    bool empty_soon = false;
    std::uint8_t next = 0;
    std::uint16_t bits = 0;
    std::uint8_t bit = 0;
    std::uint8_t start_bits = 0;
    std::uint8_t ready_bits = 0;
    std::uint8_t empty_bits = 0;

    std::uint8_t in_bit = 0; // 0: no byte is on its way; then its eight bits, the parity and the stop bit
    std::uint8_t in_data = 0;
    bool in_parity = false;
    std::array<std::uint8_t, 2> queue{};
    std::array<std::uint8_t, 2> queue_flags{};
    std::uint8_t queue_head = 0;
    std::uint8_t queued = 0;
    std::uint32_t age = 0; // ticks since the last byte came
  } uart_;
};

} // namespace vitrine::devices
