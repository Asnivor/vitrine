// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// A PAL16L8 programmable array logic part, as a machine programs it. A PAL is fixed logic: what it
// does is its fuse map, so a machine names the program it was burnt with. One program so far:
//
//   Amstrad6128Mmr: the CPC 6128's memory-mapping latch (Amstrad part 40010's companion). A write with
//   bits 7 and 6 set is the MMR: bits 5-3 the 64K bank (standard memory expansions), bits 2-0 one of
//   eight RAM configurations. Anything else is not for it. Reads are not decoded.
//
// A general fuse-map evaluator (JEDEC) can sit beside it if another machine's PAL needs one.
class Pal16l8 {
public:
  enum class Program { Amstrad6128Mmr };

  explicit Pal16l8(Program program = Program::Amstrad6128Mmr) : program_(program) {}

  // A write it may decode: true if it took it.
  bool write(int value) {
    if (program_ == Program::Amstrad6128Mmr && (value & 0xC0) == 0xC0) {
      mmr_ = static_cast<std::uint8_t>(value);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint8_t mmr() const { return mmr_; }
  [[nodiscard]] int ram_config() const { return mmr_ & 0x07; }
  [[nodiscard]] int bank() const { return (mmr_ >> 3) & 0x07; }

  // configuration 0: the straight layout the firmware expects before it configures anything
  void reset() { mmr_ = 0; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("pal16l8", 1, [&] { ar.sync("mmr", mmr_); });
  }

private:
  Program program_;
  std::uint8_t mmr_ = 0;
};

} // namespace vitrine::devices
