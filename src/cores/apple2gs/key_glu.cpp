// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2gs.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/key_glu.h"

#include "cores/apple2gs/timing.h"

#include <algorithm>

namespace vitrine::cores::apple2gs {

namespace {

// R105 and C39 hold the microcontroller in reset for about 200 ms from power-on, so the keyboard and the mouse are
// ready for its first questions.
constexpr std::uint64_t kResetTime = from_microseconds(200'000);

} // namespace

KeyGlu::KeyGlu(bool rom3, std::span<const std::uint8_t> firmware) : rom3_(rom3), mcu_(*this) {
  mcu_.set_rom(firmware);
  mcu_.set_pull_ups(2, kNotReset);
}

void KeyGlu::power_on(std::uint64_t time) {
  registers_.fill(0);
  enables_ = 0;
  glu_bus_ = 0;
  port2_ = kNoGluAccess;
  port3_ = 0;
  flags_read_ = status_read_ = mouse_y_next_ = false;
  host_low_ = line_low_ = false;
  time_ = time;
  start_ = time + kResetTime;
  started_ = false;
  for (auto* device : devices_) {
    device->power_on(to_microseconds(time));
  }
  adb_event_ = devices::AdbGsDevice::kNever;
}

void KeyGlu::run_to(std::uint64_t time) {
  if (!started_) {
    if (time < start_) {
      return;
    }
    started_ = true;
    time_ = start_;
    mcu_.reset();
  }
  while (time_ < time) {
    mcu_.execute();
  }
}

// ---- the bus ----

void KeyGlu::set_host_low(bool low) {
  if (low != host_low_) {
    host_low_ = low;
    update_line();
  }
}

void KeyGlu::update_line() {
  const std::uint64_t now = to_microseconds(time_);
  // A device that sees an edge may let go of the line itself, so this repeats until it settles.
  for (;;) {
    const bool low =
        host_low_ || std::ranges::any_of(devices_, [](const auto* device) { return device->drives_low(); });
    if (low == line_low_) {
      break;
    }
    line_low_ = low;
    for (auto* device : devices_) {
      device->line_changed(!low, now);
    }
  }
  adb_event_ = std::min(keyboard_.next_event(), mouse_.next_event());
}

void KeyGlu::mcu_cycle() {
  time_ += kClocksPerCycle;
  if (adb_event_ != devices::AdbGsDevice::kNever) {
    const std::uint64_t now = to_microseconds(time_);
    if (now >= adb_event_) {
      for (auto* device : devices_) {
        device->run_to(now);
      }
      update_line();
    }
  }
}

// ---- the microcontroller's ports ----

std::uint8_t KeyGlu::mcu_port_in(int port) {
  switch (port) {
  case 0:
    return glu_bus_;
  case 1: // the keyboard layout jumpers
    return rom3_ ? 0x06 : 0xFF;
  case 2:
    return static_cast<std::uint8_t>((rom3_ ? 0 : 0x40) | (line_low_ ? 0 : 0x80));
  default:
    return rom3_ ? 0x00 : 0x07;
  }
}

void KeyGlu::mcu_port_out(int port, std::uint8_t pins, std::uint8_t /*direction*/) {
  switch (port) {
  case 0:
    glu_bus_ = pins;
    break;
  case 2:
    port2_ = pins;
    if ((pins & kNoGluAccess) == 0) {
      if (mcu_.direction(0) == 0xFF) {
        mcu_write(pins & 7, glu_bus_);
      } else {
        glu_bus_ = mcu_read(pins & 7);
      }
    }
    break;
  case 3:
    port3_ = pins;
    set_host_low((pins & 0x08) != 0);
    break;
  default:
    break;
  }
}

// ---- the GLU, from the microcontroller ----

std::uint8_t KeyGlu::mcu_read(int reg) {
  // Reading the flags and then the command empties the command register.
  if (reg == kCommand && flags_read_) {
    registers_[kFlags] &= static_cast<std::uint8_t>(~kCommandFull);
    flags_read_ = false;
  }
  if (reg == kFlags) {
    flags_read_ = true;
  }
  return registers_[static_cast<std::size_t>(reg)];
}

void KeyGlu::mcu_write(int reg, std::uint8_t value) {
  if (reg == kFlags) {
    return;
  }
  registers_[static_cast<std::size_t>(reg)] = value;
  switch (reg) {
  case kKeyData:
    registers_[kFlags] |= kKeyStrobe;
    break;
  case kMouseX:
    registers_[kFlags] |= kMouseFull;
    mouse_y_next_ = false;
    break;
  case kAnyKey:
    if ((value & 0x80) != 0) {
      registers_[kFlags] |= kAnyKeyDown;
    } else {
      registers_[kFlags] &= static_cast<std::uint8_t>(~kAnyKeyDown);
    }
    break;
  case kData:
    registers_[kFlags] |= kDataFull;
    status_read_ = false;
    break;
  default:
    break;
  }
}

// ---- the GLU, from the 65816 ----

std::uint8_t KeyGlu::read_key() const {
  return static_cast<std::uint8_t>((registers_[kKeyData] & 0x7F) | ((registers_[kFlags] & kKeyStrobe) != 0 ? 0x80 : 0));
}

std::uint8_t KeyGlu::any_key_down() const { return registers_[kAnyKey] & 0x80; }

void KeyGlu::clear_strobe() { registers_[kFlags] &= static_cast<std::uint8_t>(~kKeyStrobe); }

std::uint8_t KeyGlu::read_mouse(bool effects) {
  const bool second = mouse_y_next_;
  if (effects) {
    mouse_y_next_ = !second;
    if (second) {
      registers_[kFlags] &= static_cast<std::uint8_t>(~kMouseFull);
    }
  }
  return registers_[second ? kMouseY : kMouseX];
}

std::uint8_t KeyGlu::read_data(bool effects) {
  if (effects && status_read_) {
    status_read_ = false;
    registers_[kFlags] &= static_cast<std::uint8_t>(~kDataFull);
  }
  return registers_[kData];
}

std::uint8_t KeyGlu::read_status(bool effects) {
  const std::uint8_t flags = registers_[kFlags];
  if (effects) {
    status_read_ = true;
  }
  return static_cast<std::uint8_t>(
      enables_ | ((flags & kCommandFull) != 0 ? kStatusCommandFull : 0) | (mouse_y_next_ ? kStatusMouseY : 0) |
      ((flags & kKeyStrobe) != 0 ? kStatusKeyFull : 0) | ((flags & kDataFull) != 0 ? kStatusDataFull : 0) |
      ((flags & kMouseFull) != 0 ? kStatusMouseFull : 0));
}

void KeyGlu::write_command(std::uint8_t value) {
  registers_[kCommand] = value;
  registers_[kFlags] |= kCommandFull;
}

void KeyGlu::write_status(std::uint8_t value) { enables_ = value & kStatusEnables; }

bool KeyGlu::irq() const {
  const std::uint8_t flags = registers_[kFlags];
  return ((flags & kDataFull) != 0 && (enables_ & kStatusDataIrq) != 0) ||
         ((flags & kKeyStrobe) != 0 && (enables_ & kStatusKeyIrq) != 0) ||
         ((flags & kMouseFull) != 0 && (enables_ & kStatusMouseIrq) != 0);
}

void KeyGlu::sync_state(emu::StateArchive& archive) {
  archive.section("Key GLU", 1, [&] {
    mcu_.sync_state(archive);
    keyboard_.sync_state(archive);
    mouse_.sync_state(archive);
    archive.sync("Time", time_);
    archive.sync("Start", start_);
    archive.sync("AdbEvent", adb_event_);
    archive.sync("Started", started_);
    archive.sync("HostLow", host_low_);
    archive.sync("LineLow", line_low_);
    archive.sync_array("Registers", std::span(registers_));
    archive.sync("Enables", enables_);
    archive.sync("GluBus", glu_bus_);
    archive.sync("Port2", port2_);
    archive.sync("Port3", port3_);
    archive.sync("FlagsRead", flags_read_);
    archive.sync("StatusRead", status_read_);
    archive.sync("MouseYNext", mouse_y_next_);
  });
}

} // namespace vitrine::cores::apple2gs
