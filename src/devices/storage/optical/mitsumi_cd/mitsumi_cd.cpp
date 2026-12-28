// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/isa/mcd.{h,cpp}, copyright-holders Carl

#include "devices/storage/optical/mitsumi_cd/mitsumi_cd.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <vector>

namespace vitrine::devices {

namespace {

using optical::CdTrack;
using optical::kLeadInFrames;
using optical::Msf;
using optical::TrackKind;

// The status byte.
constexpr int kFailed = 0x01;
constexpr int kPlaying = 0x02;
constexpr int kSoundDisc = 0x08;
constexpr int kSpinning = 0x10;
constexpr int kChanged = 0x20;
constexpr int kReady = 0x40;

// The flags. A clear bit is "there is some".
constexpr int kNoData = 0x02;
constexpr int kNoAnswer = 0x04;
constexpr int kAlways = 0x08;

constexpr int kReadContents = 0x04; // the modes
constexpr int kWholeSectors = 0x40;

constexpr int kFirstSector = 0x01; // the interrupts
constexpr int kNextSector = 0x02;

enum Command : std::uint8_t {
  kGetInformation = 0x10,
  kGetPosition = 0x20,
  kGetStatus = 0x40,
  kSetMode = 0x50,
  kSoftReset = 0x60,
  kHold = 0x70,
  kConfigure = 0x90,
  kSetVolume = 0xAE,
  kRead = 0xC0,
  kReadFast = 0xC1,
  kGetVersion = 0xDC,
  kStop = 0xF0,
  kEject = 0xF6,
  kLock = 0xFE
};

constexpr std::int64_t kFrameTime = 1'000'000 / 75; // of a sector at single speed

int from_bcd(int value) { return (value >> 4) * 10 + (value & 15); }
std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>(value / 10 << 4 | value % 10); }

std::array<std::uint8_t, 3> time_bytes(const Msf& time) {
  return {to_bcd(time.minute), to_bcd(time.second), to_bcd(time.frame)};
}

} // namespace

void MitsumiCd::reset(std::int64_t time) {
  stop();
  interrupt_ = false;
  parameters_ = given_count_ = 0;
  answer_length_ = answer_place_ = 0;
  list_place_ = 0;
  mode_ = enabled_ = 0;
  dma_ = false;
  transfer_ = 0x7FF;
  changed_ = true;
  sector_time_ = frame_start_ = time;
}

void MitsumiCd::insert(const optical::CdImage* disc, bool restored) {
  disc_ = disc;
  if (!restored) {
    stop();
    changed_ = true;
    list_place_ = 0;
  }
}

void MitsumiCd::stop() {
  reading_ = playing_ = data_ready_ = false;
  left_ = 0;
  event_ = kNever;
}

std::uint8_t MitsumiCd::status() const {
  if (disc_ == nullptr) {
    return 0;
  }
  const bool sound =
      std::ranges::all_of(disc_->tracks(), [](const CdTrack& track) { return track.kind == TrackKind::Audio; });
  return static_cast<std::uint8_t>(kReady | (changed_ ? kChanged : 0) | (playing_ ? kPlaying : 0) |
                                   (busy() ? kSpinning : 0) | (sound ? kSoundDisc : 0));
}

// ---- time ----

// Nobody has measured these drives here. An advertised 300 to 800 ms of access time is what this comes to.
std::int64_t MitsumiCd::seek_time(std::int32_t from, std::int32_t to) const {
  constexpr std::int64_t kShortest = 150'000;
  constexpr std::int64_t kLongest = 800'000;
  constexpr std::int64_t kPerSector = 3;
  return from == to ? kFrameTime : std::min(kLongest, kShortest + std::abs(to - from) * kPerSector);
}

void MitsumiCd::run_to(std::int64_t time) {
  while (event_ <= time) {
    if (playing_) {
      read_sound(event_);
    } else {
      read_sector(event_);
    }
  }
}

void MitsumiCd::read_sound(std::int64_t time) {
  if (disc_ == nullptr || place_ >= end_) {
    stop();
    return;
  }
  std::array<std::uint8_t, optical::kRawSectorBytes> raw{};
  (void)disc_->read_raw(place_, raw);
  for (std::size_t index = 0; index < sound_.size(); ++index) {
    sound_[index] = static_cast<std::int16_t>(raw[index * 2] | raw[index * 2 + 1] << 8);
  }
  frame_start_ = time;
  ++frames_;
  ++place_;
  event_ = time + kFrameTime;
}

void MitsumiCd::read_sector(std::int64_t time) {
  event_ = kNever;
  const bool whole = (mode_ & kWholeSectors) != 0;
  sector_.fill(0);
  if (disc_ != nullptr && whole) {
    (void)disc_->read_raw(place_, sector_);
  } else if (disc_ != nullptr) {
    (void)disc_->read_data(place_, std::span(sector_).first<optical::kDataSectorBytes>());
  }
  ++place_;
  --left_;
  sector_time_ = time;
  length_ = transfer_ + 1;
  taken_ = 0;
  data_ready_ = true;
  if (first_ && (enabled_ & kFirstSector) != 0) {
    interrupt_ = true;
  }
  first_ = false;
}

// The host has the sector; the next one is behind it on the disc.
void MitsumiCd::sector_taken(std::int64_t time) {
  data_ready_ = false;
  if ((enabled_ & kNextSector) != 0) {
    interrupt_ = true;
  }
  if (left_ <= 0) {
    reading_ = false;
    return;
  }
  event_ = std::max(time, sector_time_ + (fast_ ? kFrameTime / 2 : kFrameTime));
}

// ---- the ports ----

std::uint8_t MitsumiCd::peek_flags() const {
  // With DMA on, the data isn't for the processor.
  return static_cast<std::uint8_t>(kAlways | (has_data() && !dma_ ? 0 : kNoData) |
                                   (answer_place_ < answer_length_ ? 0 : kNoAnswer));
}

std::uint8_t MitsumiCd::read(int port, std::int64_t time) {
  run_to(time);
  if (port != 0) {
    interrupt_ = false;
    return peek_flags();
  }
  if (answer_place_ < answer_length_) {
    return answer_[static_cast<std::size_t>(answer_place_++)];
  }
  if (!has_data()) {
    return status();
  }
  const auto place = static_cast<std::size_t>(taken_++);
  const std::uint8_t value = place < sector_.size() ? sector_[place] : std::uint8_t{0};
  if (taken_ >= length_) {
    sector_taken(time);
  }
  return value;
}

std::uint16_t MitsumiCd::dma_read(std::int64_t time) {
  if (!has_data()) {
    return 0;
  }
  const auto place = static_cast<std::size_t>(taken_);
  std::uint16_t value = 0;
  if (place + 1 < sector_.size()) {
    value = static_cast<std::uint16_t>(sector_[place] | sector_[place + 1] << 8);
  }
  taken_ += 2;
  if (taken_ >= length_) {
    sector_taken(time);
  }
  return value;
}

void MitsumiCd::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  if (port != 0) {
    reset(time);
  } else if (parameters_ > 0) {
    --parameters_;
    parameter(value, time);
  } else {
    execute(value);
  }
}

// ---- the commands ----

void MitsumiCd::answer(std::span<const std::uint8_t> bytes) {
  answer_[0] = status();
  std::ranges::copy(bytes, answer_.begin() + 1);
  answer_length_ = static_cast<int>(bytes.size()) + 1;
  answer_place_ = 0;
}

void MitsumiCd::execute(std::uint8_t command) {
  command_ = command;
  given_count_ = 0;
  parameters_ = 0;
  answer({});
  if (command != kGetStatus && command != kSetVolume && command != kGetPosition) {
    data_ready_ = false; // a read that was going on ends
    if (reading_) {
      stop();
    }
  }
  const auto fail = [this] {
    answer_[0] = static_cast<std::uint8_t>(status() | kFailed);
    answer_length_ = 1;
  };
  switch (command) {
  case kGetInformation:
  case kGetPosition:
    if (disc_ == nullptr) {
      fail();
    } else if (command == kGetInformation) {
      answer_information();
    } else {
      answer_position();
    }
    break;
  case kGetStatus:
    changed_ = false;
    break;
  case kSetMode:
  case kLock:
    parameters_ = 1;
    break;
  case kSetVolume:
    parameters_ = 4;
    break;
  case kConfigure:
    parameters_ = 2;
    break;
  case kHold:
  case kStop:
    stop();
    list_place_ = 0;
    answer({});
    break;
  case kRead:
  case kReadFast:
    if (disc_ == nullptr) {
      fail();
    } else {
      parameters_ = 6;
    }
    break;
  case kGetVersion:
    answer(std::array<std::uint8_t, 3>{1, 'D', 0});
    break;
  case kSoftReset:
  case kEject:
    break;
  default:
    fail();
    break;
  }
}

void MitsumiCd::parameter(std::uint8_t value, std::int64_t time) {
  given_[static_cast<std::size_t>(given_count_++) % given_.size()] = value;
  if (command_ == kConfigure) {
    configure(value);
    return;
  }
  if (parameters_ > 0) {
    return;
  }
  switch (command_) {
  case kSetMode:
    mode_ = value;
    answer(std::array<std::uint8_t, 1>{0});
    break;
  case kLock:
    answer(std::array<std::uint8_t, 2>{0, 0});
    break;
  case kSetVolume:
    answer(std::span<const std::uint8_t>(given_).first(4));
    break;
  default:
    start_read(time);
    break;
  }
}

// What is set comes first: the sector's length, of two bytes, whether to use DMA, or the interrupts.
void MitsumiCd::configure(std::uint8_t value) {
  constexpr int kLength = 0x01;
  constexpr int kDma = 0x02;
  constexpr int kInterrupts = 0x10;
  if (given_count_ == 1) {
    if (value == kLength) {
      parameters_ = 2;
    }
    return;
  }
  if (parameters_ > 0) {
    return;
  }
  switch (given_[0]) {
  case kLength:
    transfer_ = static_cast<std::uint16_t>(given_[1] << 8 | value);
    break;
  case kDma:
    dma_ = value != 0;
    break;
  case kInterrupts:
    enabled_ = value;
    break;
  default:
    break;
  }
  answer(std::array<std::uint8_t, 1>{0});
}

// From a time on the disc; then the number of sectors, or for a sound track the time to stop at.
void MitsumiCd::start_read(std::int64_t time) {
  const auto place = [this](std::size_t first) {
    return (from_bcd(given_[first]) * 60 + from_bcd(given_[first + 1])) * 75 + from_bcd(given_[first + 2]) -
           kLeadInFrames;
  };
  const std::int32_t from = place_;
  stop();
  place_ = std::max(place(0), 0);
  const CdTrack* track = disc_ != nullptr ? disc_->track_at(place_) : nullptr;
  const bool sound = track != nullptr && track->kind == TrackKind::Audio;
  if (sound && command_ == kRead) {
    end_ = std::min(place(3), disc_->leadout());
    playing_ = true;
    sound_.fill(0);
    frame_start_ = time;
    ++frames_;
  } else {
    left_ = given_[3] << 16 | given_[4] << 8 | given_[5];
    reading_ = first_ = left_ > 0;
    fast_ = command_ == kReadFast;
  }
  if (busy()) {
    event_ = time + seek_time(from, place_);
  }
  answer({});
  answer_[0] |= kSpinning;
}

void MitsumiCd::answer_information() {
  std::array<std::uint8_t, 9> bytes{1, to_bcd(static_cast<int>(disc_->tracks().size()))};
  std::ranges::copy(time_bytes(Msf::from_frames(disc_->leadout() + kLeadInFrames)), bytes.begin() + 2);
  std::ranges::copy(time_bytes(Msf::from_frames(disc_->tracks().front().start + kLeadInFrames)), bytes.begin() + 5);
  answer(bytes);
}

// The Q channel where the drive is, or, with the mode for it, the table of contents an entry at a time.
void MitsumiCd::answer_position() {
  std::array<std::uint8_t, 10> bytes{};
  const auto put = [&bytes](std::size_t at, const Msf& time) {
    std::ranges::copy(time_bytes(time), bytes.begin() + static_cast<std::ptrdiff_t>(at));
  };
  if ((mode_ & kReadContents) == 0) {
    const optical::QSubcode q = disc_->subcode_q(std::max(place_ - 1, 0));
    bytes[0] = static_cast<std::uint8_t>(q.control << 4 | 1);
    bytes[1] = q.track == 0xAA ? q.track : to_bcd(q.track);
    bytes[2] = to_bcd(q.index);
    put(3, q.relative);
    put(7, q.absolute);
    answer(bytes);
    return;
  }
  const std::vector<CdTrack>& tracks = disc_->tracks();
  const auto entry = static_cast<std::size_t>(list_place_);
  if (entry >= tracks.size()) {
    constexpr std::uint8_t kLeadoutEntry = 0xA2;
    bytes[0] = 1;
    bytes[2] = kLeadoutEntry;
    put(7, Msf::from_frames(disc_->leadout() + kLeadInFrames));
    list_place_ = 0;
  } else {
    const CdTrack& track = tracks[entry];
    constexpr int kData = 0x40;
    bytes[0] = static_cast<std::uint8_t>((track.kind == TrackKind::Audio ? 0 : kData) | 1);
    bytes[2] = to_bcd(track.number);
    put(3, Msf::from_frames(track.end - track.start));
    put(7, Msf::from_frames(track.start + kLeadInFrames));
    ++list_place_;
  }
  answer(bytes);
}

void MitsumiCd::sync_state(emu::StateArchive& archive) {
  archive.section("mitsumi_cd", 1, [&] {
    archive.sync("event", event_);
    archive.sync("command", command_);
    archive.sync("parameters", parameters_);
    archive.sync_array("given", std::span(given_));
    archive.sync("given_count", given_count_);
    archive.sync_array("answer", std::span(answer_));
    archive.sync("answer_length", answer_length_);
    archive.sync("answer_place", answer_place_);
    archive.sync("mode", mode_);
    archive.sync("enabled", enabled_);
    archive.sync("dma", dma_);
    archive.sync("transfer", transfer_);
    archive.sync("changed", changed_);
    archive.sync("interrupt", interrupt_);
    archive.sync("place", place_);
    archive.sync("end", end_);
    archive.sync("left", left_);
    archive.sync("fast", fast_);
    archive.sync("reading", reading_);
    archive.sync("playing", playing_);
    archive.sync("data_ready", data_ready_);
    archive.sync("first", first_);
    archive.sync("sector_time", sector_time_);
    archive.sync("length", length_);
    archive.sync("taken", taken_);
    archive.sync("list_place", list_place_);
    archive.sync_array("sector", std::span(sector_));
    archive.sync_array("sound", std::span(sound_));
    archive.sync("frame_start", frame_start_);
    archive.sync("frames", frames_);
  });
}

} // namespace vitrine::devices
