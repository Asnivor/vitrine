// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scu/scu.cpp, include/ymir/hw/scu/*
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/soc/saturn_scu/scu_dsp.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace vitrine::devices {

// The Saturn's System Control Unit: the bridge between the SH-2s' bus, the cartridge's and the video and sound chips'.
// It collects the interrupts, moves data on three levels, has two timers and a processor for geometry. Times are the
// SH-2s' clocks. See README.md. The Link, called directly:
//   std::uint32_t scu_read(std::uint32_t address, int bytes);
//   void scu_write(std::uint32_t address, std::uint32_t value, int bytes);
//   void scu_interrupt(int level, std::uint8_t vector);   // of the first SH-2; level 0 takes it back
template <class Link>
class SaturnScu {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  // As the status register has them.
  enum Source : std::uint8_t {
    kVblankIn = 0,
    kVblankOut = 1,
    kHblankIn = 2,
    kTimer0 = 3,
    kTimer1 = 4,
    kDspEnd = 5,
    kSound = 6,
    kManager = 7,
    kPad = 8,
    kLevel0End = 11, // and downwards for the two others
    kIllegal = 12,
    kSpritesEnd = 13,
    kDisc = 16, // the first of the cartridge bus's
  };

  explicit SaturnScu(Link& link) : link_(link) {}

  void power_on() {
    dsp_.power_on();
    reset(true);
  }
  void reset(bool hard);

  // 32 bits at 25FE0000h and on. `mask`: which of them the processor writes.
  std::uint32_t read(std::uint32_t offset, std::int64_t now);
  void write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask, std::int64_t now);

  void run_to(std::int64_t now);
  [[nodiscard]] std::int64_t next_event() const { return std::min(timer1_due_, active_ >= 0 ? busy_until_ : kNever); }
  [[nodiscard]] bool dsp_running() const { return dsp_.running(); }
  // Until then a transfer has the buses.
  [[nodiscard]] std::int64_t busy_until() const { return active_ >= 0 ? busy_until_ : 0; }

  void raise(Source source, std::int64_t now);
  void drop(Source source) { status_ &= ~(1U << source); }
  void hblank(std::int64_t now);
  void vblank(bool begins, std::int64_t now);
  // The first SH-2 has taken what was asked for.
  void acknowledge();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kReach = 0x7FFFFFF;
  static constexpr std::uint32_t kAllMasked = 0xBFFF;
  static constexpr std::uint32_t kOutsideMasked = 0x8000;
  static constexpr int kAtOnce = 7;

  struct Channel {
    std::uint32_t source = 0, target = 0, count = 0;
    std::uint32_t steps = 0x101, mode = 7;
    bool enabled = false;
    bool wanted = false;
    [[nodiscard]] std::uint32_t source_step() const { return (steps >> 8 & 1) * 4; }
    [[nodiscard]] std::uint32_t target_step() const { return 1U << (steps & 7) & ~1U; }
    [[nodiscard]] bool indirect() const { return (mode >> 24 & 1) != 0; }
  };
  // One stretch of a transfer. What is read passes through a buffer of a long word.
  struct Stretch {
    std::uint32_t source = 0, target = 0, count = 0;
  };
  struct Reader;

  void trigger(int factor, std::int64_t now);
  void start_next(std::int64_t now);
  bool move(const Channel& channel, Stretch& stretch);
  void move_to_wide(const Channel& channel, Stretch& stretch);
  void move_to_narrow(const Channel& channel, Stretch& stretch);
  static int access_clocks(std::uint32_t address, int bytes);
  void put(std::uint32_t address, std::uint32_t value, int bytes) {
    write_clocks_ += access_clocks(address, bytes);
    address &= kReach;
    if (address >= 0x5C00000 && address < 0x5D80000 && !vdp1_takes(address)) {
      return;
    }
    link_.scu_write(address, value, bytes);
  }
  // The VDP1's registers miss most of what a transfer writes to them in a row: from the third on none takes anything
  // after the first, the first two take every other one. A transfer of GunBlaze-S runs on into them from the frame
  // buffer. As Mednafen has it.
  bool vdp1_takes(std::uint32_t address) {
    if (address < 0x5D00000) {
      register_writes_ = 0;
      return true;
    }
    const int before = register_writes_++;
    return before == 0 || (address < 0x5D00004 && (before & 1) == 0);
  }
  void offer_interrupt();
  void check_timer0(std::int64_t now) {
    if ((timer_mode_ & 1) != 0 && lines_ == compare_) {
      raise(kTimer0, now);
    }
  }

  Link& link_;
  ScuDsp dsp_;
  std::int64_t dsp_time_ = 0;

  std::array<Channel, 3> channels_{};
  std::int8_t active_ = -1;
  bool illegal_ = false; // how the active one ends
  std::int64_t busy_until_ = 0;
  std::int64_t read_clocks_ = 0, write_clocks_ = 0; // of the transfer in hand
  int register_writes_ = 0;                         // to the VDP1's, in a row in this stretch

  std::uint32_t status_ = 0, mask_ = kAllMasked;
  std::uint16_t unacknowledged_ = 0; // of the cartridge bus's
  bool offered_ = false;

  std::uint16_t lines_ = 0, compare_ = 0, reload_ = 0, timer_mode_ = 0;
  std::int64_t timer1_due_ = kNever;
  bool larger_ = false; // the size of the memory chips
};

} // namespace vitrine::devices

#include "devices/soc/saturn_scu/scu.inl"
