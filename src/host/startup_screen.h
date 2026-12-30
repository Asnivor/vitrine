// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::host {

// A machine's start-up screen ("© 1982 Sinclair Research Ltd"), for the start screen. Taken by running the machine
// with nothing inserted, using the user's own firmware, so none is shipped: many are their makers' artwork.
struct StartupScreen {
  enum class Result {
    Shown,      // `png` has it
    Nothing,    // the machine showed nothing (a console waiting for its cartridge)
    Cancelled,
  };
  Result result = Result::Nothing;
  std::vector<std::byte> png;
  int shown_width = 0, shown_height = 0; // the shape it is seen in (the PNG has the machine's own pixels)
  std::uint64_t frame = 0; // the frame it was taken at
};

struct StartupScreenLimits {
  std::uint64_t frames = 3000;  // give up waiting for a steady picture, and take the last one that showed something
  std::uint64_t steady = 150;   // frames a picture stays the same (but for a blinking cursor) to be the start-up screen
  double seconds = 0.0;         // of real time, as `frames`; 0: no limit
};

// True if the picture has something to show: more than one colour, and more than a border round an empty screen,
// or than one even pattern of dots.
[[nodiscard]] bool has_detail(const emu::VideoView& video);

// Runs the machine until its picture settles. Throws as host::Session does (missing firmware). `cancel` may be set
// from another thread, and is looked at every frame.
[[nodiscard]] StartupScreen capture_startup_screen(const emu::CoreFactory& factory, const emu::SettingsValues& sync,
                                                   emu::FirmwareProvider firmware, const StartupScreenLimits& limits = {},
                                                   const std::atomic<bool>* cancel = nullptr);

} // namespace vitrine::host
