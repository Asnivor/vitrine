// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/cdrom/scsi_cdrom.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kGood = 0x00;
constexpr std::uint8_t kCheckCondition = 0x02;
constexpr int kSectorsASecond = 150; // double speed
constexpr int kSeeksASecond = 5;     // 200 ms, as the drives of the day did on average

enum Command : std::uint8_t {
  kRequestSense = 0x03,
  kRead6 = 0x08,
  kSeek6 = 0x0B,
  kInquiry = 0x12,
  kModeSelect6 = 0x15,
  kModeSense6 = 0x1A,
  kRead10 = 0x28,
  kSeek10 = 0x2B,
  kModeSelect10 = 0x55,
  kModeSense10 = 0x5A,
  kRead12 = 0xA8,
};

int command_length(std::uint8_t code) {
  const int group = code >> 5;
  return group == 0 ? 6 : group == 5 ? 12 : 10;
}

} // namespace

ScsiCdrom::ScsiCdrom(int id, std::int64_t clock_hz, std::int64_t byte)
    : id_(id), sector_(clock_hz / kSectorsASecond), seek_(clock_hz / kSeeksASecond), byte_(byte) {
  drive_.reset();
}

void ScsiCdrom::reset() {
  busy_ = false;
  request_ = false;
  attention_ = false;
  next_event_ = INT64_MAX;
  reading_ = false;
  head_known_ = false;
  drive_.reset();
}

bool ScsiCdrom::select(std::uint8_t ids, bool attention, std::int64_t clock) {
  if (busy_ || (ids & (1 << id_)) == 0) {
    return false;
  }
  busy_ = true;
  attention_ = attention;
  identified_unit_ = 0;
  enter(attention ? ScsiDisk::kMessageOut : ScsiDisk::kCommand, attention ? 1 : 6, clock, byte_ * 4);
  return true;
}

void ScsiCdrom::enter(Phase phase, int length, std::int64_t clock, std::int64_t delay) {
  phase_ = phase;
  position_ = 0;
  length_ = length;
  request_ = false;
  next_event_ = clock + delay;
}

void ScsiCdrom::run_to(std::int64_t clock) {
  if (clock >= next_event_) {
    next_event_ = INT64_MAX;
    request_ = busy_;
  }
}

std::uint8_t ScsiCdrom::data() const {
  switch (phase_) {
  case ScsiDisk::kDataIn:
    return position_ < length_ ? buffer_[static_cast<std::size_t>(position_)] : 0; // 0 after the last
  case ScsiDisk::kStatus:
    return status_;
  default:
    return 0; // the only message in is COMMAND COMPLETE
  }
}

void ScsiCdrom::acknowledge(std::uint8_t value) {
  if (!request_) {
    return;
  }
  request_ = false;
  const auto at = static_cast<std::size_t>(position_);
  if (phase_ == ScsiDisk::kCommand) {
    command_[at] = value;
    if (position_ == 0) {
      length_ = command_length(value);
    }
  } else if (phase_ == ScsiDisk::kDataOut) {
    buffer_[at] = value;
  } else if (phase_ == ScsiDisk::kMessageOut && (value & 0x80) != 0) { // IDENTIFY
    identified_unit_ = value & 7;
  }
  ++position_;
}

void ScsiCdrom::release_acknowledge(std::int64_t clock) {
  if (!busy_ || request_ || next_event_ != INT64_MAX) {
    return;
  }
  if (position_ < length_) {
    next_event_ = clock + byte_;
  } else {
    advance_phase(clock);
  }
}

void ScsiCdrom::advance_phase(std::int64_t clock) {
  switch (phase_) {
  case ScsiDisk::kMessageOut:
    if (attention_) {
      enter(ScsiDisk::kMessageOut, 1, clock, byte_);
    } else {
      enter(ScsiDisk::kCommand, 6, clock, byte_ * 4);
    }
    break;
  case ScsiDisk::kCommand:
    execute(clock);
    break;
  case ScsiDisk::kDataIn:
    if (reading_ && drive_.more()) {
      send_piece(clock, sector_delay(clock, next_block_));
    } else {
      finish(kGood, clock);
    }
    break;
  case ScsiDisk::kDataOut: { // MODE SELECT's parameters, for AtapiCd with the ten byte form's longer header
    const auto sent = std::span<const std::uint8_t>(buffer_).first(static_cast<std::size_t>(length_));
    if (command_[0] == kModeSelect10) {
      drive_.take_parameters(sent);
    } else if (length_ > 4 && 4 + sent[3] < length_) {
      std::array<std::uint8_t, 8 + 256> parameters{};
      const auto pages = sent.subspan(4 + std::size_t{sent[3]});
      std::ranges::copy(pages, parameters.begin() + 8);
      drive_.take_parameters(std::span<const std::uint8_t>(parameters).first(8 + pages.size()));
    }
    finish(kGood, clock);
    break;
  }
  case ScsiDisk::kStatus:
    enter(ScsiDisk::kMessageIn, 1, clock, byte_ * 4);
    break;
  case ScsiDisk::kMessageIn:
    busy_ = false;
    next_event_ = INT64_MAX;
    break;
  }
}

void ScsiCdrom::finish(std::uint8_t status, std::int64_t clock) {
  status_ = status;
  enter(ScsiDisk::kStatus, 1, clock, byte_ * 4);
}

void ScsiCdrom::send_piece(std::int64_t clock, std::int64_t delay) {
  const auto piece = drive_.data().first(std::min(drive_.data().size(), kBuffer));
  std::ranges::copy(piece, buffer_.begin());
  enter(ScsiDisk::kDataIn, static_cast<int>(piece.size()), clock, delay);
}

// How long until a sector is in the drive's buffer: it reads on after the last one asked for, so the next is there
// already if the computer has been slower than the disc; any other needs a seek.
std::int64_t ScsiCdrom::sector_delay(std::int64_t clock, std::uint32_t block) {
  if (head_known_ && block == next_block_) {
    block_ready_ = std::max(clock, block_ready_ + sector_);
  } else {
    block_ready_ = clock + seek_ + sector_;
  }
  head_known_ = true;
  next_block_ = block + 1;
  return std::max(block_ready_ - clock, byte_ * 8);
}

void ScsiCdrom::execute(std::int64_t clock) {
  reading_ = false;
  const std::uint8_t code = command_[0];
  const int unit = (command_[1] >> 5) | identified_unit_;
  if (unit != 0) { // the drive is unit 0
    if (code == kInquiry) {
      buffer_.fill(0);
      buffer_[0] = 0x7F;
      enter(ScsiDisk::kDataIn, std::clamp<int>(command_[4], 1, 36), clock, byte_ * 16);
    } else {
      finish(kCheckCondition, clock);
    }
    return;
  }
  // The six byte commands in the forms AtapiCd takes.
  std::array<std::uint8_t, AtapiCd::kPacket> packet{};
  std::copy_n(command_.begin(), command_length(code), packet.begin());
  switch (code) {
  case kRead6:
    packet = {kRead10, 0, 0, static_cast<std::uint8_t>(command_[1] & 0x1F), command_[2], command_[3], 0};
    packet[7] = command_[4] == 0 ? 1 : 0; // a count of 0 is 256
    packet[8] = command_[4];
    break;
  case kSeek6:
    packet = {kSeek10, 0, 0, static_cast<std::uint8_t>(command_[1] & 0x1F), command_[2], command_[3]};
    break;
  case kModeSense6:
    packet = {kModeSense10, 0, command_[2], 0, 0, 0, 0, 1, 0};
    break;
  case kModeSelect6:
    packet = {kModeSelect10, command_[1], 0, 0, 0, 0, 0, 0, command_[4]};
    break;
  default:
    break;
  }

  const AtapiCd::Result result = drive_.execute(packet);
  if (!result.good) {
    finish(kCheckCondition, clock);
    return;
  }
  if (result.parameters > 0) {
    if (result.parameters > static_cast<int>(kBuffer)) {
      finish(kCheckCondition, clock);
      return;
    }
    enter(ScsiDisk::kDataOut, result.parameters, clock, byte_ * 16);
    return;
  }
  if (result.sectors > 0) {
    reading_ = true;
    const std::uint32_t block = static_cast<std::uint32_t>(packet[2]) << 24 |
                                static_cast<std::uint32_t>(packet[3]) << 16 |
                                static_cast<std::uint32_t>(packet[4]) << 8 | packet[5];
    // READ CD by time (B9) gives no block here; its first sector then takes a seek.
    send_piece(clock, sector_delay(clock, code == 0xB9 ? UINT32_MAX : block));
    return;
  }
  if (code == kModeSense6) {
    short_mode_sense(clock);
    return;
  }
  if (drive_.data().empty()) {
    if (result.seeks) {
      head_known_ = false;
    }
    finish(kGood, clock);
    return;
  }
  send_piece(clock, byte_ * 16);
  if (code == kInquiry) {
    buffer_[2] = 2; // SCSI-2, and its form of the answer
    buffer_[3] = 2;
  }
}

// MODE SENSE (6): the four byte header, a block descriptor unless told not to (DBD), and the pages.
void ScsiCdrom::short_mode_sense(std::int64_t clock) {
  const auto answer = drive_.data();
  const std::uint8_t disc_type = answer[2];
  const auto pages = answer.subspan(8);
  buffer_.fill(0);
  std::size_t size = 4;
  if ((command_[1] & 0x08) == 0) { // DBD
    buffer_[3] = 8;
    buffer_[4 + 6] = optical::kDataSectorBytes >> 8;
    size += 8;
  }
  std::ranges::copy(pages, buffer_.begin() + static_cast<std::ptrdiff_t>(size));
  size += pages.size();
  buffer_[0] = static_cast<std::uint8_t>(size - 1);
  buffer_[1] = disc_type;
  const int wanted = std::min<int>(command_[4], static_cast<int>(size));
  if (wanted == 0) {
    finish(kGood, clock);
  } else {
    enter(ScsiDisk::kDataIn, wanted, clock, byte_ * 16);
  }
}

void ScsiCdrom::sync_state(emu::StateArchive& archive) {
  archive.section("scsi_cdrom", 1, [&] {
    archive.sync("busy", busy_);
    archive.sync("request", request_);
    archive.sync("attention", attention_);
    archive.sync("phase", phase_);
    archive.sync("next_event", next_event_);
    archive.sync_array("command", std::span(command_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("status", status_);
    archive.sync("identified_unit", identified_unit_);
    archive.sync("reading", reading_);
    archive.sync("next_block", next_block_);
    archive.sync("block_ready", block_ready_);
    archive.sync("head_known", head_known_);
    if (archive.is_reading()) { // a damaged state must not lead outside the command or the buffer
      const auto room = static_cast<int>(phase_ == ScsiDisk::kCommand ? command_.size() : buffer_.size());
      length_ = std::clamp(length_, 0, room);
      position_ = std::clamp(position_, 0, length_);
      if (position_ == length_) {
        request_ = false;
      }
    }
    drive_.sync_state(archive);
  });
}

} // namespace vitrine::devices
