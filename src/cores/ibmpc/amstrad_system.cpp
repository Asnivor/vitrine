// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/amstrad/pc1512.cpp (github.com/mamedev/mame): the bits of the system ports
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/amstrad_system.h"

namespace vitrine::cores::ibmpc {
namespace {

constexpr int kMouseMost = 127;
constexpr std::uint8_t kClockControl = 11; // register B
constexpr int kClockInterrupts = 0x70;
constexpr int kFirstDay = 4; // what day the first of January is said to be: nothing looks at it

} // namespace

AmstradSystem::AmstradSystem(emu::ControllerDefinition& controller, int year)
    : axis_x_(controller.add_axis("Mouse X", {-kMouseMost, kMouseMost, 0}, "Mouse")),
      axis_y_(controller.add_axis("Mouse Y", {-kMouseMost, kMouseMost, 0}, "Mouse")) {
  clock_.set_time(year % 100, 1, 1, kFirstDay, 0, 0, 0);
}

void AmstradSystem::reset() {
  x_ = 0;
  y_ = 0;
  fitted_ = 0;
  memory_ = 0;
}

// The counters are eight bits, and the program reads them often enough to see which way they went. Down is negative.
void AmstradSystem::update(const emu::InputFrame& input) {
  x_ = static_cast<std::uint8_t>(x_ + input.axis(axis_x_));
  y_ = static_cast<std::uint8_t>(y_ - input.axis(axis_y_));
}

void AmstradSystem::run_to(std::int64_t time) {
  const std::int64_t microseconds = (time - clock_time_) / kMicrosecond;
  if (microseconds > 0) {
    clock_.advance(static_cast<int>(microseconds));
    clock_time_ += microseconds * kMicrosecond;
  }
}

void AmstradSystem::set_fitted(std::uint8_t value) {
  constexpr std::uint8_t kInverted = 0x8D; // as a PC's switches read, when the top bit is set
  fitted_ = (value & 0x80) != 0 ? value ^ kInverted : value;
}

std::uint8_t AmstradSystem::read_port(int port) {
  switch (port) {
  case 0x1:
  case 0x3:
    return clock_.read();
  case 0x8:
    return x_;
  case 0xA:
    return y_;
  default:
    return 0xFF;
  }
}

void AmstradSystem::write_port(int port, std::uint8_t value) {
  switch (port) {
  case 0x0:
  case 0x2:
    clock_.set_address(value);
    break;
  case 0x1:
  case 0x3:
    clock_.write(value);
    if (clock_.address() == kClockControl) {
      interrupts_ = (value & kClockInterrupts) != 0;
    }
    break;
  case 0x8:
    x_ = 0;
    break;
  case 0xA:
    y_ = 0;
    break;
  default:
    break;
  }
}

void AmstradSystem::sync_state(emu::StateArchive& archive) {
  archive.section("amstrad_system", 1, [&] {
    clock_.sync_state(archive);
    archive.sync("clock_time", clock_time_);
    archive.sync("interrupts", interrupts_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("fitted", fitted_);
    archive.sync("memory", memory_);
  });
}

} // namespace vitrine::cores::ibmpc
