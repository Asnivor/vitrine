// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/uzebox/sd.h"

#include <algorithm>

namespace vitrine::cores::uzebox {
namespace {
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
constexpr int kStart = 0xfe, kStartMany = 0xfc, kStopMany = 0xfd, kNothing = 255;
} // namespace
void Card::insert(std::shared_ptr<devices::DiskImage> image) {
  image_ = std::move(image);
  idle_ = true;
  select(selected_);
}
void Card::select(bool on) {
  selected_ = on;
  received_ = at_ = end_ = 0;
  writing_ = -1;
  stream_ = multiple_ = false;
}
void Card::read_sector() {
  if (!image_->read(block_++, sector_)) {
    reply_[end_++] = 8; // out of range
    stream_ = false;
    return;
  }
  reply_[end_++] = kStart;
  std::copy(sector_.begin(), sector_.end(), reply_.begin() + end_);
  end_ += 512;
  reply_[end_++] = 255;
  reply_[end_++] = 255; // CRC disabled in SPI mode
}
void Card::command() {
  const std::uint32_t argument =
      static_cast<std::uint32_t>(request_[1]) << 24 | request_[2] << 16 | request_[3] << 8 | request_[4];
  const int code = request_[0] & 63;
  at_ = 0;
  end_ = 2;
  reply_[0] = kNothing; // eight clocks before R1, as in uzem
  reply_[1] = idle_ ? 1 : 0;
  switch (code) {
  case GoIdle:
    idle_ = true;
    reply_[1] = 1;
    break;
  case Interface:
    reply_[2] = reply_[3] = 0;
    reply_[4] = request_[3];
    reply_[5] = request_[4];
    end_ = 6;
    break;
  case AppOperating:
  case SendOperating:
    idle_ = false;
    reply_[1] = 0;
    break;
  case Application:
    break;
  case Conditions:
    // Power-up complete, CCS clear: command addresses count bytes.
    reply_[2] = 128;
    reply_[3] = 255;
    reply_[4] = 128;
    reply_[5] = 0;
    end_ = 6;
    break;
  case Status:
    reply_[end_++] = 0;
    break;
  case Length:
    if (argument != 512) {
      reply_[1] |= 64;
    }
    break;
  case Read:
  case ReadMany:
    block_ = argument >> 9;
    stream_ = code == ReadMany;
    read_sector();
    break;
  case Stop:
    stream_ = false;
    break;
  case Write:
  case WriteMany:
    block_ = argument >> 9;
    writing_ = 0;
    multiple_ = code == WriteMany;
    break;
  default:
    reply_[1] |= 4;
    break; // illegal command
  }
}
std::uint8_t Card::exchange(std::uint8_t value) {
  if (!selected_ || !image_) {
    return kNothing;
  }
  if (stream_ && value == (64 | Stop)) {
    stream_ = false;
    at_ = end_ = 0;
  }
  if (at_ < end_) {
    return reply_[at_++];
  }
  if (stream_) {
    at_ = end_ = 0;
    read_sector();
    return reply_[at_++];
  }
  if (writing_ >= 0) {
    if (writing_ == 0) {
      if (value == kStopMany) {
        writing_ = -1;
      } else if (value == (multiple_ ? kStartMany : kStart)) {
        ++writing_;
      }
    } else {
      if (writing_ <= 512) {
        sector_[writing_ - 1] = value;
      }
      if (++writing_ == 516) { // token, data and two CRC bytes
        at_ = 0;
        end_ = 2;
        reply_[0] = image_->write(block_++, sector_) ? 5 : 13;
        reply_[1] = 0;
        writing_ = multiple_ ? 0 : -1;
      }
    }
    return kNothing;
  }
  if (received_ != 0 || (value & 0xc0) == 0x40) {
    request_[received_++] = value;
    if (received_ == 6) {
      received_ = 0;
      command();
    }
  }
  return kNothing;
}
void Card::sync_state(emu::StateArchive& archive) {
  archive.section("uzebox_sd", 1, [&] {
    archive.sync_array("request", std::span(request_));
    archive.sync_array("sector", std::span(sector_));
    archive.sync_array("reply", std::span(reply_));
    archive.sync("received", received_);
    archive.sync("at", at_);
    archive.sync("end", end_);
    archive.sync("writing", writing_);
    archive.sync("block", block_);
    archive.sync("selected", selected_);
    archive.sync("idle", idle_);
    archive.sync("stream", stream_);
    archive.sync("multiple", multiple_);
  });
}
} // namespace vitrine::cores::uzebox
