// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/apu/channel/length_counter.hh, changed for Vitrine (README.md)

#pragma once

namespace nba::core {

class LengthCounter {
public:
  LengthCounter(int default_length) : default_length(default_length) {
    Reset();
  }

  void Reset() {
    enabled = false;
    length = 0;
  }

  void Restart() {
    if(length == 0) {
      length = default_length;
    }
  }

  bool Tick() {
    if(enabled) {
      return --length > 0;
    }
    return true;
  }

  int length = 0;
  bool enabled = false;

private:
  int default_length = 0;
};

} // namespace nba::core
