// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/app.h"

#include "cores/registry.h"

#include <array>
#include <filesystem>
#include <stdexcept>
#include <string_view>

#ifndef VITRINE_SOURCE_UI_DIR
#define VITRINE_SOURCE_UI_DIR ""
#endif

namespace vitrine::frontend {

namespace {

constexpr int kMaxCatchUpFrames = 3;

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

constexpr std::array<std::pair<std::string_view, SDL_Scancode>, 9> kDefaultKeys = {{
    {"P1 Up", SDL_SCANCODE_UP},
    {"P1 Down", SDL_SCANCODE_DOWN},
    {"P1 Left", SDL_SCANCODE_LEFT},
    {"P1 Right", SDL_SCANCODE_RIGHT},
    {"P1 Fire", SDL_SCANCODE_Z},
    {"Key A", SDL_SCANCODE_A},
    {"Key B", SDL_SCANCODE_B},
    {"Key Space", SDL_SCANCODE_SPACE},
    {"Reset", SDL_SCANCODE_F5},
}};

} // namespace

App::App(Options options) : options_(std::move(options)) {
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());
  }
  SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");

  const float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  window_ = SDL_CreateWindow("Vitrine", static_cast<int>(1280 * scale), static_cast<int>(800 * scale),
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
  if (window_ == nullptr) {
    throw std::runtime_error(std::string("could not create the window: ") + SDL_GetError());
  }
  SDL_SetWindowMinimumSize(window_, 640, 400);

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
  ui_ = std::make_unique<Ui>(window_, device_, find_ui_dir(),
                             Ui::Callbacks{
                                 [this](const std::string& id) { start_core(id); },
                                 [this] { set_state(State::Running); },
                                 [this] {
                                   if (session_) {
                                     // Spike: a "reset" is a fresh power-on of the same machine.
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
  session_.reset();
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

int App::run() {
  last_ticks_ns_ = SDL_GetTicksNS();
  while (running_) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      handle_event(event);
    }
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
  if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE && !event.key.repeat) {
    if (state_ == State::Running) {
      set_state(State::Paused);
      return;
    }
    if (state_ == State::Paused) {
      set_state(State::Running);
      return;
    }
  }
  if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F11 && !event.key.repeat) {
    const bool fullscreen = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    SDL_SetWindowFullscreen(window_, !fullscreen);
    return;
  }
  // While the machine runs, the keyboard belongs to it; the UI only gets window events.
  const bool keyboard_event = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
                              event.type == SDL_EVENT_TEXT_INPUT;
  if (state_ == State::Running && keyboard_event) {
    return;
  }
  ui_->process_event(event);
}

void App::start_core(const std::string& core_id) {
  const emu::CoreFactory* factory = cores::find_core(core_id);
  if (factory == nullptr) {
    return;
  }
  session_ = std::make_unique<host::Session>(*factory, emu::SettingsValues(factory->sync_schema()),
                                             emu::SettingsValues(factory->settings_schema()));
  input_ = session_->make_input();
  key_bindings_.clear();
  for (const auto& [name, scancode] : kDefaultKeys) {
    if (const auto index = session_->controller().find_button(name)) {
      key_bindings_.emplace_back(scancode, *index);
    }
  }
  frame_ready_ = false;
  time_debt_ = 0;
  ui_->set_running_core(factory->info().system, factory->info().name);
  set_state(State::Running);
}

void App::stop_core() {
  session_.reset();
  frame_ready_ = false;
  set_state(State::Launcher);
}

void App::set_state(State state) {
  state_ = state;
  switch (state) {
  case State::Launcher: ui_->show(Ui::Screen::Launcher); break;
  case State::Running:
    time_debt_ = 0;
    last_ticks_ns_ = SDL_GetTicksNS();
    ui_->show(Ui::Screen::Running);
    break;
  case State::Paused: ui_->show(Ui::Screen::Paused); break;
  }
}

void App::latch_input() {
  const bool* keys = SDL_GetKeyboardState(nullptr);
  input_.clear();
  for (const auto& [scancode, button] : key_bindings_) {
    if (keys[scancode]) {
      input_.set_pressed(button, true);
    }
  }
}

// Spike pacing: run however many frames wall-clock time says are due (at most a few), then present
// on vsync. The proper throttle, audio-driven rate control and frame skip come later in phase 2.
void App::step_emulation() {
  const Uint64 now = SDL_GetTicksNS();
  const double elapsed = static_cast<double>(now - last_ticks_ns_) / 1e9;
  last_ticks_ns_ = now;
  if (state_ != State::Running || !session_) {
    return;
  }
  const Rational rate = session_->core().refresh_rate();
  const double period = static_cast<double>(rate.den) / static_cast<double>(rate.num);
  time_debt_ += elapsed;
  int frames = 0;
  while (time_debt_ >= period && frames < kMaxCatchUpFrames) {
    latch_input();
    session_->run_frame(input_);
    time_debt_ -= period;
    ++frames;
    frame_ready_ = true;
    if (options_.pause_at && session_->core().counters().frame == *options_.pause_at) {
      options_.pause_at.reset();
      set_state(State::Paused);
      return;
    }
  }
  if (time_debt_ > period * kMaxCatchUpFrames) {
    time_debt_ = 0;  // too far behind (debugger, window drag): resync rather than fast-forward
  }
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
