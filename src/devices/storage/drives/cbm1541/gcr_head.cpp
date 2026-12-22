// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1541's read/write electronics from its schematic (1540050) and service manual (251853): the 10-bit SYNC
// detector, the byte counter, BYTE READY, the stepper's two phases and the four bit rates.

#include "devices/storage/drives/cbm1541/gcr_head.h"

#include <algorithm>

namespace vitrine::devices {

void CbmGcrHead::power_on() {
  shift_ = 0;
  bit_count_ = 0;
  byte_ready_ = 0;
  sync_ = writing_ = false;
  clock_ = 0;
  last_phase_ = half_track_ & 3;
  sensor_blocked_ = 0;
}

void CbmGcrHead::insert(std::shared_ptr<GcrDisk> disk) {
  disk_ = std::move(disk);
  bit_pos_ = 0;
  sensor_blocked_ = kSensorBlocked;
}

void CbmGcrHead::eject() {
  disk_.reset();
  sensor_blocked_ = kSensorBlocked;
}

std::uint32_t CbmGcrHead::track_length(int half_track) const {
  const auto& tracks = side_ != 0 ? disk_->second_side : disk_->tracks;
  return side_ != 0 && !disk_->double_sided ? 0 : tracks[static_cast<std::size_t>(half_track)].bit_count;
}

GcrDisk::Track* CbmGcrHead::track() {
  if (!disk_ || (side_ != 0 && !disk_->double_sided)) {
    return nullptr;
  }
  auto& t = (side_ != 0 ? disk_->second_side : disk_->tracks)[static_cast<std::size_t>(half_track_)];
  return t.bit_count > 0 ? &t : nullptr;
}

void CbmGcrHead::step(int phase) {
  // The rotor turns to the phase energised, from where the head is (each half-track sits at its own phase, the
  // half-track's low two bits), not from the phase before: held at the stop by phases beyond track 1, the head
  // stays put when they come back, and only a phase one in from track 1's moves it.
  if (phase == last_phase_) {
    return;  // (the phases as they were)
  }
  last_phase_ = phase;
  const int diff = (phase - (half_track_ & 3)) & 3;
  int next = half_track_;
  if (diff == 1) {
    ++next;
  } else if (diff == 3) {
    --next;
  } else {
    return;
  }
  if (next < 0) {
    bumped_ = true;
    return;
  }
  next = std::min(next, GcrDisk::kHalfTracks - 1);
  if (next == half_track_) {
    return;
  }
  // the head keeps its place in the rotation on the new track
  if (disk_) {
    const auto old_len = track_length(half_track_);
    const auto new_len = track_length(next);
    if (old_len > 0 && new_len > 0) {
      bit_pos_ = static_cast<std::uint32_t>(static_cast<std::uint64_t>(bit_pos_) * new_len / old_len);
    }
  }
  steps_ += next - half_track_;
  half_track_ = next;
}

void CbmGcrHead::rotate(int clocks, bool motor, int zone, bool write, std::uint8_t write_byte) {
  byte_ready_ = std::max(0, byte_ready_ - clocks);
  sensor_blocked_ = std::max(0, sensor_blocked_ - clocks);
  if (!motor || !disk_) {
    sync_ = false;
    return;
  }
  const int cell = 4 * (16 - zone);
  clock_ += clocks;
  while (clock_ >= cell) {
    clock_ -= cell;
    auto* t = track();
    if (t != nullptr) {
      bit_pos_ = (bit_pos_ + 1) % t->bit_count;
    }
    if (writing_ && !write) {
      ++disk_->changes;  // a write has ended: the disk panel re-reads the disk
    }
    writing_ = write;
    if (writing_) {
      const bool bit = (write_shift_ & 0x80) != 0;
      write_shift_ = static_cast<std::uint8_t>(write_shift_ << 1);
      if (t != nullptr && !disk_->write_protected) {
        t->set_bit(bit_pos_, bit);
        disk_->dirty = true;
      }
      sync_ = false;
      if (++bit_count_ >= 8) {
        bit_count_ = 0;
        write_shift_ = write_byte;
        byte_ready_ = 32;
      }
      continue;
    }
    const bool bit = t != nullptr && t->bit(bit_pos_);
    shift_ = static_cast<std::uint16_t>(((shift_ << 1) | (bit ? 1 : 0)) & 0x3FF);
    sync_ = shift_ == 0x3FF;
    if (sync_) {
      bit_count_ = 0;
    } else if (++bit_count_ >= 8) {
      bit_count_ = 0;
      read_byte_ = static_cast<std::uint8_t>(shift_ & 0xFF);
      byte_ready_ = 32;
    }
  }
}

void CbmGcrHead::sync_state(emu::StateArchive& ar) {
  ar.sync("half_track", half_track_);
  ar.sync("last_phase", last_phase_);
  ar.sync("side", side_);
  ar.sync("bit_pos", bit_pos_);
  ar.sync("clock", clock_);
  ar.sync("shift", shift_);
  ar.sync("bit_count", bit_count_);
  ar.sync("write_shift", write_shift_);
  ar.sync("sync", sync_);
  ar.sync("byte_ready", byte_ready_);
  ar.sync("writing", writing_);
  ar.sync("read_byte", read_byte_);
}

} // namespace vitrine::devices
