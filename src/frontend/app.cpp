// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/app.h"

#include "cores/registry.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <vector>

#ifndef VITRINE_SOURCE_UI_DIR
#define VITRINE_SOURCE_UI_DIR ""
#endif

namespace vitrine::frontend {

namespace {

constexpr int kMaxCatchUpFrames = 3;
constexpr double kFastForwardSpeed = 4.0;
constexpr int kMaxFastForwardFramesPerPass = 16;
// Holding frame advance this long switches to continuous play until it is released (BizHawk).
constexpr Uint64 kFrameAdvanceHoldNs = 500'000'000;
constexpr int kDefaultWindowWidth = 1280;
constexpr int kDefaultWindowHeight = 800;

// UI assets live next to the executable in a packaged build; during development fall back to the
// source tree so edits to .rml/.rcss need no copy step.
std::filesystem::path find_ui_dir() {
  if (const char* base = SDL_GetBasePath()) {
    const auto beside = std::filesystem::path(base) / "ui";
    if (std::filesystem::exists(beside / "launcher.rml")) {
      return beside;
    }
  }
  const std::filesystem::path source(VITRINE_SOURCE_UI_DIR);
  if (!source.empty() && std::filesystem::exists(source / "launcher.rml")) {
    return source;
  }
  throw std::runtime_error("could not find the ui/ directory");
}

// Portable mode when a portable.txt sits beside the executable; otherwise the per-user data folder
// (e.g. %APPDATA%\Vitrine\Vitrine on Windows, ~/.local/share/Vitrine/Vitrine on Linux).
std::filesystem::path find_config_path() {
  if (const char* base = SDL_GetBasePath()) {
    const std::filesystem::path dir(base);
    if (std::filesystem::exists(dir / "portable.txt")) {
      return dir / "config.json";
    }
  }
  if (char* pref = SDL_GetPrefPath("Vitrine", "Vitrine")) {
    std::filesystem::path path = std::filesystem::path(pref) / "config.json";
    SDL_free(pref);
    return path;
  }
  return "config.json";
}

std::string core_path(const std::string& core_id, std::string_view leaf) {
  return "cores/" + core_id + "/" + std::string(leaf);
}

} // namespace

App::App(Options options) : options_(std::move(options)) {
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());
  }
  SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");

  config_path_ = find_config_path();
  if (const auto problem = config_.load(config_path_); !problem.empty()) {
    SDL_Log("Vitrine: %s", problem.c_str());
  }
  SDL_Log("Vitrine: config %s", config_path_.string().c_str());
  hotkeys_.load(config_);

  const float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  const auto width = config_.get_int("window/width", static_cast<std::int64_t>(kDefaultWindowWidth * scale));
  const auto height = config_.get_int("window/height", static_cast<std::int64_t>(kDefaultWindowHeight * scale));
  window_ = SDL_CreateWindow("Vitrine", static_cast<int>(width), static_cast<int>(height),
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
  if (window_ == nullptr) {
    throw std::runtime_error(std::string("could not create the window: ") + SDL_GetError());
  }
  SDL_SetWindowMinimumSize(window_, 640, 400);
  if (config_.get_bool("window/fullscreen", false)) {
    SDL_SetWindowFullscreen(window_, true);
  }

  device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL,
#ifdef NDEBUG
                                false,
#else
                                true,
#endif
                                nullptr);
  if (device_ == nullptr) {
    throw std::runtime_error(std::string("no supported GPU API (Vulkan, Direct3D 12 or Metal) is available: ") +
                             SDL_GetError());
  }
  if (!SDL_ClaimWindowForGPUDevice(device_, window_)) {
    throw std::runtime_error(std::string("could not attach the GPU to the window: ") + SDL_GetError());
  }
  SDL_Log("Vitrine: GPU driver %s", SDL_GetGPUDeviceDriver(device_));

  presenter_ = std::make_unique<Presenter>(device_);
  presenter_->set_integer_scaling(config_.get_bool("video/integer_scaling", true));
  audio_ = std::make_unique<AudioOutput>(static_cast<int>(config_.get_int("audio/buffer_ms", 80)));
  audio_->set_volume(static_cast<float>(config_.get_int("audio/volume", 100)) / 100.0f);
  host_input_ = std::make_unique<SdlHostInput>();
  ui_ = std::make_unique<Ui>(window_, device_, find_ui_dir(),
                             Ui::Callbacks{
                                 [this](const std::string& id) { start_core(id); },
                                 [this] { set_state(State::Running); },
                                 [this] {
                                   if (session_) {
                                     // A full power cycle of the same machine.
                                     start_core(session_->factory().info().id);
                                   }
                                 },
                                 [this] { stop_core(); },
                                 [this] { running_ = false; },
                             });
  SDL_ShowWindow(window_);
  if (!options_.core.empty()) {
    if (cores::find_core(options_.core) == nullptr) {
      throw std::runtime_error("unknown core '" + options_.core + "'");
    }
    start_core(options_.core);
  }
}

App::~App() {
  save_config();
  session_.reset();
  host_input_.reset();
  audio_.reset();
  ui_.reset();
  presenter_.reset();
  if (device_ != nullptr) {
    SDL_WaitForGPUIdle(device_);
    SDL_ReleaseWindowFromGPUDevice(device_, window_);
    SDL_DestroyGPUDevice(device_);
  }
  if (window_ != nullptr) {
    SDL_DestroyWindow(window_);
  }
  SDL_Quit();
}

void App::save_config() {
  if (window_ != nullptr) {
    const bool fullscreen = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    config_.set_bool("window/fullscreen", fullscreen);
    if (!fullscreen) {
      int w = 0;
      int h = 0;
      SDL_GetWindowSize(window_, &w, &h);
      config_.set_int("window/width", w);
      config_.set_int("window/height", h);
    }
  }
  hotkeys_.save(config_);
  if (session_) {
    const auto& id = session_->factory().info().id;
    config_.set_settings(core_path(id, "settings"), session_->settings());
    config_.set_string_map(core_path(id, "bindings"), input_chain_.bindings());
  }
  try {
    config_.save(config_path_);
  } catch (const std::exception& e) {
    SDL_Log("Vitrine: %s", e.what());
  }
}

int App::run() {
  last_ticks_ns_ = SDL_GetTicksNS();
  while (running_) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      handle_event(event);
    }
    host_state_ = host_input_->poll();
    hotkeys_.update(host_state_);
    hotkeys_.strip_held(host_state_);
    handle_hotkeys();
    step_emulation();
    ui_->update();
    render();
  }
  return 0;
}

void App::handle_event(SDL_Event& event) {
  if (event.type == SDL_EVENT_QUIT) {
    running_ = false;
    return;
  }
  host_input_->handle_event(event);
  // While the machine runs, the keyboard belongs to it; the UI only gets window and mouse events.
  const bool keyboard_event = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
                              event.type == SDL_EVENT_TEXT_INPUT;
  if ((state_ == State::Running || state_ == State::Halted) && keyboard_event) {
    return;
  }
  ui_->process_event(event);
}

void App::handle_hotkeys() {
  if (hotkeys_.pressed(Hotkey::Fullscreen)) {
    const bool fullscreen = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    SDL_SetWindowFullscreen(window_, !fullscreen);
  }

  const bool machine = state_ == State::Running || state_ == State::Halted;
  if (hotkeys_.pressed(Hotkey::Menu)) {
    if (machine) {
      set_state(State::Menu);
      return;
    }
    if (state_ == State::Menu) {
      set_state(State::Running);
      return;
    }
  }
  if (!machine) {
    return;
  }
  if (hotkeys_.pressed(Hotkey::Pause)) {
    set_state(state_ == State::Running ? State::Halted : State::Running);
  }
  if (hotkeys_.pressed(Hotkey::FrameAdvance)) {
    if (state_ == State::Running) {
      set_state(State::Halted);
    }
    frame_advance_pending_ = true;
    frame_advance_held_since_ = SDL_GetTicksNS();
  } else if (hotkeys_.released(Hotkey::FrameAdvance)) {
    frame_advance_held_since_.reset();
    update_status();
  }
  if (state_ == State::Running) {
    set_fast_forward(hotkeys_.held(Hotkey::FastForward));
  }
}

void App::start_core(const std::string& core_id) {
  const emu::CoreFactory* factory = cores::find_core(core_id);
  if (factory == nullptr) {
    return;
  }
  std::vector<std::string> problems;
  auto sync = config_.get_settings(core_path(core_id, "sync"), factory->sync_schema(), &problems);
  auto settings = config_.get_settings(core_path(core_id, "settings"), factory->settings_schema(), &problems);
  for (const auto& p : problems) {
    SDL_Log("Vitrine: config: %s/%s", core_id.c_str(), p.c_str());
  }

  // Drop the old chain before the session that owns its controller definition goes away.
  input_chain_ = {};
  session_ = std::make_unique<host::Session>(*factory, sync, settings);
  input_chain_ = host::InputChain(session_->controller());
  auto bindings = factory->default_bindings();
  for (auto& [control, binding] : config_.get_string_map(core_path(core_id, "bindings"))) {
    bindings[control] = binding;
  }
  input_chain_.set_bindings(bindings);

  // Write everything back, defaults included, so config.json shows every option.
  config_.set_settings(core_path(core_id, "sync"), sync);
  config_.set_string("launcher/last_core", core_id);
  save_config();

  frame_ready_ = false;
  fast_forward_ = false;
  time_debt_ = 0;
  audio_->begin(session_->core().refresh_rate());
  ui_->set_running_core(factory->info().system, factory->info().name);
  set_state(State::Running);
  ui_->show_toast();
}

void App::stop_core() {
  save_config();
  input_chain_ = {};
  session_.reset();
  frame_ready_ = false;
  set_state(State::Launcher);
}

void App::set_state(State state) {
  state_ = state;
  frame_advance_pending_ = false;
  if (state != State::Running) {
    audio_->silence();
    fast_forward_ = false;
  }
  switch (state) {
  case State::Launcher: ui_->show(Ui::Screen::Launcher); break;
  case State::Running:
    time_debt_ = 0;
    last_ticks_ns_ = SDL_GetTicksNS();
    ui_->show(Ui::Screen::Running);
    break;
  case State::Halted: break;
  case State::Menu: ui_->show(Ui::Screen::Paused); break;
  }
  update_status();
}

void App::set_fast_forward(bool on) {
  if (on == fast_forward_) {
    return;
  }
  fast_forward_ = on;
  // Fast-forward is muted; the audio stream restarts cleanly afterwards.
  audio_->silence();
  update_status();
}

void App::update_status() {
  if (state_ == State::Halted && !frame_advance_held_since_) {
    ui_->set_status("Paused  ·  " + hotkeys_.primary(Hotkey::FrameAdvance) + " frame advance  ·  " +
                    hotkeys_.primary(Hotkey::Pause) + " resume");
  } else if (fast_forward_) {
    ui_->set_status("Fast forward  ·  4×");
  } else {
    ui_->set_status("");
  }
}

// Runs `count` frames. Only the last is rendered (frame skip while catching up or fast-forwarding);
// every frame's audio goes to the device when `with_audio`.
void App::run_frames(int count, bool with_audio) {
  for (int i = 0; i < count; ++i) {
    const auto& input = input_chain_.latch(host_state_);
    const bool last = i == count - 1;
    session_->run_frame(input, {.render_video = last, .render_audio = with_audio});
    if (with_audio) {
      audio_->push_frame(session_->core().audio().samples);
    }
    if (last) {
      frame_ready_ = true;
    }
    if (options_.pause_at && session_->core().counters().frame == *options_.pause_at) {
      options_.pause_at.reset();
      frame_ready_ = true;
      set_state(State::Menu);
      return;
    }
  }
  if (with_audio && count > 0) {
    audio_->update();
  }
}

// Pacing: the wall clock decides how many frames are due (plan §10). Presentation happens on vsync
// afterwards; audio follows through rate control.
void App::step_emulation() {
  const Uint64 now = SDL_GetTicksNS();
  const double elapsed = static_cast<double>(now - last_ticks_ns_) / 1e9;
  last_ticks_ns_ = now;
  if (!session_) {
    return;
  }

  if (state_ == State::Halted) {
    const bool continuous = frame_advance_held_since_ && now - *frame_advance_held_since_ >= kFrameAdvanceHoldNs;
    if (frame_advance_pending_) {
      frame_advance_pending_ = false;
      run_frames(1, false);
      return;
    }
    if (!continuous) {
      return;
    }
  } else if (state_ != State::Running) {
    return;
  }

  const Rational rate = session_->core().refresh_rate();
  const double period = static_cast<double>(rate.den) / static_cast<double>(rate.num);
  const double speed = fast_forward_ ? kFastForwardSpeed : 1.0;
  const int max_frames = fast_forward_ ? kMaxFastForwardFramesPerPass : kMaxCatchUpFrames;
  time_debt_ += elapsed * speed;
  const int due = static_cast<int>(std::min(time_debt_ / period, static_cast<double>(max_frames)));
  time_debt_ -= due * period;
  if (time_debt_ > period * max_frames) {
    time_debt_ = 0;  // too far behind (debugger, window drag): resync rather than race to catch up
  }
  const bool with_audio = state_ == State::Running && !fast_forward_;
  run_frames(due, with_audio);
}

void App::render() {
  SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_);
  if (cmd == nullptr) {
    return;
  }
  SDL_GPUTexture* swapchain = nullptr;
  Uint32 w = 0;
  Uint32 h = 0;
  if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window_, &swapchain, &w, &h) || swapchain == nullptr) {
    SDL_CancelGPUCommandBuffer(cmd);  // minimised: nothing to draw into
    return;
  }
  if (session_ && frame_ready_) {
    presenter_->upload(cmd, session_->core().video());
    frame_ready_ = false;
  }
  presenter_->draw(cmd, swapchain, w, h, state_ != State::Launcher && session_ != nullptr);
  ui_->render(cmd, swapchain, w, h);
  SDL_SubmitGPUCommandBuffer(cmd);
}

} // namespace vitrine::frontend
