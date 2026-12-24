// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/profile/profile_drive.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kAccept = 0x55;

// The status bytes' bits.
constexpr std::uint8_t kNotAccepted = 0x80;  // byte 1
constexpr std::uint8_t kFailed = 0x01;
constexpr std::uint8_t kWasReset = 0x80;     // byte 3
constexpr std::uint8_t kBadBlock = 0x40;

// Two block numbers that aren't on the disk.
constexpr std::uint32_t kIdentity = 0xffffff;
constexpr std::uint32_t kBuffer = 0xfffffe;

constexpr int kHeads = 4;
constexpr int kSectors = 16;
constexpr int kInterleave = 5;

// Microseconds.
constexpr std::uint64_t kAnswer = 50;         // from CMD to busy: the controller's polling loop
constexpr std::uint64_t kTurnRound = 100;     // to take in a command or a block
constexpr std::uint64_t kSettle = 24'000;     // a seek, with the head's settling
constexpr std::uint64_t kHeadChange = 750;
constexpr std::uint64_t kRevolution = 16'667;  // 3,600 rpm

} // namespace

void ProfileDrive::reset(std::uint64_t now) {
  phase_ = Phase::kIdle;
  transfer_ = Transfer::kNone;
  waiting_ = false;
  ready_time_ = now + microseconds(kTurnRound);
  index_ = 0;
  status_ = {0, 0, kWasReset, 0};
}

std::uint64_t ProfileDrive::next_change(std::uint64_t now) const {
  if (waiting_) {
    return now < answer_time_ ? answer_time_ : kNever;
  }
  return now < ready_time_ ? ready_time_ : kNever;
}

void ProfileDrive::set_command(bool active, std::uint8_t bus, std::uint64_t now) {
  if (active == waiting_ || !connected()) {
    return;
  }
  waiting_ = active;
  if (active) {
    answer_time_ = std::max(now, ready_time_) + microseconds(kAnswer);
    return;
  }
  if (now < answer_time_) {
    return;  // the host gave up before the drive had noticed
  }
  ready_time_ = now + microseconds(kTurnRound);
  if (bus != kAccept) {
    status_ = {kNotAccepted, 0, status_[2], 0};
    phase_ = Phase::kIdle;
    transfer_ = Transfer::kNone;
    return;
  }
  begin(now);
}

void ProfileDrive::begin(std::uint64_t now) {
  index_ = 0;
  switch (phase_) {
  case Phase::kIdle:
    command_ = {};
    transfer_ = Transfer::kCommand;
    break;
  case Phase::kRead:
    do_read(now);
    transfer_ = Transfer::kOut;
    phase_ = Phase::kIdle;
    break;
  case Phase::kWriteData:
  case Phase::kVerifyData:
    transfer_ = Transfer::kBlockIn;
    phase_ = Phase::kWrite;
    break;
  case Phase::kWrite:
    do_write(now);
    transfer_ = Transfer::kOut;
    phase_ = Phase::kIdle;
    break;
  }
}

std::uint32_t ProfileDrive::block_number() const {
  return (std::uint32_t{command_[1]} << 16) | (std::uint32_t{command_[2]} << 8) | command_[3];
}

// When the block has passed under the head.
std::uint64_t ProfileDrive::arrival(std::uint32_t block, std::uint64_t now) {
  const auto cylinder = static_cast<int>(block / (kHeads * kSectors));
  const bool new_head = block % kSectors == 0;
  const std::uint64_t settled = now + microseconds(cylinder != cylinder_ ? kSettle : new_head ? kHeadChange : 0);
  cylinder_ = cylinder;
  const std::uint64_t revolution = microseconds(kRevolution);
  const std::uint64_t sector = revolution / kSectors;
  const std::uint64_t place = (block * kInterleave) % kSectors * sector;
  const std::uint64_t wait = (place + revolution - settled % revolution) % revolution;
  return settled + wait + sector;
}

void ProfileDrive::do_read(std::uint64_t now) {
  const std::uint32_t block = block_number();
  const std::uint8_t reset_seen = status_[2] & kWasReset;
  status_ = {0, 0, reset_seen, 0};
  if (block == kIdentity) {
    fill_identity();
  } else if (block == kBuffer) {
    // it still holds what was last read or written
  } else if (block >= image_->blocks()) {
    status_[0] |= kFailed;
    status_[2] |= kBadBlock;
  } else {
    image_->read(block, block_);
    ready_time_ = arrival(block, now);
    ++accesses_;
  }
}

void ProfileDrive::do_write(std::uint64_t now) {
  const std::uint32_t block = block_number();
  status_ = {0, 0, static_cast<std::uint8_t>(status_[2] & kWasReset), 0};
  if (block == kBuffer) {
    return;
  }
  if (block >= image_->blocks()) {
    status_[0] |= kFailed;
    status_[2] |= kBadBlock;
    return;
  }
  image_->write(block, block_);
  ready_time_ = arrival(block, now);
  if (verify_) {
    ready_time_ += microseconds(kRevolution);  // it comes round again to be read
  }
  ++accesses_;
}

// Block FFFFFF: the drive's name, type and size, then its spare blocks (none in use).
void ProfileDrive::fill_identity() {
  constexpr std::string_view kName = "PROFILE      ";
  block_.fill(0);
  std::ranges::transform(kName, block_.begin(), [](char letter) { return static_cast<std::uint8_t>(letter); });
  const std::uint32_t blocks = image_->blocks();
  const std::uint8_t type = blocks == ProfileImage::kBlocks10Mb ? 0x10 : 0x00;
  const std::array<std::uint8_t, 19> details = {
      0,    0,    type,  // the device number
      0x03, 0x98,        // the revision of its program
      static_cast<std::uint8_t>(blocks >> 16), static_cast<std::uint8_t>(blocks >> 8),
      static_cast<std::uint8_t>(blocks),
      ProfileImage::kBlockBytes >> 8, ProfileImage::kBlockBytes & 0xff,
      0x20,              // spare blocks,
      0,                 // those in use,
      0,                 // and bad blocks waiting for one
      0xff, 0xff, 0xff,  // the ends of the two lists
      0xff, 0xff, 0xff};
  std::ranges::copy(details, block_.begin() + static_cast<std::ptrdiff_t>(kName.size()));
}

std::uint8_t ProfileDrive::data() const {
  if (waiting_) {
    return static_cast<std::uint8_t>(phase_);
  }
  if (transfer_ != Transfer::kOut) {
    return 0xff;
  }
  if (index_ < kStatusBytes) {
    return status_[index_];
  }
  const std::size_t at = index_ - kStatusBytes;
  return at < block_.size() ? block_[at] : 0xff;
}

void ProfileDrive::strobe(bool write, std::uint8_t bus, std::uint64_t now) {
  if (!connected() || waiting_ || now < ready_time_) {
    return;
  }
  switch (transfer_) {
  case Transfer::kOut:
    if (!write) {
      ++index_;
      if (index_ == kStatusBytes) {
        status_[2] &= static_cast<std::uint8_t>(~kWasReset);
      }
    }
    break;
  case Transfer::kCommand:
    if (!write) {
      break;
    }
    if (index_ < kCommandBytes) {
      command_[index_] = bus;  // any more than these are ignored
    }
    ++index_;
    verify_ = command_[0] == 2;
    phase_ = command_[0] == 0 ? Phase::kRead : verify_ ? Phase::kVerifyData : Phase::kWriteData;
    break;
  case Transfer::kBlockIn:
    if (write && index_ < block_.size()) {
      block_[index_] = bus;
      ++index_;
    }
    break;
  case Transfer::kNone:
    break;
  }
}

void ProfileDrive::sync_state(emu::StateArchive& archive) {
  archive.section("ProfileDrive", 1, [&] {
    archive.sync("Phase", phase_);
    archive.sync("Transfer", transfer_);
    archive.sync("Waiting", waiting_);
    archive.sync("Verify", verify_);
    archive.sync("AnswerTime", answer_time_);
    archive.sync("ReadyTime", ready_time_);
    archive.sync("Index", index_);
    archive.sync("Cylinder", cylinder_);
    archive.sync_array("Command", std::span(command_));
    archive.sync_array("Status", std::span(status_));
    archive.sync_array("Block", std::span(block_));
  });
}

} // namespace vitrine::devices
