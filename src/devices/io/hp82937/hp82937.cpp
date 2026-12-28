// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/devices/bus/hp80_io/82937.cpp and src/devices/machine/1mb5.cpp (the translator chip's
// registers and flags, and how the 8049's ports, the latch and the cable's drivers are wired)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine: see hp82937.h.

#include "devices/io/hp82937/hp82937.h"

namespace vitrine::devices {

namespace {

constexpr int kMcuRam = 128; // an 8049's

} // namespace

Hp82937::Hp82937(std::span<const std::uint8_t> rom, AmigoDrive& unit, int host_clock_hz)
    : unit_(unit), mcu_(Link{this}, rom, kMcuRam), host_clock_hz_(host_clock_hz) {}

void Hp82937::reset() {
  status_ = 0;
  control_ = 0;
  input_ = 0;
  output_ = 0;
  input_full_ = false;
  output_full_ = false;
  halt_enabled_ = false;
  service_ = false;
  attention_ = true;
  halt_ = false;
  owed_ = 0;
  mcu_reset_ = false;
  set_mcu_reset(true);
}

// While its reset is held the 8049 stands still and the card's latch is clear.
void Hp82937::set_mcu_reset(bool on) {
  if (on == mcu_reset_) {
    return;
  }
  mcu_reset_ = on;
  if (on) {
    mcu_.reset();
    latch_ = 0;
    drive_cable();
  }
}

// ---- the computer's side of the translator ----

std::uint8_t Hp82937::read(unsigned reg) {
  if ((reg & 1) == 0) {
    return static_cast<std::uint8_t>((status_ & 0x7E) | (output_full_ ? 0x80 : 0) | (input_full_ ? 0x01 : 0));
  }
  input_full_ = false;
  update_halt();
  return input_;
}

void Hp82937::write(unsigned reg, std::uint8_t value) {
  if ((reg & 1) == 0) {
    control_ = value;
    set_mcu_reset((value & 0x80) != 0);
    attention_ = (value & 0x01) == 0;
  } else {
    output_ = value;
    output_full_ = true;
    update_halt();
  }
}

// ---- the 8049's side ----

std::uint8_t Hp82937::mcu_read(std::uint8_t address) {
  switch (address & 3) {
  case 0:
    return static_cast<std::uint8_t>((control_ & 0x7E) | (output_full_ ? 0x80 : 0) | (input_full_ ? 0x01 : 0));
  case 1:
    output_full_ = false;
    update_halt();
    return output_;
  case 3:
    return kSwitches;
  default:
    return 0xFF;
  }
}

void Hp82937::mcu_write(std::uint8_t address, std::uint8_t value) {
  switch (address & 3) {
  case 0:
    if ((status_ & 0x01) == 0 && (value & 0x01) != 0) {
      service_ = true; // the computer's interrupt
    }
    status_ = value;
    halt_enabled_ = (value & 0x80) != 0;
    update_halt();
    break;
  case 1:
    input_ = value;
    input_full_ = true;
    update_halt();
    break;
  case 3:
    latch_ = value;
    pins_changed();
    break;
  default:
    break;
  }
}

// Port 1 as its pins are: the card's receivers put the cable's lines on those that it doesn't drive.
std::uint8_t Hp82937::read_p1() const {
  const HpibLines& far = unit_.lines();
  std::uint8_t pins = kIfc | kRen; // the system controller drives these two itself
  if ((latch_ & kControllerActive) == 0 || far.srq) {
    pins |= kSrq;
  }
  if (internal_atn_) {
    pins |= kAtn;
  }
  const bool ndac = (latch_ & kEnableNdac) == 0 || internal_atn_;
  if (talker_out_) {
    pins |= kEoi | kDav;
    if (ndac && far.ndac) {
      pins |= kNdac;
    }
    if (far.nrfd) {
      pins |= kNrfd;
    }
  } else {
    if (far.eoi) {
      pins |= kEoi;
    }
    if (far.dav) {
      pins |= kDav;
    }
    if (ndac) {
      pins |= kNdac;
    }
    pins |= kNrfd;
  }
  return pins;
}

std::uint8_t Hp82937::read_dio() const { return dio_out_ ? std::uint8_t{0xFF} : unit_.lines().dio; }

// The 8049 changed a port or the latch: the cable follows, and the unit answers until nothing moves.
void Hp82937::pins_changed() {
  if (settling_) {
    return;
  }
  settling_ = true;
  constexpr int kRounds = 4;
  for (int round = 0; round < kRounds; ++round) {
    drive_cable();
    const HpibLines before = unit_.lines();
    unit_.update(host_);
    if (unit_.lines() == before) {
      break;
    }
  }
  drive_cable();
  settling_ = false;
}

void Hp82937::drive_cable() {
  const HpibLines& far = unit_.lines();
  const std::uint8_t p1 = mcu_.p1();
  const bool controller = (latch_ & kControllerActive) != 0;
  HpibLines out;
  internal_atn_ = (p1 & kAtn) != 0;
  if (controller) {
    out.atn = internal_atn_;
  } else {
    internal_atn_ = internal_atn_ && far.atn;
    out.srq = (p1 & kSrq) != 0;
  }
  talker_out_ = (controller && !internal_atn_) || ((latch_ & kTalkerActive) != 0 && internal_atn_);
  if (talker_out_) {
    out.dav = (p1 & kDav) != 0;
    out.eoi = (p1 & kEoi) != 0;
  } else {
    out.nrfd = (p1 & kNrfd) != 0;
    out.ndac = (p1 & kNdac) != 0 && !((latch_ & kEnableNdac) != 0 && !internal_atn_);
  }
  // the system controller's own two lines
  const bool ren = (p1 & kRen) != 0;
  out.ren = ren;
  out.ifc = (p1 & kIfc) != 0;
  dio_out_ = (internal_atn_ || (out.eoi && far.eoi)) && talker_out_;
  out.dio = dio_out_ ? mcu_.p2() : std::uint8_t{0xFF};
  host_ = out;
  mcu_irq_ = ((latch_ & kIfcInterrupt) != 0 && !(out.ifc && far.ifc)) || ((latch_ & kRenInterrupt) != 0 && ren) ||
             ((latch_ & kAtnInterrupt) != 0 && !internal_atn_);
}

void Hp82937::run(int host_cycles) {
  owed_ += static_cast<std::int64_t>(host_cycles) * kMcuCyclesASecond;
  while (owed_ >= host_clock_hz_) {
    const int cycles = mcu_reset_ ? 1 : mcu_.step();
    owed_ -= static_cast<std::int64_t>(cycles) * host_clock_hz_;
  }
}

void Hp82937::sync_state(emu::StateArchive& archive) {
  archive.section("hp82937", 1, [&] {
    mcu_.sync_state(archive);
    archive.sync("owed", owed_);
    archive.sync("status", status_);
    archive.sync("control", control_);
    archive.sync("input", input_);
    archive.sync("output", output_);
    archive.sync("input_full", input_full_);
    archive.sync("output_full", output_full_);
    archive.sync("halt_enabled", halt_enabled_);
    archive.sync("service", service_);
    archive.sync("attention", attention_);
    archive.sync("mcu_reset", mcu_reset_);
    archive.sync("halt", halt_);
    archive.sync("latch", latch_);
    archive.sync("internal_atn", internal_atn_);
    archive.sync("talker_out", talker_out_);
    archive.sync("dio_out", dio_out_);
    archive.sync("mcu_irq", mcu_irq_);
    archive.sync("host_dio", host_.dio);
    archive.sync("host_atn", host_.atn);
    archive.sync("host_eoi", host_.eoi);
    archive.sync("host_dav", host_.dav);
    archive.sync("host_nrfd", host_.nrfd);
    archive.sync("host_ndac", host_.ndac);
    archive.sync("host_ifc", host_.ifc);
    archive.sync("host_ren", host_.ren);
    archive.sync("host_srq", host_.srq);
  });
}

} // namespace vitrine::devices
