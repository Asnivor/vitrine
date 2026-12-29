// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Curt Coder
//
// Derived from: MAME @ db241df3f0
//               src/mame/epson/px8_m.cpp (GPL-2.0-or-later), its HD6303: the commands, their parameters and return
//               codes, and the display.

// The PX-8's second processor, an HD6303 that has the display, the ROM capsules, the loudspeaker, the microcassette and
// the serial line to printers and disk drives. The main processor sends it commands. Its program was never dumped, so
// this does what each command is described to do, or what the main processor's ROM expects of it.

#pragma once

#include "cores/shared/epson_drives.h"
#include "cores/shared/parallel_printer.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::px8 {

inline constexpr int kLcdWidth = 480;
inline constexpr int kLcdHeight = 64;

class Slave {
public:
  static constexpr std::size_t kCapsuleSpace = 0x8000;
  using Capsule = std::vector<std::uint8_t>; // empty, or kCapsuleSpace bytes

  // `ticks_per_cycle`: the main processor's clocks to one of its own.
  Slave(int ticks_per_cycle, int clock_hz, ParallelPrinter& printer);

  void attach(EpsonDrives* drives) { drives_ = drives; }
  void set_font(std::vector<std::uint8_t> font) { font_ = std::move(font); }
  [[nodiscard]] Capsule& capsule(std::size_t index) { return capsules_[index]; }
  void set_volume(int volume) { speaker_.set_volume(volume); }

  void power_on();
  void reset();

  // The two ports' registers.
  [[nodiscard]] std::uint8_t status(std::int64_t now) const;
  [[nodiscard]] std::uint8_t read_data(std::int64_t now);
  void write_command(std::uint8_t value, std::int64_t now);
  void write_data(std::uint8_t value, std::int64_t now);

  // Adds the loudspeaker's edges up to `now`; the synth's time is from `frame_start`.
  void run_sound(devices::StereoSynth& synth, std::int64_t now, std::int64_t frame_start);
  // The display, a pixel to each dot. `blink`: whether a flashing cursor shows now.
  void draw(std::uint32_t* pixels, int stride, std::uint32_t dark, bool blink) const;

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kParameterRoom = 512;
  static constexpr int kGraphicsWidth = kLcdWidth / 8;
  static constexpr int kTextWidth = 80;

  [[nodiscard]] std::size_t wanted() const;
  void execute(std::int64_t now);
  void execute_screen();
  void execute_text();
  void execute_graphics();
  void execute_cassette();
  void execute_other(std::int64_t now);

  void answer(std::uint8_t code);
  void add(std::uint8_t value) { reply_.push_back(value); }
  [[nodiscard]] int word(std::size_t at) const { return parameters_[at] << 8 | parameters_[at + 1]; }
  [[nodiscard]] std::uint8_t& at(int address) { return ram_[static_cast<std::size_t>(address & 0xFFFF)]; }
  [[nodiscard]] std::uint8_t at(int address) const { return ram_[static_cast<std::size_t>(address & 0xFFFF)]; }

  [[nodiscard]] const std::uint8_t* glyph(std::uint8_t code) const;
  [[nodiscard]] bool places_valid(int width, int most) const;
  void set_point(int x, int y, int operation);
  void move_block(int base, int width);
  void draw_line();
  void put_pattern();
  void define_pattern();
  void read_capsule();
  void send_message(std::int64_t now);
  void beep(std::int64_t now);

  const int ticks_per_cycle_;
  const int clock_hz_;
  ParallelPrinter& printer_;
  EpsonDrives* drives_ = nullptr;
  std::vector<std::uint8_t> font_;
  std::array<Capsule, 2> capsules_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> patterns_; // command 20's: for each code its width, height and bytes

  std::uint8_t command_ = 0;
  std::array<std::uint8_t, kParameterRoom> parameters_{};
  std::uint32_t count_ = 0;         // the parameters that came
  std::vector<std::uint8_t> reply_; // a return code, then what it returns
  std::uint32_t taken_ = 0;         // of the reply
  std::int64_t ready_ = 0;          // when the reply is there

  std::int32_t text_ = 0; // where the text and the graphics are
  std::int32_t graphics_ = 0;
  std::int32_t display_ = 0; // and what is shown
  std::uint8_t first_user_character_ = 0xE0;
  bool lcd_on_ = true;
  bool text_mode_ = true;
  bool seven_lines_ = false;
  std::uint8_t cursor_mode_ = 0;
  std::uint8_t cursor_x_ = 0, cursor_y_ = 0;
  std::uint8_t window_x_ = 0, window_y_ = 0;
  std::uint16_t tape_counter_ = 0;
  bool tape_protected_ = false;

  devices::OneBitBeeper speaker_{"speaker"};
  std::int64_t half_period_ = 0; // 0: silent
  std::int64_t next_edge_ = 0;
  std::int64_t sound_end_ = 0;
};

} // namespace vitrine::cores::px8
