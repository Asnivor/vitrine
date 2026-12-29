// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) Kevin Thacker (MAME's PCW driver)
// Derived from: MAME @ db241df3f0
//               src/mame/amstrad/pcw.cpp (license:GPL-2.0+, copyright-holders:Kevin Thacker): see printer.h.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/pcw/printer.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::pcw {

namespace {

constexpr std::array<std::uint8_t, 4> kHalfStep = {0x01, 0x02, 0x04, 0x08};
constexpr std::array<std::uint8_t, 4> kFullStep = {0x03, 0x06, 0x0C, 0x09};

std::vector<std::uint8_t> patched(std::span<const std::uint8_t> rom) {
  std::vector<std::uint8_t> v(rom.begin(), rom.end());
  // At power-on the controller feeds the Z80 the boot program over the bus; the core puts the program in RAM itself,
  // so the controller starts where it goes once that is done (MAME's patch: JMP 009 becomes JMP 040).
  if (v.size() > 1) {
    v[1] = 0x40;
  }
  return v;
}

} // namespace

Printer8041::Printer8041(std::span<const std::uint8_t> rom)
    : rom_(patched(rom)), mcu_(Link{this}, std::span<const std::uint8_t>(rom_.data(), std::min<std::size_t>(rom_.size(), 0x400)), 64,
                              devices::Mcs48<Link>::Variant::Upi41) {}

void Printer8041::reset(std::int64_t now_cycles) {
  time_ = now_cycles * kUnits;
  stepper_due_ = pins_due_ = -1;
  pins_ = 0;
  p2_ = p2_prev_ = 0;
  shift_ = shift_output_ = 0;
  head_motor_ = feed_motor_ = 0;
  headpos_ = 0; // (the head at the left margin)
  paper_feed_ = 0;
  mcu_.reset();
}

void Printer8041::catch_up(std::int64_t now_cycles) {
  const auto target = now_cycles * kUnits;
  while (time_ < target) {
    if (stepper_due_ >= 0 && time_ >= stepper_due_) {
      stepper_due_ = -1;
      stepper();
    }
    if (pins_due_ >= 0 && time_ >= pins_due_) {
      pins_due_ = -1;
      fire_pins();
    }
    time_ += mcu_.step() * kMcuCycle;
  }
}

void Printer8041::end_frame(std::int64_t frame_cycles) {
  const auto d = frame_cycles * kUnits;
  time_ -= d;
  if (stepper_due_ >= 0) {
    stepper_due_ -= d;
  }
  if (pins_due_ >= 0) {
    pins_due_ -= d;
  }
}

// P1: the pins 1-8 (low fires); P2: b0 pin 9, b1 the shift register's clock, b2 its data, b3 its strobe (to the
// steppers, through the stepper monostable), b4 the head's motor, b5 the paper's motor, b6 fire (through the pins'
// monostable), b7 in: the bail bar (in).
std::uint8_t Printer8041::Link::port_in(int port) {
  if (port == 1) {
    return static_cast<std::uint8_t>(p->pins_ & 0xFF);
  }
  return static_cast<std::uint8_t>(0x80 | (p->p2_ & 0x70) | ((p->pins_ & 0x100) != 0 ? 0x01 : 0x00) | 0x0E);
}

void Printer8041::Link::port_out(int port, std::uint8_t v) {
  if (port == 1) {
    p->pins_ = static_cast<std::uint16_t>((p->pins_ & 0x100) | v);
  } else {
    p->p2_written(v);
  }
}

void Printer8041::p2_written(std::uint8_t v) {
  p2_ = v & 0x70;
  if ((p2_prev_ & 0x02) == 0 && (v & 0x02) != 0) { // the shift register's clock rising
    shift_ = static_cast<std::uint8_t>((shift_ << 1) | ((v & 0x04) != 0 ? 1 : 0));
  }
  if ((v & 0x08) != 0) { // its strobe: the steppers move after the monostable's time
    shift_output_ = shift_;
    stepper_due_ = time_ + kStepperDelay;
  }
  if ((v & 0x40) != 0) {
    pins_due_ = time_ + kPinsDelay;
  }
  pins_ = static_cast<std::uint16_t>((v & 0x01) != 0 ? pins_ | 0x100 : pins_ & ~0x100);
  p2_prev_ = v;
}

void Printer8041::stepper() {
  if ((p2_ & 0x10) == 0) { // the head's motor
    const auto state = static_cast<std::uint8_t>((shift_output_ >> 4) & 0x0F);
    if (state == kFullStep[(head_motor_ + 1) & 3]) {
      headpos_ = static_cast<std::int16_t>(headpos_ + 2);
      ++head_motor_;
    }
    if (state == kHalfStep[(head_motor_ + 1) & 3]) {
      headpos_ = static_cast<std::int16_t>(headpos_ + 1);
      ++head_motor_;
    }
    if (state == kFullStep[(head_motor_ - 1) & 3]) {
      headpos_ = static_cast<std::int16_t>(headpos_ - 2);
      --head_motor_;
    }
    if (state == kHalfStep[(head_motor_ - 1) & 3]) {
      headpos_ = static_cast<std::int16_t>(headpos_ - 1);
      --head_motor_;
    }
    headpos_ = static_cast<std::int16_t>(std::clamp<int>(headpos_, 0, kWidth));
    head_motor_ &= 3;
    p2_ |= 0x10;
  }
  if ((p2_ & 0x20) == 0) { // the paper's motor
    const auto state = static_cast<std::uint8_t>(shift_output_ & 0x0F);
    if (state == kFullStep[(feed_motor_ + 1) & 3] || state == kHalfStep[(feed_motor_ + 1) & 3]) {
      ++paper_feed_;
      ++feed_motor_;
    }
    feed_motor_ &= 3;
    p2_ |= 0x20;
  }
}

void Printer8041::fire_pins() {
  if ((pins_ & 0x1FF) != 0x1FF) {
    ++pins_fired_;
  }
  p2_ |= 0x40;
}

void Printer8041::sync_state(emu::StateArchive& ar) {
  ar.section("printer8041", 1, [&] {
    ar.sync("time", time_);
    ar.sync("stepper_due", stepper_due_);
    ar.sync("pins_due", pins_due_);
    ar.sync("pins", pins_);
    ar.sync("p2", p2_);
    ar.sync("p2_prev", p2_prev_);
    ar.sync("shift", shift_);
    ar.sync("shift_output", shift_output_);
    ar.sync("head_motor", head_motor_);
    ar.sync("feed_motor", feed_motor_);
    ar.sync("headpos", headpos_);
    ar.sync("paper_feed", paper_feed_);
    mcu_.sync_state(ar);
  });
}

} // namespace vitrine::cores::pcw
