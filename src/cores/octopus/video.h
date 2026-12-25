// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/scn2674/scn2674.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::octopus {

// The Octopus's display: an SCN2674, which has 4K of characters and as much of attributes to itself, an SCB2675 that
// makes the dots, and shapes of the characters that the processor writes. From LSI's technical manual, 2.1.8 and
// appendices 4 and 5.
class Video {
public:
  static constexpr int kMaximumWidth = 800;
  static constexpr int kMaximumHeight = 352;
  static constexpr std::size_t kFontBytes = 0x2000; // the manual tells only of the first half, which is shown

  enum class Monitor : std::uint8_t { kColour, kWhite, kGreen, kAmber };

  Video();

  void reset();
  void set_monitor(Monitor monitor);
  [[nodiscard]] emu::VideoView view() const;

  // Ports C0 to CF. The floppy disk controller's two lines are in the control register as well.
  [[nodiscard]] std::uint8_t read(int port) const;
  void write(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t control() const { return control_; }

  // Time is in clocks of 8 MHz.
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return (event_ + kUnits - 1) / kUnits; }
  [[nodiscard]] bool interrupt() const { return avdc_.interrupt(); }

  [[nodiscard]] std::span<std::uint8_t> font() { return font_; }
  [[nodiscard]] std::span<const std::uint8_t> font() const { return font_; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

  // ---- what the SCN2674 asks (scn2674.h) ----
  [[nodiscard]] std::uint16_t avdc_read(std::uint16_t address) const;
  void avdc_write(std::uint16_t address, std::uint16_t value);
  void avdc_character(int column, int line, const devices::Scn2674Character& character);

private:
  static constexpr int kUnits = 22; // of a clock: the shortest time that both dot clocks divide
  static constexpr std::size_t kCells = 0x1000;
  static constexpr std::uint8_t kMonochrome = 0x80;

  [[nodiscard]] int character_dots() const;
  [[nodiscard]] int character_units() const;
  void finish_frame();
  [[nodiscard]] std::uint32_t ink(int level) const;

  devices::Scn2674 avdc_;
  std::array<std::uint8_t, kFontBytes> font_{};
  std::array<std::uint8_t, 2 * kCells> memory_{}; // the characters, then their attributes
  std::uint8_t control_ = 0;
  std::int64_t event_ = 0; // when the present line's next half starts, in units
  std::int64_t line_at_ = 0;
  bool line_ended_ = true;
  bool in_picture_ = false;

  Monitor monitor_ = Monitor::kColour;
  std::vector<std::uint32_t> drawing_;
  std::vector<std::uint32_t> shown_;
  int shown_width_ = 720;
  int shown_height_ = 325;
};

} // namespace vitrine::cores::octopus
