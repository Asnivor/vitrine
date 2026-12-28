// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Nathan Woods, Olivier Galibert, Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/devices/imagedev/floppy.cpp (mac_floppy_device), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "devices/storage/floppy/media/sony_disk.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// Apple's 3.5" drives with a Sony mechanism (README.md): the 400K one of the first Macintoshes (OA-D34V), whose speed
// the computer sets, and the 800K one (MP-F51W), which sets its own by the cylinder; and the SuperDrive (MP-F75W), an 800K one that turns
// steadily too, for MFM disks of 720K and 1.44 MB. The computer talks to them
// through sixteen one-bit registers, addressed by three of the IWM's phase lines and a head select line.
class Sony35Drive final : public IwmDrive {
public:
  enum class Model : std::uint8_t { k400K, k800K, kSuperDrive };

  // `clock`: what the times count, in hertz.
  Sony35Drive(Model model, std::uint32_t clock);

  [[nodiscard]] Model model() const { return model_; }

  // A disk put in, or (null) taken out by hand. The controller must be synchronised first.
  void insert(std::shared_ptr<SonyDisk> disk, std::uint64_t now);
  [[nodiscard]] const std::shared_ptr<SonyDisk>& disk() const { return disk_; }
  // Whether the drive has let its disk go since the last call (the computer's eject command).
  bool take_ejected();

  // The head select line (SEL): the side, and the fourth address line of the registers.
  void set_select(bool high) { select_ = high; }
  // The 400K drive's speed, in thousandths of a revolution a minute. An 800K drive ignores it.
  void set_speed(std::uint32_t milli_rpm, std::uint64_t now);

  [[nodiscard]] bool motor_on() const { return motor_; }
  [[nodiscard]] int cylinder() const { return cylinder_; }
  [[nodiscard]] std::uint32_t speed() const { return milli_rpm_; }
  // Head steps since power on, for the drive's sounds. Not state.
  [[nodiscard]] std::uint64_t steps_taken() const { return steps_taken_; }

  // ---- IwmDrive ----
  std::uint64_t next_flux(std::uint64_t time, std::uint64_t limit) override;
  void begin_write(std::uint64_t time) override;
  void write_cell(std::uint64_t time, bool flux) override;
  void write_flux(std::uint64_t time) override;
  void end_write(std::uint64_t time) override;
  bool sense(std::uint64_t time) override;
  void set_phases(std::uint64_t time, std::uint8_t phases) override;
  void set_enabled(std::uint64_t time, bool enabled) override;

  // The drive's state. Its disk's written tracks are the disk's own (SonyDisk::sync_writes).
  void sync_state(emu::StateArchive& archive);

private:
  // An angle is a fraction of a revolution in 44 bits, with whole revolutions above it.
  static constexpr int kAngleBits = 44;
  static constexpr std::uint64_t kRevolution = std::uint64_t{1} << kAngleBits;

  void command(int reg, std::uint64_t now);
  void rebase(std::uint64_t now);
  void apply_speed(std::uint32_t milli_rpm, std::uint64_t now);
  void apply_zone(std::uint64_t now);
  [[nodiscard]] std::uint64_t angle_at(std::uint64_t time) const;
  [[nodiscard]] int side() const { return model_ != Model::k400K && select_ ? 1 : 0; }
  [[nodiscard]] std::uint32_t own_speed() const;
  void clear_to(std::uint64_t cell);
  [[nodiscard]] bool noise(std::uint32_t cell, std::uint64_t revolution) const;

  Model model_;
  std::uint32_t clock_;
  std::shared_ptr<SonyDisk> disk_;

  bool enabled_ = false;
  bool select_ = false;
  bool motor_ = false;
  bool outwards_ = false;
  bool changed_ = true;
  bool ejected_ = false;
  bool writing_ = false;
  std::uint8_t phases_ = 0;
  int cylinder_ = 0;
  std::uint32_t milli_rpm_ = 0;
  std::uint64_t angle_per_clock_ = 0;
  std::uint64_t base_time_ = 0;   // the angle was base_angle_ then
  std::uint64_t base_angle_ = 0;
  std::uint64_t ready_time_ = 0;  // when the motor has come up
  std::uint32_t write_position_ = 0;
  // the SuperDrive's
  bool mfm_ = false;
  bool flux_seen_ = false;           // since the write began: the cells are counted from its first reversal
  std::uint64_t flux_angle_ = 0;
  std::uint64_t flux_cell_ = 0;      // of the first reversal
  std::uint64_t written_cells_ = 0;  // since the first reversal, and it
  std::uint64_t steps_taken_ = 0;
};

} // namespace vitrine::devices
