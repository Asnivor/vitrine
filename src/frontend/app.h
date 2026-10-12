// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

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
  enum class State { Launcher, Running, Paused };

  void handle_event(SDL_Event& event);
  void start_core(const std::string& core_id);
  void stop_core();
  void set_state(State state);
  void step_emulation();
  void render();
  void latch_input();

  SDL_Window* window_ = nullptr;
  SDL_GPUDevice* device_ = nullptr;
  std::unique_ptr<Presenter> presenter_;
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
  Uint64 last_ticks_ns_ = 0;
  double time_debt_ = 0;  // seconds of emulation owed
};

} // namespace vitrine::frontend
