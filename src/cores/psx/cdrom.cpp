// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/cdrom.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace vitrine::cores::psx {
namespace {

using namespace devices::optical;
constexpr unsigned kMotor = 2, kShell = 16, kReading = 32, kSeeking = 64, kPlaying = 128;
constexpr unsigned kData = 1, kComplete = 2, kAck = 3, kEnd = 4, kError = 5;

constexpr unsigned kReportDelay = 24'000'000;
constexpr unsigned kRound = 9; // sectors that the head goes over again and again while it holds its place

unsigned bcd(int number) {
  return static_cast<unsigned>(number / 10 * 16 + number % 10);
}

int decimal(unsigned value) {
  return static_cast<int>((value >> 4) * 10 + (value & 15));
}

} // namespace

unsigned Cdrom::disc_region(const Disc& disc) {
  std::array<std::uint8_t, kDataSectorBytes> bytes{};
  if (disc.read_data(4, bytes)) {
    // The BIOS displays 32-column lines. Padding can fall inside a word.
    const auto end = std::remove(bytes.begin(), bytes.end(), ' ');
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()),
                                static_cast<std::size_t>(end - bytes.begin()));
    if (text.find("America") != text.npos) {
      return 'A';
    }
    if (text.find("Europe") != text.npos) {
      return 'E';
    }
    if (text.find("Japan") != text.npos || text.find("Inc.") != text.npos) {
      return 'I';
    }
  }
  return 0;
}

void Cdrom::insert(const Disc* disc, bool restored, bool cold) {
  const bool replacing = !cold && disc_ && disc && disc_ != disc;
  disc_ = disc;
  region_ = disc ? disc_region(*disc) : 0;
  libcrypt_.reset();
  if (restored) {
    return;
  }
  stop();
  pending_ = false;
  valid_ = false;
  target_ = position_ = last_ = 0;
  by_header_ = false;
  if (disc != nullptr) {
    hold();
  }
  lead_in_ = disc != nullptr;
  marks_ = 0;
  mark_delay_ = lead_in_ ? 75 * kSector : 0;
  remaining_ = 0;
  open_ = !cold && disc == nullptr;
  status_ = (cold ? 0 : kShell) | (disc ? kMotor : 0);
  if (open_ || replacing) {
    ack_delay_ = 0;
    respond(kError, {0x11, 8});
  }
}

void Cdrom::respond(unsigned code, std::initializer_list<unsigned> bytes) {
  interrupt_ = code;
  head_ = size_ = 0;
  for (unsigned byte : bytes) {
    response_[size_++] = static_cast<std::uint8_t>(byte);
  }
}

void Cdrom::error(unsigned reason) {
  respond(kError, {status_ | 1, reason});
}

unsigned Cdrom::data() {
  if (remaining_ != 0) {
    --remaining_;
    return fifo_[offset_++];
  }
  return offset_ >= 8 ? fifo_[offset_ - 8] : 0;
}

unsigned Cdrom::dma_read() {
  unsigned result = 0;
  for (unsigned shift = 0; shift < 32; shift += 8) {
    result |= data() << shift;
  }
  return result;
}

unsigned Cdrom::read(unsigned port) {
  switch (port) {
  case 0:
    return index_ | (xa_.available() ? 4u : 0u) | (count_ == 0 ? 8u : 0u) | (count_ < 16 ? 16u : 0u) |
           (size_ != 0 ? 32u : 0u) | (remaining_ != 0 ? 64u : 0u) | (ack_delay_ != 0 ? 128u : 0u);
  case 1: {
    const unsigned result = response_[head_];
    head_ = (head_ + 1) & 15;
    if (size_ != 0) {
      --size_;
    }
    return result;
  }
  case 2:
    return data();
  default:
    return 0xe0 | ((index_ & 1) != 0 ? interrupt_ : enable_);
  }
}

void Cdrom::write(unsigned port, unsigned value) {
  value &= 255;
  if (port == 0) {
    index_ = value & 3;
    return;
  }
  switch (index_ * 4 + port) {
  case 1:
    command_ = value;
    ack_delay_ = command_ == 0x0a || command_ == 0x1e ? 0x13cce :
                 (status_ & kMotor) != 0 ? 0xc4e1 : 0x5cf4;
    break;
  case 2:
    if (count_ < 16) {
      parameters_[count_++] = static_cast<std::uint8_t>(value);
    }
    break;
  case 3:
    if ((value & 128) == 0) {
      remaining_ = 0;
    } else if (remaining_ == 0 && valid_) {
      fifo_ = buffer_;
      const bool whole = (mode_ & 32) != 0;
      offset_ = whole ? 12 : buffer_[15] == 1 ? 16 : 24;
      remaining_ = whole ? 2340 : 2048;
    }
    break;
  case 6:
    enable_ = value & 31;
    break;
  case 7:
    interrupt_ &= ~value;
    if ((value & 32) != 0) {
      xa_.reset();
    }
    if ((value & 64) != 0) {
      count_ = 0;
    }
    break;
  case 10:
    pending_volume_[0] = value;
    break;
  case 11:
    pending_volume_[1] = value;
    break;
  case 13:
    pending_volume_[3] = value;
    break;
  case 14:
    pending_volume_[2] = value;
    break;
  case 15:
    xa_muted_ = (value & 1) != 0;
    if ((value & 32) != 0) {
      volume_ = pending_volume_;
    }
    break;
  }
}

void Cdrom::stop() {
  status_ &= kMotor | kShell;
  second_delay_ = sector_delay_ = late_ = 0;
  seeking_ = 0;
  audio_ = 0;
  xa_.reset();
  step_ = 1;
  hover_ = 0;
}

unsigned Cdrom::period() const {
  return (mode_ & 128) != 0 && (status_ & kPlaying) == 0 ? kSector / 2 : kSector;
}

unsigned Cdrom::seek_time() const {
  // Approximate travel by the radial distance rather than sector count.
  const int distance = std::abs(head_radius(target_) - head_radius(position_));
  // What it takes besides is Mednafen's (beetle-psx-libretro @ 942961947767 mednafen/psx/cdc.c), and fits a console's
  // log.
  const int sectors = std::abs(target_ - position_);
  unsigned time = kLeastSeek + static_cast<unsigned>(distance) * 16000;
  if (sectors >= 2250) {
    constexpr unsigned kFar = 10'160'640; // 300 ms
    time += kFar;
  } else if (hover_ != 0) {
    time += (mode_ & 128) != 0 ? kRestart : 2 * kRestart;
  } else if (sectors >= 3 && sectors < 12) { // it goes past, and waits for the place to come round again
    time += 4 * period();
  }
  return time;
}

// It stays where it is, and goes on reading there.
void Cdrom::hold() {
  hover_ = by_header_ ? 3 : 1;
  hover_clocks_ = (by_header_ ? 7 : 8) * period();
}

void Cdrom::seek() {
  lead_in_ = false;
  if (pending_) {
    position_ = target_;
    pending_ = false;
  }
  last_ = position_;
}

void Cdrom::test() {
  const auto text = [this](std::string_view s) {
    respond(kAck, {});
    for (char ch : s) {
      response_[size_++] = static_cast<std::uint8_t>(ch);
    }
  };
  const auto date = model_->controller;
  const unsigned version = date & 255;
  if (version == 0xc0 && parameters_[0] >= 0x22 && parameters_[0] <= 0x25) {
    error(0x10);
    return;
  }
  switch (parameters_[0]) {
  case 0x04:
    // A raw SCEx measurement does not change the disc's authorisation.
    // Only the lead-in carries the licence marks.
    marks_ = 0;
    mark_delay_ = lead_in_ ? 75 * kSector : 0;
    if (disc_) {
      status_ |= kMotor;
    }
    respond(kAck, {status_});
    break;
  case 0x05:
    mark_delay_ = 0;
    respond(kAck, {marks_, marks_});
    break;
  case 0x20:
    respond(kAck, {date >> 24, (date >> 16) & 255, (date >> 8) & 255, version});
    break;
  case 0x21:
    respond(kAck, {(position_ == 0 ? 1u : 0u) | (open_ ? 2u : 0u)});
    break;
  case 0x22:
    switch (model_->region) {
    case 'I': text("for Japan"); break;
    case 'E': text("for Europe"); break;
    case 'Y': text("for NETNA"); break;
    case 'D': text("for US/AEP"); break;
    default: text("for U/C"); break;
    }
    break;
  case 0x23:
  case 0x24:
  case 0x25:
    if (version == 0xc3) {
      text("CXD2940Q");
    } else if (date == 0x970814c2) {
      text("CXD1817Q");
    } else if (version == 0xc2) {
      text(parameters_[0] == 0x25 ? "CXD1815Q" : "CXD2545Q");
    } else if (parameters_[0] == 0x25) {
      text(model_->region == 'Y' ? "CXD1815BQ" : "CXD1199BQ");
    } else {
      text(parameters_[0] == 0x23 ? "CXD1782BR" : "CXD2510Q");
    }
    break;
  default:
    if (parameters_[0] < 0x20) {
      respond(kAck, {status_});
    } else {
      error(0x10);
    }
  }
}

void Cdrom::execute() {
  const unsigned args = count_;
  count_ = 0;
  const auto a = parameters_[0];
  const auto b = parameters_[1];
  const auto c = parameters_[2];
  const unsigned required = command_ == 2 ? 3 : command_ == 13 || command_ == 29 ? 2 :
                            command_ == 14 || command_ == 18 || command_ == 20 || command_ == 25 ? 1 : 0;
  if (args < required || (args > required && command_ != 25 && !(command_ == 3 && args == 1))) {
    error(0x20);
    return;
  }
  if (!disc_ && ((command_ >= 3 && command_ <= 7) || (command_ >= 16 && command_ <= 22) ||
                 command_ == 27 || command_ == 29 || command_ == 30 || (command_ == 26 && open_))) {
    error(0x80);
    return;
  }
  respond(kAck, {status_});
  switch (command_) {
  case 0x01:
    if (!open_) {
      status_ &= ~kShell;
    }
    break;
  case 0x02:
    if (b >= 0x60 || c >= 0x75 || (a & 15) > 9 || (b & 15) > 9 || (c & 15) > 9 || a >= 0xa0) {
      error(0x10);
      break;
    }
    target_ = (decimal(a) * 60 + decimal(b)) * 75 + decimal(c) - 150;
    pending_ = true;
    break;
  case 0x03:
  case 0x06:
  case 0x1b: {
    const bool play = command_ == 3;
    // ReadN and ReadS reject an audio disc or a foreign licence before
    // the normal acknowledgement unless Setmode enables CD-DA reads.
    if (!play && (mode_ & 1) == 0 &&
        (disc_->tracks().front().kind == TrackKind::Audio || !licensed())) {
      error(0x40);
      break;
    }
    if (play && args != 0 && a != 0 && decimal(a) <= static_cast<int>(disc_->tracks().size())) {
      target_ = disc_->tracks()[static_cast<unsigned>(decimal(a) - 1)].start;
      pending_ = true;
    }
    const unsigned held = hover_;
    stop();
    hover_ = held;
    valid_ = false;
    status_ |= kMotor | (play ? kPlaying : kReading);
    sector_delay_ = period();
    late_ = 0;
    if (!pending_) {
      target_ = position_;
    }
    if (pending_ || held != 0) {
      seeking_ = play ? kPlaying : kReading;
      status_ = (status_ & ~(kPlaying | kReading)) | kSeeking;
      sector_delay_ += seek_time();
    }
    hover_ = 0;
    by_header_ = !play;
    sectors_ = 0;
    seek();
    break;
  }
  case 0x04:
  case 0x05:
    step_ = command_ == 4 ? 5 : -5;
    break;
  case 0x07:
  case 0x08:
  case 0x09:
  case 0x0a:
  case 0x1e: {
    const bool active = (status_ & (kPlaying | kReading)) != 0;
    const bool fast = (mode_ & 128) != 0;
    const unsigned held = hover_;
    stop();
    second_ = command_;
    if (command_ == 9) {
      hover_ = held;
      if (held == 0 && disc_ != nullptr && (status_ & kMotor) != 0) {
        // It holds a few sectors back, and reads them again if it goes on. Bedlam and Rise 2 need them.
        constexpr unsigned kBack = 4;
        position_ -= static_cast<int>(active ? std::min(sectors_, kBack) : 0);
        hold();
      }
      constexpr unsigned kPause = 1'030'000; // from a console's log
      second_delay_ = active ? (fast ? kPause : 2 * kPause) : 0x1df2;
    } else if (command_ == 8) {
      second_delay_ = (status_ & kMotor) != 0 ? (fast ? 0x18a6076 : 0xd38aca) : 0x1d7b;
    } else {
      if (command_ == 10) {
        mode_ = 0x20;
        muted_ = false;
        valid_ = pending_ = false;
        remaining_ = 0;
      }
      second_delay_ = kSector * 4;
      if (command_ == 10 && disc_ != nullptr) {
        // The head goes back to the disc's start before it says that it has done.
        constexpr unsigned kReset = 4'100'000;
        target_ = 0;
        second_delay_ = std::max(kReset, seek_time());
        position_ = last_ = 0;
        hold();
      }
    }
    break;
  }
  case 0x0b:
  case 0x0c:
    muted_ = command_ == 11;
    break;
  case 0x0d:
    file_ = a;
    channel_ = b;
    break;
  case 0x0e:
    mode_ = a;
    break;
  case 0x0f:
    respond(kAck, {status_, mode_, 0, file_, channel_});
    break;
  case 0x10: {
    Sector held{};
    const bool holds = hover_ != 0 && by_header_;
    const CdTrack* track = holds ? disc_->track_at(std::max(last_, 0)) : nullptr;
    if (holds ? track == nullptr || track->kind == TrackKind::Audio || !disc_->read_raw(last_, held) : !valid_) {
      error(0x80);
    } else {
      const Sector& from = holds ? held : buffer_;
      respond(kAck, {from[12], from[13], from[14], from[15], from[16], from[17], from[18], from[19]});
    }
    break;
  }
  case 0x11: {
    const auto q = disc_->reported_q(last_);
    libcrypt_.asked(*disc_, last_);
    respond(kAck, {q[1], q[2], q[3], q[4], q[5], q[7], q[8], q[9]});
    break;
  }
  case 0x12:
    if (a != 1) {
      error(0x10);
      break;
    }
    second_ = command_;
    second_delay_ = kSector * 4;
    break;
  case 0x13:
    respond(kAck, {status_, bcd(disc_->tracks().front().number), bcd(disc_->tracks().back().number)});
    break;
  case 0x14: {
    const int track = decimal(a);
    if (track > static_cast<int>(disc_->tracks().size())) {
      error(0x10);
      break;
    }
    const int lba = track == 0 ? disc_->leadout() : disc_->tracks()[static_cast<unsigned>(track - 1)].start;
    const auto time = Msf::from_frames(lba + 150);
    respond(kAck, {status_, bcd(time.minute), bcd(time.second)});
    break;
  }
  case 0x15:
  case 0x16:
    stop();
    status_ |= kMotor | kSeeking;
    second_ = command_;
    second_delay_ = seek_time();
    break;
  case 0x19:
    test();
    break;
  case 0x1a:
    second_ = command_;
    second_delay_ = 0x4a00;
    break;
  case 0x1c:
    stop();
    mode_ = 0x20;
    lead_in_ = disc_ != nullptr;
    marks_ = 0;
    mark_delay_ = lead_in_ ? 75 * kSector : 0;
    break;
  case 0x1d:
    second_ = command_;
    second_delay_ = kSector;
    break;
  default:
    error(0x40);
  }
}

void Cdrom::complete() {
  if (second_ == 0x1a) {
    if (!disc_) {
      respond(kError, {8, 0x40, 0, 0, 0, 0, 0, 0});
    } else if (disc_->tracks().front().kind == TrackKind::Audio) {
      respond(kError, {10, 0x90, 0, 0, 0, 0, 0, 0});
    } else if (!licensed()) {
      respond(kError, {10, 0x80, 0x20, 0, 0, 0, 0, 0});
    } else {
      const auto mark = model_->accepts(region_) && region_ != 0 ? region_ : static_cast<unsigned>(model_->home());
      respond(kComplete, {status_, 0, 0x20, 0, 'S', 'C', 'E', mark});
    }
    return;
  }
  if (second_ == 8) {
    status_ &= ~kMotor;
    valid_ = by_header_ = false;
    position_ = 0;
  } else if (disc_) {
    status_ |= kMotor;
    if (second_ == 0x15 || second_ == 0x16) {
      status_ &= ~kSeeking;
      seek();
      valid_ = second_ == 0x15 && disc_->read_raw(position_, buffer_);
      if (!valid_ && second_ == 0x15) {
        error(4);
        return;
      }
      by_header_ = second_ == 0x15;
      hold();
    } else if (second_ == 0x1d) {
      const auto q = disc_->position_q(last_);
      respond(kComplete, {q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], q[9], 0});
      return;
    }
  }
  respond(kComplete, {status_});
}

// Whether the next sector is one that the program hears nothing of: sound that goes straight to the decoder, or that
// the filter drops.
bool Cdrom::passes_unseen() const {
  if (!disc_ || seeking_ != 0 || (status_ & kPlaying) != 0 || (mode_ & 0x48) == 0) {
    return false;
  }
  const auto* track = disc_->track_at(position_);
  std::array<std::uint8_t, 2352> raw;
  return track != nullptr && track->kind == TrackKind::Mode2 && disc_->read_raw(position_, raw) &&
         (raw[18] & 0x44) == 0x44;
}

void Cdrom::sector() {
  if (!disc_) {
    return;
  }
  if (seeking_) {
    status_ = (status_ & ~kSeeking) | seeking_;
    seeking_ = 0;
    report_delay_ = kReportDelay;
  }
  // Match read_raw and subcode_q for the implicit two seconds before
  // track 1. Vib-Ribbon starts playback five sectors before INDEX 01.
  const auto track_at = [this](int lba) {
    return lba < 0 && lba >= -kLeadInFrames ? &disc_->tracks().front() : disc_->track_at(lba);
  };
  const auto* track = track_at(position_);
  if (!track || ((mode_ & 2) != 0 && (status_ & kPlaying) != 0 && track != track_at(last_))) {
    stop();
    respond(kEnd, {status_});
    return;
  }
  // A sector of data that the program hasn't fetched yet stays where it is when sound passes by.
  std::array<std::uint8_t, 2352> aside;
  auto& raw = interrupt_ == kData ? aside : buffer_;
  if (!disc_->read_raw(position_, raw)) {
    stop();
    error(4);
    return;
  }
  // The disc has gone on turning while the sector was held back. Half a sector's time is left to the program at least,
  // to fetch this one.
  sector_delay_ = period() - std::min(late_, period() / 2);
  late_ = 0;
  last_ = position_;
  position_ += step_;
  ++sectors_;
  if ((status_ & kPlaying) != 0) {
    audio_ = track->kind == TrackKind::Audio ? 588 : 0;
    const auto q = disc_->subcode_q(last_);
    if ((mode_ & 4) != 0 && report_delay_ == 0 && q.absolute.frame % 10 == 0) {
      const bool relative = (q.absolute.frame / 10 & 1) != 0;
      const auto time = relative ? q.relative : q.absolute;
      const unsigned side = static_cast<unsigned>(last_) & 1;
      int peak = 0;
      for (unsigned at = side * 2; at < buffer_.size(); at += 4) {
        const int value = static_cast<std::int16_t>(buffer_[at] | (buffer_[at + 1] << 8));
        peak = std::max(peak, std::abs(value));
      }
      const unsigned report = static_cast<unsigned>(std::min(peak, 32767)) | (side << 15);
      respond(kData, {status_, bcd(q.track), bcd(q.index), bcd(time.minute),
                      bcd(time.second) | (relative ? 128u : 0u), bcd(time.frame), report & 255, report >> 8});
    }
  } else {
    valid_ = true;
    const bool realtime = track->kind == TrackKind::Mode2 && (raw[18] & 0x44) == 0x44;
    if (realtime && (mode_ & 0x48) != 0) {
      const bool selected = (mode_ & 8) == 0 || (raw[16] == file_ && raw[17] == channel_);
      if (selected && (mode_ & 64) != 0) {
        xa_.decode(raw);
      }
      return;
    }
    respond(kData, {status_});
  }
}

std::array<int, 2> Cdrom::sample() {
  int left = 0, right = 0;
  if (xa_.available()) {
    const auto pair = xa_.sample();
    if (xa_muted_) {
      return {};
    }
    left = pair[0];
    right = pair[1];
  } else if (audio_) {
    const unsigned at = (588 - audio_--) * 4;
    left = static_cast<std::int16_t>(buffer_[at] | (buffer_[at + 1] << 8));
    right = static_cast<std::int16_t>(buffer_[at + 2] | (buffer_[at + 3] << 8));
  } else {
    return {};
  }
  if (muted_) {
    return {};
  }
  const auto mix = [&](unsigned side) {
    const int sum = left * static_cast<int>(volume_[side]) + right * static_cast<int>(volume_[side + 2]);
    return std::clamp(sum >> 7, -32768, 32767);
  };
  return {mix(0), mix(1)};
}

unsigned Cdrom::quiet() const {
  unsigned clocks = ~0u;
  for (const unsigned delay : {ack_delay_, second_delay_}) {
    if (delay != 0 && interrupt_ == 0) {
      clocks = std::min(clocks, delay);
    }
  }
  if (sector_delay_ != 0 && (interrupt_ == 0 || late_ == 0)) {
    clocks = std::min(clocks, sector_delay_);
  }
  return clocks;
}

// The head doesn't rest on the place it was sent to: it reads on, and goes back a few sectors each time it has passed
// it. Tomb Raider's music needs to see a position before the one it asked for. Mednafen has it so (beetle-psx-libretro
// @ 942961947767 mednafen/psx/cdc.c), and a console's log shows the same.
void Cdrom::hover_over(unsigned clocks) {
  hover_clocks_ = (hover_clocks_ + clocks) % (kRound * period());
  const int at = static_cast<int>(hover_clocks_ / period()) - static_cast<int>(kRound);
  last_ = std::max(position_ + static_cast<int>(hover_) - 1 + at, -kLeadInFrames);
}

void Cdrom::advance(unsigned clocks) {
  if (mark_delay_ != 0) {
    mark_delay_ -= std::min(clocks, mark_delay_);
    if (mark_delay_ == 0 && (region_ != 0 || chip_ != Modchip::None)) {
      marks_ = 1;
    }
  }
  if (chip_ == Modchip::Permanent) {
    if (clocks >= chip_delay_) {
      marks_ = (marks_ + 1) & 255;
      chip_delay_ += kChipPeriod;
    }
    chip_delay_ -= clocks;
  }
  const auto pass = [this](unsigned time) {
    report_delay_ -= std::min(time, report_delay_);
    if (hover_ != 0) {
      hover_over(time);
    }
  };
  // Hold a completed event while an older response awaits acknowledgement. Sound from the disc raises no interrupt, and
  // so comes in time all the same.
  while (clocks != 0 && (ack_delay_ || second_delay_ || sector_delay_)) {
    const bool waits = interrupt_ != 0;
    const unsigned span = std::min(clocks, quiet());
    clocks -= span;
    pass(span);
    const auto elapse = [span](unsigned& delay) {
      if (delay != 0) {
        delay -= std::min(span, delay - 1);
      }
    };
    const bool ack = ack_delay_ && ack_delay_ <= span;
    const bool second = second_delay_ && second_delay_ <= span;
    const bool read = sector_delay_ && sector_delay_ <= span && !(waits && late_ != 0);
    if (late_ != 0 && !read) {
      late_ = std::min(late_ + span, kSector);
    }
    elapse(ack_delay_);
    elapse(second_delay_);
    elapse(sector_delay_);
    if (waits) {
      if (read && passes_unseen()) {
        sector_delay_ = 0;
        sector();
      } else if (read) {
        late_ = 1; // as sector_delay_ is 1 still
      }
      continue;
    }
    if (ack) {
      ack_delay_ = 0;
      execute();
    } else if (second) {
      second_delay_ = 0;
      complete();
    } else if (read) {
      sector_delay_ = 0;
      sector();
    }
  }
  pass(clocks);
}

void Cdrom::sync_state(emu::StateArchive& archive) {
  archive.section("CDROM", 6, [&] {
    if (archive.section_version() >= 6) {
      archive.sync("late", late_);
    } else {
      late_ = 0;
    }
    if (archive.section_version() >= 4) {
      archive.sync("chip_delay", chip_delay_);
    }
    archive.sync("lead_in", lead_in_);
    archive.sync("marks", marks_);
    archive.sync("mark_delay", mark_delay_);
    xa_.sync_state(archive);
    archive.sync("xa_muted", xa_muted_);
    archive.sync_array("parameters", std::span(parameters_));
    archive.sync_array("response", std::span(response_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync_array("volume", std::span(volume_));
    archive.sync_array("pending_volume", std::span(pending_volume_));
    archive.sync("index", index_);
    archive.sync("enable", enable_);
    archive.sync("interrupt", interrupt_);
    archive.sync("count", count_);
    archive.sync("head", head_);
    archive.sync("size", size_);
    archive.sync("command", command_);
    archive.sync("second", second_);
    archive.sync("status", status_);
    archive.sync("mode", mode_);
    archive.sync("file", file_);
    archive.sync("channel", channel_);
    archive.sync("ack_delay", ack_delay_);
    archive.sync("second_delay", second_delay_);
    archive.sync("sector_delay", sector_delay_);
    archive.sync("seeking", seeking_);
    archive.sync("target", target_);
    archive.sync("position", position_);
    archive.sync("last", last_);
    archive.sync("pending", pending_);
    archive.sync("valid", valid_);
    archive.sync("open", open_);
    archive.sync("offset", offset_);
    archive.sync("remaining", remaining_);
    archive.sync("audio", audio_);
    archive.sync("muted", muted_);
    archive.sync("step", step_);
    if (archive.section_version() >= 5) {
      archive.sync("report_delay", report_delay_);
      archive.sync("hover", hover_);
      archive.sync("hover_clocks", hover_clocks_);
      archive.sync("by_header", by_header_);
      archive.sync("sectors", sectors_);
    } else {
      report_delay_ = hover_ = hover_clocks_ = sectors_ = 0;
      by_header_ = false;
    }
  });
}

} // namespace vitrine::cores::psx
