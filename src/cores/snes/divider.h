// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::snes {

// Turns the console's clocks into those of a crystal on the cartridge.
class Divider {
public:
  Divider(int hz, int crystal) : hz_(hz), crystal_(crystal) {}
  int take(int clocks) {
    rest_ += std::int64_t{clocks} * hz_;
    const std::int64_t whole = rest_ / crystal_;
    rest_ -= whole * crystal_;
    return static_cast<int>(whole);
  }
  void reset() { rest_ = 0; }
  void sync_state(emu::StateArchive& archive) { archive.sync("rest", rest_); }

private:
  std::int64_t hz_;
  std::int64_t crystal_;
  std::int64_t rest_ = 0;
};

} // namespace vitrine::cores::snes
