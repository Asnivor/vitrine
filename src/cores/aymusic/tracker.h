// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::ay {

// One frame (50 Hz) of a tracker module: the AY's registers.
struct TrackerFrame {
  std::array<std::uint8_t, 14> registers{};  // R0-R13
  bool write_envelope_shape = false;          // R13 is written (which restarts the envelope)
};

// A module's replay: a frame at a time. Its state is its own, saved with sync_state for the machine's
// savestates; the module it plays is fixed when it is made. Called once a frame, never per cycle.
class TrackerPlayer {
public:
  virtual ~TrackerPlayer() = default;
  virtual TrackerFrame next_frame() = 0;
  // How many times the song has come back to its loop point.
  [[nodiscard]] virtual int loops() const = 0;
  virtual void sync_state(emu::StateArchive& ar) = 0;
};

// A tracker module, read: what it says of itself, and a player for it.
class TrackerModule {
public:
  virtual ~TrackerModule() = default;
  [[nodiscard]] virtual std::unique_ptr<TrackerPlayer> player() const = 0;

  std::string title, author;
  std::string program;  // the tracker: "ProTracker 3.5", "Sound Tracker"...
};

// The tracker module formats played: ProTracker 3 (.pt3, and Vortex Tracker II), ProTracker 2
// (.pt2) and compiled Sound Tracker (.stc). PT3 is known by its header; PT2 and STC have none, so the
// extension says which, and the module must then read consistently.
[[nodiscard]] bool is_tracker_extension(std::string_view lower_extension);  // ".pt3", ".pt2", ".stc"
// nullopt-like nullptr with `error` if the bytes aren't a module of that kind.
[[nodiscard]] std::shared_ptr<const TrackerModule> parse_tracker_module(std::span<const std::uint8_t> bytes,
                                                                        std::string_view lower_extension,
                                                                        std::string* error = nullptr);
// How many frames the module plays before it first comes back to its loop point, up to `limit` (0
// if it doesn't by then).
[[nodiscard]] std::uint32_t tracker_length(const TrackerModule& module, std::uint32_t limit = 50 * 60 * 30);

} // namespace vitrine::cores::ay
