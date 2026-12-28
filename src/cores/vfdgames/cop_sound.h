// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_hmcs40.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The second processor as a part of its own.

#pragma once

#include "devices/cpu/cop400/cop400.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::vfdgames {

// The COP411 that makes the sounds of Entex's Turtles and Stargate. It reads an order on four lines and an answer on
// one, which is another pin in each game, and its D0 interrupts the game's processor. In Stargate it has the
// loudspeaker's resistors as well.
class CopSound {
public:
  static constexpr int kFull = 15; // the most that speaker() gives

  CopSound(std::vector<std::uint8_t> rom, int clock_hz, bool sets_loudness)
      : rom_(std::move(rom)), clock_hz_(clock_hz), sets_loudness_(sets_loudness),
        cpu_(Link{this}, devices::Cop400Model::Cop410) {
    cpu_.set_rom(rom_);
  }
  CopSound(const CopSound&) = delete;
  CopSound& operator=(const CopSound&) = delete;

  void power_on() {
    late_ = 0;
    for (std::uint8_t& digit : cpu_.ram()) {
      digit = 0;
    }
    cpu_.reset();
  }
  // What the game's processor puts on the lines.
  void put_order(std::uint8_t order, bool answer) {
    order_ = order;
    answer_ = answer;
  }
  // `periods` of the clock of the game's processor go by. Says whether an output changed.
  bool run(int periods, int clock_hz) {
    constexpr int kPeriods = 4; // to a cycle
    late_ += std::int64_t{periods} * clock_hz_;
    const std::int64_t cycle = std::int64_t{kPeriods} * clock_hz;
    if (late_ < cycle) {
      return false;
    }
    const int speaker_before = speaker();
    const bool asked_before = asks();
    while (late_ >= cycle) {
      late_ -= cycle;
      cpu_.step();
    }
    return speaker() != speaker_before || asks() != asked_before;
  }

  [[nodiscard]] bool asks() const { return (d_ & 1) == 0; }
  [[nodiscard]] int speaker() const { return cpu_.sk() ? 0 : sets_loudness_ ? (g_ & 7) | 8 : kFull; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return cpu_.ram(); }

  void sync_state(emu::StateArchive& archive) {
    cpu_.sync_state(archive);
    archive.section("cop sound", 1, [&] {
      archive.sync("order", order_);
      archive.sync("answer", answer_);
      archive.sync("d", d_);
      archive.sync("g", g_);
      archive.sync("late", late_);
    });
  }

private:
  struct Link {
    CopSound* sound;
    std::uint8_t g_in() { return !sound->sets_loudness_ && sound->answer_ ? 1 : 0; }
    std::uint8_t l_in() {
      return static_cast<std::uint8_t>(sound->order_ | (sound->sets_loudness_ && sound->answer_ ? 0x80 : 0));
    }
    std::uint8_t in_in() { return 0; }
    bool si() { return false; }
    void d_out(std::uint8_t value) { sound->d_ = value; }
    void g_out(std::uint8_t value) { sound->g_ = value; }
  };

  std::vector<std::uint8_t> rom_;
  int clock_hz_;
  bool sets_loudness_;
  std::uint8_t order_ = 0;
  bool answer_ = false;
  std::uint8_t d_ = 0;
  std::uint8_t g_ = 0;
  std::int64_t late_ = 0; // of the other processor, in periods of both clocks
  devices::Cop420<Link> cpu_;
};

} // namespace vitrine::cores::vfdgames
