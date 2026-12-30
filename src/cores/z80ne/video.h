// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/parallel_printer.h"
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

// The LX529 graphics video and printer card (model Z80NEG), after its circuit diagram and description in Nuova
// Elettronica 86/87: a Synertek SY6545-1 on a 14 MHz crystal (characters of 8 dots, 80 columns, or 40 at half the
// clock), four 2K video RAMs, three Z80 PIOs, the EP529 and EP530 character generators (256 characters of 8 by 12
// dots) and the LX530 beeper.
//
// The four RAMs are one memory of 29-bit words, reached only through the SY6545's transparent addressing: an access to
// its register 31 has the word at the update address (R18, R19) moved in the next blanking, and steps the address.
// Which way it goes is a flip-flop: an output to port 80 makes the next move a write, after which moves are reads
// again. A write stores all 29 bits at once, from the PIOs' port A outputs (ports 80, 84 and 88: RAMs 0 to 2) and the
// attribute latch (port 8E: RAM 3), so an attribute stays in force until another is written.
//
// RAM 3's bits, each active at 0: 0 blink, 1 reverse, 2 underline, 3 double brightness, 4 graphics. In graphics a
// character is 4 by 6 points of 2 by 2 dots, from RAMs 0, 1 and 2: 320 by 144 in all.
//
// PIO 0 port B drives the printer; PIO 1 port B reads the LX387 keyboard, inverted; PIO 2 port B bit 0 is the printer's
// busy line and bit 1 selects 40 columns. Any access to port 8F rings the beeper.
class Lx529 {
public:
  ParallelPrinter printer; // what is sent to it goes to the host; it is never busy
  using Crtc = devices::Crtc6845<Lx529>;

  Lx529() : crtc_(Crtc::Type::Sy6545, *this) {
    picture_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, kBackground);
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
    return {picture_.data(), kPictureWidth, kPictureHeight, kPictureWidth, kVirtualWidth, kPictureHeight, 1};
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

  // What the monitor shows of the 112 characters and 27 rows between two sync pulses: 80 by 24 with a border.
  static constexpr int kPictureWidth = 90 * 8;
  static constexpr int kPictureHeight = 26 * 12;
  static constexpr int kVirtualWidth = kPictureHeight * 4 / 3;

private:
  static constexpr std::size_t kPlaneSize = 2048;
  static constexpr std::uint32_t kBackground = 0xFF000000u;
  static constexpr std::uint32_t kNormal = 0xFFC0C0C0u;
  static constexpr std::uint32_t kBright = 0xFFFFFFFFu;
  static constexpr std::int64_t kDotsPerSecond = 14'000'000;
  static constexpr std::int64_t kCpuHz = 1'920'000;
  static constexpr int kDotsPerCharacter = 8;
  static constexpr int kFirstDot = 19 * 8; // of the picture, from the end of the horizontal sync pulse's character
  static constexpr int kFirstLine = 12;    // and from the row after the vertical one's
  // The LX530's two 555s: 1.1 x 100K x 1 uF of 1.44 / ((10K + 2 x 68K) x 10 nF).
  static constexpr std::int64_t kBeepTicks = kCpuHz * 110 / 1000;
  static constexpr std::int64_t kBeepHalf = kCpuHz / (2 * 986);

  void access_dummy_register();
  void move_word();
  void crtc_character();
  void draw_cell(int column, int raster, unsigned address, bool display, bool cursor);
  [[nodiscard]] std::uint8_t pixels(unsigned address, int raster) const;
  void ring();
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

  std::array<std::uint8_t, 4> to_ram_{};   // the PIOs' outputs and the attribute latch
  std::array<std::uint8_t, 4> from_ram_{}; // the word last read
  bool writing_ = false;                   // the next move is a write
  bool move_waits_ = false;                // for the next blanking

  bool beep_on_ = false;
  bool beep_level_ = false;
  std::int64_t beep_until_ = 0;
  std::int64_t beep_next_ = 0;
  static constexpr int kBeepAmplitude = 4000;
};

} // namespace vitrine::cores
