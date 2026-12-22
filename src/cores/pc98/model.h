// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string_view>

namespace vitrine::cores::pc98 {

enum class Processor { V30, I80286, I80386Sx, I80486 };

// Which of the two families the clocks belong to: the timer runs at 2.4576 MHz in one and 1.9968 MHz in the other.
enum class ClockFamily { k5MHz, k8MHz };

enum class SoundKind { None, k26K, k86, SpeakBoard };

// What a computer is made of, as the board needs to know it.
struct Machine {
  std::string_view model;
  Processor processor;
  int cpu_ticks; // of a clock
  ClockFamily family;
  std::uint32_t address_mask;
  bool egc;
  bool has_itf;        // a second ROM, with the power-on test, over the top of the first
  bool keyboard_commands;
  bool three_mode;     // drives that take 1.44 MB disks
};

} // namespace vitrine::cores::pc98
