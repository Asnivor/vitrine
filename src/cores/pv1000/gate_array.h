// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/casio/pv1000.cpp (NEC D65010G031), copyright-holders Wilbert Pol, with the
// sound's analysis by David Viens and lidnariq

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace vitrine::cores::pv1000 {

// The PV-1000's one big chip, NEC's gate array D65010G031: 28 by 24 characters of 8 colours, two interrupts and three
// square waves. Time is in the crystal's ticks, 17.9 MHz: five to a cycle of the processor, four to a dot. A frame
// begins with the first line that a television shows.
class GateArray {
public:
  static constexpr int kCrystalHz = 17'897'725;
  static constexpr int kTicksPerCycle = 5;
  static constexpr int kDotTicks = 4;
  static constexpr int kLineTicks = 288 * kDotTicks;
  static constexpr int kLines = 262;
  static constexpr int kFrameTicks = kLines * kLineTicks;

  static constexpr int kWidth = 240; // with eight black dots on each side
  static constexpr int kHeight = 244;

  // What it reads: characters from the cartridge, and its 2K of RAM.
  std::function<std::uint8_t(std::size_t address)> read_pattern;
  explicit GateArray(const std::array<std::uint8_t, 0x800>& ram);

  void reset();

  // Forward to `tick` of the frame, which may be past its end; then next_frame().
  void run_to(int tick) {
    while (tick >= next_event_) {
      event();
    }
  }
  void next_frame() {
    line_ = 0;
    next_event_ = kPictureEnd;
  }

  // It has the bus: the processor waits.
  [[nodiscard]] bool holds_bus(int tick) const {
    return !dark_ && line_ >= kTop && line_ < kTop + kRows * 8 && tick < line_ * kLineTicks + kPictureEnd &&
           tick >= line_ * kLineTicks;
  }
  [[nodiscard]] bool interrupt() const { return requests_ != 0; }

  // The ports F8h to FFh, by their lowest three bits. The sticks' lines are the machine's.
  void write(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t requests() const { return requests_; }
  void take_scan_request() { requests_ &= static_cast<std::uint8_t>(~kScan); }

  // Three times a tick of the sound: 1024 of the crystal's.
  static constexpr int kSoundTicks = 1024;
  void sound_tick(devices::StereoSynth& synth, std::uint32_t time);
  void set_volume(int percent) { volume_ = percent; }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPictureEnd = 248 * kDotTicks; // on a line, where the bus is free again
  static constexpr int kRequestAt = 256 * kDotTicks;
  static constexpr int kTop = 26;
  static constexpr int kRows = 24;
  static constexpr std::uint8_t kFrameEnd = 1; // the requests
  static constexpr std::uint8_t kScan = 2;

  struct Voice {
    std::uint32_t count = 0;
    std::uint8_t period = 0; // 0: it stands still
    bool high = true;
  };

  void event();
  void request();
  void draw_line();

  const std::array<std::uint8_t, 0x800>& ram_;
  std::vector<std::uint32_t> pixels_;
  int line_ = 0;
  int next_event_ = kPictureEnd;

  std::uint8_t enabled_ = 0; // the requests that the processor wants
  std::uint8_t requests_ = 0;
  std::uint8_t bank_ = 0;     // which 256 of the cartridge's characters
  bool all_from_rom_ = false; // or the last 32 are from the RAM
  bool dark_ = false;
  std::uint8_t border_ = 0;

  std::array<Voice, 3> voices_{};
  std::uint8_t mixer_ = 0;
  int volume_ = 75;
  int level_ = 0;
};

} // namespace vitrine::cores::pv1000
