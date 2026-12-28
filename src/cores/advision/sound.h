// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Dan Boris, hap
// Derived from: MAME @ db241df3f0 src/mame/entex/advision.cpp (the sound processor's pins)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The processor as a part of its own.

#pragma once

#include "devices/cpu/cop400/cop400.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::advision {

// The COP411L that makes the sounds. It reads an order on L0 to L3; G0 is the loudspeaker and D0 makes it quieter.
class Sound {
public:
  static constexpr int kClockHz = 200'000; // by its resistor and capacitor
  static constexpr int kPeriods = 4;       // to a cycle
  static constexpr int kFull = 2;          // the most that level() gives

  explicit Sound(std::vector<std::uint8_t> rom) : rom_(std::move(rom)), cpu_(Link{this}, devices::Cop400Model::Cop410) {
    cpu_.set_rom(rom_);
  }
  Sound(const Sound&) = delete;
  Sound& operator=(const Sound&) = delete;

  void power_on() {
    for (std::uint8_t& digit : cpu_.ram()) {
      digit = 0;
    }
    order_ = 0;
    set_reset(true);
  }
  void set_reset(bool held) {
    if (held) {
      cpu_.reset();
    }
    held_ = held;
  }
  void put_order(std::uint8_t order) { order_ = order; }
  void cycle() {
    if (!held_) {
      cpu_.step();
    }
  }

  [[nodiscard]] int level() const { return (g_ & 1) == 0 ? 0 : (d_ & 1) != 0 ? kFull / 2 : kFull; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return cpu_.ram(); }

  void sync_state(emu::StateArchive& archive) {
    cpu_.sync_state(archive);
    archive.section("sound", 1, [&] {
      archive.sync("order", order_);
      archive.sync("held", held_);
      archive.sync("d", d_);
      archive.sync("g", g_);
    });
  }

private:
  struct Link {
    Sound* sound;
    std::uint8_t g_in() { return 0x0F; }
    std::uint8_t l_in() { return static_cast<std::uint8_t>(0xF0 | sound->order_); }
    std::uint8_t in_in() { return 0; }
    bool si() { return false; }
    void d_out(std::uint8_t value) { sound->d_ = value; }
    void g_out(std::uint8_t value) { sound->g_ = value; }
  };

  std::vector<std::uint8_t> rom_;
  std::uint8_t order_ = 0;
  bool held_ = true;
  std::uint8_t d_ = 0;
  std::uint8_t g_ = 0;
  devices::Cop420<Link> cpu_;
};

} // namespace vitrine::cores::advision
