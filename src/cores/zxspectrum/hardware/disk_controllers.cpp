// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream)
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Hardware/Disk/ (Upd765DiskController.cs,
//               BetaDiskController.cs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/hardware/disk_controllers.h"

#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"

namespace vitrine::cores::zx {

// ---- +3 ----

Plus3Disk::Plus3Disk(std::function<std::int64_t()> cycles, std::int64_t clock_hz, bool three_and_a_half)
    : FloppyController(std::move(cycles)), three_and_a_half_(three_and_a_half) {
  drive_ = std::make_unique<devices::FloppyDrive>(three_and_a_half ? devices::FloppyDriveProfile::kFloppy35
                                                                   : devices::FloppyDriveProfile::kEme150);
  // The +3 wires only US0 to the drives, so unit 2 is drive A again (and unit 3 the absent drive B),
  // as on the CPC. Ocean's Batman: The Movie reads its game data as unit 2 and fell back to the +3
  // menu when that answered "not ready". (The uPD765 turns a drive on two units once.)
  fdc_.drives[0] = drive_.get();
  fdc_.drives[2] = drive_.get();
  fdc_.configure_timing(clock_hz);
  fdc_.fm_reads = false;  // an MFM-only data separator, as the 6128's (Kevin Thacker's suites)
  fdc_.reset();
  last_cycle_ = cycles_();
}

bool Plus3Disk::read_port(std::uint16_t port, int& value) {
  if (port == 0x3FFD) {
    catch_up(fdc_);
    value = fdc_.read_data();
    return true;
  }
  if (port == 0x2FFD) {
    catch_up(fdc_);
    value = fdc_.read_status();
    return true;
  }
  return false;
}

bool Plus3Disk::write_port(std::uint16_t port, std::uint8_t value) {
  if (port == 0x3FFD) {
    catch_up(fdc_);
    fdc_.write_data(value);
    return true;
  }
  if (port == 0x1FFD) {
    catch_up(fdc_);
    motor_ = (value & 0x08) != 0;
    drive_->motor_on = motor_;
    return true;
  }
  return false;
}

// The +3's reset clears the &1FFD latch, so the motor stops, and resets the uPD765.
void Plus3Disk::reset() {
  catch_up(fdc_);
  fdc_.reset();
  motor_ = false;
  drive_->motor_on = false;
}

void Plus3Disk::set_three_and_a_half(bool on) {
  if (on == three_and_a_half_) {
    return;
  }
  three_and_a_half_ = on;
  drive_->set_profile(on ? devices::FloppyDriveProfile::kFloppy35 : devices::FloppyDriveProfile::kEme150);
}

void Plus3Disk::sync_state(emu::StateArchive& ar) {
  ar.section("Plus3Disk", 2, [&] {
    ar.sync("motor", motor_);
    ar.sync("last_cycle", last_cycle_);
    // version 2: drive A's mechanism (a state from before kept the one the machine was made with)
    bool wide = three_and_a_half_;
    if (!ar.is_reading() || ar.section_version() >= 2) {
      ar.sync("three_and_a_half", wide);
    }
    set_three_and_a_half(wide);
    fdc_.sync_state(ar);
    drive_->sync_state(ar);
  });
}

// ---- Elwro 800 Junior ----

namespace {

constexpr std::uint8_t kElwroStatus = 0xEE;
constexpr std::uint8_t kElwroData = 0xEF;
constexpr std::uint8_t kElwroLatch = 0xF1;
constexpr std::uint8_t kElwroMotorA = 0x01;
constexpr std::uint8_t kElwroMotorB = 0x02;
constexpr std::uint8_t kElwroTerminalCount = 0x04;
constexpr std::uint8_t kElwroRun = 0x08; // low: RESET

} // namespace

ElwroDisk::ElwroDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz) : FloppyController(std::move(cycles)) {
  drive_ = std::make_unique<devices::FloppyDrive>(devices::FloppyDriveProfile::kFloppy525);
  fdc_.drives[0] = drive_.get();
  fdc_.drives[1] = &second_;
  fdc_.configure_timing(clock_hz);
  fdc_.reset();
  last_cycle_ = cycles_();
}

bool ElwroDisk::read_port(std::uint16_t port, int& value) {
  catch_up(fdc_);
  switch (static_cast<std::uint8_t>(port)) {
  case kElwroStatus: value = fdc_.read_status(); return true;
  case kElwroData: value = fdc_.read_data(); return true;
  default: return false;
  }
}

bool ElwroDisk::write_port(std::uint16_t port, std::uint8_t value) {
  catch_up(fdc_);
  switch (static_cast<std::uint8_t>(port)) {
  case kElwroData: fdc_.write_data(value); return true;
  case kElwroLatch: write_latch(value); return true;
  default: return false;
  }
}

void ElwroDisk::write_latch(std::uint8_t value) {
  const auto raised = static_cast<std::uint8_t>(value & ~latch_);
  if ((value & kElwroRun) == 0) {
    fdc_.reset();
  } else if ((raised & kElwroTerminalCount) != 0) {
    fdc_.terminal_count();
  }
  latch_ = value;
  drive_->motor_on = (value & kElwroMotorA) != 0;
  second_.motor_on = (value & kElwroMotorB) != 0;
  motor_ = drive_->motor_on || second_.motor_on;
}

void ElwroDisk::reset() {
  catch_up(fdc_);
  write_latch(0);
}

void ElwroDisk::sync_state(emu::StateArchive& ar) {
  ar.section("ElwroDisk", 1, [&] {
    ar.sync("motor", motor_);
    ar.sync("last_cycle", last_cycle_);
    ar.sync("latch", latch_);
    fdc_.sync_state(ar);
    ar.section("drive_a", 1, [&] { drive_->sync_state(ar); });
    ar.section("drive_b", 1, [&] { second_.sync_state(ar); });
  });
}

// ---- Beta 128 ----

void BetaDisk::reset() {
  catch_up(fdc_);
  fdc_.reset();
}

namespace {

// A0-A4 high selects the Beta; A7 high is the system latch (&FF), else A5-A6 pick the register.
bool decode(std::uint16_t port, bool& system, int& reg) {
  system = false;
  reg = 0;
  const int lb = port & 0xFF;
  if ((lb & 0x1F) != 0x1F) {
    return false;
  }
  if ((lb & 0x80) != 0) {
    system = true;
    return true;
  }
  reg = (lb >> 5) & 0x03;
  return true;
}

} // namespace

BetaDisk::BetaDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz, bool five_quarter_inch)
    : FloppyController(std::move(cycles)) {
  const devices::FloppyDriveProfile five{80, 2, 300, 750, 6, 15};
  drive_ = std::make_unique<devices::FloppyDrive>(five_quarter_inch ? five : devices::FloppyDriveProfile::kFloppy35);
  fdc_.set_1793(true);
  fdc_.set_drive_ready(true);
  fdc_.set_type1_commit_us(32);
  fdc_.set_external_motor(true);
  fdc_.drives[0] = drive_.get();
  fdc_.configure_timing(clock_hz);
  fdc_.reset();
  last_cycle_ = cycles_();
}

bool BetaDisk::read_port(std::uint16_t port, int& value) {
  bool system = false;
  int reg = 0;
  if (!decode(port, system, reg)) {
    return false;
  }
  catch_up(fdc_);
  if (system) {
    value = (fdc_.intrq() ? 0x80 : 0x00) | (fdc_.drq() ? 0x40 : 0x00) | 0x3F;
    return true;
  }
  switch (reg) {
  case 0:
    value = fdc_.read(0);
    break;
  case 1:
    value = fdc_.read(1);
    break;
  case 2:
    value = fdc_.read(2);
    break;
  default:
    value = fdc_.read(3);
    break;
  }
  return true;
}

bool BetaDisk::write_port(std::uint16_t port, std::uint8_t v) {
  bool system = false;
  int reg = 0;
  if (!decode(port, system, reg)) {
    return false;
  }
  catch_up(fdc_);
  if (system) {
    system_ = v;
    const int drive = v & 0x03;
    const int side = ((v >> 4) & 0x01) ^ 1;
    const bool double_density = (v & 0x40) == 0;
    fdc_.select(drive < 2 ? drive : -1, side, double_density);
    motor_ = true;
    drive_->motor_on = true;
    if ((v & 0x04) == 0) {
      fdc_.reset();  // MR held low
    }
    return true;
  }
  switch (reg) {
  case 0:
    fdc_.write(0, v);
    break;
  case 1:
    fdc_.write(1, v);
    break;
  case 2:
    fdc_.write(2, v);
    break;
  default:
    fdc_.write(3, v);
    break;
  }
  return true;
}

void BetaDisk::sync_state(emu::StateArchive& ar) {
  ar.section("BetaDisk", 2, [&] {
    ar.sync("motor", motor_);
    ar.sync("last_cycle", last_cycle_);
    ar.sync("system", system_);
    const bool current = ar.section_version() >= 2;
    devices::sync_1793_state(fdc_, ar, current);
    if (!current) {
      fdc_.select((system_ & 3) < 2 ? system_ & 3 : -1, ((system_ >> 4) & 1) ^ 1, (system_ & 0x40) == 0);
    }
    drive_->sync_state(ar);
  });
}

} // namespace vitrine::cores::zx
