// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "frontend/audio_output.h"
#include "frontend/presenter.h"
#include "frontend/ui.h"
#include "host/session.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::frontend {

// The GUI application: one window, one SDL_GPU device, the RmlUi shell and (when a machine is
// running) a host::Session. Everything emulator-related goes through the Session; this class only
// does windowing, presentation, pacing and host input.
class App {
public:
  struct Options {
    std::string core;                          // start this core immediately, skipping the launcher
    std::optional<std::uint64_t> pause_at;     // open the pause overlay after this many frames
  };

  explicit App(Options options = {});
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  int run();

private:
  // Launcher: no machine. Running: emulating in real time. Halted: paused with the picture showing
  // (frame advance works). Menu: paused with the overlay open.
  enum class State { Launcher, Running, Halted, Menu };

  void handle_event(SDL_Event& event);
  bool handle_hotkey(const SDL_KeyboardEvent& key);
  void start_core(const std::string& core_id);
  void stop_core();
  void set_state(State state);
  void set_fast_forward(bool on);
  void step_emulation();
  void run_frames(int count, bool with_audio);
  void render();
  void latch_input();
  void update_status();

  SDL_Window* window_ = nullptr;
  SDL_GPUDevice* device_ = nullptr;
  std::unique_ptr<Presenter> presenter_;
  std::unique_ptr<AudioOutput> audio_;
  std::unique_ptr<Ui> ui_;

  std::unique_ptr<host::Session> session_;
  emu::InputFrame input_;
  // Spike-level host keyboard -> control mapping, resolved to button indices when a core starts.
  // Replaced by the binding system and adapter chain (plan §11) later in phase 2.
  std::vector<std::pair<SDL_Scancode, std::size_t>> key_bindings_;

  Options options_;
  State state_ = State::Launcher;
  bool running_ = true;
  bool frame_ready_ = false;
  bool fast_forward_ = false;
  bool frame_advance_pending_ = false;
  std::optional<Uint64> frame_advance_held_since_;  // set while the frame-advance key is down
  Uint64 last_ticks_ns_ = 0;
  double time_debt_ = 0;  // seconds of emulation owed
};

} // namespace vitrine::frontend
