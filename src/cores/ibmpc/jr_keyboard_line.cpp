// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/jr_keyboard_line.h"

#include <bit>

namespace vitrine::cores::ibmpc {

void JrKeyboardLine::send(std::uint8_t code, std::int64_t time) {
  const int parity = std::popcount(code) & 1;
  bits_ = 1 | code << 1 | parity << 9;
  start_ = time;
}

bool JrKeyboardLine::level(std::int64_t time) const {
  if (start_ == kNever || time < start_) {
    return false;
  }
  const std::int64_t half = (time - start_) / (kBitTime / 2);
  if (half >= 2 * kSentBits) {
    return false;
  }
  const bool one = (bits_ >> (half / 2) & 1) != 0;
  return one == ((half & 1) == 0);
}

void JrKeyboardLine::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard line", 1, [&] {
    archive.sync("bits", bits_);
    archive.sync("start", start_);
  });
}

} // namespace vitrine::cores::ibmpc
