// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "devices/storage/floppy/media/twiggy_disk.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// The first Lisa's 5.25" drive, Apple's FileWare or "Twiggy" (README.md). The computer moves its carriage by the four
// phases of a stepping motor, shifts the speed into it a bit at a time, and reads four switches. The carriage also
// works the clamp: driven past the last track, it lets the disk go.
class TwiggyDrive final : public IwmDrive {
public:
  // `clock`: what the times count, in hertz.
  explicit TwiggyDrive(std::uint32_t clock);

  // A disk put in, or (null) taken out by hand. The controller must be synchronised first.
  void insert(std::shared_ptr<TwiggyDisk> disk, std::uint64_t now);
  [[nodiscard]] const std::shared_ptr<TwiggyDisk>& disk() const { return disk_; }
  // Whether the drive has let its disk go since the last call.
  bool take_ejected();
  // The button beside the slot, which asks for the disk.
  void set_button(bool pressed) { button_ = pressed; }

  // The head: side 1's or side 0's.
  void set_side(int side) { side_ = side; }
  // The motor's line (MT). A bit of the speed is taken from PH0 as it rises, the lowest first.
  void set_motor(bool on, bool bit, std::uint64_t now);

  [[nodiscard]] bool enabled() const { return enabled_; }
  [[nodiscard]] bool motor_on() const { return motor_; }
  // The track under the carriage (TwiggyDisk::track_at tells each side's), or none past them.
  [[nodiscard]] int place() const;
  [[nodiscard]] std::uint32_t speed() const { return milli_rpm_; }
  // Head steps since power on, for the drive's sounds. Not state.
  [[nodiscard]] std::uint64_t steps_taken() const { return steps_taken_; }

  // ---- IwmDrive ----
  std::uint64_t next_flux(std::uint64_t time, std::uint64_t limit) override;
  void begin_write(std::uint64_t time) override;
  void write_cell(std::uint64_t time, bool flux) override;
  void end_write(std::uint64_t time) override;
  bool sense(std::uint64_t time) override;
  void set_phases(std::uint64_t time, std::uint8_t phases) override;
  void set_enabled(std::uint64_t time, bool enabled) override;

  // The drive's state. Its disk's written tracks are the disk's own (TwiggyDisk::sync_writes).
  void sync_state(emu::StateArchive& archive);

private:
  // An angle is a fraction of a revolution in 44 bits, with whole revolutions above it.
  static constexpr int kAngleBits = 44;
  static constexpr std::uint64_t kRevolution = std::uint64_t{1} << kAngleBits;

  void rebase(std::uint64_t now);
  void apply_speed(std::uint64_t now);
  [[nodiscard]] std::uint64_t angle_at(std::uint64_t time) const;
  [[nodiscard]] bool noise(std::uint32_t cell, std::uint64_t revolution) const;
  // Lets the carriage follow the phases as they have been, before they change.
  void move(std::uint64_t now);

  std::uint32_t clock_;
  std::uint64_t hold_;  // for how long the phases must stay for the motor to follow
  std::shared_ptr<TwiggyDisk> disk_;

  bool enabled_ = false;
  bool motor_ = false;
  bool ejected_ = false;
  bool button_ = false;
  bool writing_ = false;
  int side_ = 0;
  std::uint8_t phases_ = 0;
  std::uint64_t phases_time_ = 0;
  int position_;  // of the carriage, in half steps
  std::uint8_t speed_code_ = 0;
  std::uint32_t milli_rpm_ = 0;
  std::uint64_t angle_per_clock_ = 0;
  std::uint64_t base_time_ = 0;  // the angle was base_angle_ then
  std::uint64_t base_angle_ = 0;
  std::uint32_t write_position_ = 0;
  std::uint64_t steps_taken_ = 0;
};

} // namespace vitrine::devices
