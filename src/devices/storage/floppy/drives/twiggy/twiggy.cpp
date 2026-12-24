// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/drives/twiggy/twiggy.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kPhase0 = 0x01;
constexpr int kAllPhases = 0x0f;

// The carriage, in half steps of its motor: a track is eight steps. The places come from what the controller's
// program expects of the switches.
constexpr int kHalfStepsPerTrack = 16;
constexpr int kCycle = 8;           // half steps in a round of the four phases
constexpr int kHomeSwitch = 28;     // closed below it: the program steps in until it opens, and calls that track 0
constexpr int kReleased = 800;      // the clamp opens here, well beyond the last track
constexpr int kLastPosition = 960;  // the end of the rails
constexpr int kStart = 32;
// The program pulses PH0 for some microseconds as it reads a switch or sends the speed, and the carriage must not
// follow. A step takes two milliseconds or more.
constexpr std::uint32_t kHoldPerSecond = 20'000;

// The speed goes by the code in a straight line: DC is the outer tracks' 217 rpm, 38 the inner ones' 318.
constexpr int kSlowestCode = 0xdc;
constexpr int kSlowestSpeed = 217'187;
constexpr int kSpeedPerCode = 618;

constexpr std::uint32_t kMilliMinute = 60'000;
// A run of more clear cells than this is not GCR: the head's amplifier turns itself up until it hears noise.
constexpr std::uint32_t kQuietCells = 3;

} // namespace

TwiggyDrive::TwiggyDrive(std::uint32_t clock) : clock_(clock), hold_(clock / kHoldPerSecond), position_(kStart) {
  apply_speed(0);
}

int TwiggyDrive::place() const {
  return std::clamp((position_ - kHalfStepsPerTrack / 2) / kHalfStepsPerTrack, 0, TwiggyDisk::kPlaces - 1);
}

// ---- turning ----

std::uint64_t TwiggyDrive::angle_at(std::uint64_t time) const {
  return motor_ ? base_angle_ + (time - base_time_) * angle_per_clock_ : base_angle_;
}

void TwiggyDrive::rebase(std::uint64_t now) {
  base_angle_ = angle_at(now);
  base_time_ = now;
}

void TwiggyDrive::apply_speed(std::uint64_t now) {
  rebase(now);
  milli_rpm_ = static_cast<std::uint32_t>(kSlowestSpeed + (kSlowestCode - speed_code_) * kSpeedPerCode);
  angle_per_clock_ = kRevolution / kMilliMinute * milli_rpm_ / clock_;
}

void TwiggyDrive::set_motor(bool on, bool bit, std::uint64_t now) {
  if (on == motor_) {
    return;
  }
  rebase(now);
  motor_ = on;
  if (on) {
    speed_code_ = static_cast<std::uint8_t>((speed_code_ >> 1) | (bit ? 0x80 : 0x00));
    apply_speed(now);
  }
}

// ---- the disk ----

void TwiggyDrive::insert(std::shared_ptr<TwiggyDisk> disk, std::uint64_t now) {
  rebase(now);
  writing_ = false;
  disk_ = std::move(disk);
  ejected_ = false;
}

bool TwiggyDrive::take_ejected() {
  const bool result = ejected_;
  ejected_ = false;
  return result;
}

// ---- the carriage ----

void TwiggyDrive::set_phases(std::uint64_t time, std::uint8_t phases) {
  if (phases != phases_) {
    move(time);
    phases_ = phases;
    phases_time_ = time;
  }
}

void TwiggyDrive::set_enabled(std::uint64_t time, bool enabled) {
  if (enabled != enabled_) {
    move(time);
    enabled_ = enabled;
    phases_time_ = time;
  }
}

// The motor rests at the phase that is on, or half way between two or in the middle of three. It goes to the nearest
// such place, and stays where two pull equally.
void TwiggyDrive::move(std::uint64_t now) {
  const int phases = phases_ & kAllPhases;
  if (!enabled_ || phases == 0 || now - phases_time_ < hold_) {
    return;
  }
  phases_time_ = now;
  int pull_across = 0;  // phases 0 and 2 are opposite, and so are 1 and 3
  int pull_along = 0;
  pull_across += (phases & 1) != 0 ? 1 : 0;
  pull_across -= (phases & 4) != 0 ? 1 : 0;
  pull_along += (phases & 2) != 0 ? 1 : 0;
  pull_along -= (phases & 8) != 0 ? 1 : 0;
  if (pull_across == 0 && pull_along == 0) {
    return;
  }
  // by the direction of the pull, in half steps
  constexpr int kRest[3][3] = {{5, 4, 3}, {6, 0, 2}, {7, 0, 1}};
  const int rest = kRest[pull_across + 1][pull_along + 1];
  const int distance = (rest - position_ % kCycle + kCycle) % kCycle;
  if (distance == 0 || distance == kCycle / 2) {
    return;
  }
  const int target = position_ + (distance < kCycle / 2 ? distance : distance - kCycle);
  if (target < 0 || target > kLastPosition) {
    return;
  }
  const bool outwards = target > position_;
  if (target / 2 != position_ / 2) {
    ++steps_taken_;
  }
  position_ = target;
  if (outwards && position_ >= kReleased && disk_ != nullptr) {
    writing_ = false;
    disk_ = nullptr;
    ejected_ = true;
  }
}

// ---- the switches ----

bool TwiggyDrive::sense(std::uint64_t time) {
  if (!enabled_) {
    return false;
  }
  move(time);
  const bool upper = (phases_ & kPhase0) != 0;
  if (side_ != 0) {
    return upper ? disk_ != nullptr : button_;
  }
  return upper ? position_ < kHomeSwitch : disk_ != nullptr && disk_->write_protected;
}

// ---- reading and writing ----

// Whether the amplifier hears a reversal in a cell that has none: a third of the cells, a different third each
// revolution. A function of the place alone (SplitMix64's finaliser), so a reader may ask again and a state needs
// nothing.
bool TwiggyDrive::noise(std::uint32_t cell, std::uint64_t revolution) const {
  std::uint64_t value = (revolution << 24) + cell + (static_cast<std::uint64_t>(place()) << 20) + 1;
  value *= 0x9e3779b97f4a7c15ull;
  value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
  value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
  return (value ^ (value >> 31)) % 3 == 0;
}

std::uint64_t TwiggyDrive::next_flux(std::uint64_t time, std::uint64_t /*limit*/) {
  if (!enabled_ || !motor_ || !disk_ || writing_) {
    return kNever;
  }
  move(time);
  if (!disk_) {
    return kNever;
  }
  if (angle_at(time) >= kRevolution * 256) {
    rebase(time);  // well before the products below run out of bits
    base_angle_ %= kRevolution * 256;
  }
  const TwiggyDisk::Track& track = disk_->track(place(), side_);
  const std::uint64_t count = track.cell_count;
  const std::uint64_t angle = angle_at(time);
  std::uint64_t revolution = angle >> kAngleBits;
  auto cell = static_cast<std::uint32_t>(((angle & (kRevolution - 1)) * count) >> kAngleBits);

  // the clear cells just passed
  std::uint32_t quiet = 0;
  for (std::uint32_t back = 1; back <= kQuietCells; ++back) {
    if (track.cell(static_cast<std::uint32_t>((cell + count - back) % count))) {
      break;
    }
    ++quiet;
  }
  for (;;) {
    const bool flux = track.cell(cell);
    if (flux || (quiet >= kQuietCells && noise(cell, revolution))) {
      // the reversal is in the middle of its cell, and heard at the first whole clock after it
      const std::uint64_t reversal =
          (revolution << kAngleBits) + ((std::uint64_t{cell} * 2 + 1) << (kAngleBits - 1)) / count;
      if (reversal + angle_per_clock_ > base_angle_) {
        const std::uint64_t heard =
            reversal <= base_angle_
                ? base_time_
                : base_time_ + (reversal - base_angle_ + angle_per_clock_ - 1) / angle_per_clock_;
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

void TwiggyDrive::begin_write(std::uint64_t time) {
  if (!enabled_ || !motor_) {
    return;
  }
  move(time);
  if (!disk_ || disk_->write_protected) {
    return;
  }
  rebase(time);
  const std::uint64_t count = disk_->track(place(), side_).cell_count;
  write_position_ = static_cast<std::uint32_t>(((base_angle_ & (kRevolution - 1)) * count) >> kAngleBits);
  writing_ = true;
}

// The cells go down one after another, whatever the ratio of the controller's cell to the track's: a cell is never
// lost or doubled, and the angle is put right as the gate closes.
void TwiggyDrive::write_cell(std::uint64_t /*time*/, bool flux) {
  if (!writing_) {
    return;
  }
  disk_->write_cell(place(), side_, write_position_, flux);
  ++write_position_;
  if (write_position_ == disk_->track(place(), side_).cell_count) {
    write_position_ = 0;
  }
}

void TwiggyDrive::end_write(std::uint64_t time) {
  if (!writing_) {
    return;
  }
  writing_ = false;
  rebase(time);
  const std::uint64_t count = disk_->track(place(), side_).cell_count;
  base_angle_ = (base_angle_ & ~(kRevolution - 1)) + (std::uint64_t{write_position_} << kAngleBits) / count;
}

void TwiggyDrive::sync_state(emu::StateArchive& archive) {
  archive.section("TwiggyDrive", 1, [&] {
    archive.sync("Enabled", enabled_);
    archive.sync("Motor", motor_);
    archive.sync("Ejected", ejected_);
    archive.sync("Button", button_);
    archive.sync("Writing", writing_);
    archive.sync("Side", side_);
    archive.sync("Phases", phases_);
    archive.sync("PhasesTime", phases_time_);
    archive.sync("Position", position_);
    archive.sync("SpeedCode", speed_code_);
    archive.sync("BaseTime", base_time_);
    archive.sync("BaseAngle", base_angle_);
    archive.sync("WritePosition", write_position_);
  });
  if (archive.is_reading()) {
    milli_rpm_ = static_cast<std::uint32_t>(kSlowestSpeed + (kSlowestCode - speed_code_) * kSpeedPerCode);
    angle_per_clock_ = kRevolution / kMilliMinute * milli_rpm_ / clock_;
  }
}

} // namespace vitrine::devices
