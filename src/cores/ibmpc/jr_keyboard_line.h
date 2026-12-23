// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::ibmpc {

// The PCjr's keyboard signal, the same by infrared light and by its cable: a start bit, eight bits from the lowest,
// even parity and eleven stop bits, 440 us each (PCjr Technical Reference, "Cordless Keyboard"). A one is high for the
// first half of its time and a zero for the second. The computer has no receiver but the processor: the start bit's
// edge interrupts it, and it times the rest itself.
class JrKeyboardLine {
public:
  static constexpr std::int64_t kBitTime = kTicksPerSecond / 1'000'000 * 440;
  static constexpr int kStopBits = 11;
  static constexpr int kSentBits = 10; // before the stop bits
  static constexpr std::int64_t kCodeTime = kBitTime * (kSentBits + kStopBits);

  void reset() { start_ = kNever; }
  void send(std::uint8_t code, std::int64_t time);
  [[nodiscard]] bool level(std::int64_t time) const;

  void sync_state(emu::StateArchive& archive);

private:
  int bits_ = 0; // the start bit lowest
  std::int64_t start_ = kNever;
};

} // namespace vitrine::cores::ibmpc
