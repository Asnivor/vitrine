// SPDX-License-Identifier: GPL-3.0-or-later AND ISC AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/cdd.cpp, Copyright (c) 2004-2025 ares team, Near et al
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/cdd.sv (the fader), Copyright (c) 2026 krikzz

#include "cores/megadrive/cd_drive.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <utility>

namespace vitrine::cores::megadrive {
namespace {

using devices::optical::CdTrack;
using devices::optical::Msf;
using devices::optical::TrackKind;

constexpr int kContentsTicks = 150; // to read the table of contents
constexpr int kNotReady = 0xF;      // in place of a report's kind, while the head moves

enum Command : std::uint8_t {
  kIdle = 0,
  kStop = 1,
  kReport = 2,
  kSeekAndPlay = 3,
  kSeekAndPause = 4,
  kPause = 6,
  kPlay = 7,
  kSkipTracks = 10,
};

enum Report : std::uint8_t {
  kAbsoluteTime = 0,
  kTrackTime = 1,
  kTrack = 2,
  kDiscTime = 3,
  kTracks = 4,
  kTrackStart = 5,
  kError = 6,
};

int check(const CdDrive::Nibbles& nibbles) { return ~std::accumulate(nibbles.begin(), nibbles.end() - 1, 0) & 0xF; }

std::int16_t signed_word(std::uint8_t low, std::uint8_t high) { return static_cast<std::int16_t>(high << 8 | low); }

} // namespace

void CdDrive::power_on() {
  // It says "stopped" until the first command. The BIOS resets it again and again if it says anything else.
  status_ = {};
  state_ = kStopped;
  put_checksum();
  changed_ = false;
  fade_ = fade_to_ = kFull;
  insert(disc_, false);
}

void CdDrive::insert(const Disc* disc, bool restored) {
  disc_ = disc;
  loaded_ = false;
  if (restored) {
    return;
  }
  state_ = disc != nullptr ? kReadingContents : kNoDisc;
  wait_ = kContentsTicks;
  lba_ = 0;
  sample_ = 0;
  data_ = false;
  has_sector_ = has_subcode_ = false;
  find_track();
}

void CdDrive::find_track() {
  const CdTrack* const track = disc_ != nullptr ? disc_->track_at(std::max(lba_, 0)) : nullptr;
  data_ = track != nullptr && track->kind != TrackKind::Audio;
}

int CdDrive::track_number() const {
  const CdTrack* const track = disc_ != nullptr ? disc_->track_at(std::max(lba_, 0)) : nullptr;
  return track != nullptr ? track->number : 0;
}

void CdDrive::advance() {
  sample_ = 0;
  loaded_ = false;
  passed_ = true;
  if (++repeated_ < repeats_) {
    return;
  }
  repeated_ = 0;
  const std::int32_t before = lba_;
  lba_ += step_;
  if (step_ < 0 && lba_ < first_) {
    lba_ = first_;
    state_ = kPaused;
  }
  if (stop_ != kNoStop && (step_ >= 0 ? before < stop_ && stop_ <= lba_ : lba_ <= stop_ && stop_ < before)) {
    lba_ = stop_;
    at_stop_ = true;
    state_ = kPaused;
  }
  if (disc_ == nullptr || lba_ >= disc_->leadout()) {
    state_ = kLeadOut;
  }
  find_track();
}

bool CdDrive::tick() {
  const bool changed = std::exchange(changed_, false);
  has_sector_ = false;
  has_subcode_ = false;
  switch (state_) {
  case kStopped:
    state_ = disc_ != nullptr ? kReadingContents : kNoDisc;
    wait_ = kContentsTicks;
    lba_ = 0;
    find_track();
    break;
  case kReadingContents:
    if (--wait_ <= 0) {
      state_ = kPaused;
    }
    break;
  case kSeeking:
    if (--wait_ <= 0) {
      state_ = then_;
      find_track();
    }
    break;
  case kPlaying:
    read_subcode();
    if (data_) {
      has_sector_ = disc_ != nullptr && disc_->read_raw(lba_, sector_);
      advance();
    }
    break;
  default:
    break;
  }
  return changed;
}

CdDrive::Sample CdDrive::sample() {
  Sample out;
  if (plays_sound()) {
    if (!loaded_) {
      loaded_ = true;
      if (disc_ == nullptr || !disc_->read_raw(lba_, sound_)) {
        sound_.fill(0);
      }
    }
    const std::size_t at = static_cast<std::size_t>(sample_) * 4;
    out.left = signed_word(sound_[at], sound_[at + 1]) * fade_ / kFull;
    out.right = signed_word(sound_[at + 2], sound_[at + 3]) * fade_ / kFull;
    if (++sample_ == kSamples) {
      advance();
    }
  }
  fade_ += fade_ < fade_to_ ? 1 : fade_ > fade_to_ ? -1 : 0;
  return out;
}

void CdDrive::set_fade(int level) { fade_to_ = std::min(level, kFull); }

// The P and Q channels. An image doesn't have the other six, which only discs with graphics use.
void CdDrive::read_subcode() {
  if (disc_ == nullptr) {
    return;
  }
  has_subcode_ = true;
  const devices::optical::QSubcode position = disc_->subcode_q(lba_);
  const auto coded = [](int value) { return static_cast<std::uint8_t>(value / 10 << 4 | value % 10); };
  std::array<std::uint8_t, 12> q = {static_cast<std::uint8_t>(position.control << 4 | 1),
                                    position.track > 99 ? position.track : coded(position.track),
                                    coded(position.index),
                                    coded(position.relative.minute),
                                    coded(position.relative.second),
                                    coded(position.relative.frame),
                                    0,
                                    coded(position.absolute.minute),
                                    coded(position.absolute.second),
                                    coded(position.absolute.frame)};
  unsigned remainder = 0;
  for (std::size_t index = 0; index < 10; ++index) {
    remainder ^= static_cast<unsigned>(q[index]) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      remainder = (remainder & 0x8000U) != 0 ? remainder << 1 ^ 0x1021U : remainder << 1;
    }
    remainder &= 0xFFFFU;
  }
  q[10] = static_cast<std::uint8_t>(~remainder >> 8 & 0xFF);
  q[11] = static_cast<std::uint8_t>(~remainder & 0xFF);
  constexpr std::uint8_t kPause = 0x80;
  constexpr std::uint8_t kPosition = 0x40;
  for (std::size_t index = 0; index < subcode_.size(); ++index) {
    const bool set = (q[index / 8] >> (7 - index % 8) & 1) != 0;
    subcode_[index] = static_cast<std::uint8_t>((position.index == 0 ? kPause : 0) | (set ? kPosition : 0));
  }
}

// ---- the commands ----
void CdDrive::put(int kind, std::array<int, 3> pairs, int last) {
  status_[1] = static_cast<std::uint8_t>(kind);
  for (std::size_t index = 0; index < pairs.size(); ++index) {
    status_[2 + index * 2] = static_cast<std::uint8_t>(pairs[index] / 10);
    status_[3 + index * 2] = static_cast<std::uint8_t>(pairs[index] % 10);
  }
  status_[8] = static_cast<std::uint8_t>(last);
}

void CdDrive::put_checksum() {
  status_[0] = state_;
  status_[9] = static_cast<std::uint8_t>(check(status_));
}

void CdDrive::seek(const Nibbles& nibbles, State then) {
  constexpr std::int32_t kEarlier = 3; // the head comes down a little before
  if (disc_ == nullptr) {
    state_ = kNoDisc;
    return;
  }
  const Msf time{static_cast<std::uint8_t>(nibbles[2] * 10 + nibbles[3]),
                 static_cast<std::uint8_t>(nibbles[4] * 10 + nibbles[5]),
                 static_cast<std::uint8_t>(nibbles[6] * 10 + nibbles[7])};
  move_to(time.frames() - devices::optical::kLeadInFrames - kEarlier, then);
  put(kNotReady, {}, 0);
}

void CdDrive::move_to(std::int32_t target, State then) {
  constexpr int kShortest = 11;
  // A second and a half from edge to edge
  wait_ =
      kShortest + std::abs(devices::optical::head_radius(lba_) - devices::optical::head_radius(target)) * 225 / 2048;
  state_ = kSeeking;
  then_ = then;
  lba_ = target;
  sample_ = 0;
  repeated_ = 0;
  loaded_ = false;
}

void CdDrive::halt() { state_ = disc_ != nullptr ? kStopped : kNoDisc; }

void CdDrive::hold(bool paused) {
  const State wanted = paused ? kPaused : kPlaying;
  if (disc_ == nullptr) {
    state_ = kNoDisc;
  } else if (state_ == kSeeking) {
    then_ = wanted;
  } else {
    state_ = wanted;
  }
}

void CdDrive::go_to(std::int32_t lba, bool paused, int ticks) {
  if (disc_ != nullptr) {
    move_to(lba, paused ? kPaused : kPlaying);
    wait_ = ticks != 0 ? ticks : wait_;
  }
}

void CdDrive::set_pace(int step, int repeats, std::int32_t first) {
  first_ = first;
  step_ = step;
  repeats_ = repeats;
  repeated_ = 0;
}

void CdDrive::report(int kind, const Nibbles& nibbles) {
  const auto time = [&](std::int32_t frames, int last) {
    const Msf msf = Msf::from_frames(std::max(frames, 0));
    put(kind, {msf.minute, msf.second, msf.frame}, last);
  };
  const int control = data_ ? 4 : 0;
  if (disc_ == nullptr) {
    put(kind, {}, 0);
    return;
  }
  const std::vector<CdTrack>& tracks = disc_->tracks();
  switch (kind) {
  case kAbsoluteTime:
    time(lba_ + devices::optical::kLeadInFrames, control);
    break;
  case kTrackTime: {
    const CdTrack* const track = disc_->track_at(std::max(lba_, 0));
    time(std::abs(lba_ - (track != nullptr ? track->start : disc_->leadout())), control);
    break;
  }
  case kTrack:
    put(kind, {track_number(), 0, 0}, 0);
    if (lba_ >= disc_->leadout()) {
      status_[2] = status_[3] = 0xA;
    }
    break;
  case kDiscTime:
    time(disc_->leadout() + devices::optical::kLeadInFrames, 0);
    break;
  case kTracks:
    put(kind, {tracks.front().number, tracks.back().number, 0}, 0);
    break;
  case kTrackStart: {
    const int number = nibbles[4] * 10 + nibbles[5];
    const auto track = std::ranges::find(tracks, number, &CdTrack::number);
    if (track == tracks.end()) {
      break;
    }
    time(track->start + devices::optical::kLeadInFrames, number % 10);
    if (track->kind != TrackKind::Audio) {
      status_[6] |= 8;
    }
    break;
  }
  case kError:
    put(kind, {}, 0);
    break;
  default:
    break;
  }
}

void CdDrive::command(const Nibbles& nibbles) {
  if (check(nibbles) != nibbles[9]) {
    state_ = kChecksumError;
  } else {
    switch (nibbles[0]) {
    case kIdle:
      // A program that only waits sees the track once the head is there (Lunar).
      if (state_ != kSeeking && status_[1] == kNotReady) {
        put(kTrack, {track_number(), status_[4] * 10 + status_[5], status_[6] * 10 + status_[7]}, status_[8]);
      }
      break;
    case kStop:
      state_ = disc_ != nullptr ? kStopped : kNoDisc;
      put(0, {}, 0);
      break;
    case kReport:
      report(nibbles[3], nibbles);
      break;
    case kSeekAndPlay:
      seek(nibbles, kPlaying);
      break;
    case kSeekAndPause:
      seek(nibbles, kPaused);
      break;
    case kPause:
    case kPlay: {
      const State wanted = nibbles[0] == kPlay ? kPlaying : kPaused;
      if (disc_ == nullptr) {
        state_ = kNoDisc;
      } else if (state_ == kSeeking) {
        then_ = wanted;
      } else {
        state_ = wanted;
      }
      break;
    }
    case kSkipTracks: // the BIOS seeks after it, so that the way there can be left out
      state_ = disc_ != nullptr ? kSeeking : kNoDisc;
      then_ = kPaused;
      wait_ = 1;
      sample_ = 0;
      loaded_ = false;
      put(kNotReady, {}, 0);
      break;
    default:
      state_ = kCommandError;
      break;
    }
  }
  put_checksum();
  changed_ = true;
}

void CdDrive::sync_state(emu::StateArchive& archive) {
  archive.section("cd_drive", 1, [&] {
    archive.sync_array("status", std::span(status_));
    archive.sync("state", state_);
    archive.sync("then", then_);
    archive.sync("changed", changed_);
    archive.sync("data", data_);
    archive.sync("wait", wait_);
    archive.sync("lba", lba_);
    archive.sync("sample", sample_);
    archive.sync("step", step_);
    archive.sync("repeats", repeats_);
    archive.sync("repeated", repeated_);
    archive.sync("first", first_);
    archive.sync("passed", passed_);
    archive.sync("stop", stop_);
    archive.sync("at_stop", at_stop_);
    archive.sync("fade", fade_);
    archive.sync("fade_to", fade_to_);
  });
  if (archive.is_reading()) {
    loaded_ = false;
  }
}

} // namespace vitrine::cores::megadrive
