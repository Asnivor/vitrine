// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/machine/pseudovia.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/io/pseudovia/pseudovia.h"

namespace vitrine::devices {

void PseudoVia::reset() {
  port_b_ = 0;
  config_ = 0;
  slots_ = 0x7f;
  latched_ = 0;
  video_ = 0;
  slot_enable_ = 0;
  enable_ = 0;
  sound_line_ = false;
}

// The slots' flag follows their lines: it can't be cleared while an enabled one asks.
int PseudoVia::flags() const {
  constexpr int kSlotLines = 0x78;
  const bool any = (~slots_ & slot_enable_ & kSlotLines) != 0;
  const bool sound = model_ == Model::kV8 && sound_line_;
  return latched_ | (any ? kAnySlot : 0) | (sound ? kSound : 0);
}

std::uint8_t PseudoVia::read(int reg) const {
  constexpr int kMonitorBits = 0x38;
  constexpr int kAnyFlag = 0x80;
  constexpr int kV8ConfigHigh = 0x04;
  switch (reg & 0x13) {
  case kPortB: return port_b_;
  case kConfig: return static_cast<std::uint8_t>(config_ | (model_ == Model::kV8 ? kV8ConfigHigh : 0));
  case kSlots: return slots_;
  case kFlags: return static_cast<std::uint8_t>(flags() | (pending() != 0 ? kAnyFlag : 0));
  case kVideo: return static_cast<std::uint8_t>((video_ & ~kMonitorBits) | (monitor_ << 3));
  case kSlotEnable: return slot_enable_;
  case kEnable: return enable_;
  default: return 0;
  }
}

void PseudoVia::set_or_clear(std::uint8_t& enables, std::uint8_t value) {
  const int bits = value & 0x7f;
  enables = static_cast<std::uint8_t>((value & 0x80) != 0 ? enables | bits : enables & ~bits);
}

void PseudoVia::write(int reg, std::uint8_t value) {
  constexpr int kEverything = 0xff;
  constexpr std::uint8_t kEveryInterrupt = 0x1f;
  switch (reg & 0x13) {
  case kPortB: port_b_ = value; break;
  case kConfig: config_ = value; break;
  case kSlots: slots_ = static_cast<std::uint8_t>(slots_ | (value & kVideoLine)); break;
  case kFlags: latched_ = static_cast<std::uint8_t>(latched_ & ~value); break;
  case kVideo: video_ = value; break;
  case kSlotEnable: set_or_clear(slot_enable_, value); break;
  case kEnable:
    set_or_clear(enable_, value);
    if (model_ == Model::kRbv && value == kEverything) {
      enable_ = kEveryInterrupt; // the IIci's ROM checks for it
    }
    break;
  default: break;
  }
}

void PseudoVia::set_slot(int line, bool on) {
  slots_ = static_cast<std::uint8_t>(on ? slots_ & ~line : slots_ | line);
}
// The RBV takes the edge, and the V8 the level.
void PseudoVia::set_sound(bool on) {
  if (model_ == Model::kRbv && on && !sound_line_) {
    latched_ |= kSound;
  }
  sound_line_ = on;
}
void PseudoVia::set_scsi(bool interrupt, bool request) {
  latched_ = static_cast<std::uint8_t>((latched_ & ~(kScsiInterrupt | kScsiRequest)) |
                                       (interrupt ? kScsiInterrupt : 0) | (request ? kScsiRequest : 0));
}

void PseudoVia::sync_state(emu::StateArchive& archive) {
  archive.section("PseudoVia", 1, [&] {
    archive.sync("PortB", port_b_);
    archive.sync("Config", config_);
    archive.sync("Slots", slots_);
    archive.sync("Latched", latched_);
    archive.sync("Video", video_);
    archive.sync("SlotEnable", slot_enable_);
    archive.sync("Enable", enable_);
    archive.sync("SoundLine", sound_line_);
  });
}

} // namespace vitrine::devices
