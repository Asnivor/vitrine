// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/mc6847/mc6847.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::apf {

class Video;

struct VdgLink {
  static constexpr bool kFetchesCss = true;

  Video* video_;
  void vdg_hs(bool level);
  void vdg_fs(bool level);
  void vdg_fetch(int count, std::uint16_t* destination);
  void vdg_render_line(unsigned burst, const std::uint8_t* colours);
};

// The console's picture: an MC6847 on the 1K of RAM it shares with the CPU, and the latch between them. In text mode
// the upper 512 bytes are the screen. In graphics the lower 512 are the screen, of cells 8 dots wide and 16 lines high,
// and the upper 512 the 32 cells' patterns: the latch keeps a cell's number, which addresses its pattern for the
// fetch, and its bit 6 is the chip's CSS. Port B of the PIA picks the mode, and CA2 lets the latch through.
//
// Times are in the 14.318 MHz clock's ticks since the machine was made.
class Video {
public:
  static constexpr int kFrameTicks = devices::vdg::kLineDuration * devices::vdg::kFrameDuration;
  static constexpr int kWidth = 720;
  static constexpr int kHeight = 240;

  explicit Video(std::span<const std::uint8_t> ram);
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  void power_on(std::int64_t now);
  // Runs the chip's line events up to `now`.
  void run_to(std::int64_t now) {
    while (vdg_.next_event() <= now) {
      vdg_.run_event(vdg_.next_event());
    }
  }
  // Draws up to `now`: before the RAM changes.
  void draw_to(std::int64_t now) {
    run_to(now);
    vdg_.update(now);
  }
  // The PIA's lines: port B bits 7 and 6, and CA2.
  void set_mode(bool graphics, bool fine, std::int64_t now);
  void set_latch_open(bool open, std::int64_t now);

  // FS: low from the picture's last line to the frame's.
  [[nodiscard]] bool field_sync() const { return field_sync_; }
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  friend struct VdgLink;

  void horizontal_sync();
  [[nodiscard]] std::uint16_t fetch(int column);
  void draw_line(const std::uint8_t* colours);

  std::span<const std::uint8_t> ram_;
  VdgLink link_;
  devices::Mc6847<VdgLink> vdg_;
  std::vector<std::uint32_t> pixels_;
  int line_address_ = 0; // the chip's address at the start of the line
  int column_ = 0;       // the next to be fetched
  std::uint8_t latch_ = 0;
  bool latch_open_ = false;
  bool graphics_ = false;
  bool fine_ = false;
  bool field_sync_ = true;
};

} // namespace vitrine::cores::apf
