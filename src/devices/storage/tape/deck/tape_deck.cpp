// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Emulation.Cores/Tapes/TapeDeck.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/tape/deck/tape_deck.h"

#include <algorithm>

namespace vitrine::devices {

void TapeDeck::load(std::vector<TapeBlock> blocks) {
  stop(false);
  blocks_ = std::move(blocks);
  played_block_ = -1;
  block_starts_.assign(1, 0);
  for (const auto& block : blocks_) {
    std::int64_t length = 0;
    for (const int period : block.periods) {
      length += period;
    }
    block_starts_.push_back(block_starts_.back() + length);
  }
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
  });
}

} // namespace vitrine::devices
