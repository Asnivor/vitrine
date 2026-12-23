// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::trs80 {

// The Aster CT-80's VDU board: an MC6845 at ports &FC and &FD, 2K of video RAM, an 8 x 12 character generator with
// two sets of 256, and a dot clock for each of its two pictures, 64 x 16 and 80 x 25. Port &FC's upper bits, which the
// 6845 has no use for, choose the picture and the deglitcher. The registers' values, and which bit goes with which
// picture, are the boot ROM's (its tables at &379D, &37AE and &37BF).
class AsterVideo {
public:
  static constexpr std::size_t kRamBytes = 0x800;
  static constexpr std::size_t kCharacterRomBytes = 0x2000;
  // Both pictures have 314 lines of 64 us, 96 characters of the slower dot clock or 128 of the faster.
  static constexpr int kLines = 314;
  static constexpr int kHeight = 312;     // the lines of the picture
  static constexpr int kMaxWidth = 1024;  // three quarters of a line's dots

  explicit AsterVideo(std::span<const std::uint8_t> characters);

  void reset();
  // Port &FC: bits 0-3 the 6845's register, bit 4 the 80-column clock and character set, bit 5 the 64-column ones,
  // bit 6 the deglitcher on, bit 7 off.
  void select(std::uint8_t value);
  // Port &FD, the register's data. Only the cursor's address can be read.
  void write(std::uint8_t value);
  [[nodiscard]] std::uint8_t read() const;

  // The dots a frame has, whichever clock makes them. `wide` shows every other character at twice its width.
  [[nodiscard]] int width() const;
  void render(std::span<const std::uint8_t> ram, bool wide, std::uint32_t* out) const;
  void end_frame() { ++frame_; }

  // How long the deglitcher holds the processor for an access to the video RAM, in the units `frame_length` counts a
  // frame in: until the line's display ends, or not at all outside it.
  [[nodiscard]] std::int64_t wait(std::int64_t time, std::int64_t frame_length) const;

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] bool cursor_shown() const;

  std::span<const std::uint8_t> characters_;
  std::array<std::uint8_t, 16> registers_{};
  std::uint8_t selected_ = 0;
  bool eighty_ = false;
  bool deglitcher_ = false;
  std::uint32_t frame_ = 0;
};

} // namespace vitrine::cores::trs80
