// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, cdd.cpp, Copyright (c) 2004-2025 ares team, Near et al

// What the registers do was measured on a LaserActive; ares's source has the notes.

#include "cores/megadrive/laser_player.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::megadrive {
namespace {

using devices::optical::CdTrack;
using devices::optical::kLeadInFrames;
using devices::optical::Msf;
using devices::optical::TrackKind;

enum Input : std::uint8_t {
  kControl = 0,
  kMixing,
  kDrive,
  kPlayback,
  kInquiry = 5,
  kSeekMode,
  kTrack,
  kMinute = 9,
  kSecond,
  kFrame,
  kSides = 13,
  kDigitalLevel = 15,
  kFirstFader = 25, // from here on nothing is held back
  kPictureFaders = 26,
};
// The outputs of a point to stop at are left alone but for the moments when it changes.
constexpr std::size_t kStopTrack = 26, kStopFrame = 27, kStopSecond = 28, kStopMinute = 29, kStopHigh = 30,
                      kStopLatched = 31;
constexpr std::size_t kLastTarget = kFrame;

constexpr std::uint8_t kLetThrough = 0x80, kHoldOutputs = 0x40, kTrigger = 0x01; // of the control
constexpr std::uint8_t kSeek = 0x20, kPause = 0x10;                              // of the drive's request
constexpr std::uint8_t kReads = 5; // that still see what was written into an output
constexpr std::uint8_t kNoButton = 0x7F;

constexpr int kMoveTicks = 75; // the trays and the motor; not measured, "many seconds" on the machine
constexpr int kStartTicks = 2;
constexpr int kSearchTicks = 56;             // three quarters of a second are played,
constexpr std::int32_t kSearchLeap = 4 * 75; // and four seconds left out

constexpr int binary(std::uint8_t digits) { return (digits >> 4) * 10 + (digits & 15); }
constexpr std::uint8_t digits(int value) { return static_cast<std::uint8_t>(value / 10 % 10 << 4 | value % 10); }

} // namespace

void LaserPlayer::power_on() {
  in_ = {};
  std::fill(in_.begin() + kPictureFaders, in_.begin() + kPictureFaders + 4, std::uint8_t{0xFF});
  reset_drive();
}

void LaserPlayer::reset_drive() {
  std::fill(in_.begin(), in_.begin() + kLastTarget + 1, std::uint8_t{0});
  in_frozen_ = out_ = out_frozen_ = out_written_ = {};
  stays_ = {};
  in_holds_ = out_holds_ = false;
  state_ = reported_ = kClosed;
  busy_ = 0;
  paused_ = false;
  set_errors(false, false, false);
  playback_ = kNormal;
  speed_ = 0;
  backwards_ = false;
  stepped_from_set_ = false;
  search_ = 0;
  seeks_ = false;
  mode_ = 0;
  video_time_ = false;
  target_ = {};
  target_in_track_ = false;
  stop_ = {};
  stopped_ = false;
  drive_.set_stop(CdDrive::kNoStop);
  set_pace();
}

void LaserPlayer::change_disc(bool there) {
  state_ = reported_ = there ? kClosed : kOpen;
  busy_ = 0;
  stopped_ = false;
  drive_.set_stop(CdDrive::kNoStop);
}

void LaserPlayer::set_errors(bool refused, bool failed, bool halted) {
  refused_ = refused;
  failed_ = failed;
  halted_ = halted;
}

// ---- the registers ----
std::uint8_t LaserPlayer::read(std::uint32_t address) {
  const std::size_t reg = address >> 1 & (kRegisters - 1);
  if ((address & 0x80) == 0) {
    return in_holds_ ? in_frozen_[reg] : in_[reg];
  }
  if (stays_[reg] != 0) {
    --stays_[reg];
    return out_written_[reg];
  }
  return out_holds_ ? out_frozen_[reg] : output(reg);
}

void LaserPlayer::write(std::uint32_t address, std::uint8_t value) {
  constexpr std::uint8_t kLoose = 0x3E; // the first output's bits that nothing drives
  const std::size_t reg = address >> 1 & (kRegisters - 1);
  if ((address & 0x80) != 0) {
    if (out_holds_) {
      out_frozen_[reg] = reg == 0 ? static_cast<std::uint8_t>((value & 0x7F) | (out_[reg] & 0x80)) : value;
    } else {
      out_written_[reg] = value;
      stays_[reg] = kReads;
    }
    if (reg == 0) {
      out_[reg] = static_cast<std::uint8_t>((value & kLoose) | (out_[reg] & ~kLoose));
    } else if (reg >= kStopTrack) {
      out_[reg] = value;
    }
    return;
  }
  if (reg == kControl) {
    if (in_holds_) {
      in_frozen_[reg] = value;
    }
    const bool hold_outputs = (value & kHoldOutputs) != 0;
    if (hold_outputs && !out_holds_) {
      for (std::size_t index = 0; index < kRegisters; ++index) {
        out_frozen_[index] = output(index);
      }
    }
    out_holds_ = hold_outputs;
    const bool hold_inputs = (value & kLetThrough) == 0;
    if (in_holds_ && !hold_inputs) {
      in_holds_ = false;
      take_all();
    } else if (hold_inputs && !in_holds_) {
      in_frozen_ = in_;
      in_holds_ = true;
    }
  }
  if (!in_holds_) {
    take(reg, value, in_[reg], false);
    return;
  }
  in_frozen_[reg] = value;
  if (reg >= kFirstFader) {
    take(reg, value, in_[reg], false);
  }
}

// What was held back goes through in this order: the target, the drive, the way of playing, and the rest.
void LaserPlayer::take_all() {
  const Registers before = in_;
  std::copy(in_frozen_.begin() + kSeekMode, in_frozen_.begin() + kLastTarget + 1, in_.begin() + kSeekMode);
  if (names_target()) {
    latch_target();
  }
  take(kDrive, in_frozen_[kDrive], before[kDrive], true);
  take(kPlayback, in_frozen_[kPlayback], before[kPlayback], true);
  for (std::size_t reg = 0; reg < kRegisters; ++reg) {
    const bool target = reg >= kSeekMode && reg <= kLastTarget;
    take(reg, in_frozen_[reg], target ? before[reg] : in_[reg], true);
  }
}

void LaserPlayer::take(std::size_t reg, std::uint8_t value, std::uint8_t before, bool together) {
  look_for_stop();
  switch (reg) {
  case kControl:
    take_control(value, before);
    break;
  case kDrive:
    take_drive(value, before, together);
    break;
  case kPlayback:
    if (value != before) {
      take_playback(value);
    }
    break;
  case kSeekMode:
    take_seek_mode(value, before);
    break;
  case kTrack:
  case kTrack + 1:
  case kMinute:
  case kSecond:
  case kFrame:
    in_[reg] = value;
    if ((in_[kSeekMode] & 3) == 3 && value != before) {
      set_stop();
    }
    if (!together && seeks_ && state_ == kRunning && ((mode_ == 1 && video_time_) || mode_ == 2) && latch_target()) {
      seek();
    }
    break;
  default:
    break;
  }
  in_[reg] = value;
}

void LaserPlayer::take_control(std::uint8_t value, std::uint8_t before) {
  if (((value ^ before) & kTrigger) == 0) {
    return;
  }
  set_errors(false, false, false);
  stopped_ = false;
  if (seeks_) {
    seek_if_named();
  }
  if (playback_ == kStepping && speed_ == 0 && in_[kPlayback] >> 4 == kStepping && (in_[kPlayback] & 7) == 1) {
    speed_ = 1; // one step more
    set_pace();
  }
  if (state_ == kRunning) {
    hold_or_play();
  }
}

void LaserPlayer::take_drive(std::uint8_t value, std::uint8_t before, bool together) {
  constexpr std::uint8_t kMeans = 0x3F;
  if (((value ^ before) & kMeans) == 0) {
    return;
  }
  const int request = value & 15;
  seeks_ = (value & kSeek) != 0;
  set_errors(false, false, false);
  if (((value ^ before) & kPause) != 0 && (request == 0 || request == kRunning || request == 7)) {
    paused_ = (value & kPause) != 0;
  }
  switch (request) {
  case kOpen:
  case kClosed:
  case kUnloaded:
    drive_.halt();
    enter(static_cast<Mechanics>(request));
    mode_ = 1;
    video_time_ = true;
    target_ = {};
    target_in_track_ = true;
    break;
  case kLoaded:
    if (!has_disc()) {
      set_errors(true, true, false);
    } else if (state_ < kLoaded) {
      spin_up();
      enter(kLoaded);
    } else {
      refused_ = true;
    }
    break;
  case kRunning: {
    if (!has_disc()) {
      set_errors(true, true, false);
      break;
    }
    if (seeks_) {
      stopped_ = false;
    }
    const bool loads = state_ < kLoaded;
    if (loads) {
      spin_up();
    }
    enter(kRunning);
    if (seeks_ && (loads || !together)) {
      seek_if_named();
    }
    hold_or_play();
    break;
  }
  case 0:
  case 7:
    if (!has_disc()) {
      refused_ = failed_ = request != 0;
    } else if (state_ == kRunning) {
      hold_or_play();
    }
    break;
  default:
    set_errors(true, !has_disc(), false);
    break;
  }
}

void LaserPlayer::enter(Mechanics state) {
  if (state != state_) {
    busy_ = state_ >= kLoaded && state >= kLoaded ? kStartTicks : kMoveTicks;
  }
  state_ = state;
}

void LaserPlayer::spin_up() {
  mode_ = 1;
  video_time_ = true;
  target_ = {};
  target_in_track_ = true;
  drive_.go_to(drive_.disc()->tracks().front().start, true);
}

void LaserPlayer::hold_or_play() { drive_.hold(paused_ || stopped_); }

void LaserPlayer::take_playback(std::uint8_t value) {
  set_errors(false, false, false);
  const int mode = value >> 4;
  if (mode > kFast) {
    refused_ = true;
    return;
  }
  playback_ = static_cast<std::uint8_t>(mode);
  speed_ = mode == kNormal ? std::uint8_t{0} : static_cast<std::uint8_t>(value & 7);
  if (mode == kFast && speed_ == 7) {
    speed_ = 6;
  }
  backwards_ = (value & 8) != 0 && mode != kSkipping && (mode != kStepping || speed_ != 0);
  stopped_ = false;
  search_ = kSearchTicks;
  set_pace();
  if (state_ == kRunning) {
    hold_or_play();
  }
}

void LaserPlayer::set_pace() {
  constexpr std::array<int, 8> kRepeats{1, 1, 2, 4, 8, 16, 30, 90};
  constexpr std::array<int, 8> kFaster{1, 2, 3, 8, 14, 20, 1, 1};
  int step = 1;
  int repeats = 1;
  if (playback_ == kStepping) {
    step = speed_ == 0 ? 0 : 1;
    repeats = kRepeats[speed_];
  } else if (playback_ == kFast) {
    step = kFaster[speed_];
  }
  const bool searching = playback_ == kFast && speed_ == 6; // it leaps back, but plays on
  drive_.set_pace(backwards_ && !searching ? -step : step, repeats);
  stepped_from_set_ = playback_ == kStepping && speed_ == 1;
  stepped_from_ = drive_.place();
}

void LaserPlayer::take_seek_mode(std::uint8_t value, std::uint8_t before) {
  const auto mode = static_cast<std::uint8_t>(value & 3);
  if (mode == 3) {
    if (((value ^ before) & 7) != 0) {
      set_stop();
    }
    return;
  }
  if (mode == 0) {
    return;
  }
  const bool video_time = (value & 4) != 0;
  const bool changed = mode != mode_ || video_time != video_time_;
  mode_ = mode;
  video_time_ = video_time;
  in_[kSeekMode] = value;
  if (changed && seeks_ && state_ == kRunning && (mode_ == 2 || video_time_) && latch_target()) {
    seek();
  }
}

// ---- seeking ----
bool LaserPlayer::names_target() const {
  const int mode = in_[kSeekMode] & 3;
  return mode == 1 || mode == 2;
}

bool LaserPlayer::latch_target() {
  if (!names_target()) {
    return false;
  }
  mode_ = in_[kSeekMode] & 3;
  video_time_ = (in_[kSeekMode] & 4) != 0;
  if (!stopped_) {
    set_errors(false, false, false);
  }
  if (!has_disc() || state_ != kRunning) {
    set_errors(true, false, true);
    return false;
  }
  target_in_track_ = mode_ == 1;
  if (target_in_track_) {
    const auto& tracks = drive_.disc()->tracks();
    const int track = binary(in_[kTrack]);
    if (in_[kTrack] > 0x99 || track < tracks.front().number || track > tracks.back().number) {
      set_errors(true, false, true);
      stopped_ = false;
      return false;
    }
  }
  target_ = {target_in_track_ ? in_[kTrack] : std::uint8_t{0}, in_[kMinute], in_[kSecond], in_[kFrame]};
  return true;
}

void LaserPlayer::seek() {
  if (!has_disc()) {
    return;
  }
  const std::int32_t time = (binary(target_[1]) * 60 + binary(target_[2])) * 75 + binary(target_[3]);
  std::int32_t from = -kLeadInFrames;
  if (target_in_track_) {
    const auto& tracks = drive_.disc()->tracks();
    const int number = std::max(binary(target_[0]), tracks.front().number);
    const auto track = std::ranges::find(tracks, number, &CdTrack::number);
    if (track == tracks.end()) {
      return;
    }
    from = track->start;
  }
  drive_.go_to(from + time, paused_ && !stopped_);
  search_ = kSearchTicks;
  stepped_from_ = from + time;
}

// To what the registers name now, or else to the last good target.
void LaserPlayer::seek_if_named() {
  if (!names_target() || latch_target()) {
    seek();
  }
}

// ---- the point to stop at ----
void LaserPlayer::clear_stop(std::uint8_t latched) {
  std::fill(out_.begin() + kStopTrack, out_.begin() + kStopLatched, std::uint8_t{0xFF});
  out_[kStopLatched] = latched;
  drive_.set_stop(CdDrive::kNoStop);
}

void LaserPlayer::set_stop() {
  if (in_[kTrack] == 0xFF) {
    clear_stop(1); // it does say 1
    return;
  }
  stop_ = {in_[kMinute], in_[kSecond], in_[kFrame]};
  out_[kStopTrack] = in_[kTrack] == 0 ? std::uint8_t{0xFF} : in_[kTrack];
  out_[kStopFrame] = stop_[2];
  out_[kStopSecond] = stop_[1];
  out_[kStopMinute] = stop_[0];
  out_[kStopHigh] = 0;
  out_[kStopLatched] = 1;
  drive_.set_stop((binary(stop_[0]) * 60 + binary(stop_[1])) * 75 + binary(stop_[2]) - kLeadInFrames);
}

void LaserPlayer::look_for_stop() {
  constexpr std::uint8_t kAgain = 0x80; // of the seek mode: from the target on, for ever
  if (!drive_.take_stop()) {
    return;
  }
  if (playback_ == kStepping && speed_ <= 1) {
    drive_.hold(paused_);
  } else if ((in_[kSeekMode] & kAgain) != 0) {
    stopped_ = false;
    seek();
  } else {
    clear_stop(0);
    set_errors(false, true, true);
    stopped_ = true;
  }
}

void LaserPlayer::tick() {
  if (busy_ != 0 && --busy_ == 0) {
    reported_ = state_;
  }
  look_for_stop();
  if (stepped_from_set_ && drive_.place() != stepped_from_) {
    speed_ = 0;
    set_pace();
  }
  if (playback_ == kFast && speed_ == 6 && state_ == kRunning && !drive_.seeking() && !paused_ && !stopped_ &&
      --search_ <= 0) {
    search_ = kSearchTicks;
    drive_.go_to(std::max(drive_.place() + (backwards_ ? -kSearchLeap : kSearchLeap), 0), false);
  }
}

// ---- what the player says ----
std::uint8_t LaserPlayer::output(std::size_t reg) {
  look_for_stop();
  const bool disc = has_disc();
  const bool spins = disc && state_ >= kLoaded;
  const bool runs = disc && state_ == kRunning;
  int value = out_[reg];
  switch (reg) {
  case 0:
    value = 0x80 | (value & 0x3E) | (in_[kControl] & kTrigger);
    break;
  case 1:
    value = 0x80;
    break;
  case 2:
    value = state_ < kClosed ? 0 : disc ? 0x20 : 0x10;
    break;
  case 3:
    value = state_ < kClosed ? 0 : spins ? 0x08 : value & 0x3F;
    break;
  case 4: // a compact disc keeps the sound's choice out of it
    value = 0x20 | (spins ? 2 : 0) | (!disc || state_ < kClosed ? (in_[kSides] & 0x10) << 3 : 0);
    break;
  case 5:
    value = kNoButton;
    break;
  case 6: {
    const bool seeking = runs && busy_ == 0 && drive_.seeking();
    value = (busy_ != 0 || seeking ? 0x80 : 0) | (seeking ? 0x20 : 0) | (paused_ || state_ == kLoaded ? 0x10 : 0) |
            (busy_ != 0 ? reported_ : state_);
    break;
  }
  case 7:
    value = stopped_ ? kStepping << 4 : playback_ << 4 | (backwards_ && speed_ != 0 ? 8 : 0) | speed_;
    break;
  case 8:
    value = (disc && state_ >= kClosed ? 0x40 : 0) | (spins ? 1 : 0);
    break;
  case 9:
    value = (refused_ ? 0x10 : 0) | (failed_ ? 2 : 0) | (halted_ ? 1 : 0);
    break;
  case 10:
  case 11:
  case 12:
  case 13:
  case 14:
  case 15:
    value = in_[kSeekMode + reg - 10];
    break;
  case 16:
    value = in_[kInquiry];
    break;
  case 17:
  case 18:
  case 19:
  case 20:
    value = inquiry(reg - 17);
    break;
  case 21:
    value = runs ? digits(drive_.track_number()) : disc && state_ >= kClosed ? 1 : 0;
    break;
  case 22: // the part of the track
    value = runs ? 1 : 0;
    break;
  case 23:
  case 24:
  case 25: {
    if (!runs) {
      value = 0;
      break;
    }
    const Msf time = drive_.disc()->subcode_q(std::max(drive_.place(), 0)).relative;
    value = digits(reg == 23 ? time.minute : reg == 24 ? time.second : time.frame);
    break;
  }
  default:
    break;
  }
  out_[reg] = static_cast<std::uint8_t>(value);
  return out_[reg];
}

// The disc's contents, or where it is: whether it is good and the kind of track, then three numbers.
std::uint8_t LaserPlayer::inquiry(std::size_t part) const {
  constexpr std::uint8_t kGood = 1;
  constexpr std::uint8_t kData = 0x40;
  if (!has_disc()) {
    return part == 0 ? std::uint8_t{0} : std::uint8_t{0xFF};
  }
  const auto& tracks = drive_.disc()->tracks();
  const auto time = [part](std::int32_t sector) {
    const Msf at = Msf::from_frames(std::max(sector + kLeadInFrames, 0));
    return digits(part == 1 ? at.minute : part == 2 ? at.second : at.frame);
  };
  const int asked = in_[kInquiry];
  switch (asked) {
  case 0xA0:
  case 0xB0:
    return part == 0   ? std::uint8_t{0}
           : part == 1 ? digits(tracks.front().number)
           : part == 2 ? digits(tracks.back().number)
                       : std::uint8_t{0};
  case 0xA1:
  case 0xB1:
    return part == 0 ? std::uint8_t{0} : time(drive_.disc()->leadout());
  default:
    break;
  }
  const bool here = asked == 0 || asked == 0xFF;
  const int number = here ? drive_.track_number() : asked < 0x99 ? binary(static_cast<std::uint8_t>(asked)) : asked;
  const auto track = std::ranges::find(tracks, number, &CdTrack::number);
  if (track == tracks.end()) {
    return part == 0 ? std::uint8_t{0} : here ? time(drive_.place()) : std::uint8_t{0xFF};
  }
  if (part == 0) {
    return static_cast<std::uint8_t>(kGood | (track->kind != TrackKind::Audio ? kData : 0));
  }
  return time(here ? drive_.place() : track->start);
}

// ---- the sound ----
CdDrive::Sample LaserPlayer::mix(CdDrive::Sample sample) const {
  constexpr int kFull = 255;
  const int mixing = in_[kMixing] >> 6;
  const int sides = in_[kSides];
  if (playback_ == kStepping) {
    return {};
  }
  if (mixing != 0) {
    const int choice = sides >> 6;
    if (choice == 2 || (mixing == 1 && (sides & 0x10) != 0)) {
      return {};
    }
    if (choice != 3) {
      sample.left = sample.left * in_[kDigitalLevel] / kFull;
      sample.right = sample.right * in_[kDigitalLevel] / kFull;
    }
  }
  const int only = sides & 3;
  if (only == 1) {
    sample.right = sample.left;
  } else if (only == 2) {
    sample.left = sample.right;
  } else if (only == 3 && mixing != 0) {
    sample.left /= 2;
    sample.right /= 2;
  }
  return sample;
}

void LaserPlayer::sync_state(emu::StateArchive& archive) {
  archive.section("laser_player", 1, [&] {
    archive.sync_array("in", std::span(in_));
    archive.sync_array("in_frozen", std::span(in_frozen_));
    archive.sync_array("out", std::span(out_));
    archive.sync_array("out_frozen", std::span(out_frozen_));
    archive.sync_array("out_written", std::span(out_written_));
    archive.sync_array("stays", std::span(stays_));
    archive.sync("in_holds", in_holds_);
    archive.sync("out_holds", out_holds_);
    archive.sync("state", state_);
    archive.sync("reported", reported_);
    archive.sync("busy", busy_);
    archive.sync("paused", paused_);
    archive.sync("refused", refused_);
    archive.sync("failed", failed_);
    archive.sync("halted", halted_);
    archive.sync("playback", playback_);
    archive.sync("speed", speed_);
    archive.sync("backwards", backwards_);
    archive.sync("stepped_from_set", stepped_from_set_);
    archive.sync("stepped_from", stepped_from_);
    archive.sync("search", search_);
    archive.sync("seeks", seeks_);
    archive.sync("mode", mode_);
    archive.sync("video_time", video_time_);
    archive.sync_array("target", std::span(target_));
    archive.sync("target_in_track", target_in_track_);
    archive.sync_array("stop", std::span(stop_));
    archive.sync("stopped", stopped_);
  });
  if (archive.is_reading()) {
    speed_ &= 7;
  }
}

} // namespace vitrine::cores::megadrive
