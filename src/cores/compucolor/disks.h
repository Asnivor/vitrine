// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/floppy/formats/ccvf/ccvf.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::compucolor {

// A disk in the machine, with what it held when it went in.
struct Disk {
  devices::CcvfDisk contents;
  std::vector<std::uint8_t> original;
  bool written = false;
  bool write_protected = false;
};

// One of the drives. It has no electronics but the motor's and the head's: the CPU steps it by driving the windings of
// its motor, and the head reads and writes the serial line's level. The clock is the CPU's, of which a bit takes 26.
class Drive {
public:
  // `four_phase`: a stepper of four windings, two steps of it to a track; else three, and a step to a track.
  void set_four_phase(bool on) { four_phase_ = on; }

  // The port's lines: chosen or not, writing or reading, the windings (one bit each) and the serial line's level.
  void select(bool on, bool writing, int windings, std::int64_t now);
  void set_level(bool level, std::int64_t now);

  [[nodiscard]] bool selected() const { return selected_; }
  [[nodiscard]] bool writing() const { return selected_ && writing_; }
  [[nodiscard]] bool motor_on() const { return selected_ || clock_ < motor_off_; }
  [[nodiscard]] bool head_level() const { return head_level_; }
  [[nodiscard]] int track() const { return step_ / steps_per_track(); }
  [[nodiscard]] std::uint64_t steps_taken() const { return steps_taken_; }

  // Turns the disk to `now`. While it reads, `line(level, time)` hears each change of the signal under the head.
  template <class Line>
  void run_to(std::int64_t now, Line&& line);

  void sync_state(emu::StateArchive& archive);

  std::shared_ptr<Disk> disk;

private:
  static constexpr int kClocksPerBit = 26;
  static constexpr int kIdleBits = 10;

  [[nodiscard]] int steps_per_track() const { return four_phase_ ? 2 : 1; }
  void step(int windings);
  void pass_bit();

  bool four_phase_ = false;
  bool selected_ = false;
  bool writing_ = false;
  std::int64_t motor_off_ = 0; // when the motor stops, once the drive isn't selected
  int winding_ = 1;            // the last one driven alone; 0 is the fourth
  int step_ = 0;
  std::uint64_t steps_taken_ = 0;

  std::int64_t clock_ = 0;
  int phase_ = 0;            // clocks into the bit
  std::size_t position_ = 0; // the bit under the head
  bool line_level_ = true;   // what the machine sends
  bool head_level_ = true;   // what the head reads
  bool last_bit_ = true;
  int same_bits_ = 0; // since the signal changed
};

template <class Line>
void Drive::run_to(std::int64_t now, Line&& line) {
  if (!motor_on()) {
    clock_ = now;
    return;
  }
  while (clock_ + (kClocksPerBit - phase_) <= now) {
    clock_ += kClocksPerBit - phase_;
    phase_ = 0;
    const bool before = head_level_;
    pass_bit();
    if (selected_ && !writing_ && head_level_ != before) {
      line(head_level_, clock_);
    }
  }
  phase_ += static_cast<int>(now - clock_);
  clock_ = now;
}

// One drive's slot.
class DiskSlot final : public QueuedSlot<std::shared_ptr<Disk>> {
public:
  DiskSlot(emu::MediaSlot slot, Drive& drive) : QueuedSlot(std::move(slot)), drive_(drive) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  [[nodiscard]] std::optional<bool> write_protected() const override;
  bool set_write_protected(bool on) override;
  void sync_state(emu::StateArchive& archive);

private:
  void changed(bool restored) override;

  Drive& drive_;
};

// The drive in the machine and the one beside it.
class Drives final : public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr std::size_t kDrives = 2;

  explicit Drives(bool four_phase);
  Drives(const Drives&) = delete;
  Drives& operator=(const Drives&) = delete;

  void attach(SlotBay& bay);

  [[nodiscard]] compucolor::Drive& operator[](std::size_t index) { return drives_[index]; }
  // The one the machine talks to, or null.
  [[nodiscard]] compucolor::Drive* selected();
  void sync_state(emu::StateArchive& archive);

  // ---- emu::DriveActivity and emu::DriveLight ----
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

private:
  std::array<compucolor::Drive, kDrives> drives_;
  std::array<DiskSlot, kDrives> slots_;
};

} // namespace vitrine::cores::compucolor
