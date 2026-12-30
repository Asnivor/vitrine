// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The registers' bits and the commands' numbers are from MAME's jaguar_butch.cpp (BSD-3-Clause, Angelo Salese); what
// the commands answer, and in what order the registers are touched, from the unit's own ROM, whose routines wait for
// it. Derived from: MAME @ db241df3f0 src/mame/atari/jaguar_butch.cpp

#include "cores/jaguar/cd_unit.h"

#include "cores/jaguar/board.h"

#include <algorithm>
#include <cstdlib>
#include <span>

namespace vitrine::cores::jaguar {
namespace {

using devices::optical::CdTrack;
using devices::optical::kLeadInFrames;
using devices::optical::Msf;

constexpr int kSampleRate = 44'100;

// The first register: what is to interrupt, and in its bits 9 to 14 what has happened.
constexpr std::uint32_t kInterrupts = 1U << 0;
constexpr std::uint32_t kHalfFull = 1U << 9;
constexpr std::uint32_t kSent = 1U << 12;
constexpr std::uint32_t kReplied = 1U << 13;
constexpr std::uint32_t kHappened = 0x7E00;
constexpr unsigned kEnableShift = 8; // from a bit that says so to the one that lets it interrupt
constexpr std::uint32_t kDriveReset = 1U << 17;
constexpr std::uint32_t kShowsRom = 1U << 18; // else the cartridge is at 800000h

// DFFF10h
constexpr std::uint32_t kFromDrive = 1U << 0;
constexpr std::uint32_t kToJerry = 1U << 1;
constexpr std::uint32_t kToQueue = 1U << 2;
constexpr std::uint32_t kPathBits = 0x0F;
constexpr std::uint32_t kNotEmpty = 1U << 4;

// The drive's own times are not known; the ROM waits for as long as it takes. These are of the size that drives of its
// day have.
constexpr int kSendMicroseconds = 100;
constexpr int kReplyMicroseconds = 200;
constexpr int kSpinUpMicroseconds = 1'000'000;
constexpr int kShortestSeek = 80'000;
constexpr int kSeekPerSector = 2; // microseconds: 0.7 s across a whole disc

constexpr std::uint16_t kError = 0x0400;
constexpr std::uint16_t kNotReady = 0x0402;
constexpr std::uint16_t kFound = 0x0100;

} // namespace

void CdUnit::reset(std::int64_t time) {
  next_pair_ = time;
  pair_rest_ = 0;
  enabled_ = path_ = subcode_ = 0;
  queued_ = first_ = 0;
  right_ = 0;
  sending_ = sent_ = replied_ = line_ = false;
  reply_ = 0;
  stop_drive();
  show_rom(true); // the console starts from it
}

void CdUnit::show_rom(bool shown) {
  rom_shown_ = shown;
  board_.memory().show_unit_rom(shown);
}

void CdUnit::stop_drive() {
  drive_ = Drive::kStopped;
  speed_ = oversampling_ = 1;
  data_mode_ = muted_ = false;
  reply_count_ = reply_next_ = 0;
  sector_ = 0;
  pair_ = repeats_ = 0;
}

void CdUnit::insert(const devices::optical::CdImage* disc) {
  disc_ = disc;
  drive_ = Drive::kStopped;
  bytes_.fill(0);
}

// ---- the registers ----

std::uint32_t CdUnit::status() const {
  return (queued_ >= kQueue / 2 ? kHalfFull : 0) | (sent_ ? kSent : 0) | (replied_ ? kReplied : 0);
}

void CdUnit::set_line() {
  const bool line = (enabled_ & kInterrupts) != 0 && (status() >> kEnableShift & enabled_ & 0x7E) != 0;
  if (line && !line_)
    board_.jerry().raise(0);
  line_ = line;
}

std::uint16_t CdUnit::read(std::uint32_t offset) {
  switch (offset & 0x3E) {
  case 0x00:
    return static_cast<std::uint16_t>(enabled_ >> 16);
  case 0x02:
    return static_cast<std::uint16_t>((enabled_ & 0xFFFF & ~kHappened) | status());
  case 0x04:
  case 0x06: // what has come and gone is seen to
    sent_ = replied_ = false;
    set_line();
    return 0;
  case 0x0A:
    return reply_;
  case 0x12:
    return static_cast<std::uint16_t>(path_ | (queued_ != 0 ? kNotEmpty : 0));
  case 0x14:
    return static_cast<std::uint16_t>(subcode_ >> 16);
  case 0x16:
    return static_cast<std::uint16_t>(subcode_ & 0xFFFF);
  case 0x24:
  case 0x28:
    return static_cast<std::uint16_t>(queued_ != 0 ? queue_[first_] >> 16 : 0);
  case 0x26:
  case 0x2A: { // with its second half a long word is gone from the queue
    if (queued_ == 0)
      return 0;
    const auto value = static_cast<std::uint16_t>(queue_[first_] & 0xFFFF);
    first_ = (first_ + 1) % kQueue;
    --queued_;
    set_line();
    return value;
  }
  case 0x2E:
    return eeprom_.output() ? 8 : 0;
  default:
    return 0;
  }
}

void CdUnit::write(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  switch (offset & 0x3E) {
  case 0x00: {
    const std::uint32_t before = enabled_;
    enabled_ = (enabled_ & 0xFFFF) | static_cast<std::uint32_t>(value) << 16;
    if ((enabled_ & ~before & kDriveReset) != 0) {
      stop_drive();
      sending_ = sent_ = replied_ = false;
      set_line();
    }
    show_rom((enabled_ & kShowsRom) != 0);
    break;
  }
  case 0x02:
    enabled_ = (enabled_ & 0xFFFF0000) | value;
    set_line();
    break;
  case 0x0A:
    command_ = value;
    command_done_ = time + ticks(kSendMicroseconds);
    sending_ = true;
    sent_ = false;
    set_line();
    break;
  case 0x12:
    path_ = value & kPathBits;
    break;
  case 0x14:
    subcode_ = (subcode_ & 0xFFFF) | static_cast<std::uint32_t>(value) << 16;
    break;
  case 0x16:
    subcode_ = (subcode_ & 0xFFFF0000) | value;
    break;
  case 0x2E:
    eeprom_.set_lines((value & 1) != 0, (value & 2) != 0, (value & 4) != 0);
    break;
  default:
    break;
  }
}

// ---- time ----

std::int64_t CdUnit::next_event() const {
  std::int64_t next = next_pair_;
  if (sending_)
    next = std::min(next, command_done_);
  if (reply_next_ < reply_count_ && !replied_)
    next = std::min(next, reply_comes_);
  if (drive_ == Drive::kSeeking)
    next = std::min(next, found_);
  return next;
}

void CdUnit::run_to(std::int64_t time) {
  while (next_event() <= time) {
    const std::int64_t now = next_event();
    if (sending_ && command_done_ == now) {
      sending_ = false;
      sent_ = true;
      run_command(now);
      set_line();
    }
    if (drive_ == Drive::kSeeking && found_ == now) {
      drive_ = plays_ ? Drive::kPlaying : Drive::kPaused;
      pair_ = repeats_ = 0;
      load_sector();
      reply(kFound);
      reply_comes_ = now;
    }
    if (reply_next_ < reply_count_ && !replied_ && reply_comes_ <= now) {
      reply_ = replies_[reply_next_++];
      if (reply_next_ == reply_count_)
        reply_next_ = reply_count_ = 0;
      replied_ = true;
      reply_comes_ = now + ticks(kReplyMicroseconds);
      set_line();
    }
    if (next_pair_ == now) {
      const int rate = pairs_per_second();
      next_pair_ += clock_hz_ / rate;
      pair_rest_ += clock_hz_ % rate;
      if (pair_rest_ >= rate) {
        pair_rest_ -= rate;
        ++next_pair_;
      }
      take_pair(now);
    }
  }
}

int CdUnit::pairs_per_second() const { return kSampleRate * speed_ * (data_mode_ ? 1 : oversampling_); }

void CdUnit::load_sector() {
  if (disc_ == nullptr || !disc_->read_raw(sector_, bytes_))
    bytes_.fill(0);
}

// The drive's clock goes on whether it plays or not, with nothing on the data line.
void CdUnit::take_pair(std::int64_t time) {
  std::uint16_t left = 0;
  std::uint16_t right = 0;
  if (drive_ == Drive::kPlaying) {
    if (data_mode_ || !muted_) {
      const std::size_t at = std::size_t{4} * pair_;
      left = static_cast<std::uint16_t>(bytes_[at] | bytes_[at + 1] << 8);
      right = static_cast<std::uint16_t>(bytes_[at + 2] | bytes_[at + 3] << 8);
    }
    if (data_mode_ || ++repeats_ >= oversampling_) {
      repeats_ = 0;
      if (++pair_ == kPairs) {
        pair_ = 0;
        ++sector_;
        load_sector();
      }
    }
  }
  if ((path_ & kFromDrive) == 0)
    left = right = 0;
  // The discs have a long word's upper half in the right channel and its lower in the next pair's left.
  if ((path_ & kToQueue) != 0 && queued_ < kQueue) {
    queue_[(first_ + queued_) % kQueue] = static_cast<std::uint32_t>(right_) << 16 | left;
    ++queued_;
    set_line();
  }
  if ((path_ & kToJerry) != 0)
    board_.jerry().receive(left, right, time);
  right_ = right;
}

// ---- the drive ----

void CdUnit::reply(unsigned value) {
  if (reply_count_ < kReplies)
    replies_[reply_count_++] = static_cast<std::uint16_t>(value);
}

void CdUnit::go_to(std::int32_t sector, bool play, std::int64_t time) {
  const int distance = std::abs(sector - sector_);
  int microseconds = kShortestSeek + kSeekPerSector * distance;
  if (drive_ == Drive::kStopped)
    microseconds += kSpinUpMicroseconds;
  sector_ = sector;
  plays_ = play;
  drive_ = Drive::kSeeking;
  found_ = time + ticks(microseconds);
}

void CdUnit::reply_tracks(int session) {
  int lowest = 0;
  int highest = 0;
  for (const CdTrack& track : disc_->tracks()) {
    if (track.session == session) {
      lowest = lowest == 0 ? track.number : lowest;
      highest = track.number;
    }
  }
  const Msf end = Msf::from_frames(disc_->session_leadout(session) + kLeadInFrames);
  reply(0x2000U | static_cast<unsigned>(lowest));
  reply(0x2100U | static_cast<unsigned>(highest));
  reply(0x2200U | end.minute);
  reply(0x2300U | end.second);
  reply(0x2400U | end.frame);
}

void CdUnit::reply_track_list(int session) {
  for (const CdTrack& track : disc_->tracks()) {
    if (track.session != session)
      continue;
    const Msf start = Msf::from_frames(track.start + kLeadInFrames);
    reply(0x6000U | static_cast<unsigned>(track.number));
    reply(track.kind == devices::optical::TrackKind::Audio ? 0x6100U : 0x6104U);
    reply(0x6200U | start.minute);
    reply(0x6300U | start.second);
    reply(0x6400U | start.frame);
  }
}

void CdUnit::run_command(std::int64_t time) {
  const unsigned value = command_ & 0xFFU;
  const unsigned command = command_ >> 8;
  const int session = static_cast<int>(value) + 1;
  reply_count_ = reply_next_ = 0; // what was still to come of the last answer is dropped
  reply_comes_ = time + ticks(kReplyMicroseconds);

  // These do without a disc.
  switch (command) {
  case 0x10:
    minute_ = static_cast<std::uint8_t>(value);
    return;
  case 0x11:
    second_ = static_cast<std::uint8_t>(value);
    return;
  case 0x15: // 1 the disc's own speed, 2 double; 8 data, which is not made to sound better
    speed_ = (value & 2) != 0 ? 2 : 1;
    data_mode_ = (value & 8) != 0;
    reply(0x1700U | value);
    return;
  case 0x50:
    reply(0x0300U | (disc_ != nullptr ? 1U : 0U));
    return;
  case 0x51:
    muted_ = value == 0;
    reply(command_);
    return;
  case 0x70:
    oversampling_ = static_cast<std::uint8_t>(1U << (std::clamp(value, 1U, 4U) - 1));
    reply(command_);
    return;
  default:
    break;
  }

  if (disc_ == nullptr) {
    reply(kNotReady);
    return;
  }
  const bool known = session <= disc_->sessions();
  const auto& tracks = disc_->tracks();
  switch (command) {
  case 0x01: { // play a track
    const auto track = std::ranges::find(tracks, static_cast<int>(value), &CdTrack::number);
    if (track == tracks.end()) {
      reply(kError);
    } else {
      go_to(track->start, true, time);
    }
    break;
  }
  case 0x02:
    drive_ = Drive::kStopped;
    reply(0x0200);
    break;
  case 0x03:
    if (known) {
      reply_tracks(session);
    } else {
      reply(kError);
    }
    break;
  case 0x04:
  case 0x05:
    if (drive_ == Drive::kPlaying || drive_ == Drive::kPaused)
      drive_ = command == 0x04 ? Drive::kPaused : Drive::kPlaying;
    if (drive_ == Drive::kSeeking) {
      plays_ = command == 0x05;
    } else {
      reply(kFound);
    }
    break;
  case 0x12:
    go_to(std::max(Msf{minute_, second_, static_cast<std::uint8_t>(value)}.frames() - kLeadInFrames, -kLeadInFrames),
          true, time);
    break;
  case 0x14:
    if (known) {
      reply_track_list(session);
    } else {
      reply(kError);
    }
    break;
  case 0x18:
    if (known) {
      go_to(std::ranges::find(tracks, session, &CdTrack::session)->start, false, time);
    } else {
      reply(kError);
    }
    break;
  case 0x54:
    reply(0x5400U | static_cast<unsigned>(disc_->sessions()));
    break;
  default:
    reply(kError);
    break;
  }
}

void CdUnit::sync_state(emu::StateArchive& archive) {
  archive.section("jaguar_cd_unit", 1, [&] {
    eeprom_.sync_state(archive);
    archive.sync_array("queue", std::span(queue_));
    archive.sync_array("replies", std::span(replies_));
    archive.sync("next_pair", next_pair_);
    archive.sync("command_done", command_done_);
    archive.sync("reply_comes", reply_comes_);
    archive.sync("found", found_);
    archive.sync("pair_rest", pair_rest_);
    archive.sync("sector", sector_);
    archive.sync("pair", pair_);
    archive.sync("repeats", repeats_);
    archive.sync("queued", queued_);
    archive.sync("first", first_);
    archive.sync("reply_count", reply_count_);
    archive.sync("reply_next", reply_next_);
    archive.sync("enabled", enabled_);
    archive.sync("path", path_);
    archive.sync("subcode", subcode_);
    archive.sync("reply", reply_);
    archive.sync("command", command_);
    archive.sync("right", right_);
    archive.sync("minute", minute_);
    archive.sync("second", second_);
    archive.sync("drive", drive_);
    archive.sync("plays", plays_);
    archive.sync("speed", speed_);
    archive.sync("oversampling", oversampling_);
    archive.sync("data_mode", data_mode_);
    archive.sync("muted", muted_);
    archive.sync("sending", sending_);
    archive.sync("sent", sent_);
    archive.sync("replied", replied_);
    archive.sync("line", line_);
    archive.sync("rom_shown", rom_shown_);
    if (archive.is_reading()) {
      show_rom(rom_shown_);
      queued_ = std::min<std::uint32_t>(queued_, kQueue);
      first_ %= kQueue;
      reply_count_ = std::min<std::uint32_t>(reply_count_, kReplies);
      reply_next_ = std::min(reply_next_, reply_count_);
      pair_ %= kPairs;
      speed_ = speed_ == 2 ? 2 : 1;
      oversampling_ = static_cast<std::uint8_t>(std::clamp<int>(oversampling_, 1, 8));
      load_sector();
    }
  });
}

} // namespace vitrine::cores::jaguar
