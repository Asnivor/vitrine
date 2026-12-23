// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/mc6847/mc6847.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::phc25 {

class Video;

struct VdgLink {
  static constexpr bool kFetchesCss = true;

  Video* video_;
  void vdg_hs(bool level);
  void vdg_fs(bool level);
  void vdg_fetch(int count, std::uint16_t* destination);
  void vdg_render_line(unsigned burst, const std::uint8_t* colours);
};

// The PHC-25's picture: an M5C6847P-1 with 6K of memory of its own and a character ROM. In text the first 512 bytes are
// the characters and those from &800 their attributes: inverse, semigraphics, and the other pair of colours. The
// graphics modes are the chip's four with GM2 high. A machine for 50 Hz stops the chip for 50 lines of each frame.
//
// Times are in the 14.318 MHz clock's ticks since the machine was made.
class Video {
public:
  static constexpr int kLineTicks = devices::vdg::kLineDuration;
  static constexpr int kLines60 = devices::vdg::kFrameDuration;
  static constexpr int kLines50 = 312;
  static constexpr int kWidth = 720;

  Video(std::span<const std::uint8_t> memory, std::span<const std::uint8_t> characters, bool fifty_hertz);
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  void power_on(std::int64_t now);
  // Runs the chip's line events up to `now`.
  void run_to(std::int64_t now) {
    while (next_event() <= now) {
      run_event(next_event());
    }
  }
  [[nodiscard]] std::int64_t next_event() const {
    return stopped_lines_ > 0 ? (rise_at_ < fall_at_ ? rise_at_ : fall_at_) : vdg_.next_event();
  }
  // Draws up to `now`: before the memory changes.
  void draw_to(std::int64_t now) {
    run_to(now);
    vdg_.update(now);
  }
  // The port's four lines to the chip.
  void set_mode(bool graphics, int mode, bool other_colours, std::int64_t now);

  [[nodiscard]] bool field_sync() const { return field_sync_; } // low while no line of the picture is shown
  [[nodiscard]] bool line_sync() const { return line_sync_; }   // low during the line's pulse
  // FS has gone low since the last call.
  [[nodiscard]] bool take_field_end() {
    const bool ended = field_ended_;
    field_ended_ = false;
    return ended;
  }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int height() const { return height_; }

  void sync_state(emu::StateArchive& archive);

private:
  friend struct VdgLink;

  static constexpr std::int64_t kNever = devices::Mc6847<VdgLink>::kNever;

  void run_event(std::int64_t at);
  void end_stopped_line(std::int64_t at);
  void line_ended();
  [[nodiscard]] std::uint16_t fetch(int line, int column) const;
  void draw_line(const std::uint8_t* colours);

  std::span<const std::uint8_t> memory_;
  std::span<const std::uint8_t> characters_;
  const bool fifty_hertz_;
  const int height_;
  VdgLink link_;
  devices::Mc6847<VdgLink> vdg_;
  std::vector<std::uint32_t> pixels_;
  int column_ = 0;      // the next to be fetched
  int output_line_ = 0; // in the frame, with the lines put in
  bool graphics_ = false;
  int mode_ = 0;
  bool other_colours_ = false;
  bool field_sync_ = true;
  bool line_sync_ = true;
  bool field_ended_ = false;
  std::int64_t event_at_ = 0; // the time of the event being run
  // the lines while the chip stands still
  int stopped_lines_ = 0;
  std::int64_t rise_at_ = kNever;
  std::int64_t fall_at_ = kNever;
};

} // namespace vitrine::cores::phc25
