// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/presenter.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace vitrine::frontend {

Rect fit_picture(int virtual_w, int virtual_h, int window_w, int window_h, bool integer_scaling) {
  if (virtual_w <= 0 || virtual_h <= 0 || window_w <= 0 || window_h <= 0) {
    return {};
  }
  int w = 0;
  int h = 0;
  const int whole = std::min(window_w / virtual_w, window_h / virtual_h);
  if (integer_scaling && whole >= 1) {
    w = virtual_w * whole;
    h = virtual_h * whole;
  } else if (static_cast<long long>(window_w) * virtual_h <= static_cast<long long>(window_h) * virtual_w) {
    w = window_w;  // width-limited
    h = static_cast<int>(static_cast<long long>(window_w) * virtual_h / virtual_w);
  } else {
    h = window_h;  // height-limited
    w = static_cast<int>(static_cast<long long>(window_h) * virtual_w / virtual_h);
  }
  return {(window_w - w) / 2, (window_h - h) / 2, w, h};
}

Presenter::Presenter(SDL_GPUDevice* device) : device_(device) {}

Presenter::~Presenter() { release(); }

void Presenter::release() {
  if (transfer_ != nullptr) {
    SDL_ReleaseGPUTransferBuffer(device_, transfer_);
    transfer_ = nullptr;
  }
  if (texture_ != nullptr) {
    SDL_ReleaseGPUTexture(device_, texture_);
    texture_ = nullptr;
  }
  tex_w_ = tex_h_ = 0;
}

void Presenter::ensure_resources(int w, int h) {
  if (texture_ != nullptr && w == tex_w_ && h == tex_h_) {
    return;
  }
  release();

  SDL_GPUTextureCreateInfo tex{};
  tex.type = SDL_GPU_TEXTURETYPE_2D;
  // Core pixels are 0xAARRGGBB words; in little-endian memory that is B, G, R, A.
  tex.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  tex.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
  tex.width = static_cast<Uint32>(w);
  tex.height = static_cast<Uint32>(h);
  tex.layer_count_or_depth = 1;
  tex.num_levels = 1;
  texture_ = SDL_CreateGPUTexture(device_, &tex);
  if (texture_ == nullptr) {
    throw std::runtime_error(std::string("could not create the picture texture: ") + SDL_GetError());
  }

  SDL_GPUTransferBufferCreateInfo tb{};
  tb.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
  tb.size = static_cast<Uint32>(w) * static_cast<Uint32>(h) * 4;
  transfer_ = SDL_CreateGPUTransferBuffer(device_, &tb);
  if (transfer_ == nullptr) {
    throw std::runtime_error(std::string("could not create the picture upload buffer: ") + SDL_GetError());
  }
  tex_w_ = w;
  tex_h_ = h;
}

void Presenter::upload(SDL_GPUCommandBuffer* cmd, const emu::VideoView& video) {
  if (video.pixels == nullptr || video.width <= 0 || video.height <= 0) {
    return;
  }
  ensure_resources(video.width, video.height);

  // cycle=true: if the GPU is still reading last frame's copy, SDL hands us a fresh buffer.
  auto* dst = static_cast<std::uint8_t*>(SDL_MapGPUTransferBuffer(device_, transfer_, true));
  if (dst == nullptr) {
    return;
  }
  const std::size_t row_bytes = static_cast<std::size_t>(video.width) * 4;
  for (int y = 0; y < video.height; ++y) {
    std::memcpy(dst + static_cast<std::size_t>(y) * row_bytes, video.row(y).data(), row_bytes);
  }
  SDL_UnmapGPUTransferBuffer(device_, transfer_);

  SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
  SDL_GPUTextureTransferInfo src{};
  src.transfer_buffer = transfer_;
  src.pixels_per_row = static_cast<Uint32>(video.width);
  src.rows_per_layer = static_cast<Uint32>(video.height);
  SDL_GPUTextureRegion region{};
  region.texture = texture_;
  region.w = static_cast<Uint32>(video.width);
  region.h = static_cast<Uint32>(video.height);
  region.d = 1;
  SDL_UploadToGPUTexture(copy, &src, &region, true);
  SDL_EndGPUCopyPass(copy);

  virtual_w_ = video.virtual_width;
  virtual_h_ = video.virtual_height;
  has_frame_ = true;
}

void Presenter::draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w,
                     std::uint32_t target_h, bool show_picture) {
  const SDL_FColor background{0.02f, 0.025f, 0.035f, 1.0f};
  const Rect r = fit_picture(virtual_w_, virtual_h_, static_cast<int>(target_w), static_cast<int>(target_h),
                             integer_scaling_);
  if (!show_picture || !has_frame_ || r.w <= 0 || r.h <= 0) {
    SDL_GPUColorTargetInfo clear{};
    clear.texture = target;
    clear.load_op = SDL_GPU_LOADOP_CLEAR;
    clear.store_op = SDL_GPU_STOREOP_STORE;
    clear.clear_color = background;
    SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cmd, &clear, 1, nullptr));
    return;
  }

  SDL_GPUBlitInfo blit{};
  blit.source.texture = texture_;
  blit.source.w = static_cast<Uint32>(tex_w_);
  blit.source.h = static_cast<Uint32>(tex_h_);
  blit.destination.texture = target;
  blit.destination.x = static_cast<Uint32>(r.x);
  blit.destination.y = static_cast<Uint32>(r.y);
  blit.destination.w = static_cast<Uint32>(r.w);
  blit.destination.h = static_cast<Uint32>(r.h);
  blit.load_op = SDL_GPU_LOADOP_CLEAR;  // clears the whole target: the letterbox bars
  blit.clear_color = background;
  // Whole-number scales stay crisp with nearest; fractional ones would shimmer, so smooth them
  // until the sharp-bilinear shader exists.
  const bool whole_multiple = r.w % virtual_w_ == 0 && r.h % virtual_h_ == 0;
  blit.filter = whole_multiple ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
  SDL_BlitGPUTexture(cmd, &blit);
}

} // namespace vitrine::frontend
