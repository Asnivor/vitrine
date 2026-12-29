// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 2006 Philip Kendall
// Derived from: Fuse @ be08653c4b loader.c (loader acceleration), fuse-emulator.sourceforge.net
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {
class TapeDeck;
}

namespace vitrine::cores::zx {

class SpectrumBase;

// Loader acceleration (after Fuse's "accelerate loaders"). Nearly every loader, the ROM's and the
// custom ones, finds each tape edge with a short loop: INC B (or DEC B) : RET Z, an IN from &FE, a
// test of the EAR bit against C, and a jump back. Each pass changes only A, F and B. When the code
// round an IN from the EAR port is such a loop (Fuse's patterns for the known loaders, or that shape
// in general), the passes until the edge are skipped: the tape jumps to the edge (and as far past it
// as the last pass would have been), B is given the count those passes would have made, and the IN
// reads the new level, so the loop ends by itself and the loader's own code after it runs (its
// border stripes too). The loader sees every pulse's true length, so pilots, syncs, data, custom
// timings and raw-pulse blocks are all accelerated. A pass's length is measured from two INs in a
// row, never across a loop's end: from an IN that saw an edge, the loader's way back into the loop
// (Robocop's takes about 150 cycles, against a 59-cycle pass) is not a pass. A count that would run out before the edge (the loader timing out) is left to happen in time.
// In screen time the ULA holds the CPU: with the loop's code in uncontended memory only the IN's
// I/O cycle is held, by the port's pattern, so each pass's length is worked out and the passes are
// stepped one by one; with the code in contended memory only uncontended stretches are skipped.
class LoaderAccel {
public:
  // On each read of the EAR port while the tape plays. `pc` is the CPU's PC as the IN reads (just
  // past it); `cycle` the cycle count. May jump the tape to its next edge.
  void on_ear_read(SpectrumBase& m, devices::TapeDeck& deck, std::int64_t cycle, std::uint16_t pc);
  // The tape stopped or started: nothing to carry over.
  void reset();
  // At the next instruction's fetch, once an edge was taken: B as the skipped passes left it.
  [[nodiscard]] bool pending() const { return pending_; }
  void apply(SpectrumBase& m);

  void sync_state(emu::StateArchive& ar);

private:
  enum Mode : int { kNone = 0, kIncreasing = 1, kDecreasing = 2 };
  int mode_ = kNone;
  std::uint16_t pc_ = 0;           // the IN being accelerated (just past it)
  std::int64_t last_in_ = 0;       // the cycle of the last IN there
  int pass_ = 0;                   // cycles a pass takes (0: not measured yet)
  int seen_ = 0;                   // the last uncontended span between two INs here (pass_ once two agree)
  bool last_level_ = false;        // the level the last IN there read
  bool after_exit_ = false;        // that IN saw an edge (so the loop ended there)
  int last_block_ = -1;            // where the tape was at the last IN there: an edge since, not
  int last_position_ = -1;         // taken here, means this IN sees it and the loop ends by itself
  bool pending_ = false;
  std::uint8_t b_ = 0;             // B for apply
  // The cycles from scanned_from_ up to first_contended_ (the first contended one found there, or
  // INT64_MAX) have no contention: skipped passes must all be uncontended, or their count isn't exact.
  std::int64_t scanned_from_ = -1;
  std::int64_t first_contended_ = 0;
};

} // namespace vitrine::cores::zx
