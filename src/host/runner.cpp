// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/runner.h"

#include "common/hash.h"
#include "host/input_generator.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <format>

namespace vitrine::host {

namespace {

void fold(Fnv1a64& h, const FrameDigest& d) {
  const std::uint64_t parts[3] = {d.video, d.audio, d.lagged ? 1u : 0u};
  h.update(std::as_bytes(std::span(parts)));
}

// Runs frames [first, last) from the session's current state, appending digests.
void run_span(Session& session, const RandomInput* input_gen, std::uint64_t first, std::uint64_t last,
              std::vector<FrameDigest>& out) {
  auto input = session.make_input();
  for (std::uint64_t f = first; f < last; ++f) {
    if (input_gen != nullptr) {
      input_gen->fill(input, f);
    }
    session.run_frame(input);
    out.push_back(session.digest());
  }
}

std::string describe(const FrameDigest& a, const FrameDigest& b) {
  return std::format("video {} vs {}, audio {} vs {}, lag {} vs {}", to_hex(a.video), to_hex(b.video),
                     to_hex(a.audio), to_hex(b.audio), a.lagged, b.lagged);
}

} // namespace

RunRecord run(Session& session, const RunOptions& options) {
  RunRecord record;
  record.core = session.factory().info().id;
  record.sync_settings = session.sync_settings().to_json();
  record.input_seed = options.input_seed;

  std::optional<RandomInput> input_gen;
  if (options.input_seed) {
    input_gen.emplace(session.controller(), *options.input_seed);
  }
  auto input = session.make_input();
  Fnv1a64 run_hash;
  if (options.record_frames) {
    record.per_frame.reserve(static_cast<std::size_t>(options.frames));
  }

  const auto start = std::chrono::steady_clock::now();
  for (std::uint64_t i = 0; i < options.frames; ++i) {
    const std::uint64_t frame = session.core().counters().frame;
    if (input_gen) {
      input_gen->fill(input, frame);
    }
    if (options.typist != nullptr) {
      options.typist->fill(input);
    }
    const auto frame_start = std::chrono::steady_clock::now();
    session.run_frame(input);
    if (i >= options.speed_from) {
      const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - frame_start).count();
      ++record.speed.frames;
      record.speed.seconds += took;
      record.speed.slowest = std::max(record.speed.slowest, took);
    }
    const FrameDigest d = session.digest();
    fold(run_hash, d);
    if (d.lagged) {
      ++record.lag_frames;
    }
    if (options.record_frames) {
      record.per_frame.push_back({frame, d});
    }
    record.final_digest = d;
    (void)session.look_ahead(input, options.look_ahead);
  }
  record.elapsed_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  record.frames = options.frames;
  record.run_digest = run_hash.value();
  return record;
}

std::string to_json(const RunRecord& record) {
  nlohmann::ordered_json j;
  j["format"] = "vitrine-run-record";
  j["version"] = 1;
  j["core"] = record.core;
  j["sync_settings"] = nlohmann::ordered_json::parse(record.sync_settings);
  j["input_seed"] = record.input_seed ? nlohmann::ordered_json(*record.input_seed) : nlohmann::ordered_json(nullptr);
  j["frames"] = record.frames;
  j["lag_frames"] = record.lag_frames;
  j["run_digest"] = to_hex(record.run_digest);
  j["final"] = {{"video", to_hex(record.final_digest.video)}, {"audio", to_hex(record.final_digest.audio)}};
  j["elapsed_seconds"] = record.elapsed_seconds;
  j["fps"] = record.elapsed_seconds > 0 ? static_cast<double>(record.frames) / record.elapsed_seconds : 0.0;
  auto frames = nlohmann::ordered_json::array();
  for (const auto& f : record.per_frame) {
    frames.push_back({{"f", f.frame},
                      {"video", to_hex(f.digest.video)},
                      {"audio", to_hex(f.digest.audio)},
                      {"lag", f.digest.lagged}});
  }
  j["per_frame"] = std::move(frames);
  return j.dump(1);
}

DeterminismReport verify_determinism(const emu::CoreFactory& factory, const emu::SettingsValues& sync_settings,
                                     std::uint64_t frames, std::uint64_t input_seed, const SessionOptions& options) {
  const emu::SettingsValues settings(factory.settings_schema());
  const std::uint64_t mid = frames / 2;

  // Pass A: power-on to N, saving a state at N/2.
  Session a(factory, sync_settings, settings, options);
  const RandomInput input_gen(a.controller(), input_seed);
  std::vector<FrameDigest> first;
  first.reserve(static_cast<std::size_t>(frames));
  run_span(a, &input_gen, 0, mid, first);
  const auto state = a.save_state();
  run_span(a, &input_gen, mid, frames, first);

  // 1. Reload the N/2 state and replay.
  a.load_state(state);
  const auto reloaded = a.save_state();
  std::vector<FrameDigest> replay;
  run_span(a, &input_gen, mid, frames, replay);
  for (std::uint64_t f = mid; f < frames; ++f) {
    const auto& x = first[static_cast<std::size_t>(f)];
    const auto& y = replay[static_cast<std::size_t>(f - mid)];
    if (!(x == y)) {
      return {false, "replay from savestate", f, describe(x, y)};
    }
  }

  // 2. A second, independent power-on.
  Session b(factory, sync_settings, settings, options);
  std::vector<FrameDigest> second;
  run_span(b, &input_gen, 0, frames, second);
  for (std::uint64_t f = 0; f < frames; ++f) {
    const auto& x = first[static_cast<std::size_t>(f)];
    const auto& y = second[static_cast<std::size_t>(f)];
    if (!(x == y)) {
      return {false, "second power-on", f, describe(x, y)};
    }
  }

  // 3. Save -> load -> save must reproduce the state exactly.
  if (reloaded != state) {
    return {false, "state round trip", mid, "the state saved after loading differs from the state loaded"};
  }

  return {true, {}, 0, {}};
}

} // namespace vitrine::host
