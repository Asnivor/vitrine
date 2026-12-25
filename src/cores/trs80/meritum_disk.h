// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace vitrine::cores::trs80 {

// The Meritum II's disk unit, a computer of its own that the machine talks to a byte at a time. No description of it
// was found: this answers what the ROM's driver (&3000 to &3275) sends, as far as the driver shows it, and the unit's
// side of it is made up to suit (docs/trs80.md, "The Meritum's disks").
class MeritumDiskUnit {
public:
  // `drive` gives one of the unit's drives, or null.
  MeritumDiskUnit(std::int64_t cpu_hz, std::function<devices::FloppyDrive*(int)> drive);

  void reset();
  void run(int cycles);

  // A byte from the machine.
  void receive(std::uint8_t value);
  // The next byte for the machine, once it is there.
  [[nodiscard]] bool has_byte() const { return next_ < answer_.size() && wait_ <= 0; }
  std::uint8_t take();
  [[nodiscard]] bool busy() const { return motor_ > 0; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Step : std::uint8_t { Command, Echo, Parameters, Data };
  static constexpr int kUnits = 4;

  void answer(std::vector<std::uint8_t> bytes, std::int64_t wait);
  void perform();
  [[nodiscard]] std::int64_t milliseconds(int count) const { return cpu_hz_ * count / 1000; }

  void set_format();
  void read(bool with_data);
  void write();
  // Turns the drive that the parameters name and moves its head to their track. Null when there is no disk in it.
  devices::FloppyDrive* turn(std::int64_t& wait);
  void stop_motors();
  [[nodiscard]] int unit() const { return parameters_[0] & (kUnits - 1); }
  [[nodiscard]] int side() const { return (parameters_[0] >> 2) & 1; }

  std::int64_t cpu_hz_;
  std::function<devices::FloppyDrive*(int)> drive_;

  Step step_ = Step::Command;
  std::uint8_t command_ = 0;
  std::vector<std::uint8_t> parameters_;
  std::vector<std::uint8_t> data_;
  std::vector<std::uint8_t> answer_;
  std::uint32_t next_ = 0;
  std::int64_t wait_ = 0;  // cycles until the next byte of the answer
  std::int64_t motor_ = 0; // and until the motors stop
  std::array<bool, kUnits> double_density_{};
};

} // namespace vitrine::cores::trs80
