// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Hitachi's SH7604: an SH-2 with its cache, two channels of DMA, a divider, timers and a serial line. Sega's 32X and
// Saturn have two each. See README.md for the timing and where it is from.

#pragma once

#include "devices/cpu/sh2/sh2_cache.h"
#include "devices/cpu/sh2/sh2_units.h"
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
class Sh7604 {
public:
  Sh7604(Link& link, bool slave) : link_(link), slave_(slave) {}

  [[nodiscard]] bool slave() const { return slave_; }
  [[nodiscard]] std::int64_t time() const { return time_; }
  void set_time(std::int64_t time) { time_ = std::max(time_, time); }
  [[nodiscard]] std::uint32_t pc() const { return pc_; }
  [[nodiscard]] std::uint32_t reg(std::size_t index) const { return r_[index]; }
  [[nodiscard]] std::uint32_t status() const { return sr(); }
  [[nodiscard]] bool asleep() const { return asleep_; }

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
  void set_request(int channel, bool on) {
    channels_[static_cast<std::size_t>(channel)].asked = on;
    settle_dma();
  }
  void receive(std::uint8_t value) {
    serial_.receive(value);
    settle_interrupts();
  }
  void capture() {
    free_timer_.capture(time_);
    settle_interrupts();
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kOutside = 0x1FFFFFFF;
  static constexpr std::uint32_t kNowhere = 0xFFFFFFFF;
  static constexpr std::uint8_t kNone = 0xFF;
  static constexpr std::size_t kStack = 15;
  enum Vector : std::uint8_t { kIllegal = 4, kIllegalSlot = 6, kAddressError = 9, kDmaAddressError = 10, kLevels = 64 };

  // ---- what an instruction needs, for the pipeline ----
  enum Need : std::uint8_t {
    kReadsN = 1,
    kReadsM = 2,
    kReads0 = 4,
    kMemory = 8,
    kResult = 16,     // of the multiplier
    kMultiplies = 32, // starts it
  };
  static constexpr std::size_t kNeeds = 0x1000;
  // All but two groups say what they are with the first and the last four bits, or the last eight.
  static constexpr std::size_t need_index(std::uint32_t op) {
    const std::uint32_t group = op >> 12;
    return group << 8 | (group == 8 || group == 12 ? op >> 8 & 15 : op & 0xFF);
  }
  static constexpr std::uint8_t need_of(std::uint32_t index);
  static constexpr std::array<std::uint8_t, kNeeds> make_needs() {
    std::array<std::uint8_t, kNeeds> needs{};
    for (std::uint32_t index = 0; index < kNeeds; ++index) {
      needs[index] = need_of(index);
    }
    return needs;
  }

  // ---- memory ----
  template <int kBytes, bool kCode = false>
  std::uint32_t read(std::uint32_t address);
  template <int kBytes>
  void write(std::uint32_t address, std::uint32_t value);
  template <int kBytes>
  std::uint32_t read_outside(std::uint32_t address) {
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
    for (int index = next_channel();
         index >= 0 && channels_[static_cast<std::size_t>(index)].burst() && dma_time_ <= time_;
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
    attention_ = std::min({free_timer_.due(), watchdog_.due(), serial_.due(), dma_on_ ? dma_time_ : kSh2Never});
  }
  void attend();
  void take_interrupt();
  void raise(std::uint8_t vector, std::uint32_t back);
  void push(std::uint32_t value) {
    r_[kStack] -= 4;
    write<4>(r_[kStack], value);
  }

  // ---- the program ----
  void execute(std::uint32_t op);
  void execute_0(std::uint32_t op);
  void execute_2(std::uint32_t op);
  void execute_3(std::uint32_t op);
  void execute_4(std::uint32_t op);
  void execute_6(std::uint32_t op);
  void execute_8(std::uint32_t op);
  void execute_c(std::uint32_t op);
  void execute_control(std::uint32_t op);
  void illegal();
  void jump(std::uint32_t target) {
    pc_ = target;
    fetched_from_ = kNowhere;
  }
  // With the instruction after it, which is executed first.
  void jump_late(std::uint32_t target);
  [[nodiscard]] bool in_slot() {
    if (!slot_) {
      return false;
    }
    bad_slot_ = true;
    return true;
  }

  [[nodiscard]] std::uint32_t sr() const {
    return (m_ ? 0x200U : 0U) | (q_ ? 0x100U : 0U) | static_cast<std::uint32_t>(mask_) << 4 | (s_ ? 2U : 0U) |
           (t_ ? 1U : 0U);
  }
  void set_sr(std::uint32_t value) {
    m_ = (value & 0x200) != 0;
    q_ = (value & 0x100) != 0;
    mask_ = static_cast<std::uint8_t>(value >> 4 & 15);
    s_ = (value & 2) != 0;
    t_ = (value & 1) != 0;
  }
  [[nodiscard]] std::int64_t sum() const { return static_cast<std::int64_t>(std::uint64_t{mach_} << 32 | macl_); }
  void set_sum(std::int64_t value) {
    mach_ = static_cast<std::uint32_t>(static_cast<std::uint64_t>(value) >> 32);
    macl_ = static_cast<std::uint32_t>(value);
  }
  void multiplied(int clocks) { multiplier_ready_ = time_ + clocks; }
  void loaded(std::size_t index, std::uint32_t value) {
    r_[index] = value;
    late_ = static_cast<std::uint8_t>(index);
  }

  static constexpr std::uint32_t signed_byte(std::uint32_t value) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int8_t>(value)));
  }
  static constexpr std::uint32_t signed_word(std::uint32_t value) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(value)));
  }

  Link& link_;
  const bool slave_;
  std::int64_t time_ = 0;
  std::int64_t attention_ = 0; // when something beside the program needs to be looked at
  std::int64_t written_ = 0;   // the end of the last write
  std::int64_t multiplier_ready_ = 0;

  std::array<std::uint32_t, 16> r_{};
  std::uint32_t pc_ = 0;   // of the next instruction
  std::uint32_t here_ = 0; // what a program's addresses near itself count from
  std::uint32_t pr_ = 0;
  std::uint32_t gbr_ = 0;
  std::uint32_t vbr_ = 0;
  std::uint32_t mach_ = 0;
  std::uint32_t macl_ = 0;
  std::uint8_t mask_ = 15;
  bool t_ = false;
  bool s_ = false;
  bool q_ = false;
  bool m_ = false;
  std::uint8_t late_ = kNone; // the register that the last instruction loads
  bool shielded_ = false;     // no interrupt after this instruction
  bool asleep_ = false;
  bool fault_ = false;    // an address that isn't even
  bool slot_ = false;     // within jump_late()
  bool bad_slot_ = false; // a jump there
  std::uint32_t fetched_ = 0;
  std::uint32_t fetched_from_ = kNowhere;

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
