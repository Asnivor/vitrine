// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: neocd_libretro @ b1e04c738c src/cdromcontroller.cpp (LGPL-3.0; its files name no authors)

#include "cores/neogeocd/drive.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>

namespace vitrine::cores::neogeocd {
namespace {

using devices::optical::CdTrack;
using devices::optical::Msf;
using devices::optical::TrackKind;

constexpr int kContentsTicks = 100; // to read the table of contents
constexpr int kLidTicks = 65;       // for a hand with another disc
constexpr int kNotReady = 0xF;      // in place of a report's kind, while the head moves

enum Command : std::uint8_t {
  kNothing = 0,
  kStop = 1,
  kReport = 2,
  kPlayFrom = 3,
  kGoTo = 4,
  kPause = 6,
  kResume = 7,
  kScanOn = 8,
  kScanBack = 9,
  kPlayTrack = 11,
  kCloseTray = 12,
  kOpenTray = 13,
};

enum Report : std::uint8_t {
  kAbsoluteTime = 0,
  kTrackTime = 1,
  kTrack = 2,
  kDiscTime = 3,
  kTracks = 4,
  kTrackStart = 5,
  kEnd = 6,
  kDiscKind = 7,
};

// The console's ROM counts five more than the nibbles.
int check(const Drive::Nibbles& nibbles) { return ~std::accumulate(nibbles.begin(), nibbles.end() - 1, 5) & 0xF; }

int pair(const Drive::Nibbles& nibbles, std::size_t at) { return nibbles[at] * 10 + nibbles[at + 1]; }

std::int16_t signed_word(std::uint8_t low, std::uint8_t high) { return static_cast<std::int16_t>(high << 8 | low); }

} // namespace

void Drive::power_on() {
  status_ = {};
  state_ = kIdle;
  started_ = false;
  wait_ = kContentsTicks;
  lba_ = 0;
  sample_ = 0;
  loaded_ = has_sector_ = false;
  find_track();
  put_checksum();
}

void Drive::insert(const Disc* disc, bool restored) {
  disc_ = disc;
  loaded_ = false;
  if (restored) {
    return;
  }
  state_ = started_ ? kTrayOpen : kIdle;
  wait_ = started_ ? kLidTicks : kContentsTicks;
  lba_ = 0;
  sample_ = 0;
  has_sector_ = false;
  find_track();
  put_checksum();
}

void Drive::stop() {
  if (state_ != kTrayOpen) {
    state_ = kIdle;
  }
}

void Drive::find_track() {
  const CdTrack* const track = disc_ != nullptr ? disc_->track_at(std::max(lba_, 0)) : nullptr;
  data_ = track != nullptr && track->kind != TrackKind::Audio;
}

void Drive::advance() {
  ++lba_;
  sample_ = 0;
  loaded_ = false;
  if (disc_ == nullptr || lba_ >= disc_->leadout()) {
    state_ = kLeadOut;
  }
  find_track();
}

void Drive::tick() {
  has_sector_ = false;
  started_ = true;
  switch (state_) {
  case kTrayOpen:
    if (wait_ > 0 && --wait_ == 0) {
      state_ = kIdle;
      wait_ = kContentsTicks;
    }
    break;
  case kIdle:
    wait_ = std::max(wait_ - 1, 0);
    break;
  case kSeeking:
    if (--wait_ <= 0) {
      state_ = then_;
      find_track();
    }
    break;
  case kPlaying:
    if (data_) {
      has_sector_ = disc_ != nullptr && disc_->read_raw(lba_, sector_);
      advance();
    }
    break;
  default:
    break;
  }
}

Drive::Sample Drive::sample() {
  Sample out;
  if (!silent()) {
    if (!loaded_) {
      loaded_ = true;
      if (disc_ == nullptr || !disc_->read_raw(lba_, sound_)) {
        sound_.fill(0);
      }
    }
    const std::size_t at = static_cast<std::size_t>(sample_) * 4;
    out.left = signed_word(sound_[at], sound_[at + 1]);
    out.right = signed_word(sound_[at + 2], sound_[at + 3]);
    if (++sample_ == kSamples) {
      advance();
    }
  }
  return out;
}

// ---- the commands ----
void Drive::put(int kind, std::array<int, 3> pairs, int last) {
  status_[1] = static_cast<std::uint8_t>(kind);
  for (std::size_t index = 0; index < pairs.size(); ++index) {
    status_[2 + index * 2] = static_cast<std::uint8_t>(pairs[index] / 10);
    status_[3 + index * 2] = static_cast<std::uint8_t>(pairs[index] % 10);
  }
  status_[8] = static_cast<std::uint8_t>(last);
}

void Drive::put_checksum() {
  status_[0] = state_;
  status_[9] = static_cast<std::uint8_t>(check(status_));
}

void Drive::seek(std::int32_t target) {
  constexpr int kShortest = 8;
  if (disc_ == nullptr) {
    state_ = kNoDisc;
    return;
  }
  // A second and a half from edge to edge
  wait_ =
      kShortest + std::abs(devices::optical::head_radius(lba_) - devices::optical::head_radius(target)) * 225 / 2048;
  state_ = kSeeking;
  lba_ = target;
  sample_ = 0;
  loaded_ = false;
  put(kNotReady, {}, 0);
}

void Drive::scan(int sectors) {
  if (disc_ != nullptr && (state_ == kPlaying || state_ == kPaused)) {
    lba_ = std::clamp(lba_ + sectors, 0, std::max(disc_->leadout() - 1, 0));
    sample_ = 0;
    loaded_ = false;
    find_track();
    state_ = kPlaying;
  }
}

// SNK's discs have indexes all along their first track, four seconds each, which other people's lack. The console's ROM
// looks at them while it loads. No image keeps them, so every disc gets them.
int Drive::track_index(int index) const {
  constexpr int kLast = 99;
  constexpr int kSeconds = 4;
  if (index == 0 || !data_ || disc_->tracks().front().number != disc_->track_at(std::max(lba_, 0))->number) {
    return index;
  }
  const Msf at = Msf::from_frames(lba_ + devices::optical::kLeadInFrames);
  const int place = at.minute * 100 + at.second - 2; // a hundred seconds to the minute, as the ROM counts
  return at.minute >= 10 || place < 0 ? kLast : std::min(place / kSeconds + 1, kLast);
}

void Drive::report(const Nibbles& nibbles) {
  const int kind = nibbles[3];
  const auto time = [&](std::int32_t frames, int last) {
    const Msf msf = Msf::from_frames(std::max(frames, 0));
    put(kind, {msf.minute, msf.second, msf.frame}, last);
  };
  if (state_ == kIdle && wait_ == 0) {
    state_ = disc_ != nullptr ? kReady : kNoDisc;
  }
  if (disc_ == nullptr || state_ == kIdle || state_ == kTrayOpen) {
    put(kind, {}, 0);
    return;
  }
  const int control = data_ ? 4 : 0;
  const std::vector<CdTrack>& tracks = disc_->tracks();
  const CdTrack* const track = disc_->track_at(std::max(lba_, 0));
  switch (kind) {
  case kAbsoluteTime:
    time(lba_ + devices::optical::kLeadInFrames, control);
    break;
  case kTrackTime:
    time(std::abs(lba_ - (track != nullptr ? track->start : disc_->leadout())), control);
    break;
  case kTrack:
    if (track == nullptr || lba_ >= disc_->leadout()) {
      put(kind, {}, 0);
    } else {
      put(kind, {track->number, track_index(disc_->subcode_q(std::max(lba_, 0)).index), 0}, control);
    }
    break;
  case kDiscTime:
    time(disc_->leadout() + devices::optical::kLeadInFrames, 0);
    break;
  case kTracks:
    put(kind, {tracks.front().number, tracks.back().number, 0}, 0);
    break;
  case kTrackStart: {
    const int number = pair(nibbles, 4);
    const auto wanted = std::ranges::find(tracks, number, &CdTrack::number);
    if (wanted == tracks.end()) {
      put(kind, {}, number % 10);
      break;
    }
    time(wanted->start + devices::optical::kLeadInFrames, number % 10);
    if (wanted->kind != TrackKind::Audio) {
      status_[6] |= 8;
    }
    break;
  }
  case kEnd:
    put(kind, {}, control);
    break;
  case kDiscKind: { // the Neo Geo CDZ asks it, and most discs want this answer
    constexpr int kGame = 2;
    put(kind, {kGame, 0, 0}, 0);
    break;
  }
  default:
    put(kind, {}, 0);
    break;
  }
}

void Drive::command(const Nibbles& nibbles) {
  constexpr int kScanSectors = 30;
  if (check(nibbles) != nibbles[9]) {
    put(0, {}, 0);
    put_checksum();
    return;
  }
  const auto can_turn = [this] { return disc_ != nullptr && state_ != kTrayOpen; };
  switch (nibbles[0]) {
  case kNothing:
    // Whoever only waits sees the track once the head is there.
    if (state_ == kPlaying && status_[1] == kNotReady) {
      const CdTrack* const track = disc_ != nullptr ? disc_->track_at(std::max(lba_, 0)) : nullptr;
      put(kTrack, {track != nullptr ? track->number : 0, 0, 0}, data_ ? 4 : 0);
    }
    break;
  case kStop:
    stop();
    put(0, {}, 0);
    break;
  case kReport:
    if (state_ != kSeeking) {
      report(nibbles);
    }
    break;
  case kPlayFrom:
  case kGoTo:
    if (can_turn()) {
      const Msf time{static_cast<std::uint8_t>(pair(nibbles, 2)), static_cast<std::uint8_t>(pair(nibbles, 4)),
                     static_cast<std::uint8_t>(pair(nibbles, 6))};
      seek(time.frames() - devices::optical::kLeadInFrames);
      then_ = nibbles[0] == kPlayFrom ? kPlaying : kPaused;
    }
    break;
  case kPause:
  case kResume: {
    const State wanted = nibbles[0] == kResume ? kPlaying : kPaused;
    if (state_ == kSeeking) {
      then_ = wanted;
    } else if (can_turn()) {
      state_ = wanted;
    }
    break;
  }
  case kScanOn:
    scan(kScanSectors);
    break;
  case kScanBack:
    scan(-kScanSectors);
    break;
  case kPlayTrack:
    if (can_turn()) {
      const std::vector<CdTrack>& tracks = disc_->tracks();
      if (const auto wanted = std::ranges::find(tracks, pair(nibbles, 2), &CdTrack::number); wanted != tracks.end()) {
        seek(wanted->start);
        then_ = kPlaying;
      }
    }
    break;
  case kCloseTray:
    if (state_ == kTrayOpen) {
      state_ = kIdle;
      wait_ = kContentsTicks;
    }
    put(0, {}, 0);
    break;
  case kOpenTray:
    state_ = kTrayOpen;
    wait_ = 0; // until it is told to close, or another disc comes
    put(0, {}, 0);
    break;
  default: // the CDZ asks more, and goes on whatever the answer is
    put(0, {}, 0);
    break;
  }
  put_checksum();
}

void Drive::sync_state(emu::StateArchive& archive) {
  archive.section("drive", 1, [&] {
    archive.sync_array("status", std::span(status_));
    archive.sync("state", state_);
    archive.sync("then", then_);
    archive.sync("data", data_);
    archive.sync("started", started_);
    archive.sync("wait", wait_);
    archive.sync("lba", lba_);
    archive.sync("sample", sample_);
  });
  if (archive.is_reading()) {
    loaded_ = has_sector_ = false;
  }
}

} // namespace vitrine::cores::neogeocd
