// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/epson_drives.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr int kTracks = 40;
constexpr int kSectors = 16;
constexpr int kSectorSize = 256;
constexpr int kRecordsPerSide = 32;
constexpr devices::DiskGeometry kGeometry = {kTracks, 2, kSectors, kSectorSize, 1, 54};

// Estimates: a record at 38,400 baud with the protocol round it, half a turn for the sector, and the head's steps.
constexpr int kMessageMs = 45;
constexpr int kSectorMs = 100;
constexpr int kStepMs = 15;
constexpr int kMotorMs = 5000; // for how long the motor goes on

} // namespace

EpsonDrives::EpsonDrives(int clock_hz)
    : DiskDrives(kGeometry, {"img", "ima", "dsk", "d88"}, {devices::FloppyDriveProfile::kFloppy525, "5.25inch"}),
      clock_hz_(clock_hz) {
  reply_.reserve(kRecord + 1);
}

std::span<const std::uint8_t> EpsonDrives::execute(std::uint8_t function, std::span<const std::uint8_t> text,
                                                   std::int64_t now) {
  constexpr std::uint8_t kReset = 0x0D;
  constexpr std::uint8_t kRead = 0x77;
  constexpr std::uint8_t kWrite = 0x78;
  constexpr std::uint8_t kFlush = 0x79;
  now_ = now;
  reply_time_ = now + static_cast<std::int64_t>(clock_hz_) * kMessageMs / 1000;
  reply_.clear();
  switch (function) {
    case kReset:
      reset();
      reply_time_ = now + static_cast<std::int64_t>(clock_hz_) * kMessageMs / 1000;
      reply_.push_back(kGood);
      break;
    case kFlush: reply_.push_back(kGood); break;
    case kRead: {
      reply_.assign(kRecord, 0);
      const Result result = read(text);
      reply_.push_back(result);
      break;
    }
    case kWrite: reply_.push_back(write(text)); break;
    default: reply_.push_back(kReadError); break;
  }
  return reply_;
}

// The text: the drive from 1, the track, and the record from 1.
EpsonDrives::Result EpsonDrives::find(std::span<const std::uint8_t> text, Place& place) const {
  if (text.size() < 3 || text[0] < 1 || text[0] > kDrives || text[1] >= kTracks || text[2] < 1 ||
      text[2] > 2 * kRecordsPerSide) {
    return kReadError;
  }
  const int record = text[2] - 1;
  place.drive = static_cast<std::size_t>(text[0] - 1);
  place.track = text[1];
  place.side = record / kRecordsPerSide;
  place.sector = record % kRecordsPerSide / 2 + 1;
  place.offset = static_cast<std::size_t>(record % 2) * kRecord;
  return drives_[place.drive].disk != nullptr ? kGood : kNotReady;
}

// The drives keep the sector they are at, so that its second record comes at once.
void EpsonDrives::go_to(const Place& place) {
  set_motors(true);
  auto& drive = drives_[place.drive];
  const std::int64_t here = static_cast<std::int64_t>(place.drive) * 4096 + place.track * 64 + place.side * 32 + place.sector;
  int delay = std::abs(place.track - drive.current_cylinder()) * kStepMs;
  delay += here != last_place_ ? kSectorMs : 0;
  last_place_ = here;
  drive.seek_to(place.track);
  reply_time_ += static_cast<std::int64_t>(clock_hz_) * delay / 1000;
}

EpsonDrives::Result EpsonDrives::read(std::span<const std::uint8_t> text) {
  Place place{};
  if (const Result found = find(text, place); found != kGood) {
    return found;
  }
  go_to(place);
  const auto track = drives_[place.drive].current_track(place.side);
  if (track == nullptr) {
    return kReadError;
  }
  devices::WeakBitRng rng{0};
  for (const auto& sector : devices::mfm_format::decode_sectors(*track, rng)) {
    if (sector.r == place.sector && sector.has_data && sector.data.size() >= place.offset + kRecord) {
      std::copy_n(sector.data.begin() + static_cast<std::ptrdiff_t>(place.offset), kRecord, reply_.begin());
      return kGood;
    }
  }
  return kReadError;
}

// The text goes on with how CP/M wants it written, which is the same here, and the record.
EpsonDrives::Result EpsonDrives::write(std::span<const std::uint8_t> text) {
  constexpr std::size_t kData = 4;
  Place place{};
  if (const Result found = find(text, place); found != kGood) {
    return found;
  }
  if (text.size() < kData + kRecord) {
    return kWriteError;
  }
  go_to(place);
  auto& drive = drives_[place.drive];
  if (drive.write_protected()) {
    return kProtected;
  }
  const auto track = drive.current_track(place.side);
  if (track == nullptr) {
    return kWriteError;
  }
  devices::WeakBitRng rng{0};
  auto sectors = devices::mfm_format::to_track_sectors(*track, rng);
  const auto sector = std::find_if(sectors.begin(), sectors.end(),
                                   [&](const devices::TrackSector& one) { return one.r == place.sector; });
  if (sector == sectors.end() || sector->data.size() < place.offset + kRecord) {
    return kWriteError;
  }
  std::copy_n(text.begin() + kData, kRecord, sector->data.begin() + static_cast<std::ptrdiff_t>(place.offset));
  sector->data_crc_error = false;
  sector->weak_copies.clear();
  drive.write_track(place.side, devices::mfm_format::build_standard_track(sectors));
  return kGood;
}

void EpsonDrives::run_to(std::int64_t now) {
  now_ = now;
  if (drives_[0].motor_on && now >= reply_time_ + static_cast<std::int64_t>(clock_hz_) * kMotorMs / 1000) {
    set_motors(false);
  }
}

void EpsonDrives::reset() {
  set_motors(false);
  last_place_ = -1;
  reply_time_ = 0;
}

void EpsonDrives::sync_state(emu::StateArchive& archive) {
  struct Program {
    EpsonDrives& unit;
    void sync_state(emu::StateArchive& inner) {
      inner.sync("now", unit.now_);
      inner.sync("reply_time", unit.reply_time_);
      inner.sync("last_place", unit.last_place_);
    }
  } program{*this};
  sync_station(archive, program);
}

} // namespace vitrine::cores
