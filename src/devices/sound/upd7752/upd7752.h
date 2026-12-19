// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

namespace vitrine::devices {

// NEC speech LSI used in the PC-6001mkII. External message handshake
// only. Parameters are accepted synchronously, without synthesising audio.
class Upd7752 {
public:
  void reset();
  void write(int port, std::uint8_t value);
  std::uint8_t read(int port) const;
  void sync_state(emu::StateArchive& archive);

private:
  std::uint8_t status_ = 0, mode_ = 0, frames_ = 0, parameter_ = 0;
};
} // namespace vitrine::devices
