// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Hitachi's SH7604: an SH-2 with its cache, two channels of DMA, a divider, timers and a serial line. Sega's 32X and
// Saturn have two each. See README.md for the timing and where it is from.

#pragma once

#include "common/least.h"
#include "devices/cpu/sh2/sh2_cache.h"
#include "devices/cpu/sh2/sh2_units.h"
#include "devices/cpu/sh2/sh_program.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace vitrine::devices {

// Link is called directly. The processor's bus is its own: `time` comes in as when the access could begin and is to be
// set to when it ends, waits for others on the bus included.
//   std::uint32_t sh2_read(Sh7604<Link>& cpu, std::uint32_t address, int bytes, std::int64_t& time);
//   void sh2_read_line(Sh7604<Link>& cpu, std::uint32_t address, std::span<std::uint32_t, 4> line, std::int64_t& time);
//   void sh2_write(Sh7604<Link>& cpu, std::uint32_t address, std::uint32_t value, int bytes, std::int64_t& time);
//   std::uint8_t sh2_vector(Sh7604<Link>& cpu, int level);   // of an interrupt, if the program wants it from outside
//   void sh2_transferred(Sh7604<Link>& cpu, int channel);    // DMA has done a unit that was asked for by a pin
//   void sh2_sent(Sh7604<Link>& cpu, std::uint8_t value);    // over the serial line
template <class Link>
class Sh7604 : public ShProgram<Sh7604<Link>, ShGeneration::Two> {
  using Program = ShProgram<Sh7604<Link>, ShGeneration::Two>;
  friend Program;
  friend class Sh7604Recompiler<Link>;

public:
  Sh7604(Link& link, bool slave) : link_(link), slave_(slave) {}

  [[nodiscard]] bool slave() const { return slave_; }
  [[nodiscard]] std::int64_t time() const { return time_; }
  // For a debugger, between two instructions
  [[nodiscard]] std::uint32_t next() const { return pc_; }
  void go_to(std::uint32_t address) {
    wake();
    if (address != pc_) {
      jump(address);
    }
  }
  void set_time(std::int64_t time) {
    wake();
    time_ = std::max(time_, time);
  }

  // ---- a program that waits ----
  // Most of a game's time its processors go round in a loop of a few instructions until an interrupt comes. A loop that
  // only reads its registers, its cache and the free timer's flags, and ends each round as it began, will go on like
  // that until something from outside or a unit inside stops it. The processor is set aside then: its time goes on,
  // always to where an instruction would have ended, and nothing is executed. What comes out is the same to the clock.
  // A delay that counts a register down (DT, BF) is passed over in the same way, up to its last round.
  void look_for_waiting(bool on) {
    wake();
    looks_ = on;
    anchor_ = kNowhere;
  }
  [[nodiscard]] bool waits() const { return waits_; }
  // As step() until time() is `end` or more. False: something comes before that, so that it has to be stepped after
  // all.
  bool wait_until(std::int64_t end);
  // Puts the program where time() says that it is. A machine does so before anyone looks at the registers.
  void wake();

  void power_on(std::int64_t time);
  // Reads where to start, and the stack.
  void reset(std::int64_t time);

  // One instruction, or one interrupt's beginning.
  void step();

  // The four lines that ask for an interrupt, 0 to 15.
  void set_interrupt(int level) {
    outside_level_ = static_cast<std::uint8_t>(level);
    settle_interrupts();
  }
  // The line that can't be masked goes down: between two instructions. It stops the DMA, too.
  void raise_nmi() {
    constexpr int kClocks = 8;
    constexpr std::uint8_t kVector = 11;
    wake();
    asleep_ = false;
    time_ += kClocks;
    raise(kVector, pc_);
    mask_ = 15;
    dma_operation_ |= 2;
    settle_dma();
  }
  void set_request(int channel, bool on) {
    channels_[static_cast<std::size_t>(channel)].asked = on;
    settle_dma();
  }
  void receive(std::uint8_t value) {
    serial_.receive(value);
    settle_interrupts();
  }
  void capture() {
    wake(); // the program may wait for just this
    anchor_ = kNowhere; // and its next round isn't like the last
    free_timer_.capture(time_);
    settle_interrupts();
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kOutside = 0x1FFFFFFF;
  static constexpr std::uint32_t kNowhere = 0xFFFFFFFF;
  static constexpr std::uint8_t kLevels = 64; // the vectors of the interrupts from outside
  using Program::asleep_;
  using Program::bad_slot_;
  using Program::gbr_;
  using Program::here_;
  using Program::kAddressError;
  using Program::kDmaAddressError;
  using Program::kIllegalSlot;
  using Program::kNone;
  using Program::kStack;
  using Program::late_;
  using Program::m_;
  using Program::mach_;
  using Program::macl_;
  using Program::mask_;
  using Program::need_index;
  using Program::need_of;
  using Program::pc_;
  using Program::pr_;
  using Program::q_;
  using Program::r_;
  using Program::shielded_;
  using Program::slot_;
  using Program::t_;
  using Program::vbr_;
  using typename Program::Need;

  // ---- memory ----
  template <int kBytes, bool kCode = false>
  std::uint32_t read(std::uint32_t address);
  template <int kBytes>
  void write(std::uint32_t address, std::uint32_t value);
  template <int kBytes>
  std::uint32_t read_outside(std::uint32_t address) {
    ++deeds_;
    finish_burst();
    return link_.sh2_read(*this, address & kOutside, kBytes, time_);
  }
  template <int kBytes>
  void write_outside(std::uint32_t address, std::uint32_t value) {
    finish_burst();
    // The program goes on while the bus writes, up to its next access.
    time_ = std::max(time_, written_);
    written_ = time_;
    link_.sh2_write(*this, address & kOutside, value, kBytes, written_);
  }
  int fill_line(std::uint32_t address) {
    ++deeds_;
    finish_burst();
    std::array<std::uint32_t, 4> line{};
    link_.sh2_read_line(*this, address & Sh2Cache::kLineMask, line, time_);
    return cache_.replace(address, line);
  }
  std::uint16_t fetch(std::uint32_t address) {
    if ((address & ~3U) != fetched_from_) {
      fetched_ = read<4, true>(address & ~3U);
      fetched_from_ = address & ~3U;
    }
    return static_cast<std::uint16_t>((address & 2) != 0 ? fetched_ : fetched_ >> 16);
  }

  // ---- the registers inside, from FFFFFE00h ----
  template <int kBytes>
  std::uint32_t read_inside(std::uint32_t address);
  template <int kBytes>
  void write_inside(std::uint32_t address, std::uint32_t value);
  std::uint8_t read_byte_register(std::uint32_t offset);
  void write_byte_register(std::uint32_t offset, std::uint8_t value);
  std::uint32_t read_long_register(std::uint32_t offset);
  void write_long_register(std::uint32_t offset, std::uint32_t value);

  // ---- DMA ----
  struct Channel {
    std::uint32_t source = 0;
    std::uint32_t target = 0;
    std::uint32_t count = 0;
    std::uint32_t control = 0;
    std::uint32_t vector = 0;
    std::uint8_t select = 0;
    bool asked = false;
    [[nodiscard]] bool automatic() const { return (control & 0x200) != 0; }
    [[nodiscard]] bool burst() const { return (control & 0x10) != 0; }
    [[nodiscard]] bool ready() const { return (control & 3) == 1 && (automatic() || (asked && (select & 3) == 0)); }
    [[nodiscard]] bool interrupt() const { return (control & 6) == 6; }
  };
  [[nodiscard]] int next_channel() const;
  void settle_dma() {
    const bool was = dma_on_;
    dma_on_ = next_channel() >= 0;
    if (dma_on_ && !was) {
      dma_time_ = std::max(dma_time_, time_);
    }
    find_attention();
  }
  void transfer(int index);
  void finish_burst() {
    if (!dma_on_ || moving_) {
      return;
    }
    // One that has begun keeps the bus between its units as well.
    for (int index = next_channel(); index >= 0 && channels_[static_cast<std::size_t>(index)].burst();
         index = next_channel()) {
      while (next_channel() == index) {
        transfer(index);
      }
      time_ = std::max(time_, dma_time_);
    }
  }

  // ---- interrupts, and what else comes by itself ----
  void settle_interrupts();
  void find_attention() {
    attention_ = least(free_timer_.due(), watchdog_.due(), serial_.due(), dma_on_ ? dma_time_ : kSh2Never);
  }
  void attend();
  void take_interrupt();
  void raise(std::uint8_t vector, std::uint32_t back);
  void push(std::uint32_t value) {
    r_[kStack] -= 4;
    write<4>(r_[kStack], value);
  }

  // ---- the program ----
  void execute_next();
  void look_at_loop();
  void set_aside();
  void prepare(std::uint32_t op, std::uint32_t need);
  void spend(ShCost cost);
  // Past the cache. The bus stays this processor's until it has written, which a link with others on the bus is told.
  [[nodiscard]] std::uint32_t read_locked(std::uint32_t address) {
    if constexpr (requires { link_.sh2_lock(*this); }) {
      finish_burst();
      link_.sh2_lock(*this);
    }
    return read_outside<1>(address);
  }
  void jump_now(std::uint32_t target) {
    constexpr int kMore = 2;
    time_ += kMore;
    jump(target);
  }
  void jump(std::uint32_t target) {
    back_ = target < pc_;
    branch_ = pc_ - 2;
    pc_ = target;
    fetched_from_ = kNowhere;
  }
  // With the instruction after it, which is executed first.
  void jump_late(std::uint32_t target);
  void multiplied(int clocks) { multiplier_ready_ = time_ + clocks; }

  Link& link_;
  const bool slave_;
  std::int64_t time_ = 0;
  std::int64_t attention_ = 0; // when something beside the program needs to be looked at
  std::int64_t written_ = 0;   // the end of the last write
  std::int64_t multiplier_ready_ = 0;

  bool fault_ = false; // an address that isn't even
  std::uint32_t fetched_ = 0;
  std::uint32_t fetched_from_ = kNowhere;

  // The recompiler's: when an instruction may not begin any more, and where a jump goes
  std::int64_t stop_ = 0;
  std::uint32_t jump_to_ = 0;
  void* recompiler_ = nullptr; // for what its code calls

  // The loop that the program may be in
  struct Round {
    std::array<std::uint32_t, 16> r{};
    std::uint32_t pr = 0, gbr = 0, vbr = 0, sr = 0, mach = 0, macl = 0;
    std::uint8_t late = 0;
    bool operator==(const Round&) const = default;
  };
  [[nodiscard]] Round round() const {
    return {r_, this->pr_, this->gbr_, vbr_, this->sr(), this->mach_, this->macl_, static_cast<std::uint8_t>(late_)};
  }
  static constexpr std::size_t kLongestRound = 512; // clocks
  static constexpr std::size_t kNoCounter = 16;
  [[nodiscard]] bool counts(const Round& before, const Round& now);
  bool looks_ = false;
  bool back_ = false; // the last instruction went to one before it
  bool waits_ = false;
  bool polls_ = false;              // the free timer's flags
  std::uint32_t deeds_ = 0;         // what a program did beside these
  std::uint32_t anchor_ = kNowhere; // where a round begins
  std::uint32_t inner_ = kNowhere;  // a loop inside it, that counts
  int differed_ = 0;                // rounds that didn't end as they began
  std::uint32_t anchor_deeds_ = 0;
  bool anchor_known_ = false; // the next two
  std::int64_t anchor_time_ = 0;
  Round anchor_round_{};
  std::int64_t began_ = 0;           // a round, while it waits
  std::int64_t last_ = 0;            // when it has to be executed again at the latest
  std::size_t counter_ = kNoCounter; // a register that each round adds the same to
  std::uint32_t each_round_ = 0;
  bool delay_ = false;       // it is counted down, and the loop ends with it
  std::uint32_t branch_ = 0; // back, and
  std::uint32_t end_ = 0;    // the last instruction of a loop that counts
  std::size_t period_ = 0;
  std::array<std::uint16_t, kLongestRound + 1> ends_{}; // the first end of an instruction from each clock of a round on

  Sh2Cache cache_;
  Sh2Divider divider_;
  Sh2FreeTimer free_timer_;
  Sh2Watchdog watchdog_;
  Sh2Serial serial_;

  std::array<Channel, 2> channels_{};
  std::uint32_t dma_operation_ = 0;
  std::int64_t dma_time_ = 0;
  bool dma_on_ = false;
  bool moving_ = false; // the DMA has the bus
  std::uint8_t last_channel_ = 1;

  std::uint8_t outside_level_ = 0;
  std::uint8_t level_ = 0; // of the most urgent
  std::uint8_t vector_ = 0;
  bool own_vector_ = false; // from a unit inside
  std::uint16_t own_levels_a_ = 0;
  std::uint16_t own_levels_b_ = 0;
  std::uint16_t interrupt_control_ = 0;
  std::array<std::uint8_t, 6> vectors_{}; // FFFFFE62h: the serial line's four, then the free timer's two
  std::uint8_t overflow_vector_ = 0;
  std::array<std::uint8_t, 2> watchdog_vectors_{};
  std::uint8_t standby_ = 0;
  std::array<std::uint32_t, 8> bus_control_{}; // FFFFFFE0h
  std::array<std::uint32_t, 16> breaks_{};     // FFFFFF40h, kept only
};

} // namespace vitrine::devices

#include "devices/cpu/sh2/sh7604.inl"
