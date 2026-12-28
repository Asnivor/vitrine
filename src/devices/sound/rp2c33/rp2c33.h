// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/sound/rp2c33_snd.cpp, copyright-holders cam900, Brad Smith, Brezza

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The sound in Ricoh's RP2C33, the chip of the Famicom's Disk System: one voice that plays a wave of 64 steps, whose
// pitch a second table bends. Clocked with the Famicom's processor.
class Rp2c33Sound {
public:
  static constexpr int kMost = 2016; // of level()

  void reset() { *this = Rp2c33Sound{}; }

  // `address` as the processor has it, 4040h to 4092h.
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read(std::uint16_t address, std::uint8_t open) const;
  void tick() {
    if (envelopes_run_ && !halted_ && envelope_speed_ != 0) {
      volume_.tick(envelope_speed_);
      bend_.tick(envelope_speed_);
    }
    if (!table_halted_) {
      table_part_ += table_pitch_;
      if (table_part_ >= kWhole) {
        table_part_ -= kWhole;
        step_table();
      }
    }
    if (!halted_ && !writing_) {
      part_ += static_cast<std::uint32_t>(std::max(static_cast<int>(pitch_) + bent_, 0));
      step_ = static_cast<std::uint8_t>((step_ + part_ / kWhole) % wave_.size());
      part_ %= kWhole;
    }
    if (++filter_part_ == kFilterCycles) {
      filter_part_ = 0;
      filter();
    }
  }
  // After the console's filter.
  [[nodiscard]] int level() const { return filtered_ / kFine; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kWhole = 0x10000;
  static constexpr std::uint8_t kLoudest = 32;
  static constexpr int kFine = 256;
  static constexpr std::uint8_t kFilterCycles = 16;

  // A gain, set or moving up or down by itself.
  struct Envelope {
    bool still = true;
    bool up = false;
    std::uint8_t speed = 0;
    std::uint8_t gain = 0;
    std::uint32_t part = 0;

    void write(std::uint8_t value) {
      still = (value & 0x80) != 0;
      up = (value & 0x40) != 0;
      speed = value & 0x3F;
      part = 0;
      if (still) {
        gain = speed;
      }
    }
    void tick(std::uint32_t common) {
      constexpr std::uint32_t kEach = 8;
      if (still || ++part < kEach * (common + 1) * (speed + 1U)) {
        return;
      }
      part = 0;
      if (up && gain < kLoudest) {
        ++gain;
      } else if (!up && gain > 0) {
        --gain;
      }
    }
  };

  void step_table();
  void bend();
  void filter();

  std::array<std::uint8_t, 64> wave_{};
  std::array<std::uint8_t, 32> table_{};
  Envelope volume_;
  Envelope bend_;
  std::uint16_t pitch_ = 0;
  std::uint16_t table_pitch_ = 0;
  bool halted_ = true;
  bool envelopes_run_ = false;
  bool table_halted_ = true;
  bool writing_ = false; // the wave: the voice holds its level
  std::uint8_t master_ = 0;
  std::uint8_t envelope_speed_ = 0;
  std::uint32_t part_ = 0;
  std::uint8_t step_ = 0;
  std::uint32_t table_part_ = 0;
  std::uint8_t table_step_ = 0; // of 64: each entry counts twice
  std::int32_t sweep_ = 0;      // seven bits with a sign
  std::int32_t bent_ = 0;       // what it adds to the pitch
  std::uint8_t filter_part_ = 0;
  std::int32_t held_ = 0;
  std::int32_t filtered_ = 0;
};

} // namespace vitrine::devices
