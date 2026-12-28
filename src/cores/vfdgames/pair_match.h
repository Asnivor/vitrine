// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_hmcs40.cpp, src/mame/layout/pairmtch.lay
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The second processor as a part of its own;
// the display as a drawing of ours.

#pragma once

#include "devices/cpu/hmcs40/hmcs40.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vitrine::cores::vfdgames {

// Pair Match's display as a drawing with titles "grid.plate", like those that the other games have as files.
[[nodiscard]] std::string pair_match_drawing();

// The second processor of Pair Match, which plays its tunes. Four lines go each way between the two; on others the
// game's processor resets this one and starts a tune, and this one answers that it has it.
class SoundProcessor {
public:
  explicit SoundProcessor(std::span<const std::uint8_t> rom) : cpu_(*this, devices::Hmcs40Model::Hmcs45, false, rom) {}

  void power_on() {
    order_ = 0;
    held_ = false;
    ahead_ = 0;
    cpu_.power_on();
  }
  // What the game's processor puts on the lines.
  void put_order(std::uint8_t order) { order_ = turned(order); }
  void put_control(bool reset, bool start) {
    if (reset && !held_) {
      cpu_.reset();
    }
    held_ = reset;
    cpu_.set_interrupt(0, start);
  }
  // A machine cycle of the game's processor goes by, whose clock is as fast. Says whether an output changed.
  bool run() {
    if (held_ || --ahead_ >= 0) {
      return take_change();
    }
    ahead_ = 0;
    cycles_ = 0;
    cpu_.step();
    ahead_ = cycles_ - 1;
    return take_change();
  }

  [[nodiscard]] std::uint8_t reply() const { return reply_; }
  [[nodiscard]] bool ready() const { return (lines_ & 2) != 0; }
  [[nodiscard]] int speaker() const { return lines_ & 1; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return cpu_.ram(); }

  void sync_state(emu::StateArchive& archive) {
    cpu_.sync_state(archive);
    archive.section("sound processor", 1, [&] {
      archive.sync("order", order_);
      archive.sync("reply", reply_);
      archive.sync("lines", lines_);
      archive.sync("held", held_);
      archive.sync("ahead", ahead_);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t) {}
  [[nodiscard]] std::uint8_t read_r(int port) const { return port == 2 ? order_ : std::uint8_t{0}; }
  [[nodiscard]] std::uint16_t read_d() const { return 0; }
  void write_r(int port, std::uint8_t lines) {
    if (port == 2) {
      changed_ = changed_ || reply_ != turned(lines);
      reply_ = turned(lines);
    }
  }
  void write_d(std::uint16_t lines) {
    const auto used = static_cast<std::uint8_t>(lines & 3);
    changed_ = changed_ || lines_ != used;
    lines_ = used;
  }
  void tick() { ++cycles_; }

private:
  // The lines are crossed: bit 0 of one is bit 3 of the other.
  [[nodiscard]] static std::uint8_t turned(std::uint8_t lines) {
    return static_cast<std::uint8_t>((lines & 1) << 3 | (lines & 2) << 1 | (lines >> 1 & 2) | (lines >> 3 & 1));
  }
  bool take_change() {
    const bool changed = changed_;
    changed_ = false;
    return changed;
  }

  std::uint8_t order_ = 0;
  std::uint8_t reply_ = 0;
  std::uint8_t lines_ = 0; // D0 the loudspeaker, D1 the answer
  bool held_ = false;      // in reset
  bool changed_ = false;
  int ahead_ = 0; // of the game's processor, in machine cycles
  int cycles_ = 0;
  devices::Hmcs40<SoundProcessor> cpu_;
};

} // namespace vitrine::cores::vfdgames
