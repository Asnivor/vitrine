// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Carl
// Derived from: MAME src/mame/olivetti/m24.cpp and m24_kbd.cpp (github.com/mamedev/mame): the system ports, how the two
//   microcontrollers are wired, the key matrix and the mouse
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/m24_system.h"

#include "devices/cpu/tms7000/tms7000.inl"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::int64_t kControllerCycle = kTicksPerSecond / 2'000'000; // half of 4 MHz
constexpr std::int64_t kKeyboardCycle = kTicksPerSecond / 400'000;     // a fifteenth of 6 MHz
// The keyboard is reset once its clock line has been low for this long.
constexpr std::int64_t kResetHold = 50'000 * kMicrosecond;
constexpr int kMouseMost = 100;
constexpr int kMostLeft = 1000;
constexpr int kReadsPerStep = 4; // the program doesn't see the mouse's signals if they change faster

// The controller's port A.
constexpr int kLineClock = 0x01;
constexpr int kLineData = 0x02;
constexpr int kLineEnabled = 0x04;
constexpr int kLineEmpty = 0x40;

// The scan code of each key: the 8049 has eight to a row.
constexpr std::array<std::array<std::uint8_t, 8>, 16> kMatrix{{
    {0x02, 0x10, 0x1E, 0x2C, 0, 0x47, 0, 0x3B},
    {0x03, 0x11, 0x1F, 0x2D, 0, 0x48, 0, 0x3C},
    {0x04, 0x12, 0x20, 0x2E, 0, 0x49, 0, 0x3D},
    {0x05, 0x13, 0x21, 0x2F, 0, 0x4B, 0, 0x3E},
    {0x06, 0x14, 0x22, 0x30, 0, 0x4C, 0, 0x3F},
    {0x07, 0x15, 0x23, 0x31, 0, 0x4D, 0, 0x40},
    {0x08, 0x16, 0x24, 0x32, 0, 0x4F, 0, 0x41},
    {0x09, 0x17, 0x25, 0x33, 0, 0x50, 0, 0x42},
    {0x0A, 0x18, 0x26, 0x34, 0, 0x51, 0, 0x43},
    {0x0B, 0x19, 0x27, 0x35, 0, 0x53, 0, 0x44},
    {0x0C, 0x1A, 0x28, 0x0D, 0, 0x52, 0, 0},
    {0x1B, 0x29, 0x1C, 0x46, 0, 0, 0, 0},
    {0x0E, 0x2B, 0x01, 0x0F, 0, 0, 0, 0},
    {0, 0, 0x39, 0, 0, 0, 0, 0},
    {0, 0x4E, 0x4A, 0x37, 0, 0, 0, 0},
    {0x2A, 0x36, 0, 0x3A, 0x38, 0x45, 0x1D, 0},
}};

} // namespace

M24System::M24System(emu::ControllerDefinition& controller, const Config& config, std::span<const std::uint8_t> roms)
    : config_(config), controller_(controller_link_), keyboard_(KeyboardLink{this}, keyboard_rom_, 128),
      clock_(kTicksPerSecond / 10), axis_x_(controller.add_axis("Mouse X", {-kMouseMost, kMouseMost, 0}, "Mouse")),
      axis_y_(controller.add_axis("Mouse Y", {-kMouseMost, kMouseMost, 0}, "Mouse")) {
  mouse_buttons_ = {controller.add_button("Mouse Left", "Mouse"), controller.add_button("Mouse Middle", "Mouse"),
                    controller.add_button("Mouse Right", "Mouse")};
  if (roms.size() >= 2 * kRomBytes) {
    std::ranges::copy(roms.first(kRomBytes), controller_rom_.begin());
    std::ranges::copy(roms.subspan(kRomBytes, kRomBytes), keyboard_rom_.begin());
  }
  const int weekday = (config.year * 365 + (config.year - 1) / 4) % 7; // right from 1901 to 2099, but for the zero
  clock_.set_time(config.year, 1, 1, weekday == 0 ? 7 : weekday, 0, 0);
  mouse_lines_ = 0x70;
}

void M24System::reset(std::int64_t time) {
  now_ = time;
  controller_time_ = time;
  keyboard_time_ = time;
  full_ = false;
  pending_ = false;
  clock_enabled_ = false;
  keyboard_data_ = true;
  cable_clock_ = true;
  cable_data_ = true;
  clock_low_since_ = kNever;
  keyboard_held_ = false;
  controller_.set_input_line(devices::Tms7000Line::Int1, false);
  (void)controller_.power_on();
  keyboard_.reset();
}

void M24System::update(const emu::InputFrame& input, std::span<const bool> keys) {
  for (std::size_t row = 0; row < kRows; ++row) {
    int down = 0;
    for (std::size_t column = 0; column < kMatrix[row].size(); ++column) {
      const std::size_t code = kMatrix[row][column];
      down |= code != 0 && keys[code] ? 1 << column : 0;
    }
    matrix_[row] = static_cast<std::uint8_t>(down);
  }
  mouse_lines_ = 0;
  for (std::size_t button = 0; button < mouse_buttons_.size(); ++button) {
    mouse_lines_ |= static_cast<std::uint8_t>(input.pressed(mouse_buttons_[button]) ? 0 : 0x10 << button);
  }
  left_x_ = std::clamp(left_x_ + input.axis(axis_x_), -kMostLeft, kMostLeft);
  left_y_ = std::clamp(left_y_ + input.axis(axis_y_), -kMostLeft, kMostLeft);
}

// ---- time ----

void M24System::run_to(std::int64_t time) {
  now_ = time;
  clock_.run_to(time);
  while (controller_time_ < time || keyboard_time_ < time) {
    if (controller_time_ <= keyboard_time_) {
      controller_time_ += controller_.step() * kControllerCycle;
    } else {
      run_keyboard();
    }
  }
}

void M24System::run_keyboard() {
  if (clock_low_since_ != kNever && keyboard_time_ - clock_low_since_ >= kResetHold) {
    keyboard_held_ = true;
    keyboard_data_ = true;
  }
  keyboard_time_ += (keyboard_held_ ? 1 : keyboard_.step()) * kKeyboardCycle;
}

// ---- the controller ----

std::uint8_t M24System::controller_read(std::uint16_t address) {
  constexpr std::uint16_t kRom = 0xF800;
  if (address >= kRom) {
    return controller_rom_[address - kRom];
  }
  if ((address & 0xF000) == 0x8000) {
    controller_.set_input_line(devices::Tms7000Line::Int1, false);
    pending_ = false;
    return to_controller_;
  }
  return 0xFF;
}

void M24System::controller_write(std::uint16_t address, std::uint8_t value) {
  if ((address & 0xF000) == 0xA000) {
    to_processor_ = value;
    full_ = true;
  }
}

std::uint8_t M24System::controller_lines() const {
  int lines = (full_ ? 0 : kLineEmpty) | (clock_enabled_ ? kLineEnabled : 0) | (~driven_ & (kLineClock | kLineData));
  if (!keyboard_data_) {
    lines &= ~kLineData;
  }
  return static_cast<std::uint8_t>(lines);
}

// It pulls a line low with a one.
void M24System::drive_cable(std::uint8_t value) {
  driven_ = value;
  cable_data_ = (value & kLineData) == 0;
  const bool high = (value & kLineClock) == 0;
  if (high == cable_clock_) {
    return;
  }
  cable_clock_ = high;
  if (!high) {
    clock_low_since_ = controller_time_;
    return;
  }
  clock_low_since_ = kNever;
  if (keyboard_held_) {
    keyboard_held_ = false;
    keyboard_.reset();
  }
}

// ---- the keyboard ----

std::uint8_t M24System::keyboard_port() const {
  return static_cast<std::uint8_t>(keyboard_latch_ | (cable_data_ ? 0 : 2));
}

void M24System::set_keyboard_port(std::uint8_t value) {
  constexpr int kDataOut = 0x04;
  // The output comes back on the input beside it. Bits 3 and 4 are lamps, and 6 and 7 are grounded.
  const bool pulled = (value & kDataOut) != 0;
  keyboard_latch_ = static_cast<std::uint8_t>((value & 0x3D) | (pulled ? 2 : 0));
  keyboard_data_ = !pulled;
}

void M24System::choose_key(std::uint8_t value) {
  key_down_ = (matrix_[static_cast<std::size_t>(value >> 3 & 15)] >> (value & 7) & 1) != 0;
}

// Two signals for each direction, a quarter of a cycle apart.
std::uint8_t M24System::mouse_port() {
  if (mouse_reads_ == 0) {
    const int step_x = std::clamp(left_x_, -1, 1);
    const int step_y = std::clamp(left_y_, -1, 1);
    left_x_ -= step_x;
    left_y_ -= step_y;
    phase_x_ = static_cast<std::uint8_t>(phase_x_ + step_x);
    phase_y_ = static_cast<std::uint8_t>(phase_y_ + step_y);
  }
  mouse_reads_ = (mouse_reads_ + 1) % kReadsPerStep;
  const int lines =
      ((phase_x_ + 1) >> 1 & 1) | (phase_x_ & 2) | (phase_y_ >> 1 & 1) << 2 | ((phase_y_ + 1) >> 1 & 1) << 3;
  return static_cast<std::uint8_t>(lines | mouse_lines_ | (key_down_ ? 0x80 : 0));
}

// ---- ports ----

std::uint8_t M24System::read_port(int port) {
  if (port >= 0x10) {
    return clock_.read(port & 15);
  }
  switch (port) {
  case 0:
    full_ = false;
    return to_processor_;
  case 4:
    return static_cast<std::uint8_t>((full_ ? 1 : 0) | (pending_ ? 2 : 0));
  case 6: {
    const int memory = config_.ram_bytes <= 0x20000   ? 0x01 // by the kinds of chips in the two banks
                       : config_.ram_bytes <= 0x40000 ? 0x82
                       : config_.ram_bytes <= 0x80000 ? 0x08
                                                      : 0x89;
    return static_cast<std::uint8_t>(memory | (config_.coprocessor ? 0x10 : 0));
  }
  case 7: {
    constexpr int kFastDrives = 0x02;
    constexpr int kDiskRomInSlot = 0x04;
    constexpr int kColor80 = 0x20;
    const int drives = std::max(config_.drives - 1, 0) << 6;
    return static_cast<std::uint8_t>((config_.large_drives ? 1 : 0) | kFastDrives | kDiskRomInSlot | kColor80 | drives);
  }
  default:
    return 0xFF;
  }
}

void M24System::write_port(int port, std::uint8_t value) {
  if (port >= 0x10) {
    clock_.write(port & 15, value);
  } else if (port == 0) {
    to_controller_ = value;
    pending_ = true;
    controller_.set_input_line(devices::Tms7000Line::Int1, true);
  }
}

void M24System::set_keyboard_clock(bool high) { clock_enabled_ = high; }

void M24System::sync_state(emu::StateArchive& archive) {
  archive.section("m24_system", 1, [&] {
    controller_.sync_state(archive);
    keyboard_.sync_state(archive);
    clock_.sync_state(archive, "clock");
    archive.sync("now", now_);
    archive.sync("controller_time", controller_time_);
    archive.sync("keyboard_time", keyboard_time_);
    archive.sync("to_processor", to_processor_);
    archive.sync("to_controller", to_controller_);
    archive.sync("full", full_);
    archive.sync("pending", pending_);
    archive.sync("clock_enabled", clock_enabled_);
    archive.sync("driven", driven_);
    archive.sync("cable_clock", cable_clock_);
    archive.sync("cable_data", cable_data_);
    archive.sync("keyboard_data", keyboard_data_);
    archive.sync("clock_low_since", clock_low_since_);
    archive.sync("keyboard_held", keyboard_held_);
    archive.sync("keyboard_latch", keyboard_latch_);
    archive.sync("key_down", key_down_);
    archive.sync_array("matrix", std::span(matrix_));
    archive.sync("mouse_lines", mouse_lines_);
    archive.sync("mouse_reads", mouse_reads_);
    archive.sync("left_x", left_x_);
    archive.sync("left_y", left_y_);
    archive.sync("phase_x", phase_x_);
    archive.sync("phase_y", phase_y_);
  });
}

} // namespace vitrine::cores::ibmpc
