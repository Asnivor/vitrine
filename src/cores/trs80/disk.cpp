// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/trs/trs80_m.cpp and trs80m3_m.cpp (the drive select latches)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/trs80/disk.h"

#include <algorithm>

namespace vitrine::cores::trs80 {

namespace {

// A Model 4 drive turns at 299 rpm, inside the 1.5% a 5.25" drive is allowed. At exactly 300 a turn is twelve frames,
// so the 60 Hz interrupt would fall on the same byte in every turn. TRSDOS 6 waits for a sector's first byte with
// interrupts on, and a sector that lost that byte to the interrupt would then lose it in every retry.
devices::FloppyDriveProfile drive_profile(Disk::Machine machine) {
  if (machine == Disk::Machine::Model4) {
    return {40, 2, 299, 500, 12, 15};
  }
  // The compatibles' 25 ms interrupt is locked to a turn at exactly 300 in the same way, eight to a turn: the LNW80
  // lost the start of TRSDOS 2.1's directory sector in all ten of its retries.
  if (machine == Disk::Machine::Genie || machine == Disk::Machine::Lnw80) {
    return {40, 1, 299, 500, 12, 15};
  }
  if (machine == Disk::Machine::Aster) {
    return {80, 2, 299, 500, 6, 15};
  }
  return {40, 1, 300, 500, 12, 15};
}

} // namespace

Disk::Disk(Machine machine, std::int64_t cpu_hz)
    : drives_{devices::FloppyDrive(drive_profile(machine)), devices::FloppyDrive(drive_profile(machine))},
      machine_(machine) {
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.host = this;
  fdc_.configure_timing(cpu_hz);
  if (memory_mapped()) {
    fdc_.set_1771(true);
  } else {
    fdc_.set_1793(true);
  }
  fdc_.reset();
}

void Disk::catch_up(std::int64_t cycle) {
  auto delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const auto step = std::min<std::int64_t>(delta, 100'000);
    fdc_.clock(static_cast<int>(step));
    delta -= step;
  }
}

void Disk::reset(std::int64_t cycle) {
  catch_up(cycle);
  fdc_.reset();
  if (two_controllers()) {
    set_double_density(false);
  }
  fdc_.select(-1, 0, !memory_mapped());
  for (auto& d : drives_) {
    d.motor_on = false;
  }
  // The Model I's drive-select latch comes up with drive 0 chosen and its motor running (the Level II
  // ROM's cold start reads the controller's status before it selects anything).
  if (memory_mapped() && drive_count_ > 0) {
    select_model1(cycle, 0x01);
  }
}

std::uint8_t Disk::read(std::int64_t cycle, int reg) {
  catch_up(cycle);
  if (memory_mapped() && (reg & 3) == 0) {
    const int d = fdc_.selected_drive();
    if (d < 0 || drives_[static_cast<std::size_t>(d & 1)].disk == nullptr) {
      return 0xFF;  // nothing there: the bus is pulled high, as the ROM's cold start expects
    }
  }
  return fdc_.read(reg & 3);
}

void Disk::write(std::int64_t cycle, int reg, std::uint8_t value) {
  catch_up(cycle);
  if (machine_ == Machine::Aster && (reg & 3) == 0 && value >= 0xF8) {
    // the same switch, from fewer of the data lines (its address decoder's PROM)
    set_double_density((value & 1) != 0);
    select_model1(cycle, select_ & 0x7F);
    return;
  }
  if (machine_ == Machine::Lnw80 && (reg & 3) == 0 && value >= 0xFE) {
    // The LNDoubler's switch: &FE to the command register for single density, &FF for double (its manual).
    set_double_density(value == 0xFF);
    select_model1(cycle, select_);
    return;
  }
  fdc_.write(reg & 3, value);
}

void Disk::set_double_density(bool on) {
  double_density_ = on;
  if (on) {
    fdc_.set_1771(false);
    fdc_.set_1793(true);
  } else {
    fdc_.set_1793(false);
    fdc_.set_1771(true);
  }
}

void Disk::select_model1(std::int64_t cycle, std::uint8_t value) {
  catch_up(cycle);
  int selected = -1;
  for (int i = 0; i < drive_count_; ++i) {
    if ((value & (1u << i)) != 0) {
      selected = i;
    }
  }
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = i == selected;
  }
  if (machine_ == Machine::Aster) {
    // Bit 7 gives bit 5 the choice of controller, in place of the switch at &37EC. The side is bit 3 and drive 3 bit 4,
    // as its CP/M's formatter makes the byte.
    select_ = value;
    if ((value & 0x80) != 0) {
      set_double_density((value & 0x20) != 0);
    }
    fdc_.select(selected, (value >> 3) & 1, double_density_);
    return;
  }
  // the 1771's interface is single density: FM always (the LNW80's other controller has MFM)
  select_ = value;
  fdc_.select(selected, (value >> 4) & 1, double_density_);
}

void Disk::select_model3(std::int64_t cycle, std::uint8_t value) {
  catch_up(cycle);
  int selected = -1;
  for (int i = 0; i < drive_count_; ++i) {
    if ((value & (1u << i)) != 0) {
      selected = i;
    }
  }
  for (int i = 0; i < 2; ++i) {
    drives_[static_cast<std::size_t>(i)].motor_on = i == selected;
  }
  fdc_.select(selected, (value >> 4) & 1, (value & 0x80) != 0);
}

bool Disk::selected_motor() const {
  return drives_[0].motor_on || drives_[1].motor_on;
}

void Disk::sync_state(emu::StateArchive& ar) {
  ar.section("wd177x", 1, [&] {
    ar.sync("last", last_);
    fdc_.sync_state(ar);
    drives_[0].sync_state(ar);
    drives_[1].sync_state(ar);
    if (two_controllers()) {
      ar.sync("double_density", double_density_);
      ar.sync("select", select_);
      if (ar.is_reading()) {
        set_double_density(double_density_);
      }
    }
  });
}

} // namespace vitrine::cores::trs80
