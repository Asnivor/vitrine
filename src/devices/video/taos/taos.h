// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2018-26 The DingusPPC Development Team
// Derived from: DingusPPC @ 82aa59be4a devices/video/taos.h and taos.cpp (what each register is), GPL-3.0-or-later
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Apple's Taos, the Pippin's video: a megabyte of its own memory shown as 640 x 480 in 256 colours or 32,768, with the
// timing for a television or a monitor in its registers (README.md). The pixel clock comes from outside.
class Taos {
public:
  static constexpr std::size_t kMemory = 0x100000;
  static constexpr int kColours = 256;
  static constexpr int kMaxWidth = 1024;
  static constexpr int kMaxHeight = 768;

  // What the switch at the console's back says.
  enum class Output : std::uint8_t { kPal = 3, kNtsc = 5, kVga = 6 };

  Taos();

  void reset(std::uint64_t now);
  void set_output(Output output) { output_ = output; }
  void set_tray_closed(bool closed) { tray_closed_ = closed; }

  // The registers, 32 bits each, by their number; the palette's entries the same.
  [[nodiscard]] std::uint32_t read(std::size_t index) const;
  void write(std::size_t index, std::uint32_t value);
  [[nodiscard]] std::uint32_t read_colour(std::size_t index) const { return palette_[index % kColours] << 8; }
  void write_colour(std::size_t index, std::uint32_t value);
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<const std::uint8_t> memory() const { return memory_; }

  // ---- the scan ----
  // The picture's size, and how many pixels and lines its frame (or its field) has with the blanking.
  struct Timing {
    int width = 640;
    int height = 480;
    int line_pixels = 800;
    int lines = 525; // in a frame that is not interlaced; in half lines of a field that is
    bool interlaced = false;
    // of a field, in pixels
    [[nodiscard]] std::uint64_t field_pixels() const {
      return static_cast<std::uint64_t>(line_pixels) * static_cast<std::uint64_t>(lines) / (interlaced ? 2u : 1u);
    }
    [[nodiscard]] std::uint64_t active_pixels() const {
      return static_cast<std::uint64_t>(line_pixels) * static_cast<std::uint64_t>(height) / (interlaced ? 2u : 1u);
    }
  };
  [[nodiscard]] const Timing& timing() const { return timing_; }
  [[nodiscard]] bool showing() const;
  // The machine says when the picture's last line is over and when the first begins.
  void set_blank(bool on);
  [[nodiscard]] bool blank() const { return blank_; }
  [[nodiscard]] bool interrupt() const { return (levels_ & enables_) != 0; }

  // The picture as it is in the memory now, `stride` words a line. Interlaced, both fields.
  void draw(std::span<std::uint32_t> pixels, std::size_t stride) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kRegisters = 0x26;

  void find_timing();

  std::vector<std::uint8_t> memory_;
  std::array<std::uint32_t, kRegisters> registers_{};
  std::array<std::uint32_t, kColours> palette_{}; // 00RRGGBB
  Timing timing_;
  Output output_ = Output::kNtsc;
  bool tray_closed_ = true;
  bool blank_ = false;
  std::uint32_t levels_ = 0;
  std::uint32_t enables_ = 0;
};

} // namespace vitrine::devices
