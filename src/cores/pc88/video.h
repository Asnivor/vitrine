// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/upd3301/upd3301.h"
#include "emu/core.h"

namespace vitrine::cores::pc88 {

// PC-88 planar graphics and text mixer. The machine supplies one scanline
// at a time and clocks the DMA that fills the next character row.
class Video {
public:
  explicit Video(bool high);
  void reset();
  void line(int raster, bool render);
  int lines() const { return high_ ? 448 : 260; }
  int active() const { return high_ ? 400 : 200; }
  emu::VideoView view() const;
  void end_frame() { monitor_.end_frame(); }
  void palette(int index, int value, bool analogue);
  void sync_state(emu::StateArchive& archive);

  static constexpr int kPlane = 0x4000;
  devices::Upd3301 crt_;
  std::array<std::uint8_t, 2048> font_{};
  std::array<std::uint8_t, 3 * kPlane> gram_{};
  int control_ = 0, mask_ = 0, background_ = 0;
  bool wide_ = false, packed_ = false;

private:
  void mix(int y);
  bool high_;
  devices::CrtMonitor monitor_;
  std::array<std::uint32_t, 640> pixels_{};
  std::array<std::uint32_t, 9> palette_{};
};
} // namespace vitrine::cores::pc88
