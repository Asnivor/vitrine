// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx81/zx81_disk.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace vitrine::cores::zx81 {

LarkenDisk::LarkenDisk() : image_(kLarkenImageBytes, 0) {}

LarkenDisk::LarkenDisk(std::vector<std::uint8_t> image) : image_(std::move(image)) {
  if (image_.size() != static_cast<std::size_t>(kLarkenImageBytes)) {
    image_.assign(kLarkenImageBytes, 0);
  }
}

std::uint8_t LarkenDisk::read_byte(int track, int offset) const {
  if (track < 0 || track >= kLarkenTracks || offset < 0 || offset >= kLarkenTrackBytes) {
    return 0xFF;
  }
  return image_[static_cast<std::size_t>(track * kLarkenTrackBytes + offset)];
}

void LarkenDisk::write_byte(int track, int offset, std::uint8_t value) {
  if (track < 0 || track >= kLarkenTracks || offset < 0 || offset >= kLarkenTrackBytes) {
    return;
  }
  const auto t = static_cast<std::size_t>(track);
  if (!written_[t]) {
    const auto begin = image_.begin() + static_cast<std::ptrdiff_t>(t * kLarkenTrackBytes);
    originals_[t].assign(begin, begin + kLarkenTrackBytes);
    written_[t] = true;
  }
  image_[t * kLarkenTrackBytes + static_cast<std::size_t>(offset)] = value;
  ++changes_;
}

bool LarkenDisk::has_writes() const {
  return std::ranges::any_of(written_, [](bool w) { return w; });
}

void LarkenDisk::revert_writes() {
  for (std::size_t t = 0; t < written_.size(); ++t) {
    if (!written_[t]) {
      continue;
    }
    const auto begin = image_.begin() + static_cast<std::ptrdiff_t>(t * kLarkenTrackBytes);
    std::copy(originals_[t].begin(), originals_[t].end(), begin);
    originals_[t].clear();
    written_[t] = false;
    ++changes_;
  }
}

void LarkenDisk::sync_writes(emu::StateArchive& ar) {
  ar.section("LarkenDiskWrites", 1, [&] {
    std::vector<int> keys;
    for (int track = 0; track < kLarkenTracks; ++track) {
      if (written_[static_cast<std::size_t>(track)]) {
        keys.push_back(track);
      }
    }
    auto count = static_cast<std::uint32_t>(keys.size());
    ar.sync("count", count);
    const bool reading = ar.is_reading();
    if (reading) {
      revert_writes();
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      int track = reading ? 0 : keys[i];
      std::vector<std::uint8_t> bytes(kLarkenTrackBytes, 0);
      if (!reading) {
        const auto begin = image_.begin() + static_cast<std::ptrdiff_t>(track * kLarkenTrackBytes);
        std::copy(begin, begin + kLarkenTrackBytes, bytes.begin());
      }
      const auto n = std::to_string(i);
      ar.sync("track" + n, track);
      ar.sync_vector("bytes" + n, bytes);
      if (reading && track >= 0 && track < kLarkenTracks) {
        const auto t = static_cast<std::size_t>(track);
        const auto begin = image_.begin() + static_cast<std::ptrdiff_t>(t * kLarkenTrackBytes);
        originals_[t].assign(begin, begin + kLarkenTrackBytes);
        written_[t] = true;
        std::copy(bytes.begin(), bytes.end(), begin);
        ++changes_;
      }
    }
  });
}

void LarkenDisk::sync_state(emu::StateArchive& ar) {
  ar.section("LarkenDisk", 1, [&] { ar.sync("write protected", write_protected); });
  sync_writes(ar);
}

LarkenController::LarkenController() { reset(); }

void LarkenController::reset() {
  latch_ = 0;
  last_command_ = 0;
  selected_drive_ = 0;
  cylinder_.fill(0);
  steps_.fill(0);
  bumps_.fill(0);
  window_ = false;
  window_cycle_ = 0;
  transfer_ = false;
  transfer_index_ = 0;
  active_track_ = 0;
}

void LarkenController::step(bool inward) {
  const auto index = static_cast<std::size_t>(selected_drive_);
  if (inward) {
    if (cylinder_[index] + 1 < kLarkenCylinders) {
      ++cylinder_[index];
    } else {
      ++bumps_[index];
    }
  } else {
    if (cylinder_[index] > 0) {
      --cylinder_[index];
    } else {
      ++bumps_[index];
    }
  }
  ++steps_[index];
}

void LarkenController::begin_transfer() {
  transfer_ = true;
  transfer_index_ = 0;
  const int side = (latch_ & kSide) != 0 ? 1 : 0;
  active_track_ = cylinder_[static_cast<std::size_t>(selected_drive_)] * 2 + side;
  active_track_ = std::clamp(active_track_, 0, kLarkenTracks - 1);
  window_ = true;
}

void LarkenController::end_transfer() {
  transfer_ = false;
  transfer_index_ = 0;
  window_ = false;
  window_cycle_ = std::numeric_limits<std::int64_t>::max();
}

std::uint8_t LarkenController::read(std::uint16_t port, std::int64_t cycle) {
  switch (static_cast<std::uint8_t>(port & 0xFF)) {
  case kCommandPort: {
    std::uint8_t status = 0;
    if (transfer_ && !write_enabled()) {
      status |= kReadReady;
    }
    if (transfer_ && write_enabled()) {
      status |= kWriteReady;
    }
    return status;
  }
  case kStatusPort: {
    if (motor_on() && !window_ && !transfer_ && cycle >= window_cycle_) {
      window_ = true;
    }
    std::uint8_t status = 0;
    const LarkenDisk* current = disk();
    if (current != nullptr && current->write_protected) {
      status |= kWriteProtected;
    }
    if (window_) {
      status |= kTrackWindow;
    }
    if (cylinder_[static_cast<std::size_t>(selected_drive_)] == 0) {
      status |= kTrackZero;
    }
    if (motor_on() && current != nullptr) {
      status |= kReady;
    }
    return status;
  }
  case kDataPort: {
    if (!transfer_ || write_enabled()) {
      return 0xFF;
    }
    std::uint8_t value = 0xFF;
    const LarkenDisk* current = disk();
    if (current != nullptr && transfer_index_ < kLarkenTrackBytes) {
      value = current->read_byte(active_track_, transfer_index_);
    }
    ++transfer_index_;
    if (transfer_index_ >= kLarkenTrackBytes) {
      end_transfer();
    }
    return value;
  }
  default:
    return 0xFF;
  }
}

void LarkenController::write(std::uint16_t port, std::uint8_t value, std::int64_t cycle) {
  switch (static_cast<std::uint8_t>(port & 0xFF)) {
  case kCommandPort:
    if (value == 0x14 && last_command_ == 0x03) {
      begin_transfer();
    }
    last_command_ = value;
    break;
  case kDrivePort: {
    const bool was_pulse = (latch_ & kStepPulse) != 0;
    latch_ = value;
    if (!was_pulse && (value & kStepPulse) != 0 && (value & kMotor) != 0) {
      step((value & kStepDirection) != 0);
    }
    if ((value & kMotor) == 0) {
      transfer_ = false;
      transfer_index_ = 0;
      last_command_ = 0;
      window_ = false;
      window_cycle_ = std::numeric_limits<std::int64_t>::max();
    } else if ((value & kWriteEnable) == 0 && (value & kStepPulse) == 0 && !transfer_) {
      // &3985: motor on with the side selected, then the ROM waits for the track window.
      window_ = false;
      window_cycle_ = cycle + kIndexDelay;
    }
    break;
  }
  case kDataPort: {
    if (!transfer_ || !write_enabled()) {
      break;
    }
    LarkenDisk* current = disk();
    if (current != nullptr && !current->write_protected && transfer_index_ < kLarkenTrackBytes) {
      current->write_byte(active_track_, transfer_index_, value);
    }
    ++transfer_index_;
    if (transfer_index_ >= kLarkenTrackBytes) {
      end_transfer();
    }
    break;
  }
  case kSelectPort:
    selected_drive_ = (value & 0x02) != 0 ? 1 : 0;
    break;
  default:
    break;
  }
}

void LarkenController::sync_state(emu::StateArchive& ar) {
  ar.section("LarkenController", 1, [&] {
    ar.sync("latch", latch_);
    ar.sync("last command", last_command_);
    ar.sync("drive", selected_drive_);
    ar.sync_array("cylinder", std::span(cylinder_));
    ar.sync("window", window_);
    ar.sync("window cycle", window_cycle_);
    ar.sync("transfer", transfer_);
    ar.sync("transfer index", transfer_index_);
    ar.sync("active track", active_track_);
  });
}

} // namespace vitrine::cores::zx81
