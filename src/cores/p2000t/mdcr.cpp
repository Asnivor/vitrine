// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Erwin Jansen
// Derived from: MAME @ db241df3f0 src/devices/machine/mdcr.cpp, mdcr.h (the Philips MDCR220 mini digital cassette
//               recorder: its transport, phase decoder, ports and recording) and
//               src/lib/formats/p2000t_cas.cpp (the .cas tape waveform)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//               The tape is a list of Vitrine TapeBlocks timed in 3.5 MHz T-states; the phase decoder
//               runs in integer 1/35 MHz time units (10 to a tape T-state, 14 to a CPU cycle).

#include "cores/p2000t/mdcr.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <string>

namespace vitrine::cores::p2000t {

namespace {

constexpr std::int64_t kTapeTstatesPerSecond = 3'500'000;
constexpr std::int64_t kHalfBitTstates = 294;  // 84 us at 3.5 MHz
constexpr std::int64_t kBotGapTstates = 1 * kTapeTstatesPerSecond;
constexpr std::int64_t kBobGapTstates = 1'802'500;  // 0.515 s
constexpr std::int64_t kMarkGapTstates = 297'500;   // 0.085 s
constexpr std::int64_t kEndGapTstates = 542'500;    // 0.155 s
constexpr std::int64_t kEotGapTstates = 6'300'000;  // 1.8 s

constexpr std::size_t kCasBlock = 1280;

void add_run(devices::TapeBlock& block, std::int64_t tstates, bool level) {
  if (tstates <= 0) {
    return;
  }
  if (!block.levels.empty() && (block.levels.back() != 0) == level) {
    block.periods.back() += static_cast<int>(tstates);
    return;
  }
  block.add_period(static_cast<int>(tstates), level);
}

void add_bit(devices::TapeBlock& block, bool bit) {
  add_run(block, kHalfBitTstates, bit);
  add_run(block, kHalfBitTstates, !bit);
}

void update_checksum(std::uint16_t& checksum, bool bit) {
  // Reverse engineered from the monitor ROM (MAME's p2000t_cas.cpp, from ROM 07AC-07C5).
  std::uint8_t e = static_cast<std::uint8_t>(checksum & 0xFF);
  std::uint8_t d = static_cast<std::uint8_t>((checksum >> 8) & 0xFF);
  e = static_cast<std::uint8_t>(e ^ (bit ? 1 : 0));
  if ((e & 0x01) != 0) {
    e = static_cast<std::uint8_t>(e ^ 0x02);
    d = static_cast<std::uint8_t>(d ^ 0x40);
  }
  const std::uint16_t value = static_cast<std::uint16_t>((static_cast<std::uint16_t>(d) << 8) | e);
  checksum = static_cast<std::uint16_t>((value >> 1) | (value << 15));
}

void add_byte(devices::TapeBlock& block, std::uint8_t byte, std::uint16_t* checksum) {
  for (int i = 0; i < 8; ++i) {
    const bool bit = ((byte >> i) & 0x01) != 0;
    if (checksum != nullptr) {
      update_checksum(*checksum, bit);
    }
    add_bit(block, bit);
  }
}

void add_bytes(devices::TapeBlock& block, std::span<const std::uint8_t> bytes, std::uint16_t* checksum) {
  for (const std::uint8_t byte : bytes) {
    add_byte(block, byte, checksum);
  }
}

std::string header_title(std::span<const std::uint8_t> block, const std::string& name) {
  if (block.size() < 0x50) {
    return name;
  }
  std::string file;
  for (std::size_t i = 0; i < 8; ++i) {
    const std::uint8_t c = block[0x36 + i];
    if (c >= 0x20 && c < 0x7F) {
      file.push_back(static_cast<char>(c));
    }
  }
  while (!file.empty() && file.back() == ' ') {
    file.pop_back();
  }
  std::string extension;
  for (std::size_t i = 0; i < 3; ++i) {
    const std::uint8_t c = block[0x3E + i];
    if (c >= 0x20 && c < 0x7F) {
      extension.push_back(static_cast<char>(c));
    }
  }
  while (!extension.empty() && extension.back() == ' ') {
    extension.pop_back();
  }
  if (file.empty()) {
    return name;
  }
  return extension.empty() ? file : file + "." + extension;
}

} // namespace

std::vector<devices::TapeBlock> read_p2000t_cas(std::span<const std::uint8_t> image, const std::string& name) {
  if (image.empty() || image.size() % kCasBlock != 0) {
    throw devices::TapeFormatError("Not a P2000T .cas tape (the size is not a multiple of 1280 bytes)");
  }
  std::vector<devices::TapeBlock> blocks;
  const std::size_t count = image.size() / kCasBlock;
  constexpr std::array<std::uint8_t, 4> kBlockMark = {0xAA, 0x00, 0x00, 0xAA};
  for (std::size_t index = 0; index < count; ++index) {
    const auto raw = image.subspan(index * kCasBlock, kCasBlock);
    devices::TapeBlock block;
    block.type = devices::TapeBlockType::CasData;
    block.data.assign(raw.begin(), raw.end());
    block.add_info(devices::TapeInfo::Title, header_title(raw, name));
    block.add_info(devices::TapeInfo::Bytes, std::to_string(kCasBlock));
    if (index == 0) {
      add_run(block, kBotGapTstates, false);
    }
    add_run(block, kBobGapTstates, false);
    add_bytes(block, kBlockMark, nullptr);
    add_run(block, kMarkGapTstates, false);
    add_byte(block, 0xAA, nullptr);
    std::uint16_t checksum = 0;
    add_bytes(block, raw.subspan(0x30, 32), &checksum);
    add_bytes(block, raw.subspan(0x100, 1024), &checksum);
    add_byte(block, static_cast<std::uint8_t>(checksum & 0xFF), nullptr);
    add_byte(block, static_cast<std::uint8_t>(checksum >> 8), nullptr);
    add_byte(block, 0xAA, nullptr);
    add_run(block, kEndGapTstates, false);
    if (index + 1 == count) {
      add_run(block, kEotGapTstates, false);
    }
    blocks.push_back(std::move(block));
  }
  return blocks;
}

std::vector<devices::TapeBlock> blank_tape_blocks() {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::Pause;
  block.add_info(devices::TapeInfo::TextDescription, "Blank tape");
  block.add_period(static_cast<int>(300 * kTapeTstatesPerSecond), false);
  std::vector<devices::TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

// ---- the phase decoder ----

void Mdcr::PhaseDecoder::reset() {
  last_signal_ = false;
  current_clock_ = 0;
  clock_period_ = 0;
  needs_sync_ = kSyncBits;
}

bool Mdcr::PhaseDecoder::pull_bit() {
  if (bit_place_ == 0) {
    return false;
  }
  const bool result = (bit_queue_ & 0x01) != 0;
  --bit_place_;
  bit_queue_ = static_cast<std::uint8_t>(bit_queue_ >> 1);
  return result;
}

bool Mdcr::PhaseDecoder::within_tolerance(std::int64_t x, std::int64_t y) const {
  // MAME: y * (1 - 0.15) < x < y * (1 + 0.15).
  return 100 * x > 85 * y && 100 * x < 115 * y;
}

void Mdcr::PhaseDecoder::add_bit(bool bit) {
  if (bit) {
    bit_queue_ = static_cast<std::uint8_t>(bit_queue_ | (1u << bit_place_));
  } else {
    bit_queue_ = static_cast<std::uint8_t>(bit_queue_ & ~(1u << bit_place_));
  }
  if (bit_place_ <= kQueueDelay) {
    ++bit_place_;
  }
  current_clock_ = 0;
}

bool Mdcr::PhaseDecoder::sync_signal(bool state) {
  --needs_sync_;
  if (needs_sync_ == kSyncBits - 1) {
    // We can only synchronise when we go up on the first bit.
    if (state) {
      add_bit(true);
    }
    return false;
  }
  if (clock_period_ != 0 && !within_tolerance(current_clock_, clock_period_)) {
    // Clock is way off.
    reset();
    return false;
  }
  const int div = kSyncBits - needs_sync_ - 1;
  clock_period_ = ((div - 1) * clock_period_ + current_clock_) / div;
  add_bit(state);
  return true;
}

bool Mdcr::PhaseDecoder::signal(bool state, std::int64_t delay) {
  current_clock_ += delay;
  if (state == last_signal_) {
    if (needs_sync_ == 0 && current_clock_ > clock_period_ && !within_tolerance(current_clock_, clock_period_)) {
      // At the last bit of a sequence only the reference signal remains: produce one last clock.
      reset();
      return true;
    }
    return false;
  }
  // A transition happened.
  last_signal_ = state;
  if (needs_sync_ > 0) {
    // We have not yet determined our clock period.
    return sync_signal(state);
  }
  // Within the current clock?
  if (within_tolerance(current_clock_, clock_period_)) {
    add_bit(state);
    return true;
  }
  // Out of sync: the clock is way out of bounds.
  if (current_clock_ > clock_period_) {
    reset();
  }
  // Likely halfway through a clock period.
  return false;
}

std::int64_t Mdcr::PhaseDecoder::units_to_timeout() const {
  if (needs_sync_ != 0 || clock_period_ <= 0) {
    return std::numeric_limits<std::int64_t>::max();
  }
  // Timeout when current_clock > clock_period and not within tolerance: 100 x >= 115 y.
  const std::int64_t threshold = (115 * clock_period_ + 99) / 100;
  if (current_clock_ >= threshold) {
    return 0;
  }
  return threshold - current_clock_;
}

// ---- the recorder ----

Mdcr::Mdcr() = default;

void Mdcr::rebuild_runs() {
  runs_.clear();
  block_starts_.clear();
  length_ = 0;
  std::int64_t tstates = 0;
  for (const auto& block : blocks_) {
    block_starts_.push_back(tstates * kUnitsPerTstate);
    for (const int period : block.periods) {
      if (period > 0) {
        tstates += period;
      }
    }
  }
  block_starts_.push_back(tstates * kUnitsPerTstate);
  const auto signal = devices::tape_signal(blocks_);
  for (const auto& run : signal) {
    if (run.tstates <= 0) {
      continue;
    }
    const std::int64_t duration = static_cast<std::int64_t>(run.tstates) * kUnitsPerTstate;
    if (!runs_.empty() && runs_.back().level == run.level) {
      runs_.back().end += duration;
    } else {
      runs_.push_back({length_, length_ + duration, run.level});
    }
    length_ += duration;
  }
}

void Mdcr::load(std::vector<devices::TapeBlock> blocks, int64_t now_units) {
  last_time_ = now_units;
  blocks_ = std::move(blocks);
  position_ = 0;
  loaded_ = !blocks_.empty();
  dirty_ = false;
  recording_ = false;
  record_armed_ = false;
  motor_on_ = false;
  fwd_bit_ = false;
  rev_bit_ = false;
  manual_fwd_ = false;
  manual_rev_ = false;
  moving_fwd_ = true;
  line_fwd_ = false;
  rdc_ = false;
  rda_ = false;
  decoder_.reset();
  rebuild_runs();
}

void Mdcr::eject(int64_t now_units) {
  last_time_ = now_units;
  blocks_.clear();
  runs_.clear();
  block_starts_.clear();
  length_ = 0;
  position_ = 0;
  loaded_ = false;
  dirty_ = false;
  recording_ = false;
  record_armed_ = false;
  motor_on_ = false;
  fwd_bit_ = false;
  rev_bit_ = false;
  manual_fwd_ = false;
  manual_rev_ = false;
  rdc_ = false;
  rda_ = false;
  decoder_.reset();
}

void Mdcr::new_bit() {
  rdc_ = !rdc_;
  rda_ = decoder_.pull_bit();
}

bool Mdcr::read_clock() const {
  // Cross talk on the wires when writing: the clock always reads false.
  if (recording_) {
    return false;
  }
  return line_fwd_ ? rdc_ : rda_;
}

bool Mdcr::read_data() const {
  return line_fwd_ ? rda_ : rdc_;
}

bool Mdcr::at_end_or_start(int64_t now_units) {
  advance_to(now_units);
  const bool bet = motor_on_ && (position_ <= 0 || position_ >= length_);
  if (bet) {
    decoder_.reset();
  }
  return bet;
}

bool Mdcr::tape_level(int64_t now_units) {
  advance_to(now_units);
  if (recording_) {
    return rec_level_;
  }
  if (!motor_on_ || runs_.empty() || length_ <= 0) {
    return false;
  }
  // the run under the head: with the tape going back, the one before a border
  const auto run = moving_fwd_ ? std::ranges::upper_bound(runs_, position_, {}, &Run::end)
                               : std::ranges::lower_bound(runs_, position_, {}, &Run::start);
  if (moving_fwd_) {
    return run != runs_.end() && run->level;
  }
  return run != runs_.begin() && std::prev(run)->level;
}

std::uint8_t Mdcr::port_input(int64_t now_units) {
  advance_to(now_units);
  std::uint8_t data = 0;
  if (!write_enabled()) {
    data = static_cast<std::uint8_t>(data | 0x08);
  }
  if (!loaded_) {
    data = static_cast<std::uint8_t>(data | 0x10);
  }
  if (!at_end_or_start(now_units)) {
    data = static_cast<std::uint8_t>(data | 0x20);
  }
  if (read_clock()) {
    data = static_cast<std::uint8_t>(data | 0x40);
  }
  if (!read_data()) {
    data = static_cast<std::uint8_t>(data | 0x80);
  }
  return data;
}

void Mdcr::wdc(int state, int64_t now_units) {
  if (state != 0) {
    write_bit(wda_, now_units);
  }
}

void Mdcr::forward_transport(int64_t now_units) {
  advance_to(now_units);
  // A forward pulse of 1 us < T < 20 us resets the phase decoder.
  constexpr std::int64_t kResetPulseUnits = 700;  // 20 us at 35 MHz
  if (fwd_pulse_seen_ && (now_units - fwd_pulse_time_) < kResetPulseUnits) {
    decoder_.reset();
  }
  fwd_pulse_time_ = now_units;
  fwd_pulse_seen_ = true;
  line_fwd_ = true;
  moving_fwd_ = true;
  motor_on_ = true;
}

void Mdcr::reverse_transport(int64_t now_units) {
  advance_to(now_units);
  if (recording_) {
    finish_recording(now_units);
  }
  line_fwd_ = false;
  moving_fwd_ = false;
  motor_on_ = true;
}

void Mdcr::stop_transport(int64_t now_units) {
  advance_to(now_units);
  if (recording_) {
    finish_recording(now_units);
  }
  motor_on_ = false;
}

void Mdcr::fwd(int state, int64_t now_units) {
  advance_to(now_units);
  fwd_bit_ = state != 0;
  if (fwd_bit_) {
    // MAME calls forward() on every write with the forward line high (so a pulse shorter than
    // 20 us resets the phase decoder).
    forward_transport(now_units);
  } else if (!rev_bit_ && !manual_rev_ && !manual_fwd_) {
    stop_transport(now_units);
  }
}

void Mdcr::rev(int state, int64_t now_units) {
  advance_to(now_units);
  rev_bit_ = state != 0;
  if (rev_bit_) {
    // MAME's rewind() clears the forward state and runs the tape backwards.
    fwd_bit_ = false;
    reverse_transport(now_units);
  } else if (!fwd_bit_ && !manual_fwd_ && !manual_rev_) {
    stop_transport(now_units);
  }
}

void Mdcr::write_bit(bool value, int64_t now_units) {
  advance_to(now_units);
  if (!recording_) {
    recording_ = true;
    rec_start_pos_ = position_;
    rec_last_change_ = 0;
    rec_emitted_tstates_ = 0;
    rec_block_ = {};
    rec_block_.type = devices::TapeBlockType::DirectRecording;
    rec_block_.recorded = true;
    rec_block_.add_info(devices::TapeInfo::TextDescription, "Recorded");
    rec_level_ = value;
  } else {
    const std::int64_t relative = position_ - rec_start_pos_;
    if (relative > rec_last_change_) {
      add_recorded_run(relative, rec_level_);
      rec_last_change_ = relative;
    }
    rec_level_ = value;
  }
  decoder_.reset();
}

void Mdcr::add_recorded_run(std::int64_t relative_units, bool level) {
  if (relative_units <= 0) {
    return;
  }
  const std::int64_t target_tstates = (relative_units + 5) / 10;
  const std::int64_t duration = target_tstates - rec_emitted_tstates_;
  if (duration > 0) {
    rec_block_.add_period(static_cast<int>(duration), level);
    rec_emitted_tstates_ = target_tstates;
  }
}

void Mdcr::finish_recording(int64_t now_units) {
  if (!recording_) {
    return;
  }
  advance_to(now_units);
  const std::int64_t relative = position_ - rec_start_pos_;
  if (relative > rec_last_change_) {
    add_recorded_run(relative, rec_level_);
    rec_last_change_ = relative;
  }
  recording_ = false;
  if (!rec_block_.periods.empty()) {
    const std::int64_t old_length = length_;
    // The tape before the first write was erased (silence): keep that leading gap from the tape's
    // start (the transport rewinds before CSAVE, so the first write is at the tape's position).
    devices::TapeBlock finished = rec_block_;
    if (rec_start_pos_ > 0) {
      const auto lead_tstates = static_cast<int>((rec_start_pos_ + 5) / 10);
      if (lead_tstates > 0) {
        devices::TapeBlock lead;
        lead.add_period(lead_tstates, false);
        lead.periods.insert(lead.periods.end(), finished.periods.begin(), finished.periods.end());
        lead.levels.insert(lead.levels.end(), finished.levels.begin(), finished.levels.end());
        lead.type = finished.type;
        lead.recorded = true;
        lead.data = finished.data;
        lead.info = finished.info;
        finished = std::move(lead);
      }
    }
    // The rest of the blank tape (or what follows the recording) is still there as erased tape, so
    // the transport does not think it has reached the end when the ROM rewinds/starts the motor
    // again after CSAVE.
    std::int64_t new_length = 0;
    for (const int period : finished.periods) {
      if (period > 0) {
        new_length += static_cast<std::int64_t>(period) * kUnitsPerTstate;
      }
    }
    if (old_length > new_length) {
      const auto tail = static_cast<int>((old_length - new_length) / kUnitsPerTstate);
      if (tail > 0) {
        finished.add_period(tail, false);
      }
    }
    blocks_.clear();
    blocks_.push_back(std::move(finished));
    rec_block_ = {};
    rebuild_runs();
    dirty_ = true;
    position_ = std::min(position_, length_);
  } else {
    rec_block_ = {};
  }
}

void Mdcr::advance_to(int64_t now_units) {
  if (now_units < last_time_) {
    last_time_ = now_units;
    return;
  }
  const std::int64_t dt = now_units - last_time_;
  last_time_ = now_units;
  if (dt <= 0 || !motor_on_) {
    return;
  }
  if (recording_) {
    if (moving_fwd_) {
      position_ += dt;
      if (length_ > 0 && position_ > length_) {
        position_ = length_;
      }
    }
    return;
  }
  std::int64_t remaining = dt;
  const int direction = moving_fwd_ ? 1 : -1;
  while (remaining > 0) {
    bool level = false;
    std::int64_t distance = 0;
    bool can_move = false;
    if (runs_.empty() || length_ <= 0) {
      break;
    }
    if (moving_fwd_) {
      if (position_ < length_) {
        std::size_t lo = 0, hi = runs_.size();
        while (lo < hi) {
          const std::size_t mid = (lo + hi) / 2;
          if (runs_[mid].end <= position_) {
            lo = mid + 1;
          } else {
            hi = mid;
          }
        }
        if (lo < runs_.size()) {
          level = runs_[lo].level;
          distance = runs_[lo].end - position_;
          can_move = true;
        }
      }
    } else {
      if (position_ > 0) {
        std::size_t lo = 0, hi = runs_.size();
        while (lo < hi) {
          const std::size_t mid = (lo + hi) / 2;
          if (runs_[mid].start < position_) {
            lo = mid + 1;
          } else {
            hi = mid;
          }
        }
        if (lo > 0) {
          const auto& run = runs_[lo - 1];
          level = run.level;
          distance = position_ - run.start;
          if (distance <= 0) {
            // At a run boundary moving backwards: the previous run's level is crossed at once.
            level = lo >= 2 ? runs_[lo - 2].level : run.level;
            distance = 1;
          }
          can_move = true;
        }
      }
    }
    if (!can_move) {
      break;
    }
    if (!decoder_.state_is(level)) {
      const bool new_bit_event = decoder_.signal(level, 0);
      if (new_bit_event) {
        new_bit();
      }
      continue;
    }
    std::int64_t timeout = std::numeric_limits<std::int64_t>::max();
    if (decoder_.synced() && decoder_.clock_period() > 0 && decoder_.state_is(level)) {
      timeout = decoder_.units_to_timeout();
    }
    std::int64_t step = remaining;
    if (distance > 0 && distance < step) {
      step = distance;
    }
    if (timeout < step) {
      step = timeout;
    }
    if (step == 0) {
      const bool new_bit_event = decoder_.signal(level, 0);
      if (new_bit_event) {
        new_bit();
      }
      if (!new_bit_event) {
        break;
      }
      continue;
    }
    const bool new_bit_event = decoder_.signal(level, step);
    if (new_bit_event) {
      new_bit();
    }
    position_ += direction * step;
    if (position_ < 0) {
      position_ = 0;
    }
    if (position_ > length_) {
      position_ = length_;
    }
    remaining -= step;
  }
}

bool Mdcr::fast_forward_until_rdc_change(int64_t now_units, int64_t max_units) {
  advance_to(now_units);
  if (!motor_on_ || recording_ || !moving_fwd_ || runs_.empty()) {
    return false;
  }
  const bool before = read_clock();
  const std::int64_t saved_position = position_;
  const PhaseDecoder saved_decoder = decoder_;
  const bool saved_rdc = rdc_;
  const bool saved_rda = rda_;
  std::int64_t moved = 0;
  bool changed = false;
  int guard = 0;
  while (guard++ < 100000 && position_ < length_ && moved <= max_units) {
    bool level = false;
    std::int64_t distance = 0;
    std::size_t lo = 0, hi = runs_.size();
    while (lo < hi) {
      const std::size_t mid = (lo + hi) / 2;
      if (runs_[mid].end <= position_) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    if (lo >= runs_.size()) {
      break;
    }
    level = runs_[lo].level;
    distance = runs_[lo].end - position_;
    if (!decoder_.state_is(level)) {
      const bool new_bit_event = decoder_.signal(level, 0);
      if (new_bit_event) {
        new_bit();
        if (read_clock() != before) {
          changed = true;
          break;
        }
      }
      continue;
    }
    std::int64_t timeout = std::numeric_limits<std::int64_t>::max();
    if (decoder_.synced() && decoder_.clock_period() > 0 && decoder_.state_is(level)) {
      timeout = decoder_.units_to_timeout();
    }
    std::int64_t step = std::min(distance, timeout);
    if (step <= 0) {
      const bool new_bit_event = decoder_.signal(level, 0);
      if (new_bit_event) {
        new_bit();
        if (read_clock() != before) {
          changed = true;
          break;
        }
      }
      if (!new_bit_event) {
        break;
      }
      continue;
    }
    if (moved + step > max_units) {
      break;
    }
    const bool new_bit_event = decoder_.signal(level, step);
    if (new_bit_event) {
      new_bit();
    }
    position_ = std::min(position_ + step, length_);
    moved += step;
    if (read_clock() != before) {
      changed = true;
      break;
    }
  }
  if (!changed) {
    position_ = saved_position;
    decoder_ = saved_decoder;
    rdc_ = saved_rdc;
    rda_ = saved_rda;
  }
  return changed;
}

void Mdcr::manual_play(int64_t now_units) {
  advance_to(now_units);
  manual_fwd_ = true;
  manual_rev_ = false;
  record_armed_ = false;
  forward_transport(now_units);
}

void Mdcr::manual_stop(int64_t now_units) {
  advance_to(now_units);
  manual_fwd_ = false;
  manual_rev_ = false;
  record_armed_ = false;
  if (fwd_bit_) {
    forward_transport(now_units);
  } else if (rev_bit_) {
    reverse_transport(now_units);
  } else {
    stop_transport(now_units);
  }
}

void Mdcr::manual_rewind(int64_t now_units) {
  advance_to(now_units);
  manual_fwd_ = false;
  manual_rev_ = false;
  record_armed_ = false;
  if (!fwd_bit_ && !rev_bit_) {
    stop_transport(now_units);
  }
  position_ = 0;
  decoder_.reset();
}

void Mdcr::manual_record(int64_t now_units) {
  advance_to(now_units);
  manual_fwd_ = true;
  manual_rev_ = false;
  record_armed_ = true;
  forward_transport(now_units);
}

void Mdcr::seek_block(std::size_t index, int64_t now_units) {
  if (index >= blocks_.size()) {
    return;
  }
  advance_to(now_units);
  position_ = block_starts_[index];
  if (position_ > length_) {
    position_ = length_;
  }
  decoder_.reset();
}

int Mdcr::current_block() const {
  if (blocks_.empty() || block_starts_.empty()) {
    return -1;
  }
  auto it = std::upper_bound(block_starts_.begin(), block_starts_.end(), position_);
  int index = static_cast<int>(it - block_starts_.begin()) - 1;
  if (index < 0) {
    index = 0;
  }
  if (index >= static_cast<int>(blocks_.size())) {
    index = static_cast<int>(blocks_.size()) - 1;
  }
  return index;
}

void Mdcr::sync_state(emu::StateArchive& ar) {
  ar.section("MDCR", 1, [&] {
    ar.sync("position", position_);
    ar.sync("last_time", last_time_);
    ar.sync("fwd_bit", fwd_bit_);
    ar.sync("rev_bit", rev_bit_);
    ar.sync("manual_fwd", manual_fwd_);
    ar.sync("manual_rev", manual_rev_);
    ar.sync("motor_on", motor_on_);
    ar.sync("moving_fwd", moving_fwd_);
    ar.sync("line_fwd", line_fwd_);
    ar.sync("record_armed", record_armed_);
    ar.sync("fwd_pulse_time", fwd_pulse_time_);
    ar.sync("fwd_pulse_seen", fwd_pulse_seen_);
    ar.sync("recording", recording_);
    ar.sync("wda", wda_);
    ar.sync("rec_level", rec_level_);
    ar.sync("rec_start_pos", rec_start_pos_);
    ar.sync("rec_last_change", rec_last_change_);
    ar.sync("rec_emitted_tstates", rec_emitted_tstates_);
    ar.sync("rdc", rdc_);
    ar.sync("rda", rda_);
    ar.section("decoder", 1, [&] {
      ar.sync("last_signal", decoder_.last_signal_);
      ar.sync("needs_sync", decoder_.needs_sync_);
      ar.sync("bit_queue", decoder_.bit_queue_);
      ar.sync("bit_place", decoder_.bit_place_);
      ar.sync("current_clock", decoder_.current_clock_);
      ar.sync("clock_period", decoder_.clock_period_);
    });
    // The in-progress recorded block and any recorded blocks on the tape (media itself is the host's).
    const auto sync_block = [&](const char* name, devices::TapeBlock& block) {
      ar.section(name, 1, [&] {
        auto count = static_cast<std::uint32_t>(block.periods.size());
        ar.sync("count", count);
        if (ar.is_reading()) {
          block.periods.resize(count);
          block.levels.resize(count);
        }
        ar.sync_array("periods", std::span(block.periods));
        ar.sync_vector("levels", block.levels);
        ar.sync("recorded", block.recorded);
      });
    };
    sync_block("rec_block", rec_block_);
    std::vector<std::uint32_t> places;
    if (!ar.is_reading()) {
      for (std::size_t i = 0; i < blocks_.size(); ++i) {
        if (blocks_[i].recorded) {
          places.push_back(static_cast<std::uint32_t>(i));
        }
      }
    }
    auto place_count = static_cast<std::uint32_t>(places.size());
    ar.sync("recorded_count", place_count);
    if (ar.is_reading()) {
      places.resize(place_count);
    }
    ar.sync_array("recorded_places", std::span(places));
    std::vector<devices::TapeBlock> recorded;
    if (!ar.is_reading()) {
      for (const std::uint32_t place : places) {
        if (place < blocks_.size()) {
          recorded.push_back(blocks_[place]);
        }
      }
    }
    auto recorded_count = static_cast<std::uint32_t>(recorded.size());
    ar.sync("recorded_blocks", recorded_count);
    if (ar.is_reading()) {
      recorded.resize(recorded_count);
    }
    for (std::size_t i = 0; i < recorded.size(); ++i) {
      sync_block("recorded_block", recorded[i]);
    }
    if (ar.is_reading()) {
      std::erase_if(blocks_, [](const devices::TapeBlock& b) { return b.recorded; });
      for (std::size_t i = 0; i < recorded.size() && i < places.size(); ++i) {
        const auto at = std::min<std::size_t>(places[i], blocks_.size());
        blocks_.insert(blocks_.begin() + static_cast<std::ptrdiff_t>(at), recorded[i]);
      }
      rebuild_runs();
      if (position_ > length_) {
        position_ = length_;
      }
    }
  });
}

} // namespace vitrine::cores::p2000t
