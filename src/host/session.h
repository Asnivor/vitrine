// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "host/frame_digest.h"
#include "host/rewind/rewinder.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::host {

struct SessionOptions {
  bool deterministic = true;
};

// The emulator minus the window: one running core plus everything the host layers around it.
// Contains no UI, no GPU, no audio device and no threads, so the GUI, the headless CLI and tests
// all drive exactly the same code (plan §4). Phase 1 covers the core lifecycle, frames and
// in-memory states; input chain, movies, rewind and A/V dumping attach here in later phases.
class Session {
public:
  // Throws on failure: invalid settings, missing firmware, core construction errors.
  Session(const emu::CoreFactory& factory, emu::SettingsValues sync_settings, emu::SettingsValues settings,
          SessionOptions options = {});

  [[nodiscard]] const emu::CoreFactory& factory() const { return *factory_; }
  [[nodiscard]] emu::Core& core() { return *core_; }
  [[nodiscard]] const emu::Core& core() const { return *core_; }
  [[nodiscard]] const emu::ControllerDefinition& controller() const { return core_->controller(); }
  [[nodiscard]] const emu::SettingsValues& sync_settings() const { return sync_settings_; }
  [[nodiscard]] const emu::SettingsValues& settings() const { return settings_; }

  // An input frame shaped for this core's controller, all controls at rest.
  [[nodiscard]] emu::InputFrame make_input() const { return emu::InputFrame(controller()); }

  emu::FrameResult run_frame(const emu::InputFrame& input, emu::RunFlags flags = {});

  // Digest of the most recent frame's video and audio.
  [[nodiscard]] FrameDigest digest() const;

  void put_settings(emu::SettingsValues settings);

  // A complete savestate: a session header (core id + canonical SyncSettings JSON) and the core's
  // state. Loading rejects a state from another core or with different SyncSettings, and on any
  // failure restores the core to exactly how it was before the attempt. A successful load is a jump
  // to another timeline, so it empties the rewind buffer.
  [[nodiscard]] std::vector<std::byte> save_state();
  void load_state(std::span<const std::byte> state);

  // The state as text, for diffing.
  [[nodiscard]] std::string dump_state_text();

  // ---- rewind (plan §8.2) ----
  // While enabled, a state is captured before frames, at the rewinder's interval.
  void enable_rewind(const RewindConfig& config);
  void disable_rewind() { rewinder_.reset(); }
  // BizHawk's "Toggle Rewind": stop capturing (keeping what is stored) without discarding the buffer.
  void set_rewind_suspended(bool suspended) { rewind_suspended_ = suspended; }
  [[nodiscard]] bool rewind_suspended() const { return rewind_suspended_; }
  [[nodiscard]] const Rewinder* rewinder() const { return rewinder_ ? &*rewinder_ : nullptr; }
  // Steps back: loads the newest captured state from before the previous frame. The caller then runs
  // one frame (with the same input as originally, if replaying) so the picture is fresh - BizHawk's
  // rewind. Returns false when there is nothing older to go back to.
  bool rewind_step();

private:
  void sync_with_header(emu::StateArchive& archive);
  void load_state_keep_rewind(std::span<const std::byte> state);

  const emu::CoreFactory* factory_;
  emu::SettingsValues sync_settings_;
  emu::SettingsValues settings_;
  std::unique_ptr<emu::Core> core_;
  bool last_lagged_ = false;
  std::optional<Rewinder> rewinder_;
  bool rewind_suspended_ = false;
  std::vector<std::byte> capture_buffer_;  // reused every capture
};

} // namespace vitrine::host
