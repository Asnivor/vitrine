// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20.cpp (BSD-3-Clause, copyright-holders Christian Grossler)

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::m20 {

// The M20's picture: 512 by 256 dots, black or lit, from the first 16K of the memory. A 6845 at 750 kHz fetches a word
// for every sixteen dots of the 12 MHz dot clock. There is no character ROM: the system's software draws its letters.
//
// The picture is drawn as the beam goes over a monitor with a fixed window, and shown when the field ends, so programs
// that set the 6845 for other sizes are shown too, as far as they fit.
class Video {
public:
  static constexpr int kDots = 16; // a character's
  static constexpr std::size_t kMemorySize = 0x4000;
  static constexpr int kHeight = 256;

  Video();
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  void power_on();
  void reset() { crtc_.reset(); }

  void clock(std::span<const std::uint8_t, kMemorySize> memory);

  void select_register(std::uint8_t value) { crtc_.write_index(value); }
  void write_register(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read_register() { return static_cast<std::uint8_t>(crtc_.read_data()); }

  // How many characters the last field took, sync to sync.
  [[nodiscard]] int field_characters() const { return field_characters_; }
  // A field has ended since this was last asked.
  [[nodiscard]] bool take_field_end();

  void set_phosphor(std::uint32_t colour);
  [[nodiscard]] emu::VideoView view() const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Listener {
    Video* video = nullptr;
    void crtc_hsync_on() { video->start_line(); }
    void crtc_hsync_off() {}
    void crtc_vsync_on() { video->vertical_sync_ = true; }
    void crtc_vsync_off() {}
    void crtc_hsync_final_character() {}
    int crtc_split_address(int /*c4*/, int /*c9*/) { return -1; }
    [[nodiscard]] bool crtc_has_split() const { return false; }
  };

  void start_line();
  void end_field();
  void show();

  Listener listener_;
  devices::Crtc6845<Listener> crtc_;
  std::vector<std::uint16_t> drawing_; // sixteen dots each, as the next
  std::vector<std::uint16_t> shown_;
  std::vector<std::uint32_t> pixels_;
  std::uint32_t phosphor_ = 0xFFFFFFFF;
  int column_ = 0; // characters since the line's sync began
  int line_ = 0;   // lines since the field's
  int characters_ = 0; // since the field began
  int field_characters_ = 0;
  bool vertical_sync_ = false; // it has just begun
  bool field_ended_ = false;
};

} // namespace vitrine::cores::m20
