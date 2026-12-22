// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::trs80 {

// Radio Shack's high-resolution graphics board for the Model 4: 32K of its own as 128 bytes by 256 lines, reached a
// byte at a time through ports &80 (the X register), &81 (Y), &82 (the byte there) and &83 (the options). Ports &8C and
// &8D give the byte and line the picture starts at, which scrolls it, and &8E mixes it with the text.
//
// From the TRS-80 Model 4P Service Manual (26-1080), 5.6.1. Without mixing the board clears the text's shift register
// and forces the 80 x 24 timing, so the picture is 640 x 240 whatever the machine's own mode is. With it the picture is
// 640 x 240 or 512 x 192 as the text is 80 or 64 columns, and a dot over a lit one reverses it (Paul Bradshaw,
// https://trs-80.com/sub-tips-model-4.htm).
class GraphicsBoard {
public:
  static constexpr std::size_t kBytesPerLine = 128;
  static constexpr std::size_t kLines = 256;

  void reset();
  void power_on();

  // The port is the low four bits of the address.
  [[nodiscard]] std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);

  [[nodiscard]] bool shown() const { return (options_ & kShown) != 0; }
  [[nodiscard]] bool mixed() const { return mixed_; }

  // Draws `columns` bytes by `lines` into `screen`. When mixed, `screen` already has the text, whose dots are two wide
  // if `wide_text` (the 40 and 32-column modes); its lines are then half as long.
  void render(int columns, int lines, bool wide_text, std::uint32_t* screen) const;

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  void sync_state(emu::StateArchive& ar);

private:
  // Bit 1 makes the CPU wait for a blanking interval before each access, which is not modelled. A counter moves after
  // an access when its bit here is 0.
  static constexpr std::uint8_t kShown = 0x01, kXDown = 0x04, kYDown = 0x08, kXHeldOnRead = 0x10, kYHeldOnRead = 0x20,
                                kXHeldOnWrite = 0x40, kYHeldOnWrite = 0x80;

  [[nodiscard]] std::size_t address() const { return y_ * kBytesPerLine + x_; }
  void step(std::uint8_t x_held, std::uint8_t y_held);

  std::array<std::uint8_t, kBytesPerLine * kLines> memory_{};
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  std::uint8_t options_ = 0;
  std::uint8_t first_column_ = 0;
  std::uint8_t first_line_ = 0;
  bool mixed_ = false;
};

} // namespace vitrine::cores::trs80
