// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Nathan Woods, Olivier Galibert, Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/devices/imagedev/floppy.cpp (mac_floppy_device), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/floppy/drives/sony35/sony35.h"

namespace vitrine::devices {
namespace {

// The registers read through SENSE: CA2, CA1 and CA0 (PH2, PH1, PH0) and SEL above them.
enum SenseRegister : int {
  kDirection = 0x0,
  kStepping = 0x1,
  kMotorOff = 0x2,
  kDiskChanged = 0x3,
  kIndexLower = 0x4,
  kSuperDriveFitted = 0x5,
  kDoubleSided = 0x6,
  kDriveAbsent = 0x7,
  kNoDisk = 0x8,
  kWritable = 0x9,
  kNotTrackZero = 0xa,
  kTachometer = 0xb,
  kIndexUpper = 0xc,
  kMfmMode = 0xd,
  kNotReady = 0xe,
  kNewInterface = 0xf // a SuperDrive's: no high density disk
};

// The commands, taken as LSTRB (PH3) rises.
enum Command : int {
  kStepInwards = 0x0,
  kStep = 0x1,
  kStartMotor = 0x2,
  kStepOutwards = 0x4,
  kStopMotor = 0x6,
  kEject = 0x7,
  kMfmOn = 0x9,
  kClearChanged = 0xc,
  kGcrOn = 0xd
};

constexpr std::uint8_t kStrobe = 0x08;
constexpr std::uint32_t kZoneSpeed[] = {394000, 429000, 472000, 525000, 590000};
// What the 400K drive turns at with no speed signal to follow (its slowest).
constexpr std::uint32_t kUndrivenSpeed = 302500;
constexpr std::uint32_t kMilliMinute = 60000;
constexpr std::uint64_t kTachometerEdges = 120;  // sixty pulses a revolution
constexpr std::uint64_t kStartRevolutions = 2;   // until the drive says it is ready
// A run of more clear cells than this is not GCR: the head's amplifier turns itself up until it hears noise.
constexpr std::uint32_t kQuietCells = 3;
constexpr std::uint32_t kMfmQuietCells = 8;
// A SuperDrive gives MFM at one rate, 500 kbit/s, by turning a 720K disk twice as fast as other drives do.
constexpr std::uint32_t kHighDensitySpeed = 300000;
constexpr std::uint32_t kMfmSpeed = 600000;
constexpr std::uint64_t kIndexPart = 64; // the index pulse's part of a revolution

} // namespace

Sony35Drive::Sony35Drive(Model model, std::uint32_t clock) : model_(model), clock_(clock) {
  apply_speed(model == Model::k400K ? kUndrivenSpeed : kZoneSpeed[0], 0);
}

// ---- turning ----

std::uint64_t Sony35Drive::angle_at(std::uint64_t time) const {
  return motor_ ? base_angle_ + (time - base_time_) * angle_per_clock_ : base_angle_;
}

void Sony35Drive::rebase(std::uint64_t now) {
  base_angle_ = angle_at(now);
  base_time_ = now;
}

void Sony35Drive::apply_speed(std::uint32_t milli_rpm, std::uint64_t now) {
  rebase(now);
  milli_rpm_ = milli_rpm;
  angle_per_clock_ = kRevolution / kMilliMinute * milli_rpm / clock_;
}

void Sony35Drive::apply_zone(std::uint64_t now) {
  if (model_ != Model::k400K && own_speed() != milli_rpm_) {
    apply_speed(own_speed(), now);
  }
}

std::uint32_t Sony35Drive::own_speed() const {
  if (mfm_) {
    return disk_ != nullptr && !disk_->high_density() ? kMfmSpeed : kHighDensitySpeed;
  }
  return kZoneSpeed[SonyDisk::zone(cylinder_)];
}

void Sony35Drive::set_speed(std::uint32_t milli_rpm, std::uint64_t now) {
  if (model_ == Model::k400K && milli_rpm != milli_rpm_) {
    apply_speed(milli_rpm, now);
  }
}

// ---- the disk ----

void Sony35Drive::insert(std::shared_ptr<SonyDisk> disk, std::uint64_t now) {
  rebase(now);
  writing_ = false;
  disk_ = std::move(disk);
  changed_ = disk_ == nullptr;
  ejected_ = false;
  apply_zone(now);
}

bool Sony35Drive::take_ejected() {
  const bool result = ejected_;
  ejected_ = false;
  return result;
}

// ---- reading and writing ----

// Whether the amplifier hears a reversal in a cell that has none: a third of the cells, a different third each
// revolution. A function of the place alone (SplitMix64's finaliser), so a reader may ask again and a state needs
// nothing.
bool Sony35Drive::noise(std::uint32_t cell, std::uint64_t revolution) const {
  std::uint64_t value = (revolution << 24) + cell + (static_cast<std::uint64_t>(cylinder_) << 20) + 1;
  value *= 0x9e3779b97f4a7c15ull;
  value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
  value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
  return (value ^ (value >> 31)) % 3 == 0;
}

std::uint64_t Sony35Drive::next_flux(std::uint64_t time, std::uint64_t /*limit*/) {
  if (!enabled_ || !motor_ || !disk_ || writing_) {
    return kNever;
  }
  if (angle_at(time) >= kRevolution * 256) {
    rebase(time);  // well before the products below run out of bits
    base_angle_ %= kRevolution * 256;
  }
  const SonyDisk::Track& track = disk_->track(cylinder_, side());
  const std::uint64_t count = track.cell_count;
  const std::uint64_t angle = angle_at(time);
  std::uint64_t revolution = angle >> kAngleBits;
  auto cell = static_cast<std::uint32_t>(((angle & (kRevolution - 1)) * count) >> kAngleBits);

  // the clear cells just passed
  const std::uint32_t longest = disk_->kind() == SonyDisk::Kind::kGcr ? kQuietCells : kMfmQuietCells;
  std::uint32_t quiet = 0;
  for (std::uint32_t back = 1; back <= longest; ++back) {
    if (track.cell(static_cast<std::uint32_t>((cell + count - back) % count))) {
      break;
    }
    ++quiet;
  }
  for (;;) {
    const bool flux = track.cell(cell);
    if (flux || (quiet >= longest && noise(cell, revolution))) {
      // the reversal is in the middle of its cell
      const std::uint64_t place =
          (revolution << kAngleBits) + ((std::uint64_t{cell} * 2 + 1) << (kAngleBits - 1)) / count;
      // It is heard at the first whole clock after it, and by then the disk has turned a little further: so it is
      // that clock, not the angle, that says whether it is still to come.
      if (place + angle_per_clock_ > base_angle_) {
        const std::uint64_t heard =
            place <= base_angle_ ? base_time_
                                 : base_time_ + (place - base_angle_ + angle_per_clock_ - 1) / angle_per_clock_;
        if (heard >= time) {
          return heard;
        }
      }
    }
    quiet = flux ? 0 : quiet + 1;
    if (++cell == count) {
      cell = 0;
      ++revolution;
    }
  }
}

void Sony35Drive::begin_write(std::uint64_t time) {
  if (!enabled_ || !motor_ || !disk_ || disk_->write_protected) {
    return;
  }
  rebase(time);
  const SonyDisk::Track& track = disk_->track(cylinder_, side());
  write_position_ =
      static_cast<std::uint32_t>(((base_angle_ & (kRevolution - 1)) * track.cell_count) >> kAngleBits);
  writing_ = true;
  flux_seen_ = false;
}

// The cells go down one after another, whatever the ratio of the controller's cell to the track's: a cell is never
// lost or doubled, and the angle is put right as the gate closes.
void Sony35Drive::write_cell(std::uint64_t time, bool flux) {
  if (!writing_) {
    return;
  }
  if (disk_->high_density()) {
    if (flux) { // the controller's cells are two of the disk's
      write_flux(time);
    }
    return;
  }
  disk_->write_cell(cylinder_, side(), write_position_, flux);
  ++write_position_;
  if (write_position_ == disk_->track(cylinder_, side()).cell_count) {
    write_position_ = 0;
  }
}

// A reversal goes in the cell nearest to where it falls, counted from the write's first, so that the two clocks'
// difference is never more than half a cell off.
void Sony35Drive::write_flux(std::uint64_t time) {
  if (!writing_) {
    return;
  }
  const std::uint64_t count = disk_->track(cylinder_, side()).cell_count;
  if (!flux_seen_) {
    flux_seen_ = true;
    flux_angle_ = angle_at(time);
    flux_cell_ = ((flux_angle_ & (kRevolution - 1)) * count) >> kAngleBits;
    written_cells_ = 1;
    disk_->write_cell(cylinder_, side(), static_cast<std::uint32_t>(flux_cell_), true);
    return;
  }
  // From the reversal before, not the first: a controller's clock is never quite the disk's, and over a sector the
  // difference would make some intervals a cell longer. By whole revolutions and the rest, as the product would not fit.
  const std::uint64_t now = angle_at(time);
  const std::uint64_t angle = now - flux_angle_;
  flux_angle_ = now;
  const std::uint64_t cell = written_cells_ - 1 + (angle >> kAngleBits) * count +
                             (((angle & (kRevolution - 1)) * count + kRevolution / 2) >> kAngleBits);
  clear_to(cell);
  disk_->write_cell(cylinder_, side(), static_cast<std::uint32_t>((flux_cell_ + cell) % count), true);
  written_cells_ = cell + 1;
}

void Sony35Drive::clear_to(std::uint64_t cell) {
  const std::uint64_t count = disk_->track(cylinder_, side()).cell_count;
  for (; written_cells_ < cell; ++written_cells_) {
    disk_->write_cell(cylinder_, side(), static_cast<std::uint32_t>((flux_cell_ + written_cells_) % count), false);
  }
}

void Sony35Drive::end_write(std::uint64_t time) {
  if (!writing_) {
    return;
  }
  if (flux_seen_) {
    writing_ = false;
    rebase(time);
    disk_->end_write();
    return;
  }
  writing_ = false;
  rebase(time);
  const std::uint64_t count = disk_->track(cylinder_, side()).cell_count;
  base_angle_ = (base_angle_ & ~(kRevolution - 1)) + (std::uint64_t{write_position_} << kAngleBits) / count;
  disk_->end_write();
}

// ---- the registers ----

bool Sony35Drive::sense(std::uint64_t time) {
  if (!enabled_) {
    return true;  // the line is pulled up
  }
  const int reg = (phases_ & 7) | (select_ ? 8 : 0);
  switch (reg) {
  case kDirection:
    return outwards_;
  case kStepping:
    return true;  // a step is over at once: the ROM waits for the head to settle by itself
  case kMotorOff:
    return !motor_;
  case kDiskChanged:
    return changed_;
  case kDoubleSided:
    return model_ != Model::k400K;
  case kDriveAbsent:
    return false;
  case kNoDisk:
    return disk_ == nullptr;
  case kWritable:
    return disk_ != nullptr && !disk_->write_protected;
  case kNotTrackZero:
    return cylinder_ != 0;
  case kTachometer:
    return motor_ && disk_ != nullptr &&
           ((((angle_at(time) & (kRevolution - 1)) * kTachometerEdges) >> kAngleBits) & 1) == 0;
  case kNotReady:
    return model_ != Model::k400K && (!motor_ || time < ready_time_);
  case kNewInterface:
    return model_ == Model::k800K || (model_ == Model::kSuperDrive && disk_ != nullptr && !disk_->high_density());
  case kIndexLower:
  case kIndexUpper:
    return model_ == Model::kSuperDrive &&
           (!motor_ || disk_ == nullptr || (angle_at(time) & (kRevolution - 1)) >= kRevolution / kIndexPart);
  case kSuperDriveFitted:
    return model_ == Model::kSuperDrive;
  case kMfmMode:
    return mfm_;
  default:
    return false;
  }
}

void Sony35Drive::set_phases(std::uint64_t time, std::uint8_t phases) {
  const bool strobe = (phases & kStrobe) != 0 && (phases_ & kStrobe) == 0;
  phases_ = phases;
  if (strobe && enabled_) {
    command((phases & 7) | (select_ ? 8 : 0), time);
  }
}

void Sony35Drive::set_enabled(std::uint64_t /*time*/, bool enabled) { enabled_ = enabled; }

void Sony35Drive::command(int reg, std::uint64_t now) {
  switch (reg) {
  case kStepInwards:
    outwards_ = false;
    break;
  case kStepOutwards:
    outwards_ = true;
    break;
  case kStep: {
    const int target = cylinder_ + (outwards_ ? -1 : 1);
    if (target >= 0 && target < SonyDisk::kCylinders) {
      cylinder_ = target;
      ++steps_taken_;
      apply_zone(now);
    }
    break;
  }
  case kStartMotor:
    if (!motor_) {
      rebase(now);
      motor_ = true;
      ready_time_ = now + kStartRevolutions * kRevolution / angle_per_clock_;
    }
    break;
  case kStopMotor:
    rebase(now);
    motor_ = false;
    break;
  case kEject:
    if (disk_) {
      writing_ = false;
      rebase(now);
      disk_ = nullptr;
      changed_ = true;
      ejected_ = true;
    }
    break;
  case kClearChanged:
    changed_ = false;
    break;
  case kMfmOn:
  case kGcrOn:
    if (model_ == Model::kSuperDrive) {
      mfm_ = reg == kMfmOn;
      apply_zone(now);
    }
    break;
  default:
    break;
  }
}

void Sony35Drive::sync_state(emu::StateArchive& archive) {
  archive.section("Sony35Drive", 1, [&] {
    archive.sync("Enabled", enabled_);
    archive.sync("Select", select_);
    archive.sync("Motor", motor_);
    archive.sync("Outwards", outwards_);
    archive.sync("Changed", changed_);
    archive.sync("Ejected", ejected_);
    archive.sync("Writing", writing_);
    archive.sync("Phases", phases_);
    archive.sync("Cylinder", cylinder_);
    archive.sync("Speed", milli_rpm_);
    archive.sync("BaseTime", base_time_);
    archive.sync("BaseAngle", base_angle_);
    archive.sync("ReadyTime", ready_time_);
    archive.sync("WritePosition", write_position_);
  });
  if (model_ == Model::kSuperDrive) {
    archive.section("SuperDrive", 1, [&] {
      archive.sync("Mfm", mfm_);
      archive.sync("FluxSeen", flux_seen_);
      archive.sync("FluxAngle", flux_angle_);
      archive.sync("FluxCell", flux_cell_);
      archive.sync("WrittenCells", written_cells_);
    });
  }
  if (archive.is_reading()) {
    angle_per_clock_ = kRevolution / kMilliMinute * milli_rpm_ / clock_;
  }
}

} // namespace vitrine::devices
