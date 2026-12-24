// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cassette.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace vitrine::cores::apple1 {

// The Apple Cassette Interface, the one card Apple sold for the Apple 1: 256 bytes of program and one flip-flop, at
// &C000-&C1FF. Any access to the first half turns the flip-flop over, which is the signal to the recorder. The signal
// from it takes the place of the ROM's lowest address line at &C080-&C0FF, so that the program reads one of two bytes.
class CassetteInterface {
public:
  static constexpr std::size_t kRomSize = 256;
  static constexpr std::uint16_t kBase = 0xC000;
  static constexpr std::uint16_t kEnd = 0xC1FF;

  CassetteInterface(Cassette& cassette, const std::array<std::uint8_t, kRomSize>& rom) : cassette_(cassette), rom_(rom) {}

  [[nodiscard]] static bool selected(std::uint16_t address) { return address >= kBase && address <= kEnd; }
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address);
  // A read without its effects.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] bool output() const { return output_; }

  // At an instruction at `pc` while a tape plays: the loop in the card's program that waits for the signal to change
  // counts its passes in Y and does nothing else. The passes that end before the next edge are taken out of the tape
  // and counted, so that the program reads what it would have in real time. Returns how many there were.
  // `last` is what the program saw at the edge before, in &29; `now` is the machine's clock.
  [[nodiscard]] int skip_passes(std::uint16_t pc, std::uint8_t last, std::int64_t now);

  void sync_state(emu::StateArchive& archive) { archive.sync("aci_output", output_); }

private:
  void turn_over();
  [[nodiscard]] bool input() const;

  Cassette& cassette_;
  const std::array<std::uint8_t, kRomSize>& rom_;
  bool output_ = false;
};

} // namespace vitrine::cores::apple1
