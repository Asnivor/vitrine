// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple1/cassette_interface.h"

#include <algorithm>

namespace vitrine::cores::apple1 {
namespace {

constexpr std::uint16_t kProgram = 0x0100;   // the offsets with this bit set only read the ROM
constexpr std::uint16_t kTapeInput = 0x0080; // and with this one the signal takes part

// DEY; LDA &C081; CMP &29; BEQ to the first: twelve cycles a pass.
constexpr std::uint16_t kWaitLoop = 0xC1BF;
constexpr std::array<std::uint8_t, 8> kWaitCode = {0x88, 0xAD, 0x81, 0xC0, 0xC5, 0x29, 0xF0, 0xF8};
// The refresh takes four of every 65 cycles from the CPU.
constexpr std::int64_t kPassCycles = 12;
constexpr std::int64_t kLineCycles = 65;
constexpr std::int64_t kLineCpuCycles = 61;

} // namespace

std::uint8_t CassetteInterface::peek(std::uint16_t address) const {
  std::size_t offset = address & 0xFF;
  if ((address & kProgram) == 0 && (address & kTapeInput) != 0 && input()) {
    offset &= ~std::size_t{1};
  }
  return rom_[offset];
}

// A stopped tape gives no signal, and the input rests. A recording that is cut off at its last wave, as some are, still
// ends with the edge that the program waits for.
bool CassetteInterface::input() const { return cassette_.playing() && cassette_.deck().ear_level(); }

std::uint8_t CassetteInterface::read(std::uint16_t address) {
  if ((address & kProgram) == 0) {
    if ((address & kTapeInput) != 0 && cassette_.playing()) {
      static_cast<void>(cassette_.ear());
    }
    turn_over();
  }
  return peek(address);
}

void CassetteInterface::write(std::uint16_t address) {
  if ((address & kProgram) == 0) {
    turn_over();
  }
}

void CassetteInterface::turn_over() {
  output_ = !output_;
  cassette_.output(output_);
}

int CassetteInterface::skip_passes(std::uint16_t pc, std::uint8_t last, std::int64_t now) {
  if (pc != kWaitLoop || !std::equal(kWaitCode.begin(), kWaitCode.end(), rom_.begin() + (kWaitLoop & 0xFF))) {
    return 0;
  }
  devices::TapeDeck& deck = cassette_.deck();
  const std::int64_t edge = deck.cycles_to_next_edge(now);
  const std::uint8_t seen = rom_[deck.ear_level() ? 0x80 : 0x81];
  if (edge <= 0 || seen != last) {
    return 0;
  }
  const std::int64_t passes = (edge - 1) * kLineCpuCycles / (kPassCycles * kLineCycles);
  if (passes <= 0) {
    return 0;
  }
  deck.advance(now, passes * kPassCycles * kLineCycles / kLineCpuCycles);
  return static_cast<int>(passes);
}

} // namespace vitrine::cores::apple1
