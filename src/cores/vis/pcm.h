// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/trs/vis.cpp (vis_audio_device), copyright-holders Carl

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::vis {

// The VIS's recorded sound at ports 220h to 22Fh: samples by DMA, and two mixer chips of four channels with 64 levels
// each, half a decibel apart (Fujitsu MB87077 by the photograph of the developer's card).
class Pcm {
public:
  static constexpr std::int64_t kNever = INT64_MAX;

  // `period` is a 44100th of a second in the machine's ticks.
  explicit Pcm(std::int64_t period) : period_(period) {}

  void reset();
  std::uint8_t read(int port);
  void write(int port, std::uint8_t value, std::int64_t time);
  void dma_write(std::uint16_t value);

  [[nodiscard]] std::int64_t next_event() const { return event_; }
  // The next sample goes out: call it at next_event().
  void step();

  [[nodiscard]] bool interrupt() const { return interrupt_; }
  [[nodiscard]] bool data_request() const { return running() && words_ < words_wanted(); }
  // Left and right, after the mixer.
  [[nodiscard]] std::array<int, 2> output() const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint8_t level = 0;
    bool on = false;
  };
  struct Mixer {
    std::array<Channel, 4> channels{};
    std::uint8_t control = 0;
  };

  [[nodiscard]] bool running() const { return (mode_ & 0x10) != 0; }
  [[nodiscard]] bool wide() const { return (mode_ & 0x08) != 0; }
  [[nodiscard]] bool mono() const { return (mode_ & 0x80) != 0; }
  [[nodiscard]] int words_wanted() const { return wide() ? 2 : 1; }

  std::int64_t period_;
  std::int64_t event_ = kNever;
  std::array<Mixer, 2> mixers_{};
  std::uint8_t mode_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t source_ = 0;
  std::uint16_t count_ = 0; // words until the interrupt
  std::uint16_t done_ = 0;
  std::array<std::uint16_t, 2> samples_{};
  int words_ = 0;
  int place_ = 0; // of the next sample, in bytes
  int left_ = 0;
  int right_ = 0;
  bool interrupt_ = false;
};

} // namespace vitrine::cores::vis
