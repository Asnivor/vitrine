// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::kc87 {

// The XY 4131, the small Czechoslovak flat plotter that Robotron's Plotter-BASIC drives through the user
// port: a pen lifted by one line, and one step of 0.1 mm for each pulse on another. What it draws comes out as HP-GL,
// which plotting programs read, through the printer service.
class Plotter final : public emu::Printer {
public:
  Plotter() { sent_.reserve(kRoom); }

  void reset();
  // The user port's eight lines as the computer drives them.
  void write(std::uint8_t value);
  // What it puts on the port: it is always ready.
  [[nodiscard]] static std::uint8_t lines() { return kBusyLines; }
  void begin_frame() { sent_.clear(); }
  // Writes out a line that ended with the pen left standing.
  void end_frame();

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return sent_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kRoom = 16384;
  static constexpr std::uint8_t kBusyLines = 0x9F; // bits 5 and 6, /READY, low

  void step(int dx, int dy);
  void finish_stroke();
  void send(const char* command);

  std::uint8_t value_ = 0;
  bool pen_down_ = false;
  int x_ = 0;
  int y_ = 0;
  int dx_ = 0; // the direction of the stroke not yet written
  int dy_ = 0;
  bool stroke_ = false;
  bool moved_ = false; // a step came in this frame
  bool started_ = false;
  std::vector<std::uint8_t> sent_;
};

} // namespace vitrine::cores::kc87
