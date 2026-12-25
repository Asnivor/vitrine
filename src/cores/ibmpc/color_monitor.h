// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/composite.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::ibmpc {

// The IBM 5153's colours. Its brown is made in the monitor: dark yellow with the green halved.
inline constexpr std::array<std::uint32_t, 16> kRgbiColors{
    0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA, 0xFFAA0000, 0xFFAA00AA, 0xFFAA5500, 0xFFAAAAAA,
    0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF, 0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF};

// The 15.7 kHz colour display of the CGA and of the machines with a CGA's picture: a beam that follows the sync pulses
// when they come near enough to where it expects them, and an RGBI or a composite input. The card writes its dots, 912
// to a line, at the beam.
class ColorMonitor {
public:
  enum class Output : std::uint8_t { kRgb, kComposite, kCompositeNew };

  // What is shown of a line of 912 dots and a field of 262: 640 by 200 and the borders.
  static constexpr int kWidth = 720;
  static constexpr int kHeight = 240;

  static constexpr int kFirstLine = 18; // the first line shown, counted from the vertical sync

  explicit ColorMonitor(Output output, int first_line = kFirstLine);

  // Where the beam is, with room for a character on; nothing when it is below the screen.
  [[nodiscard]] std::uint8_t* beam();
  // The beam moves on by so many dots. `mode` is how a composite display would take the line, if it ends here.
  void advance(int dots, CompositeDecoder::Mode mode);
  // The sync pulses as the display gets them.
  void set_syncs(bool horizontal, bool vertical, CompositeDecoder::Mode mode);
  [[nodiscard]] bool blanked() const { return horizontal_ || vertical_; }

  [[nodiscard]] std::uint32_t fields() const { return fields_; }
  [[nodiscard]] emu::VideoView video() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kLineDots = 1024; // room for a line whose sync comes late
  static constexpr int kLines = 320;

  void end_line(CompositeDecoder::Mode mode);
  void end_field();

  Output output_;
  int first_line_;
  int x_ = 0;
  int y_ = 0;
  bool horizontal_ = false;
  bool vertical_ = false;
  std::uint32_t fields_ = 0;
  std::vector<std::uint8_t> screen_; // RGBI by beam position
  std::array<CompositeDecoder::Mode, kLines> line_modes_{};
  std::vector<std::uint32_t> pixels_;
  CompositeDecoder decoder_;
};

} // namespace vitrine::cores::ibmpc
