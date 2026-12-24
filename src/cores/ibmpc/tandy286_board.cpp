// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/tandy286_board.h"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

// From the 1000 TX's and TL's Technical Reference Manuals: "four wait states are inserted in all 8-bit memory and I/O
// cycles" at 8 MHz, two at 4 MHz, and one in the 16-bit cycles of the board's own memory at either.
constexpr int kNarrowWaits = 4;
constexpr int kSlowNarrowWaits = 2;
constexpr int kWideVideo = 0x20; // of FFE8h
constexpr int kDmaClock = 2;     // the controller has half the processor's clock
constexpr int kMostDmaClocks = 1000;
// The sound chip holds the processor for 32 of its clocks while it takes a byte (SN76496 data sheet, READY).
constexpr std::int64_t kToneWait = 32 * SoundCards::kSoundTicks;
// The memory is refreshed by the board and not by DMA. How long that holds the processor isn't in the manuals: these
// are fitted to TOPBENCH's figures of a real TX and a real TL (docs/ibmpc.md, section 10), with the PC's time between
// two.
constexpr std::int64_t kRefreshPeriod = 15 * kMicrosecond;
constexpr std::int64_t kTxRefresh = 13 * kProcessor8;
constexpr std::int64_t kTlRefresh = 20 * kProcessor8;

} // namespace

void Tandy286Board::reset(std::int64_t time, bool cold) {
  if (cold) {
    clear_memory();
  }
  stall_ = 0;
  refresh_event_ = time + kRefreshPeriod;
  Board::reset(time);
}

void Tandy286Board::run_events(std::int64_t time) {
  Board::run_events(time);
  if (refresh_event_ <= time) {
    run_refresh();
  }
  if (dma_.active()) {
    run_dma();
    schedule();
  }
}

// The controller takes the bus between two instructions, and the processor waits for it.
void Tandy286Board::run_dma() {
  int clocks = 0;
  while (dma_.active() && clocks < kMostDmaClocks) {
    dma_.set_hlda(dma_.hrq());
    dma_.clock(static_cast<Board&>(*this));
    after_dma_clock();
    ++clocks;
    if (!dma_.hrq()) {
      break;
    }
  }
  dma_.set_hlda(false);
  stall_ += clocks * kDmaClock;
}

// The timer has an event more often than this, so the refreshes need none of their own.
void Tandy286Board::run_refresh() {
  const std::int64_t held = config_.model == Model::kTandy1000Tx ? kTxRefresh : kTlRefresh;
  do {
    refresh_event_ += kRefreshPeriod;
    stall_ += static_cast<int>(held / processor_ticks_);
  } while (refresh_event_ <= now_);
}

bool Tandy286Board::take_processor_reset() {
  const bool reset = reset_requested_;
  reset_requested_ = false;
  return reset;
}

bool Tandy286Board::take_map_change() {
  const bool changed = map_changed_;
  map_changed_ = false;
  return changed;
}

int Tandy286Board::take_stall() {
  const int clocks = stall_;
  stall_ = 0;
  return clocks;
}

const std::uint8_t* Tandy286Board::read_page(std::uint32_t address) const {
  const std::uint32_t page = wrapped(address) >> kPageBits;
  return shared_pages_[page] ? nullptr : read_pages_[page];
}

std::uint8_t* Tandy286Board::write_page(std::uint32_t address) const {
  const std::uint32_t page = wrapped(address) >> kPageBits;
  return shared_pages_[page] ? nullptr : write_pages_[page];
}

bool Tandy286Board::narrow(std::uint32_t address) const {
  address = wrapped(address);
  if (!shared_pages_[address >> kPageBits]) {
    return false;
  }
  return (system_controls_[0] & kWideVideo) == 0 || !later_tandy();
}

int Tandy286Board::slow_waits(std::uint32_t address, std::int64_t time) const {
  address = wrapped(address);
  const bool half = narrow(address);
  if (!half && (address & 1) != 0) {
    return 0; // it comes with the byte before it
  }
  const int own = half ? slot_waits(false) : memory_waits();
  // On the display's side, its turn among the display's own accesses, which the waits it has anyway are part of.
  return shared_pages_[address >> kPageBits] ? std::max(own, shared_wait(address, time, false)) : own;
}

int Tandy286Board::slot_waits(bool) const { return processor_ticks_ == kProcessor8 ? kNarrowWaits : kSlowNarrowWaits; }

void Tandy286Board::write_port(std::uint16_t port, std::uint8_t value, std::int64_t time) {
  Board::write_port(port, value, time);
  const int last = later_tandy() ? 0xC3 : 0xC7;
  if ((port & 0x3FF) >= 0xC0 && (port & 0x3FF) <= last) {
    stall_ += static_cast<int>(kToneWait / processor_ticks_);
  }
}

void Tandy286Board::sync_state(emu::StateArchive& archive) {
  Board::sync_state(archive);
  archive.section("tandy286", 2, [&] {
    archive.sync("stall", stall_);
    archive.sync("refresh_event", refresh_event_);
  });
}

} // namespace vitrine::cores::ibmpc
