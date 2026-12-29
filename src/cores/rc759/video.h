// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/i82730/i82730.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace vitrine::cores::rc759 {

// The Piccoline's picture: the 82730 reads the characters from the main memory, and each of them names 16 words of the
// pixel memory, which hold a character's shape or a piece of the picture. A palette of 64 cells gives the colours.
//
// Time is in fifths of the CPU's clock: the 82730's reference clock is 1.25 MHz with the 22 kHz monitor and 750 kHz
// with the 15 kHz one, a sixteenth of the dot clock.
class Video {
public:
  static constexpr int kFine = 5;
  static constexpr std::size_t kPixelBytes = 0x8000;
  static constexpr std::uint32_t kPixelStart = 0xD0000;
  static constexpr std::uint32_t kRomStart = 0xE0000;

  Video(std::span<std::uint8_t> ram, std::span<const std::uint8_t> rom, bool fast_monitor);
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  void reset();
  void clear();
  // Everything up to a time in the CPU's clocks since the start.
  void run_to(std::int64_t clock);
  // The end of the line being drawn, in the CPU's clocks.
  [[nodiscard]] std::int64_t next_line() const { return (line_end_ + kFine - 1) / kFine; }
  // Whether a frame has ended since the last call.
  bool take_frame();
  // The clocks that the 82730 now keeps the CPU off the bus, in the bursts that it is programmed for.
  int take_wait(std::int64_t clock);
  // When it next wants the bus.
  [[nodiscard]] std::int64_t next_burst() const {
    return chip_.wants_bus() ? next_burst_ : std::numeric_limits<std::int64_t>::max();
  }

  void channel_attention() { chip_.channel_attention(); }
  void reset_interrupt() { chip_.reset_interrupt(); }
  [[nodiscard]] bool interrupt() const { return chip_.interrupt(); }
  [[nodiscard]] bool vertical_sync() const { return in_sync_; }
  void set_graphics(bool on) { graphics_ = on; }
  void write_palette(int cell_pair, std::uint8_t value);

  enum class Tube : std::uint8_t { kColour, kGreen, kAmber, kWhite };
  void set_tube(Tube tube);

  [[nodiscard]] std::vector<std::uint8_t>& pixel_memory() { return pixels_; }
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return shown_; }
  [[nodiscard]] int width() const { return shown_width_; }
  [[nodiscard]] int height() const { return shown_height_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Bus {
    Video& video;
    std::uint16_t text_read(std::uint32_t address) const;
    void text_write(std::uint32_t address, std::uint16_t value) const;
  };
  using Chip = devices::I82730<Bus>;

  static constexpr int kBusClocks = 4;
  static constexpr int kDots = 16; // for each reference clock
  static constexpr int kMostWidth = 1024;
  static constexpr int kMostHeight = 512;

  [[nodiscard]] std::int64_t line_time() const;
  void draw(const Chip::Scan& scan);
  void draw_characters(const Chip::Scan& scan, std::uint32_t* line, int width);
  void show();
  void make_colour(std::size_t cell);

  std::span<std::uint8_t> ram_;
  std::span<const std::uint8_t> rom_;
  bool fast_;
  std::vector<std::uint8_t> pixels_;
  Bus bus_{*this};
  Chip chip_{bus_};
  std::array<std::uint8_t, 64> palette_{};
  std::array<std::uint32_t, 64> colours_{};
  Tube tube_ = Tube::kColour;
  bool graphics_ = false;
  bool in_sync_ = false;
  bool frame_ended_ = false;
  std::int64_t line_end_ = 0;
  std::int64_t next_burst_ = 0; // in the CPU's clocks
  int idle_line_ = 0; // while the chip has no timing yet

  std::vector<std::uint32_t> drawn_;
  std::vector<std::uint32_t> shown_;
  int shown_width_;
  int shown_height_;
};

} // namespace vitrine::cores::rc759
