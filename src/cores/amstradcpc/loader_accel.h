// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::cpc {

class Machine;

// Loader acceleration for the CPC (the idea of Fuse's "accelerate loaders", which the Spectrum core has
// in zxspectrum/hardware/loader_accel). A tape loader finds each edge with a short loop round an IN
// from PPI port B: the firmware's (&2B5A in the 6128's OS) is
//     loop: LD A,C : ADD A,2 : LD C,A : JR C,timeout : IN A,(C) : XOR L : AND &80 : JR NZ,loop
// counting in C. While no edge comes, each pass does the same to the registers. Those passes are cut
// short: the tape jumps on to just before the edge, the registers step on by the passes skipped, and the
// loop's next pass reads the edge itself. The machine's own time runs as ever (frames, video, sound,
// interrupts); only the tape comes sooner, and the loader measures every pulse at its true length.
//
// What is accelerated, for exactness:
// - two passes in a row, seen at the instruction after the IN, took the same time and stepped every
//   register the same (SP, I and the shadow set not at all, F the same), with interrupts disabled and no
//   memory or port write;
// - the loop is decoded, and holds only loads, INC/DEC and ADD A,n counters, AND/XOR/OR, rotates, BIT,
//   INs and conditional jumps and returns. Each exit test's flags must be the same in every pass (from
//   the ports, which read the same until the edge, and constants) or a counter's own carry or zero;
//   nothing compares a counter against a threshold (no CP, SUB, ADD of another amount);
// - no skipped pass would end the loop by a counter's carry or zero (a loader that times out does so
//   in its own time).
// A loop once found so is trusted: back in it after an edge (its code unchanged, interrupts still
// disabled), its passes are skipped from the first IN, by the pass and steps already measured.
class LoaderAccel {
public:
  // A read of PPI port B while the tape plays: `pc` just past the IN, `cycle` the read's.
  void on_port_read(std::uint16_t pc, std::int64_t cycle, bool level);
  [[nodiscard]] bool watching() const { return seen_read_; }
  // At the instruction fetch after such a read: decide, and step the registers and the tape.
  void at_fetch(Machine& m);
  void reset();
  void sync_state(emu::StateArchive& ar);

  // A survey of the loops met (tools and tests: docs/cpc-loaders.md): not part of the state.
  struct LoopReport {
    std::uint16_t pc = 0;          // just past the tape's IN
    std::vector<std::uint8_t> bytes;  // the code from 32 before it to 16 after
    std::string verdict;           // "accelerated" or why not
    int pass_cycles = 0;
    std::int64_t steady_passes = 0;
    std::int64_t skips = 0;
    std::int64_t skipped_passes = 0;
  };
  // (for every machine on this thread: a survey through a whole session, as tools/tests run one)
  static void set_survey(std::map<std::uint16_t, LoopReport>* sink) { survey_ = sink; }

private:
  // the registers compared between passes (indices into the Z80's Regs)
  static constexpr int kTracked = 26;
  using Snapshot = std::array<std::uint8_t, kTracked>;

  [[nodiscard]] std::string analyse_loop(const Machine& m, const std::array<std::int16_t, kTracked>& delta) const;
  // Skips the passes before the edge, from the registers `now` by `delta` a pass (and MEMPTR by `wz_step`).
  // False when none can be.
  bool skip_to_edge(Machine& m, const Snapshot& now, std::int64_t pass, const std::array<std::int16_t, kTracked>& delta,
                    std::uint16_t wz_step);
  [[nodiscard]] std::array<std::uint8_t, 48> code_around(const Machine& m, std::uint16_t pc) const;

  bool seen_read_ = false;
  std::uint16_t read_pc_ = 0;
  std::int64_t read_cycle_ = 0;
  bool read_level_ = false;

  // the last two observations at this loop
  int observed_ = 0;
  std::uint16_t pc_ = 0;
  std::uint16_t fetch_pc_ = 0;
  std::int64_t last_read_cycle_ = 0;
  std::uint64_t last_writes_ = 0;
  Snapshot last_{};
  bool last_level_ = false;
  int pass_ = 0;
  std::array<std::int16_t, kTracked> delta_{};
  bool have_delta_ = false;

  // the loop trusted (accelerated before): where, its pass, steps and code
  bool trusted_ = false;
  std::uint16_t trusted_pc_ = 0, trusted_fetch_pc_ = 0, trusted_wz_step_ = 0;
  int trusted_pass_ = 0;
  std::array<std::int16_t, kTracked> trusted_delta_{};
  std::array<std::uint8_t, 48> trusted_code_{};

  // the analysis of the loop at analysed_pc_ (empty: accelerated; else why not)
  std::uint16_t analysed_pc_ = 0;
  bool analysis_valid_ = false;
  std::string analysis_;
  static thread_local std::map<std::uint16_t, LoopReport>* survey_;
};

} // namespace vitrine::cores::cpc
