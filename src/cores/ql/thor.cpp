// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/thor.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::ql {
namespace {

constexpr std::uint32_t kRamEnd = 0xc0000;
constexpr std::uint32_t kRom = 0xe0000;
// The registers fill the top of the map. A6 and A7 pick the part, and A4 one of a pair.
constexpr std::uint32_t kRegisters = 0xfc000;
constexpr std::uint32_t kPart = 0xc0;
constexpr std::uint32_t kDrives = 0x00;   // the SCSI port and the WD1772
constexpr std::uint32_t kPorts = 0x40;    // the 6821 and the 6850
constexpr std::uint32_t kClockData = 0x80;
constexpr std::uint32_t kPairSelect = 0x10;
constexpr std::uint32_t kStrobe = 0x20;   // among the ports, any access pulses the printer's strobe
constexpr std::uint32_t kScsiControl = 0x08;

constexpr int kKeyboardRegister(std::uint32_t address) { return static_cast<int>(address >> 3 & 1); }
// The WD1772's two address lines are crossed: its sector register comes before its track register.
constexpr int kDiskRegister(std::uint32_t address) { return static_cast<int>((address & 1) << 1 | (address >> 1 & 1)); }
constexpr int kPortRegister(std::uint32_t address) { return static_cast<int>(address >> 2 & 3); }

// The 6821's port A. The drives' lines and the side's are active low, and either drive's runs both motors.
constexpr std::uint8_t kSideOne = 0x01;
constexpr std::uint8_t kFirstDrive = 0x02;
constexpr std::uint8_t kSecondDrive = 0x04;
constexpr int kFirstMouseButton = 3;
constexpr std::uint8_t kMouseX = 0x40;
constexpr std::uint8_t kMouseY = 0x80;

// The SCSI port's status: the bus's lines as they are, active low.
constexpr std::uint8_t kNoRequest = 0x80;
constexpr std::uint8_t kNoCommand = 0x02;
constexpr std::uint8_t kNoInput = 0x01;

constexpr int kDiskId = 0;
constexpr int kMostMouse = 127;
constexpr int kMouseStepsPerSecond = 4000; // half steps

bool in(std::uint32_t address, std::uint32_t start, std::size_t size) { return address - start < size; }

} // namespace

ThorBoard::ThorBoard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> rom, bool scsi, int clock)
    : rom_(std::move(rom)), ram_(kRamSize), scsi_(scsi), clock_(clock),
      keys_(controller, ibmpc::KeyboardKind::kEnhanced101), hard_disk_(kDiskId, static_cast<std::uint32_t>(clock)) {
  controller_.drives = {&drives[0], &drives[1]};
  controller_.configure_timing(clock);
  controller_.set_external_motor(true);
  mouse_buttons_ = {controller.add_button("Mouse Left", "Mouse"), controller.add_button("Mouse Middle", "Mouse"),
                    controller.add_button("Mouse Right", "Mouse")};
  mouse_axes_ = {controller.add_axis("Mouse X", {-kMostMouse, kMostMouse, 0}, "Mouse"),
                 controller.add_axis("Mouse Y", {-kMostMouse, kMostMouse, 0}, "Mouse")};
  // The clock always starts here, so that a movie plays the same.
  rtc_.set_time(1987, 6, 29, 2, 12, 0, 0);
  power_on();
}

void ThorBoard::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  keyboard_.power_on();
  reset();
}

void ThorBoard::reset() {
  pia_.reset();
  pia_.set_cx1(pia_.b, true, time_); // the printer's acknowledgement, high until it has a byte
  controller_.reset();
  scsi_lines_ = {};
  scsi_lines_.reset = true;
  update_scsi();
  scsi_lines_.reset = false;
  update_scsi();
  keyboard_.power_on();
  keys_.reset();
  look_at_port();
}

bool ThorBoard::waits_for_e(std::uint32_t address) {
  return address >= kRegisters && (address & kPart) == kPorts;
}

bool ThorBoard::interrupt() const {
  return keyboard_.interrupt() || pia_.irqa() || pia_.irqb() || (scsi_ && hard_disk_.lines().request);
}

std::vector<emu::KeyboardRow> ThorBoard::KeyCaps::keyboard_layout() const {
  auto rows = keys_.keyboard_layout();
  for (auto& row : rows) {
    for (auto& key : row.keys) {
      if (key.control == "Key `") {
        key.label = "\u00a3";
      }
    }
  }
  return rows;
}

// ---- the bus ----

std::uint8_t ThorBoard::peek(std::uint32_t address) const {
  if (in(address, kRam, kRamEnd - kRam)) {
    return ram_[address - kRam];
  }
  if (in(address, kRom, rom_.size())) {
    return rom_[address - kRom];
  }
  return address >= kRegisters ? peek_register(address) : 0;
}

std::uint8_t ThorBoard::peek_register(std::uint32_t address) const {
  switch (address & kPart) {
  case kDrives:
    if ((address & kPairSelect) != 0) {
      return controller_.peek(static_cast<int>(address & 3));
    }
    return (address & kScsiControl) != 0 ? scsi_status() : hard_disk_.lines().data;
  case kPorts:
    return (address & kPairSelect) != 0 ? keyboard_.peek(kKeyboardRegister(address)) : pia_.peek(kPortRegister(address));
  case kClockData:
    return rtc_.peek();
  default:
    return 0;
  }
}

std::uint8_t ThorBoard::read(std::uint32_t address) {
  return address >= kRegisters ? read_register(address) : peek(address);
}

std::uint8_t ThorBoard::read_register(std::uint32_t address) {
  switch (address & kPart) {
  case kDrives: {
    if ((address & kPairSelect) != 0) {
      return controller_.read(kDiskRegister(address));
    }
    if ((address & kScsiControl) != 0) {
      return scsi_status();
    }
    if (!scsi_) {
      return 0;
    }
    const std::uint8_t value = hard_disk_.lines().data;
    acknowledge(0);
    return value;
  }
  case kPorts: {
    if ((address & kStrobe) != 0) {
      printer.strobe(true);
      printer.strobe(false);
      pia_.set_cx1(pia_.b, false, time_); // it has the byte at once
      pia_.set_cx1(pia_.b, true, time_);
    }
    polled_ = true;
    if ((address & kPairSelect) != 0) {
      return keyboard_.read(kKeyboardRegister(address));
    }
    look_at_port();
    return pia_.read(kPortRegister(address), time_);
  }
  case kClockData:
    return rtc_.read();
  default:
    return 0;
  }
}

void ThorBoard::write(std::uint32_t address, std::uint8_t value) {
  if (in(address, kRam, kRamEnd - kRam)) {
    ram_[address - kRam] = value;
  } else if (address >= kRegisters) {
    write_register(address, value);
  }
}

void ThorBoard::write_register(std::uint32_t address, std::uint8_t value) {
  switch (address & kPart) {
  case kDrives:
    if ((address & kPairSelect) != 0) {
      controller_.write(kDiskRegister(address), value);
    } else if (scsi_ && (address & kScsiControl) != 0) {
      // A pulse on SEL, with the drive's bit on the bus.
      scsi_lines_.data = value;
      scsi_lines_.select = true;
      update_scsi();
      scsi_lines_.select = false;
      update_scsi();
    } else if (scsi_) {
      acknowledge(value);
    }
    break;
  case kPorts:
    if ((address & kPairSelect) != 0) {
      keyboard_.write(kKeyboardRegister(address), value);
    } else {
      pia_.write(kPortRegister(address), value, time_);
      look_at_port();
    }
    break;
  case kClockData:
    rtc_.write(value);
    break;
  default:
    rtc_.set_address(value);
    break;
  }
}

// ---- the 6821: the drives' lines, the mouse and the printer ----

void ThorBoard::look_at_port() {
  const std::uint8_t lines = pia_.value_a();
  const bool first = (lines & kFirstDrive) == 0;
  const bool second = (lines & kSecondDrive) == 0;
  controller_.select(first ? 0 : second ? 1 : -1, (lines & kSideOne) == 0 ? 1 : 0, !pia_.cb2());
  for (auto& drive : drives) {
    drive.motor_on = first || second;
  }
  printer.data(static_cast<std::uint8_t>(~pia_.value_b()));
}

void ThorBoard::update(const emu::InputFrame& input) {
  keys_.update(input, keyboard_.keyboard);
  for (std::size_t i = 0; i < mouse_axes_.size(); ++i) {
    mouse_[i].steps = std::clamp(mouse_[i].steps + input.axis(mouse_axes_[i]), -kMostMouse, kMostMouse);
  }
  std::uint8_t lines = pia_.a.in_sink;
  for (std::size_t i = 0; i < mouse_buttons_.size(); ++i) {
    const auto bit = static_cast<std::uint8_t>(1 << (kFirstMouseButton + static_cast<int>(i)));
    lines = static_cast<std::uint8_t>(input.pressed(mouse_buttons_[i]) ? lines & ~bit : lines | bit);
  }
  pia_.a.in_sink = lines;
}

void ThorBoard::turn(MouseAxis& axis) {
  if (axis.line) {
    axis.line = false;
  } else if (axis.steps != 0) {
    axis.line = true;
    axis.forwards = axis.steps > 0;
    axis.steps += axis.forwards ? -1 : 1;
  }
}

void ThorBoard::move_mouse() {
  for (auto& axis : mouse_) {
    turn(axis);
  }
  const auto lines = pia_.a.in_sink & ~(kMouseX | kMouseY);
  pia_.a.in_sink = static_cast<std::uint8_t>(lines | (mouse_[0].forwards ? kMouseX : 0) |
                                             (mouse_[1].forwards ? kMouseY : 0));
  pia_.set_cx1(pia_.a, mouse_[0].line, time_);
  if (pia_.a.cx2_in_sink != mouse_[1].line) {
    pia_.a.cx2_in_sink = mouse_[1].line;
    pia_.update_ca2(time_);
  }
}

// ---- the SCSI port ----

std::uint8_t ThorBoard::scsi_status() const {
  if (!scsi_) {
    return 0;
  }
  const auto& lines = hard_disk_.lines();
  return static_cast<std::uint8_t>((lines.request ? 0 : kNoRequest) | (lines.command ? 0 : kNoCommand) |
                                   (lines.input ? 0 : kNoInput));
}

void ThorBoard::update_scsi() { hard_disk_.update(scsi_lines_, static_cast<std::uint64_t>(time_)); }

// Every access to the data register acknowledges its byte.
void ThorBoard::acknowledge(std::uint8_t data) {
  scsi_lines_.data = data;
  scsi_lines_.acknowledge = true;
  update_scsi();
  scsi_lines_.acknowledge = false;
  update_scsi();
}

// ---- emu::SaveRam: the clock chip's battery-backed memory, not its time ----

std::vector<std::uint8_t> ThorBoard::save_ram() const {
  const auto bytes = rtc_.ram();
  return {bytes.begin(), bytes.end()};
}

void ThorBoard::load_save_ram(std::span<const std::uint8_t> data) {
  if (data.size() == devices::Mc146818::kRamSize) {
    rtc_.set_ram(data);
  } else {
    rtc_.set_ram({});
  }
}

// ---- time ----

void ThorBoard::advance(int cycles) {
  time_ += cycles;
  controller_.clock(cycles);
  keyboard_.advance(cycles);
  if (pia_.next_event() <= time_) {
    pia_.run_events(time_);
  }
  if (scsi_ && hard_disk_.busy()) {
    update_scsi();
  }
  constexpr int kMicrosecond = 1'000'000;
  microsecond_phase_ += cycles * kMicrosecond;
  if (microsecond_phase_ >= clock_) {
    rtc_.advance(microsecond_phase_ / clock_);
    microsecond_phase_ %= clock_;
  }
  mouse_phase_ += cycles * kMouseStepsPerSecond;
  if (mouse_phase_ >= clock_) {
    mouse_phase_ -= clock_;
    move_mouse();
  }
}

void ThorBoard::sync_state(emu::StateArchive& archive) {
  archive.section("Thor", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("time", time_);
    archive.sync("microsecond_phase", microsecond_phase_);
    archive.sync("mouse_phase", mouse_phase_);
    archive.sync("polled", polled_);
    for (auto& drive : drives) {
      drive.sync_state(archive);
    }
    controller_.sync_state(archive);
    pia_.sync_state(archive);
    rtc_.sync_state(archive);
    keyboard_.sync_state(archive);
    keys_.sync_state(archive);
    hard_disk_.sync_state(archive);
    printer.sync_state(archive);
    for (auto& axis : mouse_) {
      archive.sync("mouse_steps", axis.steps);
      archive.sync("mouse_forwards", axis.forwards);
      archive.sync("mouse_line", axis.line);
    }
  });
}

} // namespace vitrine::cores::ql
