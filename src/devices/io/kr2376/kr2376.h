// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/kr2376.cpp, BSD-3-Clause, Copyright Roberto Lavarone

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The SMC KR2376 (General Instrument's AY-5-2376) keyboard encoder, the standard one or the -12: 88 keys on eight lines of eleven contacts, and the ASCII code of the last one
// pressed, with a strobe that is high while it is held. A second key takes over from the first, after a gap in the
// strobe.
class Kr2376 {
public:
  enum class Variant : std::uint8_t { Standard, Twelve };

  static constexpr int kLines = 8;
  static constexpr int kContacts = 11;

  // The codes by line and contact: plain, with Shift, and with Control.
  using Codes = std::array<std::array<std::uint8_t, kContacts>, kLines>;
  struct Mask {
    Codes plain, shifted, control;
  };

  explicit Kr2376(Variant variant);
  explicit Kr2376(const Mask& mask) : mask_(mask) {} // a keyboard's own; it must outlive the encoder

  void reset();
  // The contacts closed on each line, sampled at `now` in any clock; `gap` is how long the strobe is low before a new
  // code, in the same.
  void scan(std::span<const std::uint32_t, kLines> lines, bool shift, bool control, std::int64_t now, std::int64_t gap);

  [[nodiscard]] std::uint8_t code() const { return code_; }
  [[nodiscard]] bool strobe(std::int64_t now) const { return key_ != kNone && now >= ready_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kNone = -1;

  const Mask& mask_;
  std::array<std::uint32_t, kLines> held_{};
  int key_ = kNone;
  std::uint8_t code_ = 0;
  std::int64_t ready_ = 0;
};

} // namespace vitrine::devices
