// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, Olivier Galibert, Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/devices/imagedev/floppy.cpp (mac_floppy_device: the 3.5-inch drive's registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/apple/cell_head.h"
#include "devices/storage/floppy/formats/apple/apple_disk.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Apple's 5.25" drive (Disk II, UniDisk 5.25, AppleDisk 5.25): four stepper phases the computer drives directly, and a
// motor that turns while the drive is enabled. The controller keeps the enable line down for its own motor delay.
class AppleDrive525 {
public:
  void set_image(apple_disk::Image* image, std::uint64_t time);
  [[nodiscard]] apple_disk::Image* image() const { return image_; }

  void set_enabled(bool enabled, std::uint64_t time);
  void set_phases(std::uint8_t phases);
  // The write-protect line. It also reads high while phase 1 is on, which is how firmware finds out that a drive is there
  // (MAME floppy.cpp, wpt_r); ROM 03 waits for it for ever. The drive doesn't write then either: the same phases enable
  // the SmartPort bus, and the packets the firmware sends on it would otherwise land on the disk.
  [[nodiscard]] bool write_protected() const {
    return image_ == nullptr || image_->write_protected() || (phases_ & 2) != 0;
  }

  bool next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t& at);
  void write_bit(std::uint64_t time, bool transition);
  void end_write() { writing_ = false; }

  [[nodiscard]] bool turning() const { return enabled_; }
  [[nodiscard]] unsigned quarter_track() const { return quarter_track_; }
  [[nodiscard]] std::uint64_t steps() const { return steps_; }
  void sync_state(emu::StateArchive& archive);

private:
  apple_disk::Image* image_ = nullptr;
  CellHead head_;
  unsigned quarter_track_ = 0;
  std::uint8_t phases_ = 0;
  bool enabled_ = false;
  bool writing_ = false;
  std::uint64_t steps_ = 0;
};

// Apple's 3.5" 800K drive (Sony MFD-51W): the phases and the head-select line address sixteen status bits on the sense
// line, and phase 3's rise turns the same address into a command. It keeps its motor on by itself.
class AppleDrive35 {
public:
  void set_image(apple_disk::Image* image, std::uint64_t time);
  [[nodiscard]] apple_disk::Image* image() const { return image_; }

  void set_head_select(bool selected) { head_select_ = selected; }
  // The lines as they are when the drive is selected: it addresses its registers with them, but makes no command of
  // them.
  void follow_phases(std::uint8_t phases) { phases_ = phases & 15; }
  // True if the command was to eject the disk: it is out from now on, and the machine lets go of the image.
  bool set_phases(std::uint8_t phases, std::uint64_t time);
  [[nodiscard]] bool sense(std::uint64_t time);

  bool next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t& at);
  void write_bit(std::uint64_t time, bool transition);
  void end_write() { writing_ = false; }

  [[nodiscard]] bool turning() const { return motor_on_; }
  [[nodiscard]] unsigned cylinder() const { return cylinder_; }
  [[nodiscard]] unsigned side() const { return head_select_ ? 1u : 0u; }
  [[nodiscard]] std::uint64_t steps() const { return steps_; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kLastCylinder = 79;
  // From the motor's start until the ready line goes low: about two turns.
  static constexpr std::uint64_t kSpinUp = 14'318'182ull * 3 / 10;

  [[nodiscard]] unsigned track_index() const { return cylinder_ * 2 + side(); }
  [[nodiscard]] unsigned register_address() const { return (phases_ & 7u) | (head_select_ ? 8u : 0u); }

  apple_disk::Image* image_ = nullptr;
  CellHead head_;
  std::uint64_t motor_started_ = 0;
  std::uint64_t steps_ = 0;
  unsigned cylinder_ = 0;
  std::uint8_t phases_ = 0;
  bool head_select_ = false;
  bool outward_ = false; // the step direction: towards cylinder 0
  bool motor_on_ = false;
  bool disk_changed_ = true;
  bool writing_ = false;
};

} // namespace vitrine::devices
