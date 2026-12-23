// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string_view>

namespace vitrine::cores::pc98 {

enum class Processor { V30, I80286, I80386Sx, I80486 };

// Which of the two families the clocks belong to: the timer runs at 2.4576 MHz in one and 1.9968 MHz in the other.
enum class ClockFamily { k5MHz, k8MHz };

enum class HardDiskBus { None, Sasi, Ide };

enum class SoundKind { None, k26K, k86, SpeakBoard };

// What a computer is made of, as the board needs to know it.
struct Machine {
  std::string_view model;
  Processor processor;
  int cpu_ticks; // of a clock
  ClockFamily family;
  std::uint32_t address_mask;
  bool egc;
  bool has_itf; // a second ROM, with the power-on test, over the top of the first
  bool keyboard_commands;
  bool three_mode; // drives that take 1.44 MB disks
  bool three_half_inch;
  HardDiskBus hard_disks;
  bool soft_switches;   // battery-backed switches in place of the DIP switches
  bool rom_overlay;     // port 43F puts other parts of the ROM over its top 32 KB
  bool scan_31khz;      // port 9A8 chooses the line rate
  bool pegc;            // the PC-9821's 256 colours
  bool cd;              // a CD-ROM drive on the second IDE cable
  bool coprocessor;     // the 80486DX's own x87
  bool hidden_switches; // the PC-9821As's, behind ports 468 to 46C
};

} // namespace vitrine::cores::pc98
