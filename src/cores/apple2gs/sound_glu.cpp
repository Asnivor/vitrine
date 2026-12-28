// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2gs.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/sound_glu.h"

namespace vitrine::cores::apple2gs {

SoundGlu::SoundGlu() : doc_(7'159'090, 2) { doc_.set_memory(ram_); }

void SoundGlu::power_on() {
  ram_.fill(0);
  doc_.power_on();
  reset();
}

void SoundGlu::reset() {
  doc_.reset();
  control_ = 0;
  address_ = 0;
  latch_ = 0;
  step_ = Step::Idle;
  queued_ = false;
  last_slot_ = 0;
}

std::uint8_t SoundGlu::peek(int reg) const {
  switch (reg) {
  case kControl: // the volume bits are for writing only
    return static_cast<std::uint8_t>(control_ | 0x1F | (step_ != Step::Idle ? 0x80 : 0));
  case kData:
    return latch_;
  case kAddressLow:
    return static_cast<std::uint8_t>(address_);
  default:
    return static_cast<std::uint8_t>(address_ >> 8);
  }
}

// A read while the GLU is busy is ignored.
void SoundGlu::request_read(std::uint64_t clock) {
  if (step_ == Step::Idle) {
    writing_ = false;
    slot_ = slot_after(clock > clock_ ? clock : clock_);
    step_ = Step::Waiting;
  }
}

void SoundGlu::sync_state(emu::StateArchive& archive) {
  archive.section("Sound GLU", 1, [&] {
    doc_.sync_state(archive);
    archive.sync_array("Ram", std::span(ram_));
    archive.sync("Control", control_);
    archive.sync("Address", address_);
    archive.sync("Latch", latch_);
    archive.sync("Written", written_);
    archive.sync("Held", held_);
    archive.sync("Step", step_);
    archive.sync("Writing", writing_);
    archive.sync("Queued", queued_);
    archive.sync("Clock", clock_);
    archive.sync("Slot", slot_);
    archive.sync("ToRam", to_ram_);
    archive.sync("Low", low_);
    archive.sync("LastRegister", last_register_);
    archive.sync("LastSlot", last_slot_);
  });
}

} // namespace vitrine::cores::apple2gs
