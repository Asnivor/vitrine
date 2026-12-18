// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/core.h"

namespace vitrine::cores::fm7 {

// FM-7 display RAM, scroll and RGB output. The host supplies one raster
// every 128 E clocks. On the AV the drawing unit operates on three
// planes in parallel and the second page supplies the low colour bits.
class Video {
public:
  static constexpr int kLines = 262, kDots = 1024, kHeight = 200, kTop = (kLines - kHeight) / 2;
  static constexpr int kPlane = 16384, kPage = 3 * kPlane;
  Video();
  void reset();
  void raster(int line, bool render);
  emu::VideoView view() const;
  std::uint8_t read(int address, bool effects);
  void write(int address, std::uint8_t value);
  void scroll(bool low, int value);
  void palette(int port, int value);
  std::uint8_t alu_read(int reg) const;
  void alu_write(int reg, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

  std::array<std::uint8_t, kPage * 2> ram_{};
  std::array<std::uint8_t, 8> pens_{};
  int flags_ = 0, mask_ = 0, busy_ = 0;
  bool enabled_ = false, analogue_ = false;

private:
  int translate(int address) const;
  void operate(int address);
  void draw_line();
  void mix(int y);
  devices::CrtMonitor monitor_;
  std::array<std::uint32_t, 640> pixels_{};
  std::array<std::uint32_t, 4096> palette_{};
  std::array<int, 2> offsets_{};
  std::array<std::uint8_t, 28> alu_{};
  int selected_ = 0, matches_ = 0;
};
} // namespace vitrine::cores::fm7
