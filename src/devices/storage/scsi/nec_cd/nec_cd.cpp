// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/pce/pcd/drive.cpp and scsi.cpp (the NEC commands), Copyright (c) 2004-2025
// ares team, Near et al (ISC, licenses/ares-ISC.txt)

#include "devices/storage/scsi/nec_cd/nec_cd.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::devices {
namespace {
std::uint8_t bcd(int value) { return static_cast<std::uint8_t>(value / 10 * 16 + value % 10); }

int decimal(std::uint8_t value) { return value / 16 * 10 + value % 16; }
} // namespace

NecCd::NecCd(std::uint32_t clock) : ScsiBusTarget(0, clock, optical::kDataSectorBytes) { set_attached(true); }

void NecCd::mount(const optical::CdImage* disc) {
  disc_ = disc;
  step({.reset = true}, 0);
  start_ = position_ = end_ = 0;
  by_player_ = passed_ = at_end_ = at_stop_ = false;
  repeated_ = 0;
  heard_ = {};
  set_sense(0, 0);
}

void NecCd::step(const ScsiInitiatorLines& bus, std::uint64_t now) {
  if (bus.reset) {
    mode_ = Mode::Stopped;
    remaining_ = 0;
    offset_ = 0;
    next_sector_ = 0;
  } else if (remaining_ && lines().phase() == 1) {
    // Hold the last ACK between blocks until another sector has passed the pickup.
    if (!lines().request && remaining_ % optical::kDataSectorBytes == 0 && now < next_sector_) {
      return;
    }
    if (lines().request && bus.acknowledge) {
      --remaining_;
    }
  }
  const bool requested = lines().request;
  update(bus, now);
  if (!requested && remaining_ && lines().request && remaining_ % optical::kDataSectorBytes == 0) {
    next_sector_ = now + clock() / 75;
  }
}

void NecCd::read_block(std::uint32_t lba) {
  position_ = static_cast<std::int32_t>(lba);
  passed_ = true;
  if (!disc_ || !disc_->read_data(position_, std::span(buffer_).first<optical::kDataSectorBytes>())) {
    std::ranges::fill(buffer_, 0);
  }
}

std::int32_t NecCd::address() const {
  const auto c = command();
  switch (c[9] >> 6) {
  case 0:
    return (c[3] << 16) | (c[4] << 8) | c[5];
  case 1:
    return (decimal(c[2]) * 60 + decimal(c[3])) * 75 + decimal(c[4]) - optical::kLeadInFrames;
  case 2:
    for (const auto& track : disc_->tracks()) {
      if (track.number == decimal(c[2])) {
        return track.start;
      }
    }
    if (c[2] == 0xaa || decimal(c[2]) == disc_->tracks().back().number + 1) {
      return disc_->leadout();
    }
  }
  return -1;
}

void NecCd::directory(std::uint64_t now) {
  const auto& tracks = disc_->tracks();
  const int format = command()[1] & 3;
  std::array<std::uint8_t, 4> result{};
  if (format == 0) {
    result = {bcd(tracks.front().number), bcd(tracks.back().number)};
  } else {
    auto lba = disc_->leadout();
    if (format >= 2) {
      result[3] = 1;
      for (const auto& track : tracks) {
        if (track.number == decimal(command()[2])) {
          lba = track.start;
          result[3] = track.kind == optical::TrackKind::Audio ? 0 : 4;
          break;
        }
      }
    }
    if (format == 3) {
      result[0] = static_cast<std::uint8_t>(lba >> 16);
      result[1] = static_cast<std::uint8_t>(lba >> 8);
      result[2] = static_cast<std::uint8_t>(lba);
    } else {
      const auto time = optical::Msf::from_frames(lba + optical::kLeadInFrames);
      result[0] = bcd(time.minute);
      result[1] = bcd(time.second);
      result[2] = bcd(time.frame);
    }
  }
  reply(result, result.size(), now);
}

void NecCd::run_command(std::uint64_t now) {
  const auto c = command();
  if (c[0] == 3) {
    return request_sense(now);
  }
  if (!disc_ || disc_->tracks().empty()) {
    return fail(2, 0x3a, now);
  }
  switch (c[0]) {
  case 0:
    return finish(now);
  case 8:
    if (lba6() + blocks6() > static_cast<std::uint32_t>(disc_->leadout())) {
      return fail(kIllegalRequest, kBadAddress, now);
    }
    mode_ = Mode::Reading;
    by_player_ = false;
    end_ = disc_->leadout();
    remaining_ = blocks6() * optical::kDataSectorBytes;
    next_sector_ = 0;
    return send_blocks(lba6(), blocks6(), now, clock() / 75);
  case 0xd8:
  case 0xd9: {
    const auto lba = address();
    if (lba < 0 || lba > disc_->leadout()) {
      return fail(kIllegalRequest, kBadAddress, now);
    }
    by_player_ = false;
    repeated_ = 0;
    if (c[0] == 0xd8) {
      position_ = start_ = lba;
      offset_ = 0;
      end_ = disc_->leadout();
      play_mode_ = 3;
      mode_ = (c[1] & 1) ? Mode::Playing : Mode::Paused;
    } else {
      end_ = lba;
      play_mode_ = c[1] & 3;
      mode_ = play_mode_ ? Mode::Playing : Mode::Stopped;
    }
    return finish(now);
  }
  case 0xda:
    if (mode_ != Mode::Playing && mode_ != Mode::Paused) {
      return fail(kIllegalRequest, kBadField, now);
    }
    mode_ = Mode::Paused;
    return finish(now);
  case 0xdd: {
    const auto q = disc_->subcode_q(position_);
    const Mode told = mode_ == Mode::Seeking ? Mode::Reading : mode_;
    const std::array<std::uint8_t, 10> data{static_cast<std::uint8_t>(told),
                                            static_cast<std::uint8_t>((q.control << 4) | 1),
                                            q.track == 0xaa ? q.track : bcd(q.track),
                                            bcd(q.index),
                                            bcd(q.relative.minute),
                                            bcd(q.relative.second),
                                            bcd(q.relative.frame),
                                            bcd(q.absolute.minute),
                                            bcd(q.absolute.second),
                                            bcd(q.absolute.frame)};
    return reply(data, data.size(), now);
  }
  case 0xde:
    return directory(now);
  default:
    return fail(kIllegalRequest, kBadOpcode, now);
  }
}

bool NecCd::sample(std::int16_t& left, std::int16_t& right) {
  left = right = 0;
  if (!disc_ || mode_ != Mode::Playing || position_ >= end_) {
    return false;
  }
  if (offset_ == 0) {
    load_sound();
  }
  left = static_cast<std::int16_t>(audio_[offset_] | (audio_[offset_ + 1] << 8));
  right = static_cast<std::int16_t>(audio_[offset_ + 2] | (audio_[offset_ + 3] << 8));
  offset_ += 4;
  if (offset_ == audio_.size()) {
    offset_ = 0;
    if (++position_ >= end_) {
      reach_end();
      return take_end();
    }
  }
  return false;
}

void NecCd::load_sound() {
  const auto* track = disc_->track_at(position_);
  if (!track || track->kind != optical::TrackKind::Audio || !disc_->read_raw(position_, audio_)) {
    audio_.fill(0);
  }
}

void NecCd::reach_end() {
  if (play_mode_ == 1) {
    position_ = start_;
  } else {
    mode_ = Mode::Stopped;
    at_end_ = play_mode_ == 2;
  }
}

// ---- in a LaserActive ----
int NecCd::track_number() const {
  const auto* track = disc_ ? disc_->track_at(std::max(position_, 0)) : nullptr;
  return track ? track->number : 0;
}

bool NecCd::on_data() const {
  const auto* track = disc_ ? disc_->track_at(std::max(position_, 0)) : nullptr;
  return track && track->kind != optical::TrackKind::Audio;
}

void NecCd::hold(bool paused) {
  const Mode wanted = paused ? Mode::Paused : Mode::Playing;
  (mode_ == Mode::Seeking ? then_ : mode_) = wanted;
}

void NecCd::go_to(std::int32_t lba, bool paused, int ticks) {
  if (!disc_) {
    return;
  }
  // As the Mega-CD's: a second and a half from edge to edge.
  constexpr int kShortest = 11;
  const int way = std::abs(optical::head_radius(position_) - optical::head_radius(lba));
  wait_ = ticks != 0 ? ticks : kShortest + way * 225 / 2048;
  mode_ = Mode::Seeking;
  then_ = paused ? Mode::Paused : Mode::Playing;
  position_ = lba;
  offset_ = 0;
  repeated_ = 0;
  by_player_ = true;
}

void NecCd::set_pace(int step, int repeats, std::int32_t first) {
  step_ = step;
  repeats_ = repeats;
  first_ = first;
  repeated_ = 0;
}

void NecCd::tick() {
  if (mode_ == Mode::Seeking && --wait_ <= 0) {
    mode_ = then_;
    offset_ = 0;
    return;
  }
  if (mode_ != Mode::Playing || offset_ == 0) {
    return; // the first sector is still to come
  }
  offset_ = 0;
  passed_ = true;
  if (!by_player_) {
    if (++position_ >= end_) {
      reach_end();
    }
    return;
  }
  if (++repeated_ < repeats_) {
    return;
  }
  repeated_ = 0;
  const std::int32_t before = position_;
  position_ += step_;
  if (step_ < 0 && position_ < first_) {
    position_ = first_;
    mode_ = Mode::Paused;
  }
  if (stop_ != kNoStop && (step_ >= 0 ? before < stop_ && stop_ <= position_ : position_ <= stop_ && stop_ < before)) {
    position_ = stop_;
    at_stop_ = true;
    mode_ = Mode::Paused;
  }
  if (position_ >= disc_->leadout()) {
    mode_ = Mode::Stopped;
  }
}

optical::DiscHead::Sample NecCd::sample() {
  heard_ = {};
  if (!disc_ || mode_ != Mode::Playing) {
    return heard_;
  }
  if (offset_ == 0) {
    load_sound();
  }
  if (offset_ < audio_.size()) {
    heard_.left = static_cast<std::int16_t>(audio_[offset_] | (audio_[offset_ + 1] << 8));
    heard_.right = static_cast<std::int16_t>(audio_[offset_ + 2] | (audio_[offset_ + 3] << 8));
    offset_ += 4;
  }
  return {heard_.left * gain_ / 256, heard_.right * gain_ / 256};
}

void NecCd::sync_state(emu::StateArchive& archive) {
  sync_target(archive);
  archive.sync("DriveMode", mode_);
  archive.sync("AudioStart", start_);
  archive.sync("Sector", position_);
  archive.sync("AudioEnd", end_);
  archive.sync("PlayMode", play_mode_);
  archive.sync_array("Audio", std::span(audio_));
  archive.sync("AudioOffset", offset_);
  archive.sync("Remaining", remaining_);
  archive.sync("NextSector", next_sector_);
  if (by_ticks_) {
    archive.sync("ByPlayer", by_player_);
    archive.sync("Then", then_);
    archive.sync("Wait", wait_);
    archive.sync("Step", step_);
    archive.sync("Repeats", repeats_);
    archive.sync("Repeated", repeated_);
    archive.sync("First", first_);
    archive.sync("Stop", stop_);
    archive.sync("AtStop", at_stop_);
    archive.sync("Passed", passed_);
    archive.sync("AtEnd", at_end_);
    archive.sync("Gain", gain_);
    archive.sync("HeardLeft", heard_.left);
    archive.sync("HeardRight", heard_.right);
  }
}
} // namespace vitrine::devices
