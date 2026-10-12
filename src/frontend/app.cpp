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

// VITRINE_CONFIG names the file outright (tests, side-by-side setups). Otherwise portable mode when a
// portable.txt sits beside the executable, else the per-user data folder (e.g.
// %APPDATA%\Vitrine\Vitrine on Windows, ~/.local/share/Vitrine/Vitrine on Linux).
std::filesystem::path find_config_path() {
  if (const char* explicit_path = SDL_getenv("VITRINE_CONFIG"); explicit_path != nullptr && *explicit_path != 0) {
    return explicit_path;
  }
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

// Vitrine's own options, shown as the "Vitrine" settings tab and stored under "host".
const emu::SettingsSchema& host_schema() {
  static const emu::SettingsSchema schema = [] {
    emu::SettingsSchema s;
    s.add_bool("integer_scaling", "Integer scaling",
               "Scale the picture by whole numbers only, for perfectly even pixels. Off: fill the window.", true);
    s.add_int("volume", "Volume", "Output volume, 0 to 100.", 100, 0, 100);
    s.add_bool("show_fps", "Show FPS", "Show the emulation speed in the corner.", false);
    s.add_bool("show_frame_counter", "Show frame counter", "Show the frame and lag counters in the corner.", false);
    s.add_int("audio_buffer_ms", "Audio buffer (ms)",
              "Lower is more responsive, higher is safer on busy machines. Takes effect when Vitrine restarts.", 80,
              20, 500);
    return s;
  }();
  return schema;
}

bool is_modifier(const std::string& name) {
  return name == "Shift" || name == "Ctrl" || name == "Alt" || name == "Gui" || name.ends_with(" Shift") ||
         name.ends_with(" Ctrl") || name.ends_with(" Alt") || name.ends_with(" GUI");
}

} // namespace

App::App(Options options) : host_settings_(host_schema()), options_(std::move(options)) {
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());
  }
  SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");

  config_path_ = find_config_path();
  std::string startup_notice;
  if (const auto problem = config_.load(config_path_); !problem.empty()) {
    SDL_Log("Vitrine: %s", problem.c_str());
    startup_notice = "Your settings file could not be read, so defaults are in use. The old file was kept.";
  }
  SDL_Log("Vitrine: config %s", config_path_.string().c_str());
  hotkeys_.load(config_);
  {
    std::vector<std::string> problems;
    host_settings_ = config_.get_settings("host", host_schema(), &problems);
    for (const auto& p : problems) {
      SDL_Log("Vitrine: config: host/%s", p.c_str());
    }
  }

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

  presenter_ = std::make_unique<Presenter>(device_, window_);
  audio_ = std::make_unique<AudioOutput>(static_cast<int>(host_settings_.get_int("audio_buffer_ms")));
  apply_host_settings();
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
                                 [this] { open_settings(); },
                                 SettingsScreen::Callbacks{
                                     [this](const std::string& page, const emu::SettingsValues& values) {
                                       if (page == "core" && session_) {
                                         session_->put_settings(values);
                                         config_.set_settings(core_path(session_->factory().info().id, "settings"),
                                                              values);
                                       } else if (page == "host") {
                                         host_settings_ = values;
                                         apply_host_settings();
                                       }
                                       save_config();
                                     },
                                     [this](const std::string& page, const emu::SettingsValues& values) {
                                       if (page == "sync" && session_) {
                                         const auto id = session_->factory().info().id;
                                         config_.set_settings(core_path(id, "sync"), values);
                                         start_core(id);
                                       }
                                     },
                                     [this](const std::string& page, const std::string& name) {
                                       capture_ = Capture{page, name, host_input_->poll()};
                                     },
                                     [this] {
                                       capture_.reset();
                                       ui_->show(Ui::Screen::Paused);
                                     },
                                 },
                             });
  SDL_ShowWindow(window_);
  if (!startup_notice.empty()) {
    ui_->notify(startup_notice);
  }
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
  config_.set_settings("host", host_settings_);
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
    if (capture_) {
      process_capture(host_state_);
      hotkeys_.resync(host_state_);  // keys used while capturing must not fire hotkeys
      host_state_.pressed.clear();   // ...or reach the machine
    } else {
      hotkeys_.update(host_state_);
      hotkeys_.strip_held(host_state_);
      handle_hotkeys();
    }
    step_emulation();
    update_info();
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
    if (ui_->settings().is_open()) {
      ui_->show(Ui::Screen::Paused);  // back out of settings to the pause menu
      return;
    }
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

// The corner readout: emulation speed (frames emulated per wall-clock second, averaged over half a
// second) and the frame/lag counters, each optional.
void App::update_info() {
  const bool fps = host_settings_.get_bool("show_fps");
  const bool counter = host_settings_.get_bool("show_frame_counter");
  if (!session_ || state_ == State::Launcher || (!fps && !counter)) {
    ui_->set_info("");
    return;
  }
  const Uint64 now = SDL_GetTicksNS();
  const auto frame = session_->core().counters().frame;
  if (fps_window_start_ == 0) {
    fps_window_start_ = now;
    fps_window_frame_ = frame;
  } else if (now - fps_window_start_ >= 500'000'000) {
    const double seconds = static_cast<double>(now - fps_window_start_) / 1e9;
    fps_ = static_cast<double>(frame - fps_window_frame_) / seconds;
    fps_window_start_ = now;
    fps_window_frame_ = frame;
  }
  std::string text;
  if (fps) {
    char buf[32];
    SDL_snprintf(buf, sizeof buf, "%.1f fps", fps_);
    text = buf;
  }
  if (counter) {
    const auto c = session_->core().counters();
    if (!text.empty()) {
      text += "   ·   ";
    }
    text += "frame " + std::to_string(c.frame) + "   lag " + std::to_string(c.lag_count);
  }
  ui_->set_info(text);
}

void App::apply_host_settings() {
  presenter_->set_integer_scaling(host_settings_.get_bool("integer_scaling"));
  audio_->set_volume(static_cast<float>(host_settings_.get_int("volume")) / 100.0f);
}

void App::open_settings() {
  if (!session_) {
    return;
  }
  const auto& factory = session_->factory();
  std::vector<SettingsScreen::SettingsPage> pages;
  pages.push_back({"sync", "Machine", "How the " + factory.info().system +
                                          " is built. Changes restart the machine and are stored with "
                                          "savestates and movies.",
                   session_->sync_settings(), true});
  if (!factory.settings_schema().fields().empty()) {
    pages.push_back({"core", "Picture & sound", "Cosmetic options for this machine. They apply immediately.",
                     session_->settings(), false});
  }
  pages.push_back({"host", "Vitrine", "Options for Vitrine itself, shared by every machine.", host_settings_, false});

  std::vector<SettingsScreen::BindingPage> binding_pages;
  SettingsScreen::BindingPage controls{"controls", "Controls",
                                       "Click a control, then press a key or gamepad button.", {}};
  const auto bindings = input_chain_.bindings();
  for (const auto& button : session_->controller().buttons()) {
    const auto it = bindings.find(button.name);
    controls.rows.push_back({button.name, button.name, it != bindings.end() ? it->second : ""});
  }
  binding_pages.push_back(std::move(controls));
  SettingsScreen::BindingPage hotkeys{"hotkeys", "Hotkeys",
                                      "Vitrine's own keys. F-keys by default, so machines with full keyboards keep "
                                      "every key they need.",
                                      {}};
  for (std::size_t i = 0; i < static_cast<std::size_t>(Hotkey::Count); ++i) {
    const auto h = static_cast<Hotkey>(i);
    hotkeys.rows.push_back({hotkey_info(h).id, hotkey_info(h).label, hotkeys_.binding_text(h)});
  }
  binding_pages.push_back(std::move(hotkeys));
  ui_->settings().open(std::move(pages), std::move(binding_pages));
}

// Rebinding: the first key or pad button pressed after capture began (with any modifiers held as
// a chord) becomes the binding. Escape cancels, Delete unbinds. Mouse buttons are ignored here,
// since the mouse is how capture was started; bind them by editing config.json.
void App::process_capture(const host::HostInput& raw) {
  auto& cap = *capture_;
  // Keys released since capture began may count again when re-pressed.
  std::erase_if(cap.baseline.pressed, [&](const std::string& n) { return !raw.is_pressed(n); });

  std::string key;
  for (const auto& name : raw.pressed) {
    if (!cap.baseline.is_pressed(name) && !is_modifier(name) && !name.starts_with("Mouse ")) {
      key = name;
      break;
    }
  }
  if (key.empty()) {
    return;
  }

  const std::string page = cap.page;
  const std::string target = cap.name;
  capture_.reset();
  if (key == "Escape") {
    ui_->settings().cancel_capture();
    return;
  }
  std::string text;
  if (key != "Delete") {
    for (const char* mod : {"Ctrl", "Shift", "Alt", "Gui"}) {
      if (raw.is_pressed(mod)) {
        text += std::string(mod) + "+";
      }
    }
    text += key;
  }
  if (page == "controls" && session_) {
    input_chain_.set_binding(target, text);
  } else if (page == "hotkeys") {
    if (const auto h = find_hotkey(target)) {
      hotkeys_.set_binding(*h, text);
    }
  }
  ui_->settings().set_binding(page, target, text);
  ui_->notify(text.empty() ? target + " is now unbound" : target + " bound to " + text);
  save_config();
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
      if (options_.pause_screen.starts_with("settings")) {
        open_settings();
        const auto colon = options_.pause_screen.find(':');
        if (colon != std::string::npos) {
          ui_->settings().select_tab(std::stoi(options_.pause_screen.substr(colon + 1)));
        }
      }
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
  Presenter::Mode mode = Presenter::Mode::Clear;
  if (session_ && state_ != State::Launcher) {
    // Menus float over a frosted copy of the paused game.
    mode = state_ == State::Menu ? Presenter::Mode::Frosted : Presenter::Mode::Picture;
  }
  presenter_->draw(cmd, swapchain, w, h, mode);
  ui_->render(cmd, swapchain, w, h);
  SDL_SubmitGPUCommandBuffer(cmd);
}

} // namespace vitrine::frontend
