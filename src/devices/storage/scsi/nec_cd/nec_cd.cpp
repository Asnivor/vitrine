// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/pce/pcd/drive.cpp and scsi.cpp (the NEC commands), Copyright (c) 2004-2025
// ares team, Near et al (ISC, licenses/ares-ISC.txt)

#include "devices/storage/scsi/nec_cd/nec_cd.h"

#include <algorithm>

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
    remaining_ = blocks6() * optical::kDataSectorBytes;
    next_sector_ = 0;
    return send_blocks(lba6(), blocks6(), now, clock() / 75);
  case 0xd8:
  case 0xd9: {
    const auto lba = address();
    if (lba < 0 || lba > disc_->leadout()) {
      return fail(kIllegalRequest, kBadAddress, now);
    }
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
    const std::array<std::uint8_t, 10> data{static_cast<std::uint8_t>(mode_),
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
    const auto* track = disc_->track_at(position_);
    if (!track || track->kind != optical::TrackKind::Audio || !disc_->read_raw(position_, audio_)) {
      audio_.fill(0);
    }
  }
  left = static_cast<std::int16_t>(audio_[offset_] | (audio_[offset_ + 1] << 8));
  right = static_cast<std::int16_t>(audio_[offset_ + 2] | (audio_[offset_ + 3] << 8));
  offset_ += 4;
  if (offset_ == audio_.size()) {
    offset_ = 0;
    if (++position_ >= end_) {
      if (play_mode_ == 1) {
        position_ = start_;
      } else {
        mode_ = Mode::Stopped;
        return play_mode_ == 2;
      }
    }
  }
  return false;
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
}
} // namespace vitrine::devices
