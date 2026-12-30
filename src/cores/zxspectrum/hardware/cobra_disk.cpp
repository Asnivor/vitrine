// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall, Darren Salt
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ a624495c5e
//               peripherals/cobra_fdc.c, by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the ports
//               and what is wired to the CTC
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/hardware/cobra_disk.h"

#include <utility>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint16_t kControllerOff = 0x02; // A1
constexpr std::uint16_t kCtcOff = 0x04;        // A2
constexpr std::uint16_t kData = 0x08;          // A3: the 8272's A0

constexpr int channel_of(std::uint16_t port) { return (port >> 3) & 3; }

constexpr int kByteChannel = 0;
constexpr int kEndChannel = 2;
constexpr int kFrameChannel = 3;

// An idle controller is looked at this often, for the end of a seek.
constexpr std::int64_t kIdleStep = 64;

} // namespace

CobraDisk::CobraDisk(std::function<std::int64_t()> cycles, std::int64_t clock_hz)
    : FloppyController(std::move(cycles)) {
  drive_ = std::make_unique<devices::FloppyDrive>(devices::FloppyDriveProfile::kFloppy35);
  fdc_.drives[2] = drive_.get();
  fdc_.drives[3] = &second_;
  fdc_.paced_writes = true;
  fdc_.configure_timing(clock_hz);
  fdc_.reset();
  ctc_.set_zero_count_listener(
      [](void* self, int channel, std::int64_t cycle) { static_cast<CobraDisk*>(self)->zero_count(channel, cycle); },
      this);
  drive_->motor_on = true;
  second_.motor_on = true;
  motor_ = true;
  last_cycle_ = cycles_();
}

void CobraDisk::zero_count(int channel, std::int64_t cycle) {
  if (channel < kEndChannel) {
    ctc_.pulse_trigger(channel + 1, cycle);
  } else if (channel == kEndChannel) {
    ending_ = true;
  }
}

// TC comes as the last byte's INT rises. The 8272 still hands that byte over, or takes it, before it ends the transfer.
void CobraDisk::byte_moved() {
  if (ending_) {
    ending_ = false;
    fdc_.terminal_count();
  }
}

void CobraDisk::run_controller() {
  catch_up(fdc_);
  ctc_.set_trigger(kByteChannel, fdc_.int_line(), last_cycle_);
}

void CobraDisk::run(bool frame_signal) {
  const auto now = cycles_();
  if (fdc_.active() || now - last_cycle_ >= kIdleStep) {
    run_controller();
  }
  ctc_.set_trigger(kFrameChannel, frame_signal, now);
  ctc_.run_to(now);
}

bool CobraDisk::read_port(std::uint16_t port, int& value) {
  if ((port & kControllerOff) == 0) {
    run_controller();
    if ((port & kData) != 0) {
      value = fdc_.read_data();
      byte_moved();
      run_controller();
    } else {
      value = fdc_.read_status();
    }
    return true;
  }
  if ((port & kCtcOff) == 0) {
    value = ctc_.read(channel_of(port), cycles_());
    return true;
  }
  return false;
}

bool CobraDisk::write_port(std::uint16_t port, std::uint8_t value) {
  if ((port & kControllerOff) == 0) {
    if ((port & kData) != 0) {
      run_controller();
      fdc_.write_data(value);
      byte_moved();
      run_controller();
    }
    return true;
  }
  if ((port & kCtcOff) == 0) {
    ctc_.write(channel_of(port), value, cycles_());
    return true;
  }
  return false;
}

void CobraDisk::reset() {
  run_controller();
  fdc_.reset();
  ctc_.reset();
  ending_ = false;
}

void CobraDisk::sync_state(emu::StateArchive& ar) {
  ar.section("CobraDisk", 1, [&] {
    ar.sync("last_cycle", last_cycle_);
    ar.sync("ending", ending_);
    fdc_.sync_state(ar);
    ctc_.sync_state(ar);
    drive_->sync_state(ar);
    second_.sync_state(ar);
  });
}

} // namespace vitrine::cores::zx
