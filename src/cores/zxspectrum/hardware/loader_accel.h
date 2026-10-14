// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 2006 Philip Kendall
// Derived from: Fuse loader.c (loader acceleration), fuse-emulator.sourceforge.net
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {
class TapeDeck;
}

namespace vitrine::cores::zx {

class SpectrumBase;

// Loader acceleration (Fuse's "accelerate loaders"): nearly every loader, the ROM's and the custom
// ones (Speedlock, Alkatraz, Dinaload, Digital Integration, the Search Loader...), finds each tape
// edge with a short loop of INC B (or DEC B), IN A,(&FE) and a test against the last level. When the
// code before an IN from the EAR port is such a loop and the pulse being waited for is a data bit
// (a short or a long one), the tape jumps to its next edge at once and, at the next instruction,
// the loop is left as if it had found it: B set to a short or a long count, C's bit 5 to the new
// level, the carry set, and the loop's RET done. The loader still decodes every bit itself, so
// protected loaders work; it just doesn't wait for them.
class LoaderAccel {
public:
  // On each read of the EAR port while the tape plays (the deck brought up to `cycle`). `pc` is the
  // CPU's PC as the IN reads (just past it).
  void on_ear_read(SpectrumBase& m, devices::TapeDeck& deck, std::int64_t cycle, std::uint16_t pc);
  // The tape stopped or started: nothing to carry over.
  void reset();
  // At the next instruction's fetch, once an edge was taken: the loop left as if it found it.
  [[nodiscard]] bool pending() const { return pending_; }
  void apply(SpectrumBase& m);

  void sync_state(emu::StateArchive& ar);

private:
  enum Mode : int { kNone = 0, kIncreasing = 1, kDecreasing = 2 };
  int mode_ = kNone;
  std::uint16_t pc_ = 0;     // the IN being accelerated (just past it)
  int last_block_ = -1;      // where the tape was after the last edge taken here: an edge since,
  int last_position_ = -1;   // not taken here, means the loop is about to see it for itself
  bool pending_ = false;
  bool long_pulse_ = false;  // the pulse just skipped
  bool level_ = false;       // the EAR level after it
};

} // namespace vitrine::cores::zx
