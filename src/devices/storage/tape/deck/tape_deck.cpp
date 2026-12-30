// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Emulation.Cores/Tapes/TapeDeck.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/tape/deck/tape_deck.h"

#include <algorithm>
#include <span>
#include <string>

namespace vitrine::devices {

void TapeDeck::rebuild_starts() {
  played_block_ = -1;
  block_starts_.assign(1, 0);
  for (const auto& block : blocks_) {
    std::int64_t length = 0;
    for (const int period : block.periods) {
      length += period;
    }
    block_starts_.push_back(block_starts_.back() + length);
  }
}

void TapeDeck::load(std::vector<TapeBlock> blocks) {
  stop(false);
  recording_ = false;
  blocks_ = std::move(blocks);
  rebuild_starts();
  current_ = 0;
  position_ = 0;
  wait_edge_ = 0;
}

void TapeDeck::eject() {
  stop(false);
  blocks_.clear();
  played_block_ = -1;
  block_starts_.clear();
  current_ = 0;
  position_ = 0;
  wait_edge_ = 0;
}

void TapeDeck::set_current_block(int index) {
  if (index == current_) {
    return;
  }
  if (index >= 0 && index < static_cast<int>(blocks_.size())) {
    current_ = index;
    position_ = 0;
  }
}

int TapeDeck::position() const {
  if (blocks_.empty() || current_ < 0 || position_ >= static_cast<int>(blocks_[static_cast<std::size_t>(current_)].periods.size())) {
    return 0;
  }
  return position_;
}

std::int64_t TapeDeck::elapsed_tstates() const {
  if (blocks_.empty() || current_ < 0 || current_ >= static_cast<int>(blocks_.size())) {
    return length_tstates();
  }
  const auto& periods = blocks_[static_cast<std::size_t>(current_)].periods;
  const auto done = std::min<std::size_t>(static_cast<std::size_t>(std::max(position_, 0)), periods.size());
  // The periods already played in this block, summed incrementally from the last call.
  if (played_block_ != current_ || played_count_ > done) {
    played_block_ = current_;
    played_count_ = 0;
    played_tstates_ = 0;
  }
  for (; played_count_ < done; ++played_count_) {
    played_tstates_ += periods[played_count_];
  }
  std::int64_t elapsed = block_starts_[static_cast<std::size_t>(current_)] + played_tstates_;
  // While the motor runs, part of the current period has gone by too (a long pause is one period).
  if (playing_ && done < periods.size()) {
    const auto into = static_cast<double>(host_.total_cycles() - last_cycle_) / cycles_per_tape_tstate_;
    elapsed += static_cast<std::int64_t>(std::clamp(into, 0.0, static_cast<double>(periods[done])));
  }
  return elapsed;
}

std::string TapeDeck::block_info(int index) const {
  const auto& bl = blocks_[static_cast<std::size_t>(index)];
  std::string s = "(" + std::to_string(index + 1) + " of " + std::to_string(blocks_.size()) + ") : " +
                  tape_block_type_name(bl.type);
  if (!bl.info.empty()) {
    s += " - ";
    s += tape_info_name(bl.info.front().first);
    s += ": " + bl.info.front().second;
  }
  return s;
}

void TapeDeck::play() {
  if (playing_) {
    return;
  }
  host_.notify_play();
  last_cycle_ = host_.total_cycles();
  // A part-played period cannot be resumed mid-flight, so the current one starts over; the
  // position itself is kept.
  wait_edge_ = 0;

  const int count = static_cast<int>(blocks_.size());
  if (count > 0 && current_ >= 0) {
    while (position_ >= static_cast<int>(blocks_[static_cast<std::size_t>(current_)].periods.size())) {
      position_ = 0;
      if (++current_ >= count) {
        break;
      }
    }
    if (current_ >= count) {
      rewind();  // end of tape
      return;
    }
    wait_edge_ = scale(blocks_[static_cast<std::size_t>(current_)].periods[static_cast<std::size_t>(position_)]);
    playing_ = true;
  }
}

void TapeDeck::stop(bool advance_at_block_end) {
  if (recording_) {
    finish_recording();
    return;
  }
  if (!playing_) {
    return;
  }
  host_.notify_stop();
  playing_ = false;

  const int count = static_cast<int>(blocks_.size());
  if (advance_at_block_end && current_ >= 0 &&
      position_ >= static_cast<int>(blocks_[static_cast<std::size_t>(current_)].periods.size()) - 1) {
    if (++current_ >= count) {
      current_ = -1;
    }
    wait_edge_ = 0;
    position_ = 0;
    if (current_ < 0 && count > 0) {
      current_ = 0;
    }
  }
  last_cycle_ = host_.total_cycles();
}

// ---- recording ----

void TapeDeck::record() {
  if (recording_) {
    return;
  }
  stop(false);
  recording_ = true;
  rec_start_cycle_ = rec_last_cycle_ = host_.total_cycles();
  rec_emitted_ = 0;
  rec_block_ = {};
  rec_block_.type = TapeBlockType::DirectRecording;
  rec_block_.recorded = true;
  rec_block_.add_info(TapeInfo::TextDescription, "Recorded");
  rec_block_.initial_level = rec_level_;
}

void TapeDeck::record_level(bool level, std::int64_t cpu_cycle) {
  if (!recording_ || level == rec_level_) {
    rec_level_ = level;
    return;
  }
  // the period at the old level, up to this change, in tape T-states (from the recording's start: no drift)
  const auto total = static_cast<std::int64_t>(static_cast<double>(cpu_cycle - rec_start_cycle_) / cycles_per_tape_tstate_);
  const auto period = total - rec_emitted_;
  if (period > 0) {
    rec_block_.add_period(static_cast<int>(std::min<std::int64_t>(period, 0x7FFFFFFF)), rec_level_);
    rec_emitted_ = total;
  }
  rec_level_ = level;
  rec_last_cycle_ = cpu_cycle;
}

void TapeDeck::finish_recording() {
  record_level(!rec_level_, host_.total_cycles());  // the last period, to now
  rec_level_ = !rec_level_;  // (the line didn't change: that was only to close the period)
  recording_ = false;
  last_cycle_ = host_.total_cycles();
  if (rec_block_.periods.empty()) {
    return;
  }
  // put in at the head: before the current block at its start, else after it
  int at = blocks_.empty() ? 0 : (position_ == 0 ? current_ : current_ + 1);
  at = std::clamp(at, 0, static_cast<int>(blocks_.size()));
  blocks_.insert(blocks_.begin() + at, std::move(rec_block_));
  rec_block_ = {};
  rebuild_starts();
  current_ = std::min(at + 1, static_cast<int>(blocks_.size()) - 1);
  position_ = at + 1 < static_cast<int>(blocks_.size()) ? 0 : static_cast<int>(blocks_[static_cast<std::size_t>(current_)].periods.size());
  wait_edge_ = 0;
}

bool TapeDeck::has_recordings() const {
  return std::ranges::any_of(blocks_, [](const TapeBlock& b) { return b.recorded; });
}

void TapeDeck::rewind() {
  stop();
  host_.notify_rewind();
  current_ = 0;
  position_ = 0;
  wait_edge_ = 0;
}

void TapeDeck::skip_block(bool forward) {
  const int count = static_cast<int>(blocks_.size());
  if (count == 0) {
    return;
  }
  int target = current_;
  if (forward) {
    target = current_ == count - 1 ? 0 : target + 1;
  } else {
    target = current_ == 0 ? count - 1 : target - 1;
  }
  const auto info = block_info(target);
  if (forward) {
    host_.notify_next_block(info);
  } else {
    host_.notify_prev_block(info);
  }
  set_current_block(target);
}

bool TapeDeck::ear_bit(std::int64_t cpu_cycle) {
  std::int64_t cycles = cpu_cycle - last_cycle_;
  const bool is48k = host_.is_48k_mode();

  if (!playing_) {
    last_cycle_ = cpu_cycle;
    return false;
  }
  if (current_ < 0) {
    rewind();  // end of tape
    return level_;
  }

  const int count = static_cast<int>(blocks_.size());
  while (cycles >= wait_edge_) {
    cycles -= wait_edge_;

    if (position_ == 0 && playing_) {
      host_.notify_playing_block(block_info(current_));
    }
    ++position_;

    if (position_ >= static_cast<int>(blocks_[static_cast<std::size_t>(current_)].periods.size())) {
      if (blocks_[static_cast<std::size_t>(current_)].periods.empty()) {
        host_.notify_skip_block(block_info(current_));  // skipped because it is empty
      }
      // Skip empty blocks, acting on any commands.
      while (position_ >= static_cast<int>(blocks_[static_cast<std::size_t>(current_)].periods.size())) {
        const auto command = blocks_[static_cast<std::size_t>(current_)].command;
        bool should_stop = false;
        if (command == TapeCommand::StopTheTape || (command == TapeCommand::StopTheTape48K && is48k)) {
          host_.notify_stopped_auto();
          should_stop = true;
          if (current_ >= count) {
            rewind();
          } else {
            stop();
          }
          host_.notify_stop_command();
        }
        if (should_stop) {
          break;
        }
        position_ = 0;
        if (++current_ >= count) {
          break;
        }
      }
      if (current_ >= count) {
        current_ = -1;
        rewind();
        return level_;
      }
    }

    const auto& block = blocks_[static_cast<std::size_t>(current_)];
    wait_edge_ = position_ < static_cast<int>(block.periods.size()) ? scale(block.periods[static_cast<std::size_t>(position_)]) : 0;
    // Blocks with an explicit level per period use it; blocks that only list periods (pure tones,
    // pulse sequences) toggle, which is what a datacorder does.
    if (position_ < static_cast<int>(block.levels.size())) {
      level_ = block.levels[static_cast<std::size_t>(position_)] != 0;
    } else {
      level_ = !level_;
    }
  }
  last_cycle_ = cpu_cycle - cycles;
  return level_;
}

std::int64_t TapeDeck::cycles_to_next_edge(std::int64_t cpu_cycle) {
  ear_bit(cpu_cycle);
  if (!playing_ || current_ < 0) {
    return -1;
  }
  return wait_edge_ - (cpu_cycle - last_cycle_);
}

void TapeDeck::skip_edge(std::int64_t cpu_cycle, std::int64_t past) {
  ear_bit(cpu_cycle);
  if (!playing_) {
    return;
  }
  last_cycle_ = cpu_cycle - wait_edge_ - past;  // the rest of the pulse, and `past` of the next, gone by
  ear_bit(cpu_cycle);
}

void TapeDeck::advance(std::int64_t cpu_cycle, std::int64_t cycles) {
  ear_bit(cpu_cycle);
  if (!playing_ || cycles <= 0) {
    return;
  }
  last_cycle_ -= cycles;
  ear_bit(cpu_cycle);
}

void TapeDeck::sync_state(emu::StateArchive& ar) {
  ar.section("TapeDeck", 1, [&] {
    ar.sync("counter", counter_);
    ar.sync("current_block", current_);
    ar.sync("position", position_);
    ar.sync("playing", playing_);
    ar.sync("last_cycle", last_cycle_);
    ar.sync("wait_edge", wait_edge_);
    ar.sync("level", level_);
    ar.section("recording", 2, [&] {
      // (ints as a count and the values)
      const auto sync_ints = [&](const std::string& name, std::vector<std::int32_t>& v) {
        auto n = static_cast<std::uint32_t>(v.size());
        ar.sync(name + "_count", n);
        if (ar.is_reading()) {
          v.resize(n);
        }
        ar.sync_array(name, std::span(v));
      };
      ar.sync("recording", recording_);
      ar.sync("level", rec_level_);
      ar.sync("start_cycle", rec_start_cycle_);
      ar.sync("emitted", rec_emitted_);
      ar.sync("last_cycle", rec_last_cycle_);
      sync_ints("periods", rec_block_.periods);
      ar.sync_vector("levels", rec_block_.levels);
      // The recording under way is a block like record() makes, or stop() would put it in unmarked (version 1 kept
      // only its periods and levels, so a state loaded during a recording lost it from the written tape).
      bool rec_initial = rec_block_.initial_level;
      if (ar.section_version() >= 2) {
        ar.sync("initial_level", rec_initial);
      }
      if (ar.is_reading()) {
        TapeBlock b;
        b.type = TapeBlockType::DirectRecording;
        b.recorded = true;
        b.add_info(TapeInfo::TextDescription, "Recorded");
        b.initial_level = rec_initial;
        b.periods = std::move(rec_block_.periods);
        b.levels = std::move(rec_block_.levels);
        rec_block_ = std::move(b);
      }
      // the recorded blocks on the tape, with their places; loading takes the tape back to its own blocks first
      std::vector<std::int32_t> places;
      std::vector<std::int32_t> lengths;
      std::vector<std::int32_t> periods;
      std::vector<std::uint8_t> levels;
      std::vector<std::uint8_t> initial;
      if (!ar.is_reading()) {
        for (std::size_t i = 0; i < blocks_.size(); ++i) {
          const auto& b = blocks_[i];
          if (!b.recorded) {
            continue;
          }
          places.push_back(static_cast<std::int32_t>(i));
          lengths.push_back(static_cast<std::int32_t>(b.periods.size()));
          periods.insert(periods.end(), b.periods.begin(), b.periods.end());
          levels.insert(levels.end(), b.levels.begin(), b.levels.end());
          initial.push_back(b.initial_level ? 1 : 0);
        }
      }
      sync_ints("places", places);
      sync_ints("lengths", lengths);
      sync_ints("block_periods", periods);
      ar.sync_vector("block_levels", levels);
      ar.sync_vector("block_initial", initial);
      if (ar.is_reading()) {
        std::erase_if(blocks_, [](const TapeBlock& b) { return b.recorded; });
        std::size_t p = 0;
        for (std::size_t k = 0; k < places.size(); ++k) {
          TapeBlock b;
          b.type = TapeBlockType::DirectRecording;
          b.recorded = true;
          b.add_info(TapeInfo::TextDescription, "Recorded");
          b.initial_level = k < initial.size() && initial[k] != 0;
          const auto n = static_cast<std::size_t>(std::max(0, lengths[k]));
          for (std::size_t j = 0; j < n && p < periods.size(); ++j, ++p) {
            b.add_period(periods[p], p < levels.size() && levels[p] != 0);
          }
          const auto at = std::clamp<std::size_t>(static_cast<std::size_t>(std::max(0, places[k])), 0, blocks_.size());
          blocks_.insert(blocks_.begin() + static_cast<std::ptrdiff_t>(at), std::move(b));
        }
        rebuild_starts();
      }
    });
  });
}

} // namespace vitrine::devices
