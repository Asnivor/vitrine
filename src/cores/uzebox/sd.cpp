// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem @ ec485800f8 tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Standard-capacity SD in SPI mode, following the command responses in
// uzem avr8.cpp. The kernel sends byte offsets and can initialise with CMD1.
// The host owns the image and the card owns any transfer in progress.

#include "cores/uzebox/sd.h"

#include <algorithm>

namespace vitrine::cores::uzebox {

namespace {

// Command indices in the SD Physical Layer specification. The old MMC
// initialisation sequence and ACMD41 both leave the card ready for data.
enum Command {
  GoIdle = 0,
  SendOperating = 1,
  Interface = 8,
  Stop = 12,
  Status = 13,
  Length = 16,
  Read = 17,
  ReadMany = 18,
  Write = 24,
  WriteMany = 25,
  AppOperating = 41,
  Application = 55,
  Conditions = 58
};

// SPI token and response formats. The command byte starts with 01.
constexpr int kCommandPrefix = 0x40;
constexpr int kPrefixMask = 0xc0;
constexpr int kCommandIndex = 0x3f;
constexpr int kDataToken = 0xfe;
constexpr int kWriteMultipleToken = 0xfc;
constexpr int kStopWriteToken = 0xfd;
constexpr int kIdleByte = 0xff;
constexpr int kReady = 0;
constexpr int kInIdleState = 0x01;
constexpr int kIllegalCommand = 0x04;
constexpr int kParameterError = 0x40;
constexpr int kOutOfRange = 0x08;
constexpr int kWriteAccepted = 0x05;
constexpr int kWriteError = 0x0d;
constexpr int kBusy = 0x00;

// uzem puts one idle byte before the R1 status. R3 and R7 append four bytes.
constexpr int kStatusIndex = 1;
constexpr int kShortReply = 2;
constexpr int kLongReply = kShortReply + 4;
constexpr int kPowerUp = 0x80;
constexpr int kVoltageHigh = 0xff;
constexpr int kVoltageLow = 0x80;
constexpr int kSectorShift = 9; // byte offset to sector number
constexpr int kCrcBytes = 2;

} // namespace

void Card::insert(std::shared_ptr<devices::DiskImage> image) {
  image_ = std::move(image);
  idle_ = true;
  select(selected_);
}

void Card::select(bool on) {
  selected_ = on;
  command_bytes_ = 0;
  reply_position_ = 0;
  reply_length_ = 0;
  write_position_ = kWriteInactive;
  reading_multiple_ = false;
  writing_multiple_ = false;
}

void Card::read_sector() {
  if (!image_->read(sector_number_++, sector_)) {
    reply_[reply_length_++] = kOutOfRange;
    reading_multiple_ = false;
    return;
  }
  reply_[reply_length_++] = kDataToken;
  std::copy(sector_.begin(), sector_.end(), reply_.begin() + reply_length_);
  reply_length_ += kSectorBytes;
  reply_[reply_length_++] = kIdleByte;
  reply_[reply_length_++] = kIdleByte; // CRC disabled in SPI mode
}

void Card::execute_command() {
  // The command argument is big-endian, with a CRC byte after it.
  const std::uint32_t argument =
      static_cast<std::uint32_t>(request_[1]) << 24 | request_[2] << 16 | request_[3] << 8 | request_[4];
  const int code = request_[0] & kCommandIndex;
  reply_position_ = 0;
  reply_length_ = kShortReply;
  reply_[0] = kIdleByte; // eight clocks before R1, as in uzem
  reply_[kStatusIndex] = idle_ ? kInIdleState : kReady;

  switch (code) {
  case GoIdle:
    idle_ = true;
    reply_[kStatusIndex] = kInIdleState;
    break;
  case Interface:
    // R7 echoes the voltage and check pattern in the low two bytes.
    reply_[2] = 0;
    reply_[3] = 0;
    reply_[4] = request_[3];
    reply_[5] = request_[4];
    reply_length_ = kLongReply;
    break;
  case AppOperating:
  case SendOperating:
    idle_ = false;
    reply_[kStatusIndex] = kReady;
    break;
  case Application:
    break;

  case Conditions:
    // Power-up complete, CCS clear: command addresses count bytes.
    reply_[2] = kPowerUp;
    reply_[3] = kVoltageHigh;
    reply_[4] = kVoltageLow;
    reply_[5] = 0;
    reply_length_ = kLongReply;
    break;
  case Status:
    reply_[reply_length_++] = 0;
    break;
  case Length:
    if (argument != kSectorBytes) {
      reply_[kStatusIndex] |= kParameterError;
    }
    break;

  // Single and streaming transfers use the same byte-addressed first sector.
  case Read:
  case ReadMany:
    sector_number_ = argument >> kSectorShift;
    reading_multiple_ = code == ReadMany;
    read_sector();
    break;
  case Stop:
    reading_multiple_ = false;
    break;
  case Write:
  case WriteMany:
    sector_number_ = argument >> kSectorShift;
    write_position_ = kWaitingForToken;
    writing_multiple_ = code == WriteMany;
    break;
  default:
    reply_[kStatusIndex] |= kIllegalCommand;
    break; // illegal command
  }
}

std::uint8_t Card::exchange(std::uint8_t value) {
  if (!selected_ || !image_) {
    return kIdleByte;
  }

  // CMD12 interrupts a multiple read even in the middle of a sector.
  if (reading_multiple_ && value == (kCommandPrefix | Stop)) {
    reading_multiple_ = false;
    reply_position_ = 0;
    reply_length_ = 0;
  }
  if (reply_position_ < reply_length_) {
    return reply_[reply_position_++];
  }
  if (reading_multiple_) {
    reply_position_ = 0;
    reply_length_ = 0;
    read_sector();
    return reply_[reply_position_++];
  }

  if (write_position_ != kWriteInactive) {
    write_byte(value);
    return kIdleByte;
  }

  if (command_bytes_ != 0 || (value & kPrefixMask) == kCommandPrefix) {
    request_[command_bytes_++] = value;
    if (command_bytes_ == kCommandBytes) {
      command_bytes_ = 0;
      execute_command();
    }
  }
  return kIdleByte;
}
// SPI writes have a token, one sector and two CRC bytes. Position one
// is the first data byte. A multi-block write waits for another token.
void Card::write_byte(std::uint8_t value) {
  constexpr int kFirstDataByte = 1;
  constexpr int kWriteEnd = kFirstDataByte + kSectorBytes + kCrcBytes + 1;
  if (write_position_ == kWaitingForToken) {
    if (value == kStopWriteToken) {
      write_position_ = kWriteInactive;
    } else if (value == (writing_multiple_ ? kWriteMultipleToken : kDataToken)) {
      ++write_position_;
    }
    return;
  }

  if (write_position_ <= kSectorBytes) {
    sector_[write_position_ - kFirstDataByte] = value;
  }
  ++write_position_;
  if (write_position_ == kWriteEnd) {
    reply_position_ = 0;
    reply_length_ = 2; // data response followed by one busy byte
    reply_[0] = image_->write(sector_number_++, sector_) ? kWriteAccepted : kWriteError;
    reply_[1] = kBusy;
    write_position_ = writing_multiple_ ? kWaitingForToken : kWriteInactive;
  }
}

void Card::sync_state(emu::StateArchive& archive) {
  archive.section("uzebox_sd", 1, [&] { sync_transfer(archive); });
}

void Card::sync_transfer(emu::StateArchive& archive) {
  archive.sync_array("request", std::span(request_));
  archive.sync_array("sector", std::span(sector_));
  archive.sync_array("reply", std::span(reply_));
  archive.sync("received", command_bytes_);
  archive.sync("at", reply_position_);
  archive.sync("end", reply_length_);
  archive.sync("writing", write_position_);
  archive.sync("block", sector_number_);
  archive.sync("selected", selected_);
  archive.sync("idle", idle_);
  archive.sync("stream", reading_multiple_);
  archive.sync("multiple", writing_multiple_);
}

} // namespace vitrine::cores::uzebox
