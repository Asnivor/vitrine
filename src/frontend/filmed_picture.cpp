// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/filmed_picture.h"

#include "frontend/monitors.h"
#include "frontend/presenter.h"

#include <RmlUi/Core.h>
#include <RmlUi_Renderer_SDL_GPU.h>

#include <cstring>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::frontend {

namespace {

// Read back as it is: 0xAARRGGBB, as every VideoView.
constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;

std::runtime_error gpu_error(const char* what) { return std::runtime_error(std::string(what) + ": " + SDL_GetError()); }

} // namespace

struct FilmedPicture::Impl {
  Impl(SDL_GPUDevice* d, bool running)
      : device(d), own_rmlui(!running), presenter(d, kFormat), render_interface(d, kFormat) {}

  SDL_GPUDevice* device;
  bool own_rmlui;
  Presenter presenter;
  Rml::SystemInterface system_interface;
  RenderInterface_SDL_GPU render_interface;
  Rml::Context* context = nullptr;
  Rml::ElementDocument* document = nullptr;
  host::FilmLook look;
  bool set = false;
  const BezelModel* machine = nullptr; // the machine's monitor
  const BezelModel* monitor = nullptr; // the one drawn: none, if the look has none
  SDL_GPUTexture* target = nullptr;
  SDL_GPUTransferBuffer* buffer = nullptr;
  int width = 0, height = 0;
  Rect lettered{}; // the case the lettering was laid out for
  std::vector<std::uint32_t> pixels;

  void release_target() {
    SDL_ReleaseGPUTransferBuffer(device, std::exchange(buffer, nullptr));
    SDL_ReleaseGPUTexture(device, std::exchange(target, nullptr));
  }

  void ensure_target(int w, int h) {
    if (target != nullptr && w == width && h == height) {
      return;
    }
    release_target();
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = kFormat;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = static_cast<Uint32>(w);
    info.height = static_cast<Uint32>(h);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    target = SDL_CreateGPUTexture(device, &info);
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tinfo.size = static_cast<Uint32>(w) * static_cast<Uint32>(h) * 4;
    buffer = SDL_CreateGPUTransferBuffer(device, &tinfo);
    if (target == nullptr || buffer == nullptr) {
      throw gpu_error("could not make a picture of that size");
    }
    width = w;
    height = h;
    pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    context->SetDimensions({w, h});
  }

  // The monitor's lettering, over where the presenter drew its case.
  void letter(const BezelLayout& layout) {
    if (layout.device == lettered) {
      return;
    }
    lettered = layout.device;
    Rml::String rml;
    for (const auto& t : bezel_lettering(*monitor, layout)) {
      rml += std::format(
          "<div class=\"bz {}\" style=\"left:{}px;top:{}px;font-size:{}px;line-height:{}px;color:{};{}\">{}</div>",
          t.style, t.left, t.top, t.font_px, t.font_px, bezel_text_color(t.color),
          t.width > 0 ? std::format("width:{}px;", t.width) : "", Rml::StringUtilities::EncodeRml(t.text));
    }
    document->GetElementById("case")->SetInnerRML(rml);
    context->Update();
  }
};

FilmedPicture::FilmedPicture(SDL_GPUDevice* device, const std::filesystem::path& ui_dir, bool rmlui_running)
    : impl_(std::make_unique<Impl>(device, rmlui_running)) {
  auto& s = *impl_;
  if (s.own_rmlui) {
    Rml::SetSystemInterface(&s.system_interface);
    Rml::SetRenderInterface(&s.render_interface);
    if (!Rml::Initialise()) {
      throw std::runtime_error("could not initialise RmlUi");
    }
    for (const char* face : {"inter/Inter-Regular.ttf", "inter/Inter-SemiBold.ttf", "inter/Inter-Bold.ttf",
                             "inter/InterDisplay-Bold.ttf", "anton/Anton-Regular.ttf"}) {
      const auto path = (ui_dir / "fonts" / face).string();
      if (!Rml::LoadFontFace(path, false)) {
        throw std::runtime_error("could not load font " + path);
      }
    }
  }
  s.context = Rml::CreateContext("film", {16, 16}, &s.render_interface);
  s.document = s.context != nullptr ? s.context->LoadDocument((ui_dir / "film.rml").string()) : nullptr;
  if (s.document == nullptr) {
    throw std::runtime_error("could not load ui/film.rml");
  }
  s.document->Show();
}

FilmedPicture::~FilmedPicture() {
  auto& s = *impl_;
  if (s.own_rmlui) {
    Rml::Shutdown();
  }
  s.render_interface.Shutdown();
  s.release_target();
}

void FilmedPicture::set_look(const host::FilmLook& look, const BezelModel* monitor) {
  auto& s = *impl_;
  if (s.set && s.look == look && s.machine == monitor) {
    return;
  }
  s.set = true;
  s.machine = monitor;
  s.look = look;
  s.monitor = look.monitor == "none" ? nullptr : monitor;
  s.lettered = {};
  s.document->GetElementById("case")->SetInnerRML("");
  s.context->Update();
  s.presenter.set_integer_scaling(look.integer_scaling);
  s.presenter.set_style(picture_style(look.style));
  s.presenter.set_bezel(s.monitor, true, bezel_fit(look.fit));
  const bool tube_shown = monitor != nullptr && (look.tube_mask || monitor->tube.mask == BezelTube::Lcd);
  s.presenter.set_tube(tube_shown ? monitor->tube : BezelTube{});
}

emu::VideoView FilmedPicture::film(const emu::VideoView& video) {
  auto& s = *impl_;
  s.ensure_target(s.look.width, s.look.height);
  const auto w = static_cast<Uint32>(s.width);
  const auto h = static_cast<Uint32>(s.height);
  SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(s.device);
  if (cmd == nullptr) {
    throw gpu_error("could not draw the picture");
  }
  s.presenter.upload(cmd, video);
  s.presenter.draw(cmd, s.target, w, h, Presenter::Mode::Picture);
  if (s.monitor != nullptr && s.presenter.bezel_layout()) {
    s.letter(*s.presenter.bezel_layout());
    s.render_interface.BeginFrame(cmd, s.target, w, h);
    s.context->Render();
    s.render_interface.EndFrame();
  }
  SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
  SDL_GPUTextureRegion from{};
  from.texture = s.target;
  from.w = w;
  from.h = h;
  from.d = 1;
  SDL_GPUTextureTransferInfo to{};
  to.transfer_buffer = s.buffer;
  SDL_DownloadFromGPUTexture(copy, &from, &to);
  SDL_EndGPUCopyPass(copy);
  SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
  if (fence == nullptr) {
    throw gpu_error("could not draw the picture");
  }
  SDL_WaitForGPUFences(s.device, true, &fence, 1);
  SDL_ReleaseGPUFence(s.device, fence);
  const void* bytes = SDL_MapGPUTransferBuffer(s.device, s.buffer, false);
  if (bytes == nullptr) {
    throw gpu_error("could not read the picture back");
  }
  std::memcpy(s.pixels.data(), bytes, s.pixels.size() * 4);
  SDL_UnmapGPUTransferBuffer(s.device, s.buffer);
  return {s.pixels.data(), s.width, s.height, s.width, s.width, s.height};
}

std::filesystem::path find_ui_dir() {
  if (const char* base = SDL_GetBasePath()) {
    // beside the program (Windows, portable), or an installed tree's share/vitrine (Linux)
    for (const auto& dir : {std::filesystem::path(base) / "ui", std::filesystem::path(base) / "../share/vitrine/ui"}) {
      if (std::filesystem::exists(dir / "launcher.rml")) {
        return dir.lexically_normal();
      }
    }
  }
  const std::filesystem::path source(VITRINE_SOURCE_UI_DIR);
  if (!source.empty() && std::filesystem::exists(source / "launcher.rml")) {
    return source;
  }
  // a build folder copied elsewhere: its source tree is gone
  throw std::runtime_error("could not find the ui/ directory beside the program.\n\n"
                           "A build folder only runs where it was built. For a copy that runs anywhere, "
                           "use the folder made by scripts/package.ps1 or scripts/package.sh (in dist/).");
}

FilmDevice::FilmDevice() {
  // A machine with no display still has a graphics card: SDL's offscreen driver then.
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
      throw gpu_error("could not start the graphics");
    }
  }
  device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL,
                                false, nullptr);
  if (device_ == nullptr) {
    const auto error = gpu_error("no supported GPU API (Vulkan, Direct3D 12 or Metal) is available");
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    throw error;
  }
}

FilmDevice::~FilmDevice() {
  SDL_WaitForGPUIdle(device_);
  SDL_DestroyGPUDevice(device_);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

} // namespace vitrine::frontend
