// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the owners' description of the registers, the machine's ROM and VT-DOS (docs/laser500.md). The cells
// that follow a gap's bytes were found by what the ROM and the DOS need to work.

#include "cores/laser500/disk_unit.h"

#include "common/hash.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::cores::laser500 {
namespace {

constexpr std::int64_t kCellsPerSecond = 250'000;
constexpr int kByteCells = 8;
constexpr int kSyncCells = 10;
constexpr int kLastHalfTrack = 2 * static_cast<int>(devices::NibbleDisk::kSideTracks) + 1;
constexpr int kStepMilliseconds = 3;

// Port &10.
constexpr std::uint8_t kPhases = 0x0F;
constexpr std::uint8_t kEnable = 0x10;
constexpr std::uint8_t kSecondDrive = 0x20;
constexpr std::uint8_t kRead = 0x40;
constexpr std::uint8_t kSecondSide = 0x80;

// Port &12.
constexpr std::uint8_t kReady = 0x80;
constexpr std::uint8_t kProtected = 0x01;
constexpr std::uint8_t kUnused = 0x7E;

constexpr std::uint8_t kGap = 0xFF;
constexpr std::uint8_t kTopBit = 0x80;

} // namespace

// ---- DriveSlot ----

std::size_t DriveSlot::add(std::vector<std::uint8_t> image, std::string name) {
  auto disk = std::make_shared<devices::NibbleDisk>(devices::NibbleDisk::from_nic(image));
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> DriveSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{queue_.entries()[index].value->to_nic(), slot_.extensions.front()};
}

std::optional<bool> DriveSlot::write_protected() const {
  return disk_ != nullptr ? std::optional<bool>(disk_->write_protected) : std::nullopt;
}

bool DriveSlot::set_write_protected(bool on) {
  if (disk_ == nullptr) {
    return false;
  }
  disk_->write_protected = on;
  return true;
}

void DriveSlot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  disk_ = entry != nullptr ? entry->value : nullptr;
}

void DriveSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      archive.sync("write_protected", entry.value->write_protected);
      entry.value->sync_writes(archive);
    }
  });
}

// ---- DiskUnit ----

DiskUnit::DiskUnit(int clock_hz)
    : clock_hz_(clock_hz),
      slots_{DriveSlot({"disk1", "Disk drive 1", {"nic"}}), DriveSlot({"disk2", "Disk drive 2", {"nic"}})} {}

void DiskUnit::attach(SlotBay& bay) {
  for (DriveSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void DiskUnit::reset(std::int64_t now) {
  turn(now);
  latch_ = 0;
  sync_bytes_ = false;
  ready_ = false;
}

bool DiskUnit::enabled() const { return (latch_ & kEnable) != 0; }
bool DiskUnit::reading() const { return (latch_ & kRead) != 0; }
std::size_t DiskUnit::selected() const { return (latch_ & kSecondDrive) != 0 ? 1 : 0; }

std::uint8_t DiskUnit::read(std::uint8_t port, std::int64_t now) {
  turn(now);
  switch (port) {
  case 0x12: {
    const devices::NibbleDisk* disk = slots_[selected()].disk();
    const bool is_protected = disk != nullptr && disk->write_protected;
    return static_cast<std::uint8_t>(kUnused | (ready_ ? kReady : 0) | (is_protected ? kProtected : 0));
  }
  case 0x13:
    ready_ = false;
    return reading() ? read_ : written_; // the ROM writes and reads back to see that the interface is there
  default:
    return 0xFF;
  }
}

void DiskUnit::write(std::uint8_t port, std::uint8_t value, std::int64_t now) {
  turn(now);
  switch (port) {
  case 0x10: {
    const bool was_reading = reading();
    latch_ = value;
    if (was_reading && !reading()) {
      sync_bytes_ = true; // a gap comes first, and VT-DOS doesn't say so
    }
    if (enabled()) {
      step();
    }
    break;
  }
  case 0x11:
    sync_bytes_ = value == kGap;
    break;
  case 0x13:
    written_ = value;
    ready_ = false;
    break;
  default:
    break;
  }
}

// The head follows the one phase that is on to the nearest of its places, two of them a track.
void DiskUnit::step() {
  constexpr std::array<std::uint8_t, 4> kPhase = {1, 2, 4, 8};
  const auto on = std::find(kPhase.begin(), kPhase.end(), static_cast<std::uint8_t>(latch_ & kPhases));
  if (on == kPhase.end()) {
    return;
  }
  int& half_track = half_tracks_[selected()];
  const int away = (static_cast<int>(on - kPhase.begin()) - half_track) & 3;
  const int before = half_track;
  if (away == 1) {
    half_track = std::min(half_track + 1, kLastHalfTrack);
  } else if (away == 3) {
    half_track = std::max(half_track - 1, 0);
  }
  steps_[selected()] += half_track != before ? 1 : 0;
}

void DiskUnit::turn(std::int64_t now) {
  const std::int64_t passed = now - turned_to_;
  turned_to_ = now;
  if (!enabled()) {
    return;
  }
  phase_ += passed * kCellsPerSecond;
  devices::NibbleDisk* disk = slots_[selected()].disk();
  const std::size_t track =
      disk != nullptr ? disk->track_at(half_tracks_[selected()] / 2, (latch_ & kSecondSide) != 0 ? 1 : 0) : 0;
  if (disk != nullptr && !reading() && !disk->write_protected && phase_ >= clock_hz_) {
    disk->begin_write(track);
  }
  while (phase_ >= clock_hz_) {
    phase_ -= clock_hz_;
    pass_cell(disk, track);
  }
}

void DiskUnit::pass_cell(devices::NibbleDisk* disk, std::size_t track) {
  position_ = (position_ + 1) % static_cast<std::uint32_t>(devices::NibbleDisk::kCells);
  if (reading()) {
    cells_left_ = 0;
    const bool one = disk != nullptr ? disk->cell(track, position_) : noise();
    shifter_ = static_cast<std::uint8_t>((shifter_ << 1) | (one ? 1 : 0));
    if ((shifter_ & kTopBit) != 0) {
      read_ = shifter_;
      shifter_ = 0;
      ready_ = true;
    }
    return;
  }
  if (cells_left_ == 0) {
    shifter_ = written_;
    ready_ = true;
    cells_left_ = sync_bytes_ ? kSyncCells : kByteCells;
  }
  if (disk != nullptr && !disk->write_protected) {
    disk->set_cell(track, position_, (shifter_ & kTopBit) != 0);
  }
  shifter_ = static_cast<std::uint8_t>(shifter_ << 1);
  --cells_left_;
}

// A drive without a disk reads its own amplifier.
bool DiskUnit::noise() {
  constexpr std::uint16_t kTaps = 0xB400;
  const bool one = (noise_ & 1) != 0;
  noise_ = static_cast<std::uint16_t>((noise_ >> 1) ^ (one ? kTaps : 0));
  return one;
}

void DiskUnit::sync_state(emu::StateArchive& archive) {
  archive.section("disk_unit", 1, [&] {
    for (DriveSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    archive.sync_array("half_tracks", std::span(half_tracks_));
    archive.sync_array("steps", std::span(steps_));
    archive.sync("latch", latch_);
    archive.sync("sync_bytes", sync_bytes_);
    archive.sync("ready", ready_);
    archive.sync("written", written_);
    archive.sync("read", read_);
    archive.sync("shifter", shifter_);
    archive.sync("cells_left", cells_left_);
    archive.sync("position", position_);
    archive.sync("turned_to", turned_to_);
    archive.sync("phase", phase_);
    archive.sync("noise", noise_);
  });
}

std::vector<emu::DriveActivity::Drive> DiskUnit::drives() const {
  std::vector<Drive> out;
  for (std::size_t index = 0; index < kDrives; ++index) {
    Drive activity;
    activity.kind = "5.25inch";
    activity.motor = enabled() && selected() == index;
    activity.disk = slots_[index].disk() != nullptr;
    activity.steps = steps_[index] / 2;
    activity.cylinder = half_tracks_[index] / 2;
    activity.step_ms = 2 * kStepMilliseconds;
    out.push_back(activity);
  }
  return out;
}

} // namespace vitrine::cores::laser500
