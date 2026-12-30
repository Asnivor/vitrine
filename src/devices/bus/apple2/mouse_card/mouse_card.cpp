// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/bus/a2bus/mouse.cpp (how the card's chips are connected), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/bus/apple2/mouse_card/mouse_card.h"

#include <utility>

namespace vitrine::devices {
namespace {

// The microcontroller's port B.
constexpr std::uint8_t kRight = 0x01;
constexpr std::uint8_t kStepX = 0x02;
constexpr std::uint8_t kDown = 0x04;
constexpr std::uint8_t kStepY = 0x08;
constexpr std::uint8_t kNoInterrupt = 0x40;
constexpr std::uint8_t kButtonUp = 0x80;

// The 6821's port B.
constexpr std::uint8_t kNoSync = 0x01;
constexpr std::uint8_t kPage = 0x0e;

void take_step(std::int32_t& left, std::uint8_t& lines, std::uint8_t step, std::uint8_t forward) {
  if (left == 0) {
    return;
  }
  lines = static_cast<std::uint8_t>(left > 0 ? lines | forward : lines & ~forward);
  lines ^= step;
  left += left > 0 ? -1 : 1;
}

} // namespace

MouseCard::MouseCard(std::vector<std::uint8_t> rom, std::vector<std::uint8_t> program)
    : rom_(std::move(rom)), mcu_(*this, std::move(program)) {
  rom_.resize(kRomSize, 0xff);
  power_on();
}

void MouseCard::power_on() {
  mouse_ = 0;
  left_x_ = left_y_ = 0;
  time_ = step_wait_ = 0;
  sync_ = false;
  pia_.reset();
  mcu_.power_on();
  put_pins();
}

void MouseCard::reset() {
  pia_.reset();
  mcu_.reset();
  put_pins();
}

void MouseCard::step_mouse() {
  take_step(left_x_, mouse_, kStepX, kRight);
  take_step(left_y_, mouse_, kStepY, kDown);
}

void MouseCard::put_pins() {
  pia_.input_a = port_a_;
  pia_.input_b = static_cast<std::uint8_t>(port_c_ << 4 | 0x0e | (sync_ ? 0 : kNoSync));
}

std::uint8_t MouseCard::rom(std::uint8_t offset) const {
  return rom_[static_cast<std::size_t>((pia_.b_output() & pia_.b_direction() & kPage) << 7 | offset)];
}
std::uint8_t MouseCard::read_port(unsigned port) { return pia_.read_access(static_cast<int>(port & 3)); }
void MouseCard::write_port(unsigned port, std::uint8_t value) { pia_.write(static_cast<int>(port & 3), value); }

std::uint8_t MouseCard::mcu_port_in(int port) const {
  switch (port) {
  case 0: return pia_.a_output();
  case 1: return static_cast<std::uint8_t>(mouse_ | 0x30 | kNoInterrupt | (button_ ? 0 : kButtonUp));
  default: return static_cast<std::uint8_t>((pia_.b_output() & pia_.b_direction()) >> 4); // (nothing pulls them up)
  }
}

void MouseCard::mcu_port_out(int port, std::uint8_t value, std::uint8_t direction) {
  const auto pins = static_cast<std::uint8_t>(value | ~direction);
  switch (port) {
  case 0: port_a_ = pins; break;
  case 1: irq_ = (pins & kNoInterrupt) == 0; break;
  default: port_c_ = static_cast<std::uint8_t>(value & direction); break;
  }
  put_pins();
}

void MouseCard::sync_state(emu::StateArchive& ar) {
  ar.section("MouseCard", 1, [&] {
    pia_.sync_state(ar);
    mcu_.sync_state(ar);
    ar.sync("Time", time_);
    ar.sync("StepWait", step_wait_);
    ar.sync("LeftX", left_x_);
    ar.sync("LeftY", left_y_);
    ar.sync("Mouse", mouse_);
    ar.sync("PortA", port_a_);
    ar.sync("PortC", port_c_);
    ar.sync("Button", button_);
    ar.sync("Sync", sync_);
    ar.sync("Irq", irq_);
    if (ar.is_reading()) {
      put_pins();
    }
  });
}

} // namespace vitrine::devices
