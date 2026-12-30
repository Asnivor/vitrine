// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/devices/machine/1ma6.cpp and hp_dc100_tape.cpp (the controller's registers and states, the
// drive's speeds, its tachometer and holes, and the order in which bits are read and written)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine: see hp1ma6.h.

#include "devices/storage/tape/hp1ma6/hp1ma6.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr int kSlowSpeed = 10; // inches a second
constexpr int kFastSpeed = 60;
constexpr int kGoSpeed = 2;
constexpr std::int64_t kAcceleration = 1200;
constexpr int kTopBit = HtiTape::kWordBits - 1;

} // namespace

Hp1ma6::Hp1ma6(int clock_hz)
    : slow_((static_cast<std::int64_t>(kSlowSpeed) * HtiTape::kInch << kFraction) / clock_hz),
      fast_((static_cast<std::int64_t>(kFastSpeed) * HtiTape::kInch << kFraction) / clock_hz),
      go_((static_cast<std::int64_t>(kGoSpeed) * HtiTape::kInch << kFraction) / clock_hz),
      acceleration_(std::max<std::int64_t>(1, (kAcceleration * HtiTape::kInch << kFraction) /
                                                  (static_cast<std::int64_t>(clock_hz) * clock_hz))) {}

void Hp1ma6::reset() {
  stop_tape();
  data_ = 0;
  status_ = 0;
  control_ = 0;
  shifter_ = 0;
  shifter_bit_ = 0;
  command_ = Command::Idle;
  set_point_ = 0;
  track_ = 0;
}

void Hp1ma6::insert(HtiTape* tape, bool write_protected) {
  stop_tape();
  set_point_ = 0;
  tape_ = tape;
  write_protected_ = write_protected;
  place_ = static_cast<std::int64_t>(kInsertedAt) << kFraction;
  // the next reading of the status shows the change: the bit comes back only after it
  status_ &= static_cast<std::uint8_t>(~kCassetteIn);
}

// ---- the registers ----

std::uint8_t Hp1ma6::read(unsigned reg) {
  if ((reg & 1) != 0) {
    return data_;
  }
  if (command_ == Command::Idle) {
    status_ |= kReady;
  } else if (command_ == Command::Stopping || command_ == Command::FastMove || command_ == Command::WriteGap) {
    status_ &= static_cast<std::uint8_t>(~kReady);
  }
  // asked to write: may it? (with no cartridge the switch that feels the tab is open as well)
  if ((control_ & (kWriteSync | kWriteGap)) != 0 && (tape_ == nullptr || !write_protected_)) {
    status_ |= kWriteEnabled;
  } else {
    status_ &= static_cast<std::uint8_t>(~kWriteEnabled);
  }
  if (command_ == Command::Idle || gap_reached()) {
    status_ |= kGap;
  }
  const std::uint8_t value = status_;
  // these four are kept until read
  status_ &= static_cast<std::uint8_t>(~(kHole | kGap | kTach | kReady));
  if (tape_ != nullptr) {
    status_ |= kCassetteIn;
  }
  return value;
}

void Hp1ma6::write(unsigned reg, std::uint8_t value) {
  if ((reg & 1) != 0) {
    data_ = value;
  } else {
    start_command(value);
  }
}

// ---- the controller ----

void Hp1ma6::start_command(std::uint8_t control) {
  control_ = control;
  const bool run = (control & kPowerUp) != 0 && (control & kMotorOn) != 0;
  command_ = run ? Command::Starting : Command::Stopping;
  set_operation(Operation::Idle); // what was being written goes to the track it was for
  track_ = (control & kTrack) != 0 ? 1 : 0;
  std::int64_t set_point = 0;
  if (run) {
    set_point = (control & kFast) != 0 ? fast_ : slow_;
    if ((control & kForward) == 0) {
      set_point = -set_point;
    }
  }
  set_speed(set_point);
  motion();
}

void Hp1ma6::motion() {
  switch (command_) {
  case Command::Stopping:
    if (speed_now() < go_) {
      command_ = Command::Idle;
    }
    break;
  case Command::Starting: {
    const bool at_speed = speed_now() >= slow_;
    switch (control_ & (kFast | kWriteData | kWriteSync | kWriteGap)) {
    case 0: // read
      if (at_speed) {
        command_ = Command::ReadWaitSync;
        set_operation(Operation::Read);
      }
      break;
    case kFast:
    case kWriteGap:
    case kWriteGap | kWriteData: // only to move
      command_ = Command::FastMove;
      break;
    case kWriteData: // write over a record: first find its start, reading
      if (at_speed) {
        command_ = Command::WriteWaitSync;
        set_operation(Operation::Read);
      }
      break;
    case kWriteSync: // write a record from its preamble
      if (at_speed) {
        load_write_byte();
        command_ = Command::WritePreamble;
        set_operation(Operation::Write);
      }
      break;
    case kWriteSync | kWriteGap: // erase
      if (at_speed) {
        command_ = Command::WriteGap;
        set_operation(Operation::Erase);
      }
      break;
    default:
      break;
    }
    break;
  }
  default:
    break;
  }
}

void Hp1ma6::bit_read(bool bit) {
  switch (command_) {
  case Command::ReadWaitSync:
    if (bit) { // the 1 that ends the preamble
      command_ = Command::Read;
      shifter_bit_ = 7;
      shifter_ = 0;
    }
    break;
  case Command::Read:
    if (bit) {
      shifter_ |= static_cast<std::uint8_t>(1u << shifter_bit_);
    }
    if (shifter_bit_ != 0) {
      --shifter_bit_;
    } else {
      data_ = shifter_;
      shifter_bit_ = 7;
      shifter_ = 0;
      status_ |= kReady;
    }
    break;
  case Command::WriteWaitSync:
    command_ = Command::WritePreamble;
    load_write_byte();
    set_operation(Operation::Write);
    break;
  default:
    break;
  }
}

bool Hp1ma6::bit_to_write() {
  // the first eight bits written are a preamble of zeros; the bytes follow
  const bool bit = command_ == Command::WritePreamble ? false : ((shifter_ >> shifter_bit_) & 1) != 0;
  if (shifter_bit_ != 0) {
    --shifter_bit_;
  } else {
    if (command_ == Command::Write) {
      load_write_byte();
    }
    command_ = Command::Write;
    shifter_bit_ = 7;
  }
  return bit;
}

void Hp1ma6::load_write_byte() {
  shifter_bit_ = 7;
  shifter_ = data_;
  status_ |= kReady; // the next byte may be given
}

// ---- the drive ----

void Hp1ma6::set_speed(std::int64_t set_point) {
  if (tape_ == nullptr || set_point == set_point_) {
    return;
  }
  set_point_ = set_point;
  if (!running_) {
    running_ = true;
    speed_ = 0;
    gap_from_ = position();
  }
}

void Hp1ma6::stop_tape() {
  if (running_) {
    stop_operation();
  }
  running_ = false;
  speed_ = 0;
}

void Hp1ma6::set_operation(Operation operation) {
  if (tape_ == nullptr || !running_ || operation == operation_) {
    return;
  }
  const Operation previous = operation_;
  stop_operation();
  operation_ = operation;
  const Position here = position();
  const bool forward = moving_forward();
  switch (operation) {
  case Operation::Idle:
    gap_from_ = here;
    break;
  case Operation::Read: {
    const std::size_t word = tape_->next_word(track(), here, forward);
    const bool found = word != HtiTape::kNone;
    read_word_ = found ? tape_->word(track(), word).position : kNowhere;
    load_read_word(found);
    gap_from_ = here;
    break;
  }
  case Operation::Write:
    bit_forward_ = forward;
    if (previous == Operation::Read) {
      // In the middle of a word that was being read: the rest of it is written. (As in MAME, the bits already
      // read are not kept, and the reading's own step to the next bit follows this.)
      written_word_ = 0;
      if (forward) {
        if (--bit_ < 0) {
          bit_ = kTopBit;
          word_place_ = next_bit_;
        }
      } else if (++bit_ > kTopBit) {
        bit_ = 0;
        word_place_ = next_bit_;
      }
    } else {
      written_word_ = 0;
      bit_ = forward ? kTopBit : 0;
      word_place_ = here;
      next_bit_ = here;
    }
    break;
  case Operation::Erase:
    word_place_ = here;
    break;
  }
}

void Hp1ma6::stop_operation() {
  if (operation_ == Operation::Write) {
    store_written_word();
  } else if (operation_ == Operation::Erase && tape_ != nullptr) {
    tape_->write_gap(track(), word_place_, position());
    changed_ = true;
  }
  operation_ = Operation::Idle;
  gap_from_ = kNowhere;
}

bool Hp1ma6::word_valid() const {
  return tape_ != nullptr && read_word_ != kNowhere && tape_->find(track(), read_word_) != HtiTape::kNone;
}

HtiTape::Word Hp1ma6::word_being_read() const { return tape_->word(track(), tape_->find(track(), read_word_)).bits; }

// The word at read_word_ is the next to read, if `found`: its first bit ends one bit's length in.
void Hp1ma6::load_read_word(bool found) {
  if (!found || !word_valid()) {
    read_word_ = kNowhere;
    stop_operation();
    gap_from_ = position();
    return;
  }
  const bool forward = moving_forward();
  const HtiTape::Word word = word_being_read();
  bit_forward_ = forward;
  bit_ = forward ? kTopBit : 0;
  const Position start = forward ? read_word_ : read_word_ + HtiTape::word_length(word);
  word_place_ = start;
  const Position length = HtiTape::bit_length(((word >> bit_) & 1) != 0);
  next_bit_ = forward ? start + length : start - length;
}

void Hp1ma6::read_event() {
  const HtiTape::Word word = word_being_read();
  bit_read(((word >> bit_) & 1) != 0);
  // the controller may just have turned to writing; the step to the next bit is the same
  const bool forward = moving_forward();
  if (forward ? --bit_ >= 0 : ++bit_ <= kTopBit) {
    const Position length = HtiTape::bit_length(((word >> bit_) & 1) != 0);
    next_bit_ += forward ? length : -length;
    return;
  }
  // the next word, wherever it is
  std::size_t next = tape_->find(track(), read_word_);
  bool found = next != HtiTape::kNone;
  if (found) {
    if (forward) {
      ++next;
      found = next < tape_->words(track());
    } else if (next == 0) {
      found = false;
    } else {
      --next;
    }
  }
  read_word_ = found ? tape_->word(track(), next).position : kNowhere;
  load_read_word(found);
}

void Hp1ma6::write_event() {
  const bool bit = bit_to_write();
  if (bit) {
    written_word_ |= static_cast<HtiTape::Word>(1u << bit_);
  }
  const bool forward = moving_forward();
  const Position length = HtiTape::bit_length(bit);
  if (forward) {
    if (--bit_ < 0) {
      store_written_word();
    }
    next_bit_ += length;
  } else {
    if (++bit_ > kTopBit) {
      store_written_word();
    }
    next_bit_ -= length;
  }
}

void Hp1ma6::store_written_word() {
  const bool forward = moving_forward();
  if ((forward && bit_ == kTopBit) || (!forward && bit_ == 0)) {
    return; // nothing gathered
  }
  const Position length = HtiTape::word_length(written_word_);
  if (!forward) {
    word_place_ -= length;
  }
  if (tape_ != nullptr && word_place_ >= 0 && word_place_ + length <= HtiTape::kLength) {
    tape_->write_word(track(), word_place_, written_word_, forward);
    changed_ = true;
  }
  written_word_ = 0;
  if (forward) {
    bit_ = kTopBit;
    word_place_ += length;
  } else {
    bit_ = 0;
  }
}

bool Hp1ma6::gap_reached() const {
  if (tape_ == nullptr || gap_from_ == kNowhere) {
    return false;
  }
  const Position here = position();
  const Position gone = gap_from_ > here ? gap_from_ - here : here - gap_from_;
  if (gone < kMinGap) {
    return false;
  }
  const Position back = moving_forward() ? here - kMinGap : here + kMinGap;
  return tape_->just_gap(track(), std::clamp(back, 0, HtiTape::kLength), here);
}

// What went under the head, the lamp and the tachometer between two places.
void Hp1ma6::passed(Position before, Position now) {
  const bool forward = now > before;
  if (forward ? now / kTachTick != before / kTachTick
              : (now + kTachTick - 1) / kTachTick != (before + kTachTick - 1) / kTachTick) {
    status_ |= kTach;
  }
  if (const auto hole = HtiTape::next_hole(before, forward); hole && (forward ? *hole <= now : *hole >= now)) {
    status_ |= kHole;
  }
  // every bit whose end was reached; an operation may end, or turn into another, at any of them
  constexpr int kMostBits = 64;
  for (int count = 0; count < kMostBits; ++count) {
    const bool reading = operation_ == Operation::Read;
    if ((!reading && operation_ != Operation::Write) || bit_forward_ != forward ||
        (forward ? next_bit_ > now : next_bit_ < now)) {
      break;
    }
    if (reading) {
      if (!word_valid()) { // written over meanwhile
        load_read_word(false);
        break;
      }
      read_event();
    } else {
      write_event();
    }
  }
}

void Hp1ma6::advance(int cycles) {
  if (!running_) {
    return;
  }
  const std::int64_t speed_before = speed_;
  bool arrived = false;
  if (speed_ != set_point_) {
    const std::int64_t change = acceleration_ * cycles;
    speed_ = speed_ < set_point_ ? std::min(speed_ + change, set_point_) : std::max(speed_ - change, set_point_);
    arrived = speed_ == set_point_;
  }
  const Position before = position();
  constexpr std::int64_t kEnd = static_cast<std::int64_t>(HtiTape::kLength) << kFraction;
  place_ = std::clamp<std::int64_t>(place_ + (speed_before + speed_) * cycles / 2, 0, kEnd);
  const Position now = position();
  if ((speed_before < 0 && speed_ > 0) || (speed_before > 0 && speed_ < 0)) { // turned round
    if (gap_from_ != kNowhere) {
      gap_from_ = now;
    }
  }
  if (now != before) {
    passed(before, now);
  }
  const std::int64_t was = speed_before < 0 ? -speed_before : speed_before;
  const std::int64_t is = speed_now();
  const bool crossed = (was < slow_) != (is < slow_) || (was < go_) != (is < go_);
  if (arrived && speed_ == 0) {
    stop_tape();
  }
  if (arrived || crossed) {
    motion();
  }
}

void Hp1ma6::sync_state(emu::StateArchive& archive) {
  archive.section("hp1ma6", 1, [&] {
    archive.sync("data", data_);
    archive.sync("status", status_);
    archive.sync("control", control_);
    archive.sync("shifter", shifter_);
    archive.sync("shifter_bit", shifter_bit_);
    archive.sync("command", command_);
    archive.sync("place", place_);
    archive.sync("speed", speed_);
    archive.sync("set_point", set_point_);
    archive.sync("running", running_);
    archive.sync("track", track_);
    archive.sync("operation", operation_);
    archive.sync("read_word", read_word_);
    archive.sync("written_word", written_word_);
    archive.sync("bit", bit_);
    archive.sync("word_place", word_place_);
    archive.sync("next_bit", next_bit_);
    archive.sync("bit_forward", bit_forward_);
    archive.sync("gap_from", gap_from_);
    archive.sync("write_protected", write_protected_);
    archive.sync("changed", changed_);
  });
}

} // namespace vitrine::devices
