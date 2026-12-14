// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Corder, Robbbert
// Derived from: MAME src/mame/jupiter/jupace.cpp (the .ace snapshot decoder and the register patch)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// A .ace is the memory from &2000 to &7FFF with a run-length scheme:
//
//   ED 00          end marker
//   ED 01 <byte>   one byte
//   ED <count> <byte>   <byte> repeated <count> times (count 2-240)
//   <byte>         itself
//
// then the CPU state area described in jupace_snapshot.h.

#include "cores/jupace/jupace_snapshot.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores::jupace {

namespace {

constexpr std::uint8_t kEscape = 0xED;
constexpr std::uint16_t kStart = 0x2000;
constexpr std::uint16_t kEnd = 0x8000;

std::uint16_t word(const std::array<std::uint8_t, 0x10000>& memory, std::uint16_t address) {
  return static_cast<std::uint16_t>(memory[address] | (memory[static_cast<std::uint16_t>(address + 1)] << 8));
}

// The memory size the original machine had, at &2080: 0000, 4000, 8000 or C000.
bool memory_size_is_sane(const std::array<std::uint8_t, 0x10000>& memory) {
  return (word(memory, 0x2080) & 0x3FFF) == 0;
}

} // namespace

bool is_ace_snapshot(std::span<const std::uint8_t> data) {
  // No signature: it is a memory image, so any first byte is possible. Only an image too small to hold the
  // end marker is rejected here; the decoder has the last word.
  return !data.empty();
}

AceSnapshot read_ace_snapshot(std::span<const std::uint8_t> data) {
  AceSnapshot snapshot;
  std::uint32_t index = kStart;
  std::size_t pos = 0;
  bool done = false;
  while (!done && index < kEnd) {
    if (pos >= data.size()) {
      throw std::runtime_error("The .ace snapshot ends before its end marker");
    }
    const std::uint8_t value = data[pos++];
    if (value != kEscape) {
      snapshot.memory[index++] = value;
      continue;
    }
    if (pos >= data.size()) {
      throw std::runtime_error("The .ace snapshot ends in the middle of a run");
    }
    const std::uint8_t count = data[pos++];
    if (count == 0) {
      done = true;
    } else if (count == 1) {
      if (pos >= data.size()) {
        throw std::runtime_error("The .ace snapshot ends in the middle of a run");
      }
      snapshot.memory[index++] = data[pos++];
    } else {
      if (pos >= data.size()) {
        throw std::runtime_error("The .ace snapshot ends in the middle of a run");
      }
      const std::uint8_t repeated = data[pos++];
      for (std::uint8_t i = 0; i < count && index < kEnd; ++i) {
        snapshot.memory[index++] = repeated;
      }
    }
  }
  if (!done) {
    // ran off the top of the image without an end marker: MAME accepts it only if it filled the space
    if (index < kEnd) {
      throw std::runtime_error("The .ace snapshot has no end marker");
    }
  }

  // The CPU area, used only when the image's memory size looks like a real machine's (many games have rubbish
  // there and expect the machine to have booted normally).
  if (memory_size_is_sane(snapshot.memory)) {
    snapshot.registers = true;
    snapshot.af = word(snapshot.memory, 0x2100);
    snapshot.bc = word(snapshot.memory, 0x2104);
    snapshot.de = word(snapshot.memory, 0x2108);
    snapshot.hl = word(snapshot.memory, 0x210C);
    snapshot.ix = word(snapshot.memory, 0x2110);
    snapshot.iy = word(snapshot.memory, 0x2114);
    snapshot.pc = word(snapshot.memory, 0x211C);
    snapshot.af2 = word(snapshot.memory, 0x2120);
    snapshot.bc2 = word(snapshot.memory, 0x2124);
    snapshot.de2 = word(snapshot.memory, 0x2128);
    snapshot.hl2 = word(snapshot.memory, 0x212C);
    snapshot.interrupt_mode = snapshot.memory[0x2130] & 0x03;
    snapshot.iff1 = snapshot.memory[0x2134] != 0 ? 1 : 0;
    snapshot.iff2 = snapshot.memory[0x2138] != 0 ? 1 : 0;
    snapshot.i = snapshot.memory[0x213C];
    snapshot.r = snapshot.memory[0x2140];
    // A stack pointer in the ROM or the top of a 48K machine's space is not one the game meant.
    const auto sp = word(snapshot.memory, 0x2118);
    snapshot.stack_pointer = snapshot.memory[0x2119] < 0x80 || word(snapshot.memory, 0x2080) == 0;
    snapshot.sp = sp;
  }
  return snapshot;
}

} // namespace vitrine::cores::jupace
