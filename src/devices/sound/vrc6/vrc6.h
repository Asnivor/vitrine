// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The sound of Konami's VRC6: two pulse voices with eight widths, and a sawtooth. Clocked with the Famicom's processor.
class Vrc6 {
public:
  void reset() { *this = Vrc6{}; }

  // `voice` 0 and 1 are the pulses, 2 the sawtooth; `reg` 0 to 2. Voice 0's fourth is the common control.
  void write(unsigned voice, unsigned reg, std::uint8_t value) {
    if (reg == 3) {
      if (voice == 0) {
        halted_ = (value & 1) != 0;
        shift_ = (value & 4) != 0 ? 8 : (value & 2) != 0 ? 4 : 0;
      }
      return;
    }
    Voice& its = voices_[voice];
    its.reg[reg] = value;
    if (reg == 2 && (value & 0x80) == 0) {
      its.step = 0;
      sum_ = 0;
    }
  }

  void tick() {
    if (halted_) {
      return;
    }
    for (Voice& voice : voices_) {
      if ((voice.reg[2] & 0x80) == 0) {
        continue;
      }
      if (voice.left != 0) {
        --voice.left;
        continue;
      }
      voice.left = static_cast<std::uint16_t>(((voice.reg[2] & 15U) << 8 | voice.reg[1]) >> shift_);
      if (&voice != &voices_[2]) {
        voice.step = (voice.step + 1) & 15;
      } else {
        step_saw(voice);
      }
    }
  }

  // Of 61 at most.
  [[nodiscard]] int level() const {
    int sum = sum_ >> 3;
    for (std::size_t index = 0; index < 2; ++index) {
      const Voice& voice = voices_[index];
      const bool always = (voice.reg[0] & 0x80) != 0;
      if ((voice.reg[2] & 0x80) != 0 && (always || voice.step <= (voice.reg[0] >> 4 & 7))) {
        sum += voice.reg[0] & 15;
      }
    }
    return sum;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("vrc6", 1, [&] {
      for (Voice& voice : voices_) {
        archive.section("voice", 1, [&] {
          archive.sync_array("reg", std::span(voice.reg));
          archive.sync("left", voice.left);
          archive.sync("step", voice.step);
        });
      }
      archive.sync("sum", sum_);
      archive.sync("halted", halted_);
      archive.sync("shift", shift_);
    });
    shift_ &= 15;
  }

private:
  struct Voice {
    std::array<std::uint8_t, 3> reg{};
    std::uint16_t left = 0;
    std::uint8_t step = 0;
  };

  // The rate is added on every second of fourteen steps, and then the sum begins anew.
  void step_saw(Voice& voice) {
    constexpr std::uint8_t kSteps = 14;
    ++voice.step;
    if (voice.step >= kSteps) {
      voice.step = 0;
      sum_ = 0;
    } else if ((voice.step & 1) == 0) {
      sum_ = static_cast<std::uint8_t>(sum_ + (voice.reg[0] & 0x3F));
    }
  }

  std::array<Voice, 3> voices_{};
  std::uint8_t sum_ = 0;
  bool halted_ = false;
  std::uint8_t shift_ = 0;
};

} // namespace vitrine::devices
