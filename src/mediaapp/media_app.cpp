// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "mediaapp/media_app.h"

#include "host/media/image_tool.h"
#include "host/state/codec.h"
#include "window/desk_dialogs.h"
#include "window/program_files.h"
#include "window/ui_fonts.h"
#include "window/window_chrome.h"

#include <RmlUi/Core.h>
#include <RmlUi_Platform_SDL.h>
#include <RmlUi_Renderer_SDL_GPU.h>

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace vitrine::frontend {
namespace {

constexpr int kWidth = 1180, kHeight = 760;
constexpr int kLeastWidth = 760, kLeastHeight = 480;
constexpr Sint32 kIdleWait = 100; // milliseconds between looks at what others hand over, with nothing going on
constexpr Uint64 kLively = 400;   // and how long after something the window is drawn at the display's pace
constexpr SDL_FColor kBackground{0.071F, 0.086F, 0.125F, 1.0F}; // the window's own, theme.rcss's .mt-window

[[noreturn]] void fail(const char* what) { throw std::runtime_error(std::string(what) + ": " + SDL_GetError()); }

void clear(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target) {
  SDL_GPUColorTargetInfo info{};
  info.texture = target;
  info.clear_color = kBackground;
  info.load_op = SDL_GPU_LOADOP_CLEAR;
  info.store_op = SDL_GPU_STOREOP_STORE;
  SDL_EndGPURenderPass(SDL_BeginGPURenderPass(commands, &info, 1, nullptr));
}

} // namespace

struct MediaApp::Interface {
  Interface(SDL_Window* window, SDL_GPUDevice* device) : system(window), render(device, window) {}
  SystemInterface_SDL system;
  RenderInterface_SDL_GPU render;
  TextInputMethodEditor_SDL text;
  Rml::Context* context = nullptr;
};

MediaApp::MediaApp(Options options) : options_(std::move(options)) {
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fail("could not start the display");
  }
  SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
  config_path_ = find_config_path("media");
  const bool picture = !options_.capture.empty();
  if (!options_.alone && !picture) {
    instance_ = std::make_unique<host::SingleInstance>(config_path_.parent_path());
    if (!instance_->first() && instance_->hand_over(options_.files)) {
      running_ = false;
      return;
    }
  }
  if (const auto problem = config_.load(config_path_); !problem.empty()) {
    SDL_Log("Vitrine Media: %s", problem.c_str());
  }
  make_window();
  dialogs_ = std::make_unique<FileDialogs>(window_);
  sound_ = std::make_unique<SoundPlayer>();
  desk_ = std::make_unique<host::MediaDesk>(
      config_, desk_dialogs(*dialogs_, [this] { save_config(); }, [this] { running_ = false; }), around());

  const auto ui = find_ui_dir();
  rml_ = std::make_unique<Interface>(window_, device_);
  Rml::SetSystemInterface(&rml_->system);
  Rml::SetRenderInterface(&rml_->render);
  Rml::SetTextInputHandler(&rml_->text);
  if (!Rml::Initialise()) {
    throw std::runtime_error("could not start the interface");
  }
  load_ui_fonts(ui);
  int width = 0, height = 0;
  SDL_GetWindowSizeInPixels(window_, &width, &height);
  rml_->context = Rml::CreateContext("media", {width, height});
  if (rml_->context == nullptr) {
    throw std::runtime_error("could not start the interface");
  }
  rml_->context->SetDensityIndependentPixelRatio(SDL_GetWindowDisplayScale(window_));
  tool_ = std::make_unique<MediaTool>(rml_->context, ui, *desk_, MediaTool::Place::Alone);
  tool_->open();
  if (!options_.files.empty()) {
    desk_->open(options_.files);
  } else if (!picture) {
    desk_->open_last();
  }
  desk_->act_all(options_.steps);
  if (!options_.about.empty()) {
    tool_->open_about(options_.about);
  }
}

MediaApp::~MediaApp() {
  tool_.reset();
  if (rml_ != nullptr) {
    Rml::Shutdown();
  }
  rml_.reset();
  desk_.reset(); // stops what it is saving
  sound_.reset();
  dialogs_.reset();
  if (device_ != nullptr) {
    SDL_ReleaseWindowFromGPUDevice(device_, window_);
    SDL_DestroyGPUDevice(device_);
  }
  if (window_ != nullptr) {
    SDL_DestroyWindow(window_);
  }
  SDL_Quit();
}

void MediaApp::make_window() {
  const float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  auto width = static_cast<int>(config_.get_int("window/width", static_cast<std::int64_t>(kWidth * scale)));
  auto height = static_cast<int>(config_.get_int("window/height", static_cast<std::int64_t>(kHeight * scale)));
  if (SDL_Rect usable{}; SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.w > 0) {
    width = std::min(width, usable.w * 9 / 10); // saved on a larger screen, it still has to fit
    height = std::min(height, usable.h * 9 / 10);
  }
  window_ = SDL_CreateWindow("Vitrine Media", width, height,
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN |
                                 (config_.get_bool("window/maximized", false) ? SDL_WINDOW_MAXIMIZED : 0));
  if (window_ == nullptr) {
    fail("could not create the window");
  }
  SDL_SetWindowMinimumSize(window_, kLeastWidth, kLeastHeight);
  style_window_chrome(window_);
  set_window_icon(window_, find_ui_dir() / "vitrine-media-icon.png");
#ifdef NDEBUG
  constexpr bool kDebug = false;
#else
  constexpr bool kDebug = true;
#endif
  device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL,
                                kDebug, nullptr);
  if (device_ == nullptr) {
    fail("no supported GPU API (Vulkan, Direct3D 12 or Metal) is available");
  }
  if (!SDL_ClaimWindowForGPUDevice(device_, window_)) {
    fail("could not attach the GPU to the window");
  }
}

host::MediaDesk::Around MediaApp::around() {
  host::MediaDesk::Around out;
  add_sound(out, *sound_);
  if (has_program("vitrine")) {
    out.run = [](const std::filesystem::path& file) { start_program("vitrine", {"--game", host::to_utf8(file)}); };
    out.run_label = "Run in Vitrine";
  }
  if (const char* base = SDL_GetBasePath()) {
#ifdef _WIN32
    out.associations = host::system_associations(host::to_path(base) / "vitrine-media.exe");
#else
    out.associations = host::system_associations(host::to_path(base) / "vitrine-media");
#endif
  }
  return out;
}

void MediaApp::save_config() const {
  try {
    config_.save(config_path_);
  } catch (const std::exception& e) {
    SDL_Log("Vitrine Media: %s", e.what());
  }
}

int MediaApp::run() {
  if (!running_) {
    return 0; // the one that is running has the files
  }
  if (!options_.capture.empty()) {
    capture();
    return 0;
  }
  SDL_ShowWindow(window_);
  Uint64 lively_until = SDL_GetTicks() + kLively;
  while (running_) {
    SDL_Event event;
    bool any = SDL_GetTicks() < lively_until ? SDL_PollEvent(&event) : SDL_WaitEventTimeout(&event, kIdleWait);
    if (any) {
      lively_until = SDL_GetTicks() + kLively;
    }
    while (any) {
      handle_event(event);
      any = SDL_PollEvent(&event);
    }
    dialogs_->pump();
    take_handed_over();
    if (desk_->update()) {
      lively_until = SDL_GetTicks() + kLively;
    }
    tool_->update();
    name_window();
    rml_->context->Update();
    if (SDL_GetTicks() < lively_until) {
      render();
    }
  }
  if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MAXIMIZED) == 0) {
    int width = 0, height = 0;
    SDL_GetWindowSize(window_, &width, &height);
    config_.set_int("window/width", width);
    config_.set_int("window/height", height);
    config_.set_bool("window/maximized", false);
  } else {
    config_.set_bool("window/maximized", true);
  }
  desk_->keep_open_files();
  save_config();
  return 0;
}

void MediaApp::handle_event(SDL_Event& event) {
  switch (event.type) {
  case SDL_EVENT_QUIT:
    running_ = running_ && !desk_->may_close();
    return;
  case SDL_EVENT_DROP_BEGIN:
    dropped_.clear();
    return;
  case SDL_EVENT_DROP_FILE:
    if (event.drop.data != nullptr) {
      dropped_.push_back(path_from_utf8(event.drop.data));
    }
    return;
  case SDL_EVENT_DROP_COMPLETE:
    if (!dropped_.empty()) {
      desk_->take(std::exchange(dropped_, {}));
    }
    return;
  case SDL_EVENT_KEY_DOWN:
    if (tool_->key(event.key)) {
      return;
    }
    break;
  default:
    break;
  }
  RmlSDL::InputEventHandler(rml_->context, window_, event);
}

// Files of a second start of this program: it has ended, and they are this one's.
void MediaApp::take_handed_over() {
  if (instance_ == nullptr) {
    return;
  }
  if (const auto files = instance_->take()) {
    if (!files->empty()) {
      desk_->open(*files);
    }
    if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) != 0) {
      SDL_RestoreWindow(window_);
    }
    SDL_RaiseWindow(window_);
  }
}

void MediaApp::name_window() {
  const auto file = desk_->shown();
  auto title = file.empty() ? std::string("Vitrine Media") : host::to_utf8(file.filename()) + " - Vitrine Media";
  if (title != title_) {
    title_ = std::move(title);
    SDL_SetWindowTitle(window_, title_.c_str());
  }
}

void MediaApp::render() {
  SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(device_);
  if (commands == nullptr) {
    return;
  }
  SDL_GPUTexture* target = nullptr;
  Uint32 width = 0, height = 0;
  if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, window_, &target, &width, &height) || target == nullptr) {
    SDL_CancelGPUCommandBuffer(commands); // minimised: nothing to draw into
    SDL_Delay(10);
    return;
  }
  const Rml::Vector2i size(static_cast<int>(width), static_cast<int>(height));
  if (rml_->context->GetDimensions() != size) {
    rml_->context->SetDimensions(size);
    rml_->context->Update();
  }
  clear(commands, target);
  rml_->render.BeginFrame(commands, target, width, height);
  rml_->context->Render();
  rml_->render.EndFrame();
  SDL_SubmitGPUCommandBuffer(commands);
}

// The window as it would be at a size and a display scaling, drawn off the screen.
void MediaApp::capture() {
  const auto width = static_cast<Uint32>(options_.capture_width), height = static_cast<Uint32>(options_.capture_height);
  rml_->context->SetDimensions({options_.capture_width, options_.capture_height});
  rml_->context->SetDensityIndependentPixelRatio(options_.capture_scale);
  for (int i = 0; i < 4; ++i) { // what is followed or asked for is settled in a few turns
    tool_->update();
    rml_->context->Update();
  }
  SDL_GPUTextureCreateInfo info{};
  info.type = SDL_GPU_TEXTURETYPE_2D;
  info.format = SDL_GetGPUSwapchainTextureFormat(device_, window_);
  info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
  info.width = width;
  info.height = height;
  info.layer_count_or_depth = 1;
  info.num_levels = 1;
  SDL_GPUTexture* target = SDL_CreateGPUTexture(device_, &info);
  SDL_GPUTransferBufferCreateInfo buffer_info{};
  buffer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
  buffer_info.size = width * height * 4;
  SDL_GPUTransferBuffer* buffer = SDL_CreateGPUTransferBuffer(device_, &buffer_info);
  if (target == nullptr || buffer == nullptr) {
    fail("could not take the picture");
  }
  SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(device_);
  clear(commands, target);
  rml_->render.BeginFrame(commands, target, width, height);
  rml_->context->Render();
  rml_->render.EndFrame();
  SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
  SDL_GPUTextureRegion from{};
  from.texture = target;
  from.w = width;
  from.h = height;
  from.d = 1;
  SDL_GPUTextureTransferInfo to{};
  to.transfer_buffer = buffer;
  SDL_DownloadFromGPUTexture(copy, &from, &to);
  SDL_EndGPUCopyPass(copy);
  SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
  SDL_WaitForGPUFences(device_, true, &fence, 1);
  SDL_ReleaseGPUFence(device_, fence);
  const auto* bytes = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(device_, buffer, false));
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height);
  const bool blue_first =
      info.format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || info.format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
  for (std::size_t i = 0; i < pixels.size(); ++i) {
    const auto* p = bytes + i * 4;
    const std::uint32_t red = blue_first ? p[2] : p[0], green = p[1], blue = blue_first ? p[0] : p[2];
    pixels[i] = 0xFF000000U | red << 16 | green << 8 | blue;
  }
  SDL_UnmapGPUTransferBuffer(device_, buffer);
  SDL_ReleaseGPUTransferBuffer(device_, buffer);
  SDL_ReleaseGPUTexture(device_, target);
  const auto w = options_.capture_width, h = options_.capture_height;
  const auto png = host::encode_png(emu::VideoView{pixels.data(), w, h, w, w, h});
  std::ofstream out(options_.capture, std::ios::binary);
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  if (!out.flush()) {
    throw std::runtime_error("could not write " + host::to_utf8(options_.capture));
  }
}

} // namespace vitrine::frontend
