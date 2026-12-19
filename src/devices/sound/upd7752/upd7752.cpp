// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Angelo Salese
// Derived from: MAME src/devices/sound/upd7752.cpp (external message register descriptions)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd7752/upd7752.h"

namespace vitrine::devices {
namespace {
enum Register { kParameter = 0, kMode = 2, kCommand = 3 };
constexpr int kExternal = 0x20, kRequest = 0x40, kBusy = 0x80;
constexpr int kExternalMessage = 0xFE, kStop = 0xFF;
} // namespace

void Upd7752::reset() { status_ = mode_ = frames_ = parameter_ = 0; }

std::uint8_t Upd7752::read(int port) const { return (port & 3) == kParameter ? status_ : 0xFF; }

void Upd7752::write(int port, std::uint8_t value) {
  switch (port & 3) {
  case kMode:
    mode_ = value & 7; // frame period and rate
    break;
  case kCommand:
    if (value == kExternalMessage) {
      status_ = kExternal | kRequest;
      frames_ = 0;
    } else if (value == kStop) {
      status_ = 0;
    }
    break;
  case kParameter:
    if ((status_ & kExternal) == 0) {
      return;
    }
    if (frames_ == 0) {
      frames_ = value >> 3; // N1, zero terminates an external message
      status_ = frames_ == 0 ? 0 : kExternal | kRequest | kBusy;
    } else {
      parameter_ = value; // amplitude, fricative and pitch
      --frames_;
    }
    break;
  }
}

void Upd7752::sync_state(emu::StateArchive& archive) {
  archive.section("upd7752", 1, [&] {
    archive.sync("status", status_);
    archive.sync("mode", mode_);
    archive.sync("frames", frames_);
    archive.sync("parameter", parameter_);
  });
}
} // namespace vitrine::devices
