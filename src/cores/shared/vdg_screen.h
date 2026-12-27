// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/mc6847/mc6847.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores {

// An MC6847 that addresses its own memory (no SAM in between), with the 60 Hz picture it makes: for the machines that
// wire the chip straight to a video RAM, such as the SPC-1000 and the MC-1000. It owns the chip's address counter,
// which moves on a row of bytes at the end of each row of dots, and the framebuffer.
//
// Time is the machine's clock in quarters of the VDG's own (14.31818 MHz), absolute. The machine calls run_to() as its
// clock advances and touch() before it changes a byte the chip may be about to fetch.
//
// Host provides:
//   std::uint16_t vdg_data(unsigned address, unsigned text_row);  // bits 0-7 data, 8 INV, 9 A/S, 10 INT/EXT
//   void vdg_field_sync(bool level);                              // FS, low in the vertical blanking
//
// The chip may be AMI's S68047, which makes its dots with a clock of its own: 256 of them take 41 us of a line, where
// Motorola's take 35.8, so a television shows fewer of the border's.
template <class Host, devices::VdgKind kKind = devices::VdgKind::Mc6847>
class VdgScreen {
  static constexpr bool kAmi = kKind == devices::VdgKind::S68047;

public:
  using Chip = devices::Mc6847<VdgScreen, kKind>;
  using Colours = std::array<std::uint32_t, kAmi ? devices::kS68047Colours : devices::kVdgColours>;

  static constexpr int kClockHz = 14'318'180;
  static constexpr int kLineTicks = Chip::kLineTicks;
  static constexpr int kFrameTicks = kLineTicks * devices::vdg::kFrameDuration;
  // What a television shows of the picture and its border.
  static constexpr int kWidth = kAmi ? 656 : 720;
  static constexpr int kHeight = 240;
  // The half dots, of 14.31818 MHz or AMI's 12.5, on an NTSC line of square dots.
  static constexpr int kVirtualWidth = kAmi ? 645 : 617;
  static constexpr int kLeft = kAmi ? devices::vdg::kActiveLineStart - 72 : devices::vdg::kLeftBorderStart + 8;
  static constexpr int kTop = 14;

  explicit VdgScreen(Host& host) : host_(host), chip_(*this) { picture_.fill(kBlackPixel); }
  VdgScreen(const VdgScreen&) = delete;
  VdgScreen& operator=(const VdgScreen&) = delete;

  void set_colours(const Colours& colours) { colours_ = colours; }

  // The chip has no reset line: only switching the machine on starts it. A frame begins at `now`.
  void power_on(std::int64_t now) {
    chip_.reset(now);
    graphics_ = false;
    graphics_mode_ = 0;
    row_address_ = 0;
    row_line_ = 0;
    fetched_ = 0;
    next_ = chip_.next_event();
  }

  void run_to(std::int64_t now) {
    while (next_ <= now) {
      chip_.run_event(next_);
      next_ = chip_.next_event();
    }
  }
  void touch(std::int64_t now) { chip_.update(now); }

  // The mode inputs: A/G, GM2-GM0 and CSS (which a machine may also drive byte by byte, from its host's vdg_data()).
  void set_mode(bool graphics, unsigned graphics_mode, bool css, std::int64_t now) {
    chip_.set_mode((graphics ? 0x80u : 0u) | (graphics_mode << 4) | (css ? 0x08u : 0u), now);
    graphics_ = graphics;
    graphics_mode_ = graphics_mode;
  }

  [[nodiscard]] emu::VideoView video() const {
    return {picture_.data(), kWidth, kHeight, kWidth, kVirtualWidth, 2 * kHeight, 1};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("vdg_screen", 1, [&] {
      archive.sync("graphics", graphics_);
      archive.sync("graphics_mode", graphics_mode_);
      archive.sync("row_address", row_address_);
      archive.sync("row_line", row_line_);
      archive.sync("fetched", fetched_);
      archive.sync_array("picture", std::span(picture_));
      chip_.sync_state(archive);
      if (archive.is_reading()) {
        next_ = chip_.next_event();
      }
    });
  }

  // ---- the chip's callbacks ----
  void vdg_hs(bool level) {
    if (!level) {
      fetched_ = 0;
      if (chip_.scanline() == static_cast<unsigned>(devices::vdg::kActiveAreaStart)) {
        row_address_ = 0;
        row_line_ = 0;
      }
    }
  }
  void vdg_fs(bool level) { host_.vdg_field_sync(level); }
  void vdg_fetch(int count, std::uint16_t* data) {
    for (int index = 0; index < count; ++index) {
      data[index] = host_.vdg_data(row_address_ + fetched_, chip_.row);
      ++fetched_;
    }
  }
  // The line that has just ended.
  void vdg_render_line(unsigned /*burst*/, const std::uint8_t* colours) {
    const int line = static_cast<int>(chip_.scanline());
    if (line >= devices::vdg::kActiveAreaStart && line < devices::vdg::kActiveAreaEnd && ++row_line_ >= lines_a_row()) {
      row_line_ = 0;
      row_address_ += bytes_a_row();
    }
    if (line < kTop || line >= kTop + kHeight) {
      return;
    }
    std::uint32_t* pixels = picture_.data() + static_cast<std::ptrdiff_t>(line - kTop) * kWidth;
    for (int x = 0; x < kWidth; ++x) {
      pixels[x] = colours_[colours[kLeft + x]];
    }
  }

private:
  static constexpr std::uint32_t kBlackPixel = 0xFF000000u;

  [[nodiscard]] unsigned lines_a_row() const {
    static constexpr std::array<unsigned, 8> kGraphicsLines = {3, 3, 3, 2, 2, kAmi ? 2u : 1u, 1, 1};
    return graphics_ ? kGraphicsLines[graphics_mode_] : 12;
  }
  [[nodiscard]] unsigned bytes_a_row() const {
    // CG1 and the resolution graphics modes but the last fetch 16 bytes a line
    const bool narrow =
        graphics_ &&
        (graphics_mode_ == 0 || ((graphics_mode_ & 1) != 0 && graphics_mode_ != 7 && !(kAmi && graphics_mode_ == 5)));
    return narrow ? 16 : 32;
  }

  Host& host_;
  Chip chip_;
  // The data sheet's typical outputs taken to RGB, as the Dragon's core does it (cores/dragon/machine.cpp).
  // A machine with AMI's chip brings its own.
  Colours colours_ = {0xFF45D545u, 0xFFFFFFA2u, 0xFF413491u, 0xFF911F41u, 0xFFFFFFFFu, 0xFF45C395u,
                      0xFFF15BF1u, 0xFFF17B45u, 0xFF000000u, 0xFF004400u, 0xFF5A0500u, 0xFFFFE1A2u};
  std::int64_t next_ = 0; // the chip's next event
  bool graphics_ = false;
  unsigned graphics_mode_ = 0;
  unsigned row_address_ = 0; // the first byte of the row being shown
  unsigned row_line_ = 0;    // and how many of its lines have been
  unsigned fetched_ = 0;     // bytes fetched in the line
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> picture_{};
};

} // namespace vitrine::cores
