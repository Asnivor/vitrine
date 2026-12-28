// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/evo/tsconf_dma.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::cores::tsconf {

// The TS-Configuration's DMA, which copies words of 16 bits between the memory and what is on the board while the CPU
// goes on: blocks of 1 to 256 words, up to 1024 of them, each of which may begin a line further on. It can leave out
// the pixels that are 0, or add to the ones that are there.
//
// `Bus` has std::uint8_t dma_read(int address), void dma_write(int address, std::uint8_t), void dma_palette(int, ...)
// and void dma_sprites(int, ...) of the same form, and std::uint8_t dma_card(std::uint8_t sent).
class Dma {
public:
  // Registers &1A to &1F, from 0: the source's three bytes, then the destination's.
  void write_address(int which, std::uint8_t value) {
    int& address = which < 3 ? source_ : destination_;
    switch (which % 3) {
    case 0:
      address = (address & 0x3FFF00) | (value & 0xFE);
      break;
    case 1:
      address = (address & 0x3FC0FF) | ((value & 0x3F) << 8);
      break;
    default:
      address = (address & 0x003FFF) | (value << 14);
    }
  }
  void write_length(std::uint8_t value) { length_ = value; }
  void write_count_low(std::uint8_t value) { count_ = (count_ & 0x300) | value; }
  void write_count_high(std::uint8_t value) { count_ = (count_ & 0x0FF) | ((value & 3) << 8); }

  void start(std::uint8_t control, std::int64_t now) {
    control_ = control;
    words_ = 0;
    blocks_ = 0;
    busy_ = true;
    next_ = now + kStart;
  }
  void stop() { *this = {}; }

  [[nodiscard]] bool busy() const { return busy_; }
  // When the next word is done.
  [[nodiscard]] std::int64_t next() const { return next_; }

  // Copies a word. True when it was the last.
  template <class Bus>
  bool step(Bus& bus) {
    if (words_ == 0) {
      from_ = source_;
      to_ = destination_;
    }
    next_ += copy(bus);
    if (task() != kFill) {
      from_ = following(from_, (control_ & kAlignSource) != 0);
    }
    to_ = following(to_, (control_ & kAlignDestination) != 0);
    if (++words_ <= length_) {
      return false;
    }
    words_ = 0;
    const int line = (control_ & kWide) != 0 ? 512 : 256;
    if (task() != kFill) {
      source_ = (control_ & kAlignSource) != 0 ? (source_ + line) & kMemory : from_;
    }
    destination_ = (control_ & kAlignDestination) != 0 ? (destination_ + line) & kMemory : to_;
    if (++blocks_ <= count_) {
      return false;
    }
    busy_ = false;
    return true;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("dma", 1, [&] {
      archive.sync("source", source_);
      archive.sync("destination", destination_);
      archive.sync("from", from_);
      archive.sync("to", to_);
      archive.sync("length", length_);
      archive.sync("count", count_);
      archive.sync("words", words_);
      archive.sync("blocks", blocks_);
      archive.sync("fill", fill_);
      archive.sync("control", control_);
      archive.sync("busy", busy_);
      archive.sync("next", next_);
    });
  }

private:
  static constexpr int kMemory = 0x3FFFFF;
  static constexpr int kStart = 1;  // 28 MHz clocks
  static constexpr int kAccess = 4; // to the memory
  // The control register: where from and to is in bits 0 to 2 and 7.
  static constexpr int kSaturate = 0x40;
  static constexpr int kAlignSource = 0x20;
  static constexpr int kAlignDestination = 0x10;
  static constexpr int kWide = 0x08; // lines of 512 bytes, and pixels of 8 bits

  enum Task {
    kCopy = 1,
    kFromCard = 2,
    kFill = 4,
    kAdd = 6,
    kOver = 9,
    kToCard = 10,
    kToPalette = 12,
    kToSprites = 13
  };
  [[nodiscard]] int task() const { return ((control_ >> 4) & 8) | (control_ & 7); }

  [[nodiscard]] int following(int address, bool in_line) const {
    const int low = (control_ & kWide) != 0 ? 0x1FF : 0xFF;
    return in_line ? (address & ~low) | ((address + 2) & low) : (address + 2) & kMemory;
  }

  // Gives the clocks it takes.
  template <class Bus>
  int copy(Bus& bus) {
    const int to = to_;
    switch (task()) {
    case kCopy:
      for (int byte = 0; byte < 2; ++byte) {
        bus.dma_write(to + byte, bus.dma_read(from_ + byte));
      }
      return kAccess * 2;
    case kFromCard:
      for (int byte = 0; byte < 2; ++byte) {
        bus.dma_write(to + byte, bus.dma_card(0xFF));
      }
      return kAccess * 2;
    case kToCard:
      for (int byte = 0; byte < 2; ++byte) {
        static_cast<void>(bus.dma_card(bus.dma_read(from_ + byte)));
      }
      return kAccess * 2;
    case kFill:
      if (blocks_ == 0 && words_ == 0) {
        fill_ = bus.dma_read(from_) | (bus.dma_read(from_ + 1) << 8);
      }
      bus.dma_write(to, static_cast<std::uint8_t>(fill_));
      bus.dma_write(to + 1, static_cast<std::uint8_t>(fill_ >> 8));
      return kAccess;
    case kOver:
    case kAdd:
      for (int byte = 0; byte < 2; ++byte) {
        bus.dma_write(to + byte, mixed(bus.dma_read(to + byte), bus.dma_read(from_ + byte)));
      }
      return kAccess * 3;
    case kToPalette:
      for (int byte = 0; byte < 2; ++byte) {
        bus.dma_palette(to + byte, bus.dma_read(from_ + byte));
      }
      return kAccess + 1;
    case kToSprites:
      for (int byte = 0; byte < 2; ++byte) {
        bus.dma_sprites(to + byte, bus.dma_read(from_ + byte));
      }
      return kAccess * 2;
    default: // the hard disk, the drives and the slow ports aren't there to answer
      return kAccess * 2;
    }
  }

  // A byte is one pixel or two.
  [[nodiscard]] std::uint8_t mixed(int there, int source) const {
    if ((control_ & kWide) != 0) {
      return static_cast<std::uint8_t>(pixel(there, source, 0xFF));
    }
    return static_cast<std::uint8_t>((pixel(there >> 4, source >> 4, 0x0F) << 4) |
                                     pixel(there & 15, source & 15, 0x0F));
  }
  [[nodiscard]] int pixel(int there, int source, int most) const {
    if (task() == kOver) {
      return source != 0 ? source : there;
    }
    const int sum = there + source;
    return (control_ & kSaturate) != 0 ? std::min(sum, most) : sum & most;
  }

  int source_ = 0;
  int destination_ = 0;
  int from_ = 0;
  int to_ = 0;
  int length_ = 0; // one less than the words of a block
  int count_ = 0;  // one less than the blocks
  int words_ = 0;
  int blocks_ = 0;
  int fill_ = 0;
  std::uint8_t control_ = 0;
  bool busy_ = false;
  std::int64_t next_ = 0;
};

} // namespace vitrine::cores::tsconf
