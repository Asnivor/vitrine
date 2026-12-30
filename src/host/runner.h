// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "host/frame_digest.h"
#include "host/session.h"
#include "host/typing/typist.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::host {

struct RunOptions {
  std::uint64_t frames = 600;
  // Drive the core with RandomInput(seed); no input at all if unset.
  std::optional<std::uint64_t> input_seed;
  Typist* typist = nullptr;   // types while it has anything to type, over the input
  bool record_frames = true;  // keep every frame's digest in the record
  int look_ahead = 0;         // look this many frames ahead after each (Session::look_ahead): nothing may come out different
  std::uint64_t speed_from = 0; // the first frame of those that RunRecord::speed is about
};

struct FrameRecord {
  std::uint64_t frame = 0;  // the core's frame counter before the frame ran
  FrameDigest digest;
};

// A core-neutral record of a run (plan §12.4): enough to diff two runs, two builds, or two
// emulators. Serialised as JSON.
struct RunRecord {
  std::string core;
  std::string sync_settings;  // canonical JSON
  std::optional<std::uint64_t> input_seed;
  std::uint64_t frames = 0;
  std::uint64_t lag_frames = 0;
  FrameDigest final_digest;
  std::uint64_t run_digest = 0;  // hash over every frame's digest: one number for the whole run
  double elapsed_seconds = 0;
  // The machine's own frames alone, without this runner's digests, from RunOptions::speed_from on.
  struct Speed {
    std::uint64_t frames = 0;
    double seconds = 0;
    double slowest = 0; // the longest frame, in seconds
  } speed;
  std::vector<FrameRecord> per_frame;
};

// Runs `options.frames` frames on an existing session.
[[nodiscard]] RunRecord run(Session& session, const RunOptions& options);

[[nodiscard]] std::string to_json(const RunRecord& record);

struct DeterminismReport {
  bool passed = false;
  std::string check;          // which check failed, empty if passed
  std::uint64_t frame = 0;    // first mismatching frame
  std::string detail;
};

// BizHawk's core-health check, extended. With the same seeded input on every pass:
//  1. replay: run 0..N saving a state at N/2, reload it and replay N/2..N - every frame must match;
//  2. power-on: a second fresh session must match the first frame for frame;
//  3. save/load round trip: the state saved after reloading must equal the original bytes.
[[nodiscard]] DeterminismReport verify_determinism(const emu::CoreFactory& factory,
                                                   const emu::SettingsValues& sync_settings, std::uint64_t frames,
                                                   std::uint64_t input_seed, const SessionOptions& options = {});

} // namespace vitrine::host
