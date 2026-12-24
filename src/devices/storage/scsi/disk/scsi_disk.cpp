// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/disk/scsi_disk.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kGood = 0x00;
constexpr std::uint8_t kCheckCondition = 0x02;
constexpr std::uint8_t kIllegalRequest = 0x05;
constexpr std::uint8_t kInvalidCommand = 0x20;
constexpr std::uint8_t kBlockOutOfRange = 0x21;
constexpr std::uint8_t kInvalidUnit = 0x25;
// The geometry MODE SENSE reports.
constexpr std::uint32_t kHeads = 8;
constexpr std::uint32_t kSectors = 32;

int command_length(std::uint8_t code) {
  const int group = code >> 5;
  return group == 0 ? 6 : group == 5 ? 12 : 10;
}

std::uint32_t big_endian(std::span<const std::uint8_t> bytes) {
  std::uint32_t value = 0;
  for (const std::uint8_t byte : bytes) {
    value = value << 8 | byte;
  }
  return value;
}

} // namespace

void ScsiDisk::reset() {
  busy_ = false;
  request_ = false;
  attention_ = false;
  next_event_ = INT64_MAX;
  blocks_left_ = 0;
  sense_key_ = 0;
  sense_code_ = 0;
}

bool ScsiDisk::select(std::uint8_t ids, bool attention, std::int64_t clock, const ScsiMedium* medium) {
  if (busy_ || medium == nullptr || (ids & (1 << id_)) == 0) {
    return false;
  }
  busy_ = true;
  attention_ = attention;
  identified_unit_ = 0;
  blocks_left_ = 0;
  enter(attention ? kMessageOut : kCommand, attention ? 1 : 6, clock, byte_ * 4);
  return true;
}

void ScsiDisk::enter(Phase phase, int length, std::int64_t clock, std::int64_t delay) {
  phase_ = phase;
  position_ = 0;
  length_ = length;
  request_ = false;
  next_event_ = clock + delay;
}

void ScsiDisk::run_to(std::int64_t clock) {
  if (clock >= next_event_) {
    next_event_ = INT64_MAX;
    request_ = busy_;
  }
}

std::uint8_t ScsiDisk::data() const {
  switch (phase_) {
  case kDataIn: return position_ < length_ ? buffer_[static_cast<std::size_t>(position_)] : 0; // 0 after the last
  case kStatus: return status_;
  default: return 0; // the only message in is COMMAND COMPLETE
  }
}

void ScsiDisk::acknowledge(std::uint8_t value) {
  if (!request_) {
    return;
  }
  request_ = false;
  const auto at = static_cast<std::size_t>(position_);
  if (phase_ == kCommand) {
    command_[at] = value;
    if (position_ == 0) {
      length_ = command_length(value);
    }
  } else if (phase_ == kDataOut) {
    buffer_[at] = value;
  } else if (phase_ == kMessageOut && (value & 0x80) != 0) { // IDENTIFY
    identified_unit_ = value & 7;
  }
  ++position_;
}

void ScsiDisk::release_acknowledge(std::int64_t clock, ScsiMedium* medium) {
  if (!busy_ || request_ || next_event_ != INT64_MAX) {
    return;
  }
  if (position_ < length_) {
    next_event_ = clock + byte_;
  } else {
    advance_phase(clock, medium);
  }
}

void ScsiDisk::advance_phase(std::int64_t clock, ScsiMedium* medium) {
  switch (phase_) {
  case kMessageOut:
    // Messages out go on while the initiator holds ATN; only IDENTIFY's logical unit matters to a disk that never
    // disconnects (see acknowledge()).
    if (attention_) {
      enter(kMessageOut, 1, clock, byte_);
    } else {
      enter(kCommand, 6, clock, byte_ * 4);
    }
    break;
  case kCommand: execute(clock, medium); break;
  case kDataIn:
    if (blocks_left_ > 0 && medium != nullptr && block_ < medium->blocks()) {
      --blocks_left_;
      medium->read_block(block_++, buffer_);
      enter(kDataIn, static_cast<int>(buffer_.size()), clock, byte_ * 8);
    } else {
      finish(kGood, clock);
    }
    break;
  case kDataOut:
    if (blocks_left_ > 0 && medium != nullptr && block_ < medium->blocks()) {
      medium->write_block(block_++, buffer_);
      if (--blocks_left_ > 0) {
        enter(kDataOut, static_cast<int>(buffer_.size()), clock, byte_ * 8);
        break;
      }
    }
    finish(kGood, clock);
    break;
  case kStatus: enter(kMessageIn, 1, clock, byte_ * 4); break;
  case kMessageIn:
    busy_ = false;
    next_event_ = INT64_MAX;
    break;
  }
}

void ScsiDisk::finish(std::uint8_t status, std::int64_t clock) {
  status_ = status;
  enter(kStatus, 1, clock, byte_ * 4);
}

void ScsiDisk::fail(std::uint8_t key, std::uint8_t code, std::int64_t clock) {
  sense_key_ = key;
  sense_code_ = code;
  finish(kCheckCondition, clock);
}

void ScsiDisk::start_blocks(bool write, std::uint32_t block, std::uint32_t count, std::int64_t clock,
                            ScsiMedium* medium) {
  if (block > medium->blocks() || count > medium->blocks() - block) {
    fail(kIllegalRequest, kBlockOutOfRange, clock);
    return;
  }
  if (count == 0) {
    finish(kGood, clock);
    return;
  }
  block_ = block;
  blocks_left_ = count;
  if (!write) {
    --blocks_left_;
    medium->read_block(block_++, buffer_);
  }
  enter(write ? kDataOut : kDataIn, static_cast<int>(buffer_.size()), clock, access_);
}

void ScsiDisk::mode_sense(std::int64_t clock, const ScsiMedium& medium) {
  const int page = command_[2] & 0x3F;
  const std::uint32_t blocks = medium.blocks();
  buffer_.fill(0);
  std::size_t size = 4;
  const auto put = [&](std::uint32_t value, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) {
      buffer_[size++] = static_cast<std::uint8_t>(value >> (i * 8));
    }
  };
  if ((command_[1] & 8) == 0) {
    buffer_[3] = 8; // one block descriptor
    put(blocks, 4);
    put(ScsiMedium::kBlock, 4);
  }
  if (page == 3 || page == 0x3F) {
    const std::size_t start = size;
    put(0x0316, 2);
    size = start + 10;
    put(kSectors, 2);
    put(ScsiMedium::kBlock, 2);
    put(1, 2);
    size = start + 24;
  }
  if (page == 4 || page == 0x3F) {
    const std::size_t start = size;
    put(0x0416, 2);
    put(blocks / (kHeads * kSectors), 3);
    put(kHeads, 1);
    size = start + 20;
    put(3600, 2);
    size = start + 24;
  }
  buffer_[0] = static_cast<std::uint8_t>(size - 1);
  const int wanted = std::min<int>(command_[4], static_cast<int>(size));
  if (wanted == 0) {
    finish(kGood, clock);
  } else {
    enter(kDataIn, wanted, clock, byte_ * 16);
  }
}

void ScsiDisk::execute(std::int64_t clock, ScsiMedium* medium) {
  const std::uint8_t code = command_[0];
  const int unit = (command_[1] >> 5) | identified_unit_; // the disk is unit 0
  if (medium == nullptr) {
    fail(0x02, 0x04, clock); // not ready
    return;
  }
  if (unit != 0 && code != 0x03 && code != 0x12) {
    fail(kIllegalRequest, kInvalidUnit, clock);
    return;
  }
  const std::uint32_t short_block = big_endian(std::span(command_).subspan(1, 3)) & 0x1FFFFF;
  const std::uint32_t short_count = command_[4] == 0 ? 256 : command_[4];
  const std::uint32_t long_block = big_endian(std::span(command_).subspan(2, 4));
  const std::uint32_t long_count = big_endian(std::span(command_).subspan(7, 2));
  if (code != 0x03) {
    sense_key_ = 0;
    sense_code_ = 0;
  }
  switch (code) {
  case 0x00: // TEST UNIT READY
  case 0x01: // REZERO UNIT
  case 0x04: // FORMAT UNIT
  case 0x0B: // SEEK
  case 0x16: // RESERVE
  case 0x17: // RELEASE
  case 0x1B: // START STOP UNIT
  case 0x1E: // PREVENT ALLOW MEDIUM REMOVAL
  case 0x2B: // SEEK (10)
  case 0x2F: // VERIFY
  case 0x35: // SYNCHRONIZE CACHE
    finish(kGood, clock);
    break;
  case 0x03: { // REQUEST SENSE
    buffer_.fill(0);
    buffer_[0] = 0x70;
    buffer_[2] = sense_key_;
    buffer_[7] = 10;
    buffer_[12] = sense_code_;
    sense_key_ = 0;
    sense_code_ = 0;
    const int wanted = command_[4] == 0 ? 4 : command_[4];
    enter(kDataIn, std::min(wanted, 18), clock, byte_ * 16);
    break;
  }
  case 0x08: start_blocks(false, short_block, short_count, clock, medium); break;
  case 0x0A: start_blocks(true, short_block, short_count, clock, medium); break;
  case 0x28: start_blocks(false, long_block, long_count, clock, medium); break;
  case 0x2A: start_blocks(true, long_block, long_count, clock, medium); break;
  case 0x12: { // INQUIRY
    static constexpr std::string_view kIdentity = "VITRINE HARD DISK       1.0 ";
    buffer_.fill(0);
    buffer_[0] = unit != 0 ? 0x7F : 0x00;
    buffer_[2] = 1;
    buffer_[3] = 1;
    buffer_[4] = 31;
    std::ranges::copy(kIdentity, buffer_.begin() + 8);
    const int wanted = std::min<int>(command_[4], 36);
    if (wanted == 0) {
      finish(kGood, clock);
    } else {
      enter(kDataIn, wanted, clock, byte_ * 16);
    }
    break;
  }
  case 0x15: // MODE SELECT: taken and not used
    if (command_[4] == 0) {
      finish(kGood, clock);
    } else {
      enter(kDataOut, command_[4], clock, byte_ * 16);
    }
    break;
  case 0x1A: mode_sense(clock, *medium); break;
  case 0x25: { // READ CAPACITY
    const std::uint32_t last = medium->blocks() - 1;
    for (std::size_t i = 0; i < 4; ++i) {
      buffer_[i] = static_cast<std::uint8_t>(last >> (24 - i * 8));
      buffer_[4 + i] = static_cast<std::uint8_t>(ScsiMedium::kBlock >> (24 - i * 8));
    }
    enter(kDataIn, 8, clock, byte_ * 16);
    break;
  }
  case 0x37: { // READ DEFECT DATA: the lists and the format asked for, and no defects
    buffer_.fill(0);
    buffer_[1] = command_[2] & 0x1F;
    const int wanted = static_cast<int>(std::min<std::uint32_t>(long_count, 4));
    if (wanted == 0) {
      finish(kGood, clock);
    } else {
      enter(kDataIn, wanted, clock, byte_ * 16);
    }
    break;
  }
  default: fail(kIllegalRequest, kInvalidCommand, clock); break;
  }
}

void ScsiDisk::sync_state(emu::StateArchive& archive) {
  archive.section("scsi_disk", 2, [&] {
    archive.sync("busy", busy_);
    archive.sync("request", request_);
    archive.sync("attention", attention_);
    archive.sync("phase", phase_);
    archive.sync("next_event", next_event_);
    archive.sync_array("command", std::span(command_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("block", block_);
    archive.sync("blocks_left", blocks_left_);
    archive.sync("status", status_);
    archive.sync("sense_key", sense_key_);
    archive.sync("sense_code", sense_code_);
    if (archive.section_version() >= 2) {
      archive.sync("identified_unit", identified_unit_);
    } else {
      identified_unit_ = 0;
    }
    if (archive.is_reading()) { // a damaged state must not lead outside the command or the buffer
      const auto room = static_cast<int>(phase_ == kCommand ? command_.size() : buffer_.size());
      length_ = std::clamp(length_, 0, room);
      position_ = std::clamp(position_, 0, length_);
      if (position_ == length_) {
        request_ = false;
      }
    }
  });
}

} // namespace vitrine::devices
