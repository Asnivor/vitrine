// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include "cores/psx/timers.h"

#include <array>
#include <bit>
#include <cstdint>

namespace vitrine::cores::psx {

// PlayStation DMA, from psx-spx DMA Channels. The board calls step at a bus
// arbitration point. It moves at most one word and returns the bus occupancy
// in CPU clocks, or zero when the CPU can use the bus.
class Dma {
public:
  void sync_state(emu::StateArchive& archive);
  enum Channel : unsigned { kMdecIn, kMdecOut, kGpu, kCdrom, kSpu, kPio, kOtc };
  enum Port : unsigned { kAddress = 0, kBlock = 4, kControl = 8, kPriority = 0x70, kInterrupt = 0x74 };
  Dma();
  bool active() const { return on_ != 0; }
  bool draws_or_decodes() const { // nothing is on but the GPU, the MDEC and the ordering table
    return (on_ & ~(1u << kGpu | 1u << kOtc | 1u << kMdecIn | 1u << kMdecOut)) == 0;
  }
  bool leaves_drive_alone() const { return (on_ & (1u << kCdrom | 1u << kPio)) == 0; }
  bool sounds() const { return (on_ & 1u << kSpu) != 0; }
  std::uint64_t next(std::uint64_t now) const; // when a channel that is on may go on after its pause, or never
  bool cd_burst(bool request) const {
    const auto& cd = channels_[kCdrom];
    return (priority_ & (8u << (4 * kCdrom))) != 0 && cd.mode() == kBurst &&
           (cd.control & (kBusy | kChop | kPause)) == kBusy &&
           (cd.words != 0 || (cd.control & kTrigger) != 0 || (request && !cd.output()));
  }
  std::uint32_t read(unsigned offset) const;
  void write(unsigned offset, std::uint32_t value, std::uint32_t mask, Interrupts& interrupts);
  template <class Bus> unsigned step(Bus& bus, std::uint64_t now, Interrupts& interrupts);

private:
  enum Mode : unsigned { kBurst, kSlice, kList, kReserved };
  static constexpr unsigned kBusy = 1u << 24, kTrigger = 1u << 28, kPause = 1u << 29;
  static constexpr unsigned kEnd = 0xffffff, kChop = 0x100;

  struct Transfer {
    std::uint32_t address = 0, block = 0, control = 0;
    std::uint32_t cursor = 0, next = 0;
    unsigned words = 0, window = 0;
    std::uint64_t resume = 0;

    unsigned mode() const { return (control >> 9) & 3; }
    bool output() const { return (control & 1) != 0; }
  };

  void find_on();
  void update_irq(Interrupts& interrupts);
  void complete(unsigned index, bool done, Interrupts& interrupts);
  void advance(unsigned index, std::uint64_t end, Interrupts& interrupts);
  std::array<Transfer, 7> channels_{};
  std::uint32_t priority_ = 0x07654321, interrupt_ = 0;
  unsigned on_ = 0; // the channels that are busy, a bit each; found from their control words
};

} // namespace vitrine::cores::psx

#include "cores/psx/dma.inl"
