// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Emulation.Cores/Tapes/TapeDeck.cs, Tapes/ITapeHost.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/tape/tape_block.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::devices {

// What a TapeDeck needs from the machine it is in. A core with a motor line or a fast loader layers
// those on top; the deck knows nothing of either.
class TapeHost {
public:
  virtual ~TapeHost() = default;
  // The CPU's running cycle count; pulse periods are measured against it.
  [[nodiscard]] virtual std::int64_t total_cycles() const = 0;
  // Gates the "stop the tape if in 48K mode" command.
  [[nodiscard]] virtual bool is_48k_mode() const { return false; }
  // The tape's EAR level, for the machine's tape-noise beeper.
  virtual void feed_beeper(bool) {}
  // Notifications, for an on-screen message or nothing at all.
  virtual void notify_play() {}
  virtual void notify_stop() {}
  virtual void notify_rewind() {}
  virtual void notify_next_block(const std::string&) {}
  virtual void notify_prev_block(const std::string&) {}
  virtual void notify_playing_block(const std::string&) {}
  virtual void notify_skip_block(const std::string&) {}
  virtual void notify_stopped_auto() {}
  // A STOP_THE_TAPE block was reached (a host that auto-detects loading may reset its timing).
  virtual void notify_stop_command() {}
};

// A cassette transport: holds the tape as blocks, plays, stops, rewinds and skips, and produces the
// EAR level by measuring pulse periods against the CPU's cycle count.
//
// Tape formats time pulses in 3.5 MHz T-states; `cycles_per_tape_tstate` scales them to the host
// CPU (1.0 on a Spectrum, 4.0/3.5 on a CPC). At exactly 1.0 no scaling happens at all.
class TapeDeck {
public:
  TapeDeck(TapeHost& host, double cycles_per_tape_tstate) : host_(host), cycles_per_tape_tstate_(cycles_per_tape_tstate) {}

  void load(std::vector<TapeBlock> blocks);
  void eject();
  [[nodiscard]] const std::vector<TapeBlock>& blocks() const { return blocks_; }
  [[nodiscard]] bool loaded() const { return !blocks_.empty(); }

  [[nodiscard]] int current_block() const { return blocks_.empty() ? -1 : current_; }
  // Moves to the start of a block (ignored when out of range or already there).
  void set_current_block(int index);
  [[nodiscard]] int position() const;
  // How far through the tape it is, and how long it is, in tape T-states (3.5 MHz): the periods
  // played, plus the part of the current one that has gone by while the motor runs. For showing the
  // tape (the reels turn through a long pause), not for timing.
  [[nodiscard]] std::int64_t elapsed_tstates() const;
  [[nodiscard]] std::int64_t length_tstates() const { return block_starts_.empty() ? 0 : block_starts_.back(); }
  // Where a block starts on the tape, in tape T-states (0 if out of range).
  [[nodiscard]] std::int64_t block_start_tstates(int index) const {
    return index >= 0 && index < static_cast<int>(block_starts_.size()) ? block_starts_[static_cast<std::size_t>(index)] : 0;
  }
  [[nodiscard]] bool playing() const { return playing_; }
  [[nodiscard]] bool ear_level() const { return level_; }
  // The level the EAR input sees while the tape is stopped (a machine feeds its own output back).
  void set_ear_level(bool level) { level_ = level; }

  // Starts playing from wherever the head is: a deck does not rewind when its motor stops, and a
  // loader that drops the motor between records (the CPC firmware) must carry on where it left off.
  void play();
  // Stops; on a block's last period this moves on to the next block (the Spectrum auto-stop's case).
  void stop() { stop(true); }
  // A transport simply running down (the CPC motor) passes advance_at_block_end = false so the gap
  // between records is still there when it restarts.
  void stop(bool advance_at_block_end);
  // Rewinds to the start.
  void rewind();

  // ---- recording (decision 20) ----
  // RECORD with PLAY: the deck stops playing and takes what the machine writes, `record_level` at each change of
  // its tape output, until stop(). What was recorded becomes a block (marked `recorded`) put in at the head's
  // place: before the current block when the head is at its start, else after it; the rest of the tape stays.
  // On an empty deck it is the tape's only block.
  void record();
  [[nodiscard]] bool recording() const { return recording_; }
  // The machine's tape output at `cpu_cycle` (a change, or not: unchanged levels are ignored).
  void record_level(bool level, std::int64_t cpu_cycle);
  // Whether any block is a recording (the tape has been recorded on).
  [[nodiscard]] bool has_recordings() const;
  void skip_block(bool forward);
  void reset() { rewind(); }

  // Called every CPU cycle; every 20 it brings the signal up to date for the tape-noise beeper.
  void tape_cycle() {
    if (playing_ && ++counter_ > 20) {
      counter_ = 0;
      host_.feed_beeper(ear_bit(host_.total_cycles()));
    }
  }
  // The EAR level at `cpu_cycle`.
  bool ear_bit(std::int64_t cpu_cycle);
  // Loader acceleration: CPU cycles from `cpu_cycle` to the next edge (the deck brought up to it
  // first; -1 if not playing); and that edge taken now, with `past` cycles of the pulse after it
  // already gone by (where the CPU would be when it saw the edge).
  [[nodiscard]] std::int64_t cycles_to_next_edge(std::int64_t cpu_cycle);
  void skip_edge(std::int64_t cpu_cycle, std::int64_t past);
  // The tape moved on `cycles` at once, short of the next edge (CPU cycles; a loader's skipped passes).
  void advance(std::int64_t cpu_cycle, std::int64_t cycles);
  // Restarts the activity timestamp (for a host that auto-stops after a quiet period).
  void reset_last_cycle_to_now() { last_cycle_ = host_.total_cycles(); }

  // The transport and signal state, and the blocks recorded on the tape (with their places: a state from before
  // a recording brings the tape back without it). The rest of the tape is media and is not saved here.
  void sync_state(emu::StateArchive& ar);

  // "(n of m) : description - key: value", as the notifications use.
  [[nodiscard]] std::string block_info(int index) const;

private:
  [[nodiscard]] int scale(int period) const {
    return cycles_per_tape_tstate_ == 1.0 ? period : static_cast<int>(period * cycles_per_tape_tstate_);
  }

  TapeHost& host_;
  double cycles_per_tape_tstate_;
  std::vector<TapeBlock> blocks_;
  std::vector<std::int64_t> block_starts_;  // each block's start, then the tape's end (from blocks_)
  // elapsed_tstates()'s running sum of the current block's played periods (a cache, not state)
  mutable int played_block_ = -1;
  mutable std::size_t played_count_ = 0;
  mutable std::int64_t played_tstates_ = 0;
  int counter_ = 0;
  int current_ = 0;
  int position_ = 0;
  bool playing_ = false;
  std::int64_t last_cycle_ = 0;
  int wait_edge_ = 0;
  bool level_ = false;

  void finish_recording();
  void rebuild_starts();
  bool recording_ = false;
  bool rec_level_ = false;           // the level being recorded
  std::int64_t rec_start_cycle_ = 0;  // where the recording began (CPU cycles)
  std::int64_t rec_emitted_ = 0;      // tape T-states recorded so far (periods are taken from the start, no drift)
  std::int64_t rec_last_cycle_ = 0;  // the last change
  TapeBlock rec_block_;
};

} // namespace vitrine::devices
