// SPDX-License-Identifier: GPL-2.0-or-later
// Hatari contributors, original blitter by Martin Griffiths
// Derived from: Hatari src/blitter.c (2.6.1, Blitter_ProcessWord final-word bus behaviour, Blitter_Control_WriteByte)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/blitter.h"

namespace vitrine::cores::atarist {
namespace {
constexpr int kBurst = 64; // shared grants, Hatari blitter.c BLITTER_NONHOG_BUS_BLITTER
constexpr int kHog = 0x40;
constexpr int kSmudge = 0x20;
constexpr int kExtraSource = 0x80;
constexpr int kNoFinalSource = 0x40;
} // namespace

int Blitter::word(int reg) const { return registers_[reg] * 256 + registers_[reg + 1]; }

void Blitter::set_word(int reg, int value) {
  registers_[reg] = static_cast<std::uint8_t>(value >> 8);
  registers_[reg + 1] = static_cast<std::uint8_t>(value);
}

unsigned Blitter::address(int reg) const { return registers_[reg + 1] * 65536u + (word(reg + 2) & 0xfffe); }

void Blitter::increment(int reg, int step) {
  const auto next = address(reg) + static_cast<std::int16_t>(word(step));
  registers_[reg + 1] = static_cast<std::uint8_t>(next >> 16);
  set_word(reg + 2, next & 0xfffe);
}

void Blitter::write(int reg, std::uint8_t data) {
  registers_[reg] = data;
  if (reg == kWidth + 1) {
    width_ = word(kWidth);
  }
  if (reg == kControl && busy()) {
    if (word(kHeight) == 0) {
      registers_[kControl] &= 0x7f;
    }
    slots_ = 0;
    cpu_slots_ = 0;
    // The word in hand goes on from where it was (Hatari, Blitter_Control_WriteByte): TOS sets the busy bit again and
    // again to give a shared blit the bus back, and a word started over would read its source twice.
  }
}

void Blitter::cpu_access() {
  if (cpu_slots_ > 0) {
    --cpu_slots_;
  }
}

int Blitter::combine() const {
  // HOP chooses ones, halftone, source or their AND. Smudge indexes the
  // halftone RAM with the low nibble of the already skewed source.
  const int source = (buffer_ >> (registers_[kSkew] & 15)) & 0xffff;
  const int line = (registers_[kControl] & kSmudge) != 0 ? source & 15 : registers_[kControl] & 15;
  int pattern = 0xffff;
  if ((registers_[kHop] & 1) != 0) {
    pattern &= word(line * 2);
  }
  if ((registers_[kHop] & 2) != 0) {
    pattern &= source;
  }
  // LOP is a four-entry truth table indexed by inverted source and destination.
  const int op = registers_[kLop];
  int result = 0;
  if ((op & 1) != 0) {
    result |= pattern & destination_;
  }
  if ((op & 2) != 0) {
    result |= pattern & ~destination_;
  }
  if ((op & 4) != 0) {
    result |= ~pattern & destination_;
  }
  if ((op & 8) != 0) {
    result |= ~pattern & ~destination_;
  }
  return (destination_ & ~mask_) | (result & mask_);
}

void Blitter::transfer(std::span<std::uint8_t> ram, std::span<const std::uint8_t> rom, unsigned rom_base) {
  const int remaining = word(kWidth);
  const bool first = remaining == width_;
  const bool last = remaining == 1;
  const bool suppress = (registers_[kSkew] & kNoFinalSource) != 0;
  const int op = registers_[kLop] & 15;
  const bool source_used =
      (op & 3) != (op >> 2) && ((registers_[kHop] & 2) != 0 || (registers_[kControl] & kSmudge) != 0);
  const auto fetch = [&](int reg) {
    const unsigned offset = address(reg);
    // GEM copies font and window artwork straight from TOS ROM.
    if (offset >= rom_base && offset - rom_base + 1 < rom.size()) {
      return rom[offset - rom_base] * 256 + rom[offset - rom_base + 1];
    }
    return offset + 1 < ram.size() ? ram[offset] * 256 + ram[offset + 1] : 0xffff;
  };
  const auto shift = [&](unsigned data) {
    if ((word(kSourceX) & 0x8000) != 0) {
      buffer_ = (buffer_ >> 16) | (data << 16);
    } else {
      buffer_ = (buffer_ << 16) | data;
    }
  };
  if (++slots_ == kBurst && (registers_[kControl] & kHog) == 0) {
    slots_ = 0;
    cpu_slots_ = kBurst;
  }
  if (phase_ == Phase::Start) {
    mask_ = word(first ? kFirst : last ? kLast : kMiddle);
    phase_ = Phase::Source;
    if (first && source_used && (registers_[kSkew] & kExtraSource) != 0) {
      bus_word_ = fetch(kSource);
      shift(bus_word_);
      increment(kSource, kSourceX);
      return;
    }
  }
  if (phase_ == Phase::Source) {
    phase_ = Phase::Destination;
    if (source_used && !(suppress && last && !first)) {
      bus_word_ = fetch(kSource);
      shift(bus_word_);
      increment(kSource, last || (suppress && remaining == 2) ? kSourceY : kSourceX);
      return;
    }
  }
  if (phase_ == Phase::Destination) {
    phase_ = Phase::Write;
    if (mask_ != 0xffff || (op & 5) != ((op >> 1) & 5)) {
      destination_ = fetch(kDestination);
      bus_word_ = destination_;
      return;
    }
  }
  // The last word still clocks the source shift register under NFSR.
  // The word on the bus before the write can be a destination read.
  // The write itself then leaves the result for the following line.
  // Hatari Blitter_ProcessWord and tests/blitter/blitemu.ttp, X count 1.
  if (last && suppress) {
    shift(bus_word_);
  }
  const unsigned offset = address(kDestination);
  const int result = combine();
  bus_word_ = result;
  if (offset + 1 < ram.size()) {
    ram[offset] = static_cast<std::uint8_t>(result >> 8);
    ram[offset + 1] = static_cast<std::uint8_t>(result);
  }
  if (last && suppress) {
    shift(bus_word_);
  }
  phase_ = Phase::Start;
  increment(kDestination, last ? kDestinationY : kDestinationX);
  set_word(kWidth, last ? width_ : remaining - 1);
  if (last) {
    set_word(kHeight, word(kHeight) - 1);
    const int direction = (word(kDestinationY) & 0x8000) != 0 ? -1 : 1;
    auto& control = registers_[kControl];
    control = static_cast<std::uint8_t>((control & 0xf0) | ((control + direction) & 15));
    if (word(kHeight) == 0) {
      control &= 0x3f;
    }
  }
}

void Blitter::sync_state(emu::StateArchive& archive) {
  archive.section("Blitter", 1, [&] {
    archive.sync_array("Registers", std::span(registers_));
    archive.sync("Buffer", buffer_);
    archive.sync("BusWord", bus_word_);
    archive.sync("Destination", destination_);
    archive.sync("Mask", mask_);
    archive.sync("Width", width_);
    archive.sync("Slots", slots_);
    archive.sync("CpuSlots", cpu_slots_);
    archive.sync("Phase", phase_);
  });
}
} // namespace vitrine::cores::atarist
