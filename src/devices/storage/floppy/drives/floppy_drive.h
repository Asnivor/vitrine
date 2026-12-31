// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// A drive mechanism's characteristics.
struct FloppyDriveProfile {
  int cylinders = 0;          // nominal reach; 0 = unspecified
  int sides = 2;              // heads
  int rpm = 300;
  int spin_up_ms = 1000;      // motor on to at-speed
  int track_to_track_ms = 0;  // fastest step (0 = no floor)
  int settle_ms = 0;          // after the last step
  int last_cylinder = 0;      // where the head meets its stop; 0 = never

  static const FloppyDriveProfile kGeneric;
  // The 3" drives of the Spectrum +3 and the CPC (Matsushita EME-150 / EME-156): single-sided,
  // 40 tracks, 12 ms a step.
  static const FloppyDriveProfile kEme150;
  // A 3.5" double-sided 80-track drive.
  static const FloppyDriveProfile kFloppy35;
  // The PC's 360K drive: 5.25", double-sided, 40 tracks. The AT's BIOS tells it from a 1.2M one by its stop.
  static const FloppyDriveProfile kFloppy525Pc360;
  // A 5.25" double-sided 80-track drive (the BBC Micro's: 40-track discs read in it too, as an image's
  // tracks are where the drive steps to).
  static const FloppyDriveProfile kFloppy525;
  // A Japanese 1.2 MB drive (2HD, 77 to 80 tracks): 500 kbit/s at 360 rpm, 3 ms a step.
  static const FloppyDriveProfile kFloppy2Hd;
};

// A floppy drive: motor, head position and rotation, holding a FluxDisk.
class FloppyDrive {
public:
  explicit FloppyDrive(FloppyDriveProfile profile = FloppyDriveProfile::kGeneric) : profile_(profile) {}

  [[nodiscard]] const FloppyDriveProfile& profile() const { return profile_; }
  void set_profile(const FloppyDriveProfile& p) {
    profile_ = p;
    cycles_per_rev_ = 0;  // re-derive the timing on the next clock
  }

  // The disk in the drive (none = empty).
  std::shared_ptr<FluxDisk> disk;
  // How many steps of the head there are from one of the disk's tracks to the next: 2 for a disk of 40 tracks in a
  // drive of 80, whose head finds nothing in between. The machine sets it with the disk.
  int steps_per_track = 1;
  // How many tracks the head moves for a step pulse of the controller's: 2 where the board makes two of each, so that
  // programs for drives of 40 tracks find their disks in one of 80.
  int tracks_per_pulse = 1;

  bool motor_on = false;
  // Tracks the head has moved, ever: for drive sounds. Not machine state (savestates leave it be).
  std::uint64_t steps_taken = 0;
  [[nodiscard]] int current_cylinder() const { return cylinder_; }
  [[nodiscard]] bool write_protected() const { return disk && disk->write_protected; }
  [[nodiscard]] bool track0() const { return cylinder_ == 0; }
  [[nodiscard]] bool ready() const { return disk && motor_on && disk->cylinders() > 0; }
  [[nodiscard]] int side_count() const { return disk ? disk->sides() : 0; }
  [[nodiscard]] int track_to_track_ms() const { return profile_.track_to_track_ms; }
  [[nodiscard]] int settle_ms() const { return profile_.settle_ms; }

  [[nodiscard]] bool at_speed() const { return cycles_spin_up_ > 0 && spin_up_ >= cycles_spin_up_; }
  [[nodiscard]] bool index() const { return at_speed() && rotation_ < index_window_; }
  [[nodiscard]] int rotation_cycles() const { return rotation_; }
  [[nodiscard]] int cycles_per_revolution();

  void configure_timing(std::int64_t cpu_clock_hz);
  void clock(int cpu_cycles) {
    if (motor_on && cycles_per_rev_ != 0 && spin_up_ >= cycles_spin_up_ && rotation_ + cpu_cycles < cycles_per_rev_) {
      rotation_ += cpu_cycles; // at speed, and not yet round
    } else {
      clock_slow(cpu_cycles);
    }
  }
  // Its motor is off, and clock() would change nothing.
  [[nodiscard]] bool at_rest() const { return !motor_on && spin_up_ == 0 && cycles_per_rev_ != 0; }

  // The head can go a little past the nominal cylinder count (disks are often formatted to 42
  // tracks on a 40-track 3" drive), so stepping in is not clamped, unless the profile has a stop.
  void step(bool toward_higher_cylinder) {
    for (int i = 0; i < tracks_per_pulse; ++i) {
      step_once(toward_higher_cylinder);
    }
  }
  void step_once(bool toward_higher_cylinder) {
    if (toward_higher_cylinder) {
      if (profile_.last_cylinder > 0 && cylinder_ >= profile_.last_cylinder) {
        return;
      }
      ++cylinder_;
      ++steps_taken;
    } else if (cylinder_ > 0) {
      --cylinder_;
      ++steps_taken;
    }
  }
  void seek_to(int cylinder) {
    const int target = cylinder < 0 ? 0 : cylinder;
    steps_taken += static_cast<std::uint64_t>(target > cylinder_ ? target - cylinder_ : cylinder_ - target);
    cylinder_ = target;
  }

  // A single-sided drive has one head and ignores side select, so side 1 reads side 0.
  [[nodiscard]] FluxDisk::Track current_track(int side) const {
    return disk && cylinder_ % steps_per_track == 0 ? disk->track(cylinder_ / steps_per_track, head(side)) : nullptr;
  }
  void write_track(int side, FluxDisk::Track track) {
    if (disk && cylinder_ % steps_per_track == 0) {
      disk->write_track(cylinder_ / steps_per_track, head(side), std::move(track));
    }
  }

  // Goes on as `other` is now: its motor, speed, head and turn, but not its disk. For one drive that two controllers
  // with clocks of their own share, each with a FloppyDrive of its own.
  void continue_from(const FloppyDrive& other);

  void sync_state(emu::StateArchive& ar);

private:
  void clock_slow(int cpu_cycles);
  [[nodiscard]] int head(int side) const { return profile_.sides == 1 ? 0 : side; }

  FloppyDriveProfile profile_;
  int cylinder_ = 0;
  std::int64_t cpu_hz_ = 3'546'900;
  int cycles_per_rev_ = 0;
  int cycles_spin_up_ = 0;
  int index_window_ = 0;
  int rotation_ = 0;  // position within a revolution, in CPU cycles
  int spin_up_ = 0;   // spin-up so far, in CPU cycles
};

} // namespace vitrine::devices
