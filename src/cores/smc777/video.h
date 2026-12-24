// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/services.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::smc777 {

// The picture: an HD46505S-P whose characters are 8 dots of 16.1119 MHz, text and its attributes, characters drawn in
// RAM, graphics behind the text, and on the palette board 16 colours of 4096. All its memory is behind I/O ports.
class Video {
public:
  static constexpr int kClockHz = 16'111'900; // half the crystal's 32.2238 MHz
  static constexpr int kLineDots = 1024;
  static constexpr int kLines = 262;
  static constexpr int kFrameDots = kLineDots * kLines;

  static constexpr std::size_t kTextSize = 0x800;
  static constexpr std::size_t kGraphicsSize = 0x8000;

  explicit Video(bool palette_board);

  // The ports of the CRTC and of the mode.
  void write_index(std::uint8_t value) { crtc_.write_index(value); }
  [[nodiscard]] std::uint8_t read_index() const { return static_cast<std::uint8_t>(crtc_.index()); }
  void write_register(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read_register() { return static_cast<std::uint8_t>(crtc_.read_data()); }
  void set_mode(std::uint8_t value) { mode_ = value; }
  [[nodiscard]] std::uint8_t mode() const { return mode_; }
  void set_border(std::uint8_t value) { border_ = value & 0x0F; }
  void set_blank(bool blank) { blank_ = blank; }

  // The palette board: whether the text and the graphics go through it, and its colours.
  void select_text_palette(bool on) { text_palette_ = on && palette_board_; }
  void select_graphics_palette(bool on) { graphics_palette_ = on && palette_board_; }
  // `component`: 0 red, 1 green, 2 blue.
  void set_level(int colour, int component, std::uint8_t level);

  [[nodiscard]] std::span<std::uint8_t, kTextSize> text() { return text_; }
  [[nodiscard]] std::span<std::uint8_t, kTextSize> attributes() { return attributes_; }
  [[nodiscard]] std::span<std::uint8_t, kTextSize> characters() { return characters_; }
  [[nodiscard]] std::span<std::uint8_t, kGraphicsSize> graphics() { return graphics_; }

  [[nodiscard]] bool displaying() const { return crtc_.disptmg(); }
  // True once after each start of the field's sync.
  [[nodiscard]] bool take_vsync() {
    const bool started = vsync_started_;
    vsync_started_ = false;
    return started;
  }

  void power_on();
  void reset() { crtc_.reset(); }

  // Runs the CRTC to `dot` of the frame.
  void run_until(int dot, bool render) {
    while (dot_ + kCharacterDots <= dot) {
      run_character(render);
    }
  }
  void end_frame();

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCharacterDots = 8;
  static constexpr std::size_t kColours = 16;
  using Dots = std::array<std::uint32_t, kCharacterDots>;
  using Colours = std::array<std::uint32_t, kColours>;

  // The memory's address for the character on its way to the screen. The dots come two characters after their address,
  // which is why the programs set the CRTC to delay its display and cursor signals by two.
  struct Fetch {
    int address = 0;
    int raster = 0;
  };

  using Crtc = devices::Crtc6845<Video>;
  friend Crtc;
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {
    vsync_started_ = true;
    ++fields_;
  }
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*raster*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  void run_character(bool render);
  void draw_graphics(const Fetch& fetch, Dots& dots) const;
  void draw_text(const Fetch& fetch, Dots& dots) const;
  void set_shown_colours();

  const bool palette_board_;
  Crtc crtc_;
  devices::CrtMonitor monitor_;
  std::array<std::uint8_t, kTextSize> text_{};
  std::array<std::uint8_t, kTextSize> attributes_{};
  std::array<std::uint8_t, kTextSize> characters_{};
  std::array<std::uint8_t, kGraphicsSize> graphics_{};
  std::array<std::array<std::uint8_t, 3>, kColours> levels_{};
  Colours palette_{}; // the levels as the picture's pixels

  std::array<Fetch, 2> pipeline_{};
  std::uint8_t mode_ = 0;
  std::uint8_t border_ = 0;
  std::uint8_t fields_ = 0; // counts them for the blinking characters
  bool blank_ = false;
  bool text_palette_ = false;
  bool graphics_palette_ = false;
  bool cursor_ = false; // of the character of 16 dots
  bool vsync_started_ = false;
  bool vsync_seen_ = false;
  bool picture_done_ = false; // the frame's picture has been taken from the monitor
  int dot_ = 0;               // of the frame
};

} // namespace vitrine::cores::smc777
