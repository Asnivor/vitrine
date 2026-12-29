// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/vdg_screen.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::cores {

// The LX388 video card: a Motorola MC6847 on a 14.31818 MHz crystal (3.58 MHz at the chip, the article's figure) and
// 512 bytes of video RAM at EC00-EDFF, shown as 32 columns by 16 rows of characters. Bits 0-5 of each byte are the
// character; bits 6 and 7 tell the MC6847's INV, A/S and INT/EXT pins the mode (the card's Table 2):
//   00, 10  alphanumerics
//   11      inverted alphanumerics
//   01      semigraphics 6
// Port EB bit 7 reads the field sync, high while the picture is in the vertical retrace (the monitor and BASIC wait
// for it before changing the video RAM).
class Lx388 {
public:
  Lx388() : screen_(*this) {}

  void power_on(std::int64_t now);
  void run_to(std::int64_t now) { screen_.run_to(now); }
  void touch(std::int64_t now) { screen_.touch(now); }
  void write(unsigned offset, std::uint8_t value) { video_[offset & (kSize - 1)] = value; }
  [[nodiscard]] std::uint8_t read(unsigned offset) const { return video_[offset & (kSize - 1)]; }
  [[nodiscard]] std::uint8_t field_sync() const { return static_cast<std::uint8_t>(retrace_ ? 0x80 : 0x00); }
  [[nodiscard]] emu::VideoView video() const { return screen_.video(); }
  [[nodiscard]] std::span<std::uint8_t> span() { return video_; }
  void sync_state(emu::StateArchive& archive, std::int64_t now);

  // VdgScreen's host.
  [[nodiscard]] std::uint16_t vdg_data(unsigned address, unsigned row) const;
  void vdg_field_sync(bool level) { retrace_ = !level; }

  static constexpr std::size_t kSize = 512;

private:
  VdgScreen<Lx388> screen_;
  std::array<std::uint8_t, kSize> video_{};
  bool retrace_ = false;
};

// The LX529 graphics video and printer card (model Z80NEG): a Synertek SY6545-1 CRT controller at 14 MHz / 8 (a
// 1.75 MHz character clock; 112 characters of 8 dots make a 64 us line, 27 rows of 12 lines a frame), 8K of video RAM
// in four 2K planes (character codes, two graphics planes and the attribute plane), three Z80 PIOs, the EP529/EP530
// character generators (256 characters of 16 bytes, 8 by 12 dots) and the LX530 beeper.
//
// Transparent memory addressing (SY6545 data sheet): the CPU writes and reads the planes through the CRTC's update
// address, R18/R19. Port 80h/84h/88h (PIO 0, 1 and 2 port A) carry planes 0, 1 and 2, port 8Eh the attributes (plane
// 3); a write to CRTC register 31 (the dummy register) increments the update address, so consecutive characters go
// down the page (the monitor's and SONE's sequences: data first, then R31). PIO 1 port B reads the LX387 keyboard,
// inverted, bit 7 low while a key is held; PIO 0 port B drives the printer; PIO 2 port B bit 1 selects 40 columns
// (1) or 80 (0) and bit 0 reads the printer's busy line (low when ready). The beeper at port 8F sounds the LX530's
// 1000 or 200 Hz tone (bit 0 of the byte written chooses the lower, unverified).
//
// Attributes (plane 3, a guess from the monitor's 0xFF for ordinary text): bits 0-3 low = inverse, underline, blink at
// 1.5 Hz, bright; high nibble unused.
class Lx529 {
public:
  using Crtc = devices::Crtc6845<Lx529>;

  Lx529() : crtc_(Crtc::Type::Sy6545, *this) {
    picture_.assign(static_cast<std::size_t>(kFrameWidth) * kFrameHeight, kBackground);
    wire_pios();
  }

  // The character generators: EP529 (characters 00-7F) then EP530 (80-FF), 16 bytes each.
  void set_font(std::span<const std::uint8_t> font) {
    for (std::size_t i = 0; i < font_.size() && i < font.size(); ++i) {
      font_[i] = font[i];
    }
  }

  void power_on();
  void reset();
  void run_to(std::int64_t clock, devices::StereoSynth& synth, std::int64_t frame_start, int frame_cycles);
  [[nodiscard]] std::uint8_t read(std::uint8_t port);
  void write(std::uint8_t port, std::uint8_t value);
  [[nodiscard]] std::span<std::uint8_t> screen_ram() { return planes_[0]; }
  [[nodiscard]] emu::VideoView video() const {
    return {picture_.data(), kFrameWidth, kFrameHeight, kFrameWidth, kVirtualWidth, kFrameHeight, 1};
  }
  void sync_state(emu::StateArchive& archive);

  // Crtc6845's listener.
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() { ++vsyncs_; }
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int /*c4*/, int /*c9*/) { return -1; }
  bool crtc_has_split() const { return false; }

  std::function<std::uint8_t()> keyboard_read;

  static constexpr int kFrameWidth = 112 * 8; // 112 characters of 8 dots
  static constexpr int kFrameHeight = 27 * 12; // 27 rows of 12 lines
  static constexpr int kVirtualWidth = 597;    // 4:3 dots: 896 x 0.667

private:
  static constexpr std::size_t kPlaneSize = 2048;
  static constexpr std::uint32_t kBackground = 0xFF000000u;
  static constexpr std::uint32_t kNormal = 0xFFC0C0C0u;
  static constexpr std::uint32_t kBright = 0xFFFFFFFFu;
  static constexpr std::int64_t kDotsPerSecond = 14'000'000;
  static constexpr std::int64_t kCpuHz = 1'920'000;
  static constexpr int kDotsPerCharacter = 8;
  static constexpr std::int64_t kBeepTicks = 38'000; // about 20 ms at 1.92 MHz

  [[nodiscard]] std::uint16_t update_address() const {
    return static_cast<std::uint16_t>(crtc_.update_address() & 0x7FF);
  }
  void increment_update_address();
  void crtc_character();
  void draw_cell(int column, int raster, unsigned address, bool display, bool cursor);
  void start_beep(std::uint8_t value);
  void run_beep(std::int64_t clock, devices::StereoSynth& synth, std::int64_t frame_start, int frame_cycles);
  void wire_pios();

  Crtc crtc_;
  devices::Z80Pio pio_[3];
  std::array<std::uint8_t, 0x1000> font_{};
  std::array<std::array<std::uint8_t, kPlaneSize>, 4> planes_{};
  std::vector<std::uint32_t> picture_;
  std::int64_t crtc_next_dot_ = 0; // in dots of the 14 MHz clock
  std::uint64_t vsyncs_ = 0;
  bool columns40_ = false;
  std::uint8_t printer_ = 0;

  // The beeper: a square wave of 1000 or 200 Hz for a short time after a write to port 8F.
  bool beep_on_ = false;
  bool beep_level_ = false;
  bool beep_high_ = true;
  std::int64_t beep_until_ = 0;
  std::int64_t beep_next_ = 0;
  static constexpr int kBeepAmplitude = 4000;
};

} // namespace vitrine::cores
