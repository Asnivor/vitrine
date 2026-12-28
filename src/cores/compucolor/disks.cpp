// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/compucolor/floppy.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The disk is the serial line's level at each bit's time, not a list of flux reversals.

#include "cores/compucolor/disks.h"

#include "common/hash.h"

#include <span>

namespace vitrine::cores::compucolor {
namespace {

constexpr int kLastTrack = static_cast<int>(devices::kCcvfTracks) - 1;
constexpr int kStepMilliseconds = 10;
// The motor runs on for as long as 100K takes to charge 10uF: 0.68 s, in the CPU's clocks.
constexpr std::int64_t kMotorRunsOn = 1'357'824;
constexpr const char* kExtension = "ccvf";

emu::MediaSlot drive_slot(const char* id, const char* name) { return {id, name, {kExtension}}; }

} // namespace

// ---- Drive ----

void Drive::select(bool on, bool writing, int windings, std::int64_t now) {
  if (selected_ && !on) {
    motor_off_ = now + kMotorRunsOn;
  }
  selected_ = on;
  writing_ = writing;
  if (on) {
    step(windings);
  }
}

void Drive::set_level(bool level, std::int64_t now) {
  if (writing()) {
    run_to(now, [](bool, std::int64_t) {});
  }
  line_level_ = level;
}

// The rotor follows a winding next to the one it is at. Anything else but one winding alone leaves it where it is.
void Drive::step(int windings) {
  const bool one = windings == 1 || windings == 2 || windings == 4 || (four_phase_ && windings == 0);
  if (!one || windings == winding_) {
    return;
  }
  const int last = four_phase_ ? 0 : 1;
  const int next = winding_ == 4 ? last : winding_ == 0 ? 1 : winding_ * 2;
  const int previous = winding_ == 1 ? (four_phase_ ? 0 : 4) : winding_ == 0 ? 4 : winding_ / 2;
  const int before = track();
  if (windings == next && step_ < (kLastTrack + 1) * steps_per_track() - 1) {
    ++step_;
  } else if (windings == previous && step_ > 0) {
    --step_;
  }
  winding_ = windings;
  steps_taken_ += track() != before ? 1 : 0;
}

// The bit the head is over has gone by.
void Drive::pass_bit() {
  const std::size_t start = static_cast<std::size_t>(track()) * devices::kCcvfTrackBytes;
  position_ = (position_ + 1) % devices::kCcvfTrackBits;
  const std::size_t at = start + position_ / 8;
  const int mask = 1 << (position_ % 8);
  if (writing() && disk != nullptr && !disk->write_protected) {
    std::uint8_t& levels = disk->contents.levels[at];
    levels = static_cast<std::uint8_t>(line_level_ ? levels | mask : levels & ~mask);
    disk->written = true;
  }
  const bool bit = disk == nullptr || (disk->contents.levels[at] & mask) != 0;
  same_bits_ = bit == last_bit_ ? same_bits_ + 1 : 0;
  last_bit_ = bit;
  // Flux has no level of its own. The amplifier turns its output over at each reversal; when none has come for longer
  // than a byte can last, the line is at rest.
  head_level_ = bit || same_bits_ >= kIdleBits;
}

void Drive::sync_state(emu::StateArchive& archive) {
  archive.section("compucolor_drive", 1, [&] {
    archive.sync("selected", selected_);
    archive.sync("writing", writing_);
    archive.sync("motor_off", motor_off_);
    archive.sync("winding", winding_);
    archive.sync("step", step_);
    archive.sync("steps_taken", steps_taken_);
    archive.sync("clock", clock_);
    archive.sync("phase", phase_);
    archive.sync("position", position_);
    archive.sync("line_level", line_level_);
    archive.sync("head_level", head_level_);
    archive.sync("last_bit", last_bit_);
    archive.sync("same_bits", same_bits_);
  });
}

// ---- DiskSlot ----

std::size_t DiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  auto disk = std::make_shared<Disk>();
  disk->contents = devices::read_ccvf(image);
  disk->original = disk->contents.levels;
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> DiskSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->written) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{devices::write_ccvf(queue_.entries()[index].value->contents), kExtension};
}

std::optional<bool> DiskSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool DiskSlot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

void DiskSlot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? entry->value : nullptr;
}

void DiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      Disk& disk = *entry.value;
      archive.sync("written", disk.written);
      if (disk.written) {
        archive.sync_vector("levels", disk.contents.levels);
      } else if (archive.is_reading()) {
        disk.contents.levels = disk.original;
      }
    }
  });
}

// ---- Drives ----

Drives::Drives(bool four_phase)
    : slots_{DiskSlot(drive_slot("disk1", "Disk drive CD0"), drives_[0]),
             DiskSlot(drive_slot("disk2", "Disk drive CD1"), drives_[1])} {
  for (compucolor::Drive& drive : drives_) {
    drive.set_four_phase(four_phase);
  }
}

void Drives::attach(SlotBay& bay) {
  for (DiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

compucolor::Drive* Drives::selected() {
  for (compucolor::Drive& drive : drives_) {
    if (drive.selected()) {
      return &drive;
    }
  }
  return nullptr;
}

void Drives::sync_state(emu::StateArchive& archive) {
  archive.section("compucolor_disks", 1, [&] {
    for (DiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    for (compucolor::Drive& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}

std::vector<emu::DriveActivity::Drive> Drives::drives() const {
  std::vector<DriveActivity::Drive> out;
  for (const compucolor::Drive& drive : drives_) {
    DriveActivity::Drive activity;
    activity.kind = "5.25inch";
    activity.motor = drive.motor_on() && drive.disk != nullptr;
    activity.disk = drive.disk != nullptr;
    activity.steps = drive.steps_taken();
    activity.step_ms = kStepMilliseconds;
    out.push_back(activity);
  }
  return out;
}

bool Drives::light_on() const { return drives_[0].selected() || drives_[1].selected(); }

} // namespace vitrine::cores::compucolor
