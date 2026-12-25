// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/tms5220/tms5220.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace vitrine::cores::ti99 {

// TI's Speech Synthesizer: a CD2501E (a TMS5200) at 640 kHz with 32K of words in two ROMs on a serial bus. It hangs on
// the 99/4A's side, and on a card in the expansion box for the Geneve. Without both ROMs there is none.
class SpeechUnit {
public:
  SpeechUnit(int cpu_hz, const emu::CoreCreateParams& params, const std::string& firmware) : cpu_hz_(cpu_hz) {
    if (!params.firmware) {
      return;
    }
    constexpr std::size_t kRomBytes = 16384;
    auto first = params.firmware(firmware + "1");
    const auto second = params.firmware(firmware + "2");
    if (first && second && first->size() == kRomBytes && second->size() == kRomBytes) {
      first->insert(first->end(), second->begin(), second->end());
      chip_.emplace(std::move(*first), devices::Tms5220::Variant::kTms5200);
      chip_->set_lines(kIdle);
    }
  }

  [[nodiscard]] bool fitted() const { return chip_.has_value(); }

  void reset() {
    if (chip_) {
      chip_->reset();
      chip_->set_lines(kIdle);
    }
  }
  void restart_clock(std::int64_t cycle) {
    clock_ = cycle * kHz / cpu_hz_;
    level_ = 0;
  }

  // Speaks up to a cycle of the processor; `frame` is the one at which the synth's frame began.
  void run_to(std::int64_t cycle, devices::StereoSynth& synth, std::int64_t frame) {
    if (!chip_) {
      return;
    }
    const std::int64_t end = cycle * kHz / cpu_hz_;
    while (clock_ < end) {
      ++clock_;
      chip_->io_clock();
      if (clock_ % devices::Tms5220::kClockDivider == 0) {
        const int level = chip_->sample() / 2;
        const std::int64_t at = clock_ * cpu_hz_ / kHz - frame;
        synth.add_delta(static_cast<std::uint32_t>(at), level - level_, level - level_);
        level_ = level;
      }
    }
  }

  // An access, after run_to() to its cycle. `wait` lets some time pass and speaks up to then: the unit holds the
  // processor while it is busy.
  template <typename Wait> std::uint8_t access(bool writing, std::uint8_t data, Wait wait) {
    if (!chip_) {
      return 0;
    }
    chip_->set_lines(writing ? kWriting : kReading);
    if (writing) {
      chip_->data_w(data);
    }
    while (chip_->io_pending()) {
      wait();
    }
    const std::uint8_t result = chip_->status_r();
    chip_->set_lines(kIdle);
    return result;
  }

  void sync_state(emu::StateArchive& archive) {
    if (chip_) {
      archive.section("speech", 1, [&] {
        archive.sync("clock", clock_);
        archive.sync("level", level_);
        chip_->sync_state(archive);
      });
    }
  }

private:
  static constexpr int kHz = 640000;
  // The chip's /RS and /WS.
  static constexpr int kReading = 1;
  static constexpr int kWriting = 2;
  static constexpr int kIdle = 3;

  int cpu_hz_;
  std::optional<devices::Tms5220> chip_;
  std::int64_t clock_ = 0;
  int level_ = 0;
};

} // namespace vitrine::cores::ti99
