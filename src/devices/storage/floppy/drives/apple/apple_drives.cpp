// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, Olivier Galibert, Miodrag Milanovic
// Derived from: MAME src/devices/imagedev/floppy.cpp (mac_floppy_device: the 3.5-inch drive's registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/drives/apple/apple_drives.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

void write_cell(apple_disk::Image& image, CellHead& head, unsigned index, bool& writing, std::uint64_t time,
                bool transition) {
  const apple_disk::Track* track = image.track(index);
  if (track == nullptr || track->cells == 0) {
    return;
  }
  const std::uint32_t cell = writing ? head.next_write_cell(*track, image.bit_time(), time)
                                     : head.begin_write(*track, image.bit_time(), time);
  writing = true;
  image.write(index, cell, transition);
}

} // namespace

// ---- 5.25" ----

void AppleDrive525::set_image(apple_disk::Image* image, std::uint64_t time) {
  image_ = image;
  head_.start(time);
}

void AppleDrive525::set_enabled(bool enabled, std::uint64_t time) {
  if (enabled && !enabled_) {
    head_.start(time);
  }
  enabled_ = enabled;
}

// The rotor settles over the one energised magnet, or half way between two neighbours. Two quarter tracks (one phase) is
// as far as a magnet pulls it.
void AppleDrive525::set_phases(std::uint8_t phases) {
  const std::uint8_t previous = phases_;
  phases_ = phases & 15;
  if (!enabled_ || phases_ == previous) {
    return;
  }
  for (unsigned phase = 0; phase < 4; ++phase) {
    const unsigned single = 1u << phase;
    const unsigned pair = single | (1u << ((phase + 1) & 3));
    if (phases_ != single && phases_ != pair) {
      continue;
    }
    const int target = static_cast<int>(phase * 2) + (phases_ == pair ? 1 : 0);
    const int here = static_cast<int>(quarter_track_);
    const int distance = ((target - here + 4) & 7) - 4;
    if (distance != 0 && distance >= -2 && distance <= 2) {
      ++steps_;
      quarter_track_ = static_cast<unsigned>(std::clamp(here + distance, 0, 159));
    }
    return;
  }
}

bool AppleDrive525::next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t& at) {
  if (image_ == nullptr || !enabled_) {
    return false;
  }
  return head_.next_flux(image_->track(quarter_track_), image_->bit_time(), from, to, at);
}

void AppleDrive525::write_bit(std::uint64_t time, bool transition) {
  if (image_ != nullptr && enabled_ && !image_->write_protected()) {
    write_cell(*image_, head_, quarter_track_, writing_, time, transition);
  }
}

void AppleDrive525::sync_state(emu::StateArchive& archive) {
  archive.section("AppleDrive525", 1, [&] {
    head_.sync_state(archive);
    archive.sync("QuarterTrack", quarter_track_);
    archive.sync("Phases", phases_);
    archive.sync("Enabled", enabled_);
    archive.sync("Writing", writing_);
    archive.sync("Steps", steps_);
    if (archive.is_reading() && quarter_track_ > 159) {
      throw emu::StateError("5.25-inch drive head out of range");
    }
  });
}

// ---- 3.5" ----

void AppleDrive35::set_image(apple_disk::Image* image, std::uint64_t time) {
  if (image_ != image) {
    disk_changed_ = true;
  }
  image_ = image;
  head_.start(time);
}

bool AppleDrive35::set_phases(std::uint8_t phases, std::uint64_t time) {
  const bool strobe = (phases & 8) != 0 && (phases_ & 8) == 0;
  phases_ = phases & 15;
  if (!strobe) {
    return false;
  }
  switch (register_address()) {
  case 0x0: // the next steps go in
    outward_ = false;
    break;
  case 0x4: // or out
    outward_ = true;
    break;
  case 0x1: // one step
    if (outward_ && cylinder_ > 0) {
      --cylinder_;
      ++steps_;
    } else if (!outward_ && cylinder_ < kLastCylinder) {
      ++cylinder_;
      ++steps_;
    }
    break;
  case 0x2:
    if (!motor_on_) {
      motor_on_ = true;
      motor_started_ = time;
      head_.start(time);
    }
    break;
  case 0x6:
    motor_on_ = false;
    break;
  case 0x7: // eject
    if (image_ != nullptr) {
      image_ = nullptr;
      motor_on_ = false;
      disk_changed_ = true;
      return true;
    }
    break;
  case 0xC: // clear the disk-changed flag
    disk_changed_ = false;
    break;
  default: // the SuperDrive's MFM and GCR modes, which this drive lacks
    break;
  }
  return false;
}

bool AppleDrive35::sense(std::uint64_t time) {
  switch (register_address()) {
  case 0x0:
    return outward_;
  case 0x1: // stepping: a step is over at once
    return true;
  case 0x2:
    return !motor_on_;
  case 0x3:
    return disk_changed_;
  case 0x4: // the heads' read data, which only a SuperDrive shows usefully
  case 0xC:
    return false;
  case 0x5: // a SuperDrive?
    return false;
  case 0x6: // double-sided
    return true;
  case 0x7: // no drive?
    return false;
  case 0x8: // no disk?
    return image_ == nullptr;
  case 0x9:
    return image_ != nullptr && !image_->write_protected();
  case 0xA:
    return cylinder_ != 0;
  case 0xB: { // the tachometer: 60 pulses a turn
    if (image_ == nullptr || !motor_on_) {
      return false;
    }
    const std::uint32_t position = head_.position(image_->track(track_index()), image_->bit_time(), time);
    return ((position * 120) >> 16) % 2 == 0;
  }
  case 0xE: // not ready
    return !motor_on_ || image_ == nullptr || time - motor_started_ < kSpinUp;
  case 0xF: // the 800K drive, as against the 400K one
    return true;
  default:
    return false;
  }
}

bool AppleDrive35::next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t& at) {
  if (image_ == nullptr || !motor_on_) {
    return false;
  }
  return head_.next_flux(image_->track(track_index()), image_->bit_time(), from, to, at);
}

void AppleDrive35::write_bit(std::uint64_t time, bool transition) {
  if (image_ != nullptr && motor_on_ && !image_->write_protected()) {
    write_cell(*image_, head_, track_index(), writing_, time, transition);
  }
}

void AppleDrive35::sync_state(emu::StateArchive& archive) {
  archive.section("AppleDrive35", 1, [&] {
    head_.sync_state(archive);
    archive.sync("MotorStarted", motor_started_);
    archive.sync("Steps", steps_);
    archive.sync("Cylinder", cylinder_);
    archive.sync("Phases", phases_);
    archive.sync("HeadSelect", head_select_);
    archive.sync("Outward", outward_);
    archive.sync("MotorOn", motor_on_);
    archive.sync("DiskChanged", disk_changed_);
    archive.sync("Writing", writing_);
    if (archive.is_reading() && cylinder_ > kLastCylinder) {
      throw emu::StateError("3.5-inch drive head out of range");
    }
  });
}

} // namespace vitrine::devices
