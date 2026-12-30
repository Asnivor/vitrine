// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall, Darren Salt
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ b505ad2a24
//               peripherals/if1_fdc.c, by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the ports
//               and the timer
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/hardware/hc_disk.h"

#include <utility>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint8_t kPortStatus = 0x85;
constexpr std::uint8_t kPortData = 0x87;
constexpr std::uint8_t kPortLatch = 0x05; // and &07
constexpr std::uint8_t kPortLatchMask = 0xFD;

constexpr std::uint8_t kTerminalCount = 0x01;
constexpr std::uint8_t kDrive1 = 0x02;
constexpr std::uint8_t kDrive2 = 0x04;
constexpr std::uint8_t kHold = 0x08;
constexpr std::uint8_t kRun = 0x10; // low: RESET

constexpr bool is_latch(std::uint16_t port) { return (port & kPortLatchMask) == kPortLatch; }

} // namespace

HcDisk::HcDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz)
    : FloppyController(std::move(cycles)), hold_cycles_(clock_hz * 17 / 10) { // (470K and 3.3 uF)
  drive_ = std::make_unique<devices::FloppyDrive>(devices::FloppyDriveProfile::kFloppy35);
  fdc_.drives[0] = drive_.get();
  fdc_.drives[1] = &second_;
  fdc_.configure_timing(clock_hz);
  fdc_.reset();
  last_cycle_ = cycles_();
}

void HcDisk::select(bool first, bool second) {
  drive_->motor_on = first;
  second_.motor_on = second;
  motor_ = first || second;
}

void HcDisk::catch_up_all() {
  catch_up(fdc_);
  if (release_at_ != 0 && last_cycle_ >= release_at_) {
    release_at_ = 0;
    select(false, false);
  }
}

bool HcDisk::read_port(std::uint16_t port, int& value) {
  const auto low = static_cast<std::uint8_t>(port);
  if (low != kPortStatus && low != kPortData && !is_latch(port)) {
    return false;
  }
  catch_up_all();
  if (low == kPortStatus) {
    value = fdc_.read_status();
  } else if (low == kPortData) {
    value = fdc_.read_data();
  } else {
    const bool timing = release_at_ != 0 || (latch_ & kHold) != 0;
    value = timing ? 0xFE : 0xFF;
  }
  return true;
}

bool HcDisk::write_port(std::uint16_t port, std::uint8_t value) {
  if (static_cast<std::uint8_t>(port) == kPortData) {
    catch_up_all();
    fdc_.write_data(value);
    return true;
  }
  if (is_latch(port)) {
    catch_up_all();
    write_latch(value);
    return true;
  }
  return false;
}

void HcDisk::write_latch(std::uint8_t value) {
  const auto raised = static_cast<std::uint8_t>(value & ~latch_);
  const auto lowered = static_cast<std::uint8_t>(latch_ & ~value);
  if ((value & kRun) == 0) {
    fdc_.reset();
  } else if ((raised & kTerminalCount) != 0) {
    fdc_.terminal_count();
  }
  if ((value & kHold) != 0) {
    release_at_ = 0;
  } else if ((lowered & kHold) != 0) {
    release_at_ = last_cycle_ + hold_cycles_;
  }
  latch_ = value;
  const bool selected = (value & kHold) != 0 || release_at_ != 0;
  select(selected && (value & kDrive1) != 0, selected && (value & kDrive2) != 0);
}

void HcDisk::reset() {
  catch_up_all();
  write_latch(0);
}

void HcDisk::sync_state(emu::StateArchive& ar) {
  ar.section("HcDisk", 1, [&] {
    ar.sync("motor", motor_);
    ar.sync("last_cycle", last_cycle_);
    ar.sync("release_at", release_at_);
    ar.sync("latch", latch_);
    fdc_.sync_state(ar);
    drive_->sync_state(ar);
    second_.sync_state(ar);
  });
}

} // namespace vitrine::cores::zx
