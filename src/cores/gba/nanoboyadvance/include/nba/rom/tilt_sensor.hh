// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <nba/archive.hh>
#include <nba/integer.hh>

namespace nba {

// The accelerometer of Yoshi's and Koro Koro Puzzle's cartridges, where others have their RAM: 55h and AAh ask for a
// reading, and the two axes of 12 bits come in bytes, with a bit that says that they are ready.
struct TiltSensor {
  static constexpr int kLevel = 0x3A0;

  // From level, in the sensor's steps; about 0xD0 of them are the pull of the earth.
  void SetTilt(int x, int y) {
    tilt_x = x;
    tilt_y = y;
  }

  void Reset() { asked = false; }

  auto Read(u32 address) const -> u8 {
    switch(address & 0xFF00) {
      case 0x8200: return u8(latch_x);
      case 0x8300: return u8(latch_x >> 8 | 0x80);
      case 0x8400: return u8(latch_y);
      case 0x8500: return u8(latch_y >> 8);
      default: return 0xFF;
    }
  }

  void Write(u32 address, u8 value) {
    switch(address & 0xFF00) {
      case 0x8000: {
        if(value == 0x55) {
          asked = true;
        }
        break;
      }
      case 0x8100: {
        if(value == 0xAA && asked) {
          asked = false;
          latch_x = u16((kLevel + tilt_x) & 0xFFF);
          latch_y = u16((kLevel + tilt_y) & 0xFFF);
        }
        break;
      }
      default: break;
    }
  }

  void Sync(Archive& archive) {
    archive.sync("tilt_asked", asked);
    archive.sync("tilt_x", latch_x);
    archive.sync("tilt_y", latch_y);
  }

private:
  bool asked = false;
  u16 latch_x = kLevel;
  u16 latch_y = kLevel;
  int tilt_x = 0;
  int tilt_y = 0;
};

} // namespace nba
