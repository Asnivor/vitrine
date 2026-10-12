// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/types.h"

#include <SDL3/SDL.h>

#include <cstdint>

namespace vitrine::frontend {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
};

// Where the emulated picture goes in a window: the core's virtual (aspect-correct) size, scaled to
// fit and centred. With integer scaling, the largest whole multiple of the virtual size that fits
// is used when there is one. Pure function, so it is unit-testable.
[[nodiscard]] Rect fit_picture(int virtual_w, int virtual_h, int window_w, int window_h, bool integer_scaling);

// Gets the core's framebuffer onto the swapchain. Spike-level: upload + scaled blit, no shaders.
// The filter chain of plan §9 (prescale, shader presets, overlays) replaces the blit later.
class Presenter {
public:
  explicit Presenter(SDL_GPUDevice* device);
  ~Presenter();
  Presenter(const Presenter&) = delete;
  Presenter& operator=(const Presenter&) = delete;

  // Copies a frame into the GPU texture. Call outside any render pass.
  void upload(SDL_GPUCommandBuffer* cmd, const emu::VideoView& video);

  // Clears the target, then draws the last uploaded frame (if any) letterboxed into it.
  void draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w, std::uint32_t target_h,
            bool show_picture);

  void set_integer_scaling(bool on) { integer_scaling_ = on; }

private:
  void ensure_resources(int w, int h);
  void release();

  SDL_GPUDevice* device_;
  SDL_GPUTexture* texture_ = nullptr;
  SDL_GPUTransferBuffer* transfer_ = nullptr;
  int tex_w_ = 0, tex_h_ = 0;
  int virtual_w_ = 0, virtual_h_ = 0;
  bool has_frame_ = false;
  bool integer_scaling_ = true;
};

} // namespace vitrine::frontend
