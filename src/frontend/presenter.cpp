// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/presenter.h"

#include "host/video/beam.h"
#include "shaders/beam.frag.h"
#include "shaders/bezel.frag.h"
#include "shaders/blur.frag.h"
#include "shaders/crt.frag.h"
#include "shaders/quad.vert.h"
#include "shaders/sharp_bilinear.frag.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::frontend {

namespace {

constexpr SDL_FColor kBackground{0.02f, 0.025f, 0.035f, 1.0f};
constexpr SDL_GPUTextureFormat kOffscreenFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr SDL_GPUTextureFormat kLitFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;  // the dark steps matter
constexpr std::uint32_t kBlurDownscale = 4;  // blur at a quarter of the window size
constexpr int kBlurIterations = 2;
constexpr float kBlurSpread = 1.6f;
constexpr float kFrostedDim = 0.55f;  // brightness of the frosted backdrop
constexpr int kGlowBlurIterations = 2;
constexpr float kGlowBlurSpread = 1.5f;

// The window area a case is fitted into: with the whole case, a small margin all round so it stands
// clear of the edges; with the picture first, all of it (the case may run off the edges anyway).
Rect bezel_room(int x, int w, int h, BezelFit fit) {
  if (fit != BezelFit::Case) {
    return {x, 0, w, h};
  }
  const int margin = std::max(std::min(w, h) / 40, 4);
  return {x + margin, margin, std::max(w - 2 * margin, 1), std::max(h - 2 * margin, 1)};
}

struct ShaderBytes {
  const unsigned char* spirv;
  std::size_t spirv_size;
  const unsigned char* dxil;
  std::size_t dxil_size;
  const unsigned char* msl;
  std::size_t msl_size;
};

SDL_GPUShader* create_shader(SDL_GPUDevice* device, const ShaderBytes& bytes, SDL_GPUShaderStage stage,
                             Uint32 samplers, Uint32 uniform_buffers) {
  const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device);
  SDL_GPUShaderCreateInfo info{};
  info.stage = stage;
  info.num_samplers = samplers;
  info.num_uniform_buffers = uniform_buffers;
  if ((formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0) {
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.code = bytes.spirv;
    info.code_size = bytes.spirv_size;
    info.entrypoint = "main";
  } else if ((formats & SDL_GPU_SHADERFORMAT_DXIL) != 0) {
    info.format = SDL_GPU_SHADERFORMAT_DXIL;
    info.code = bytes.dxil;
    info.code_size = bytes.dxil_size;
    info.entrypoint = "main";
  } else if ((formats & SDL_GPU_SHADERFORMAT_MSL) != 0) {
    info.format = SDL_GPU_SHADERFORMAT_MSL;
    info.code = bytes.msl;
    info.code_size = bytes.msl_size;
    info.entrypoint = "main0";  // SPIRV-Cross renames `main` for Metal
  } else {
    throw std::runtime_error("the GPU driver accepts no shader format Vitrine ships");
  }
  SDL_GPUShader* shader = SDL_CreateGPUShader(device, &info);
  if (shader == nullptr) {
    throw std::runtime_error(std::string("could not create a shader: ") + SDL_GetError());
  }
  return shader;
}

SDL_GPUGraphicsPipeline* create_pipeline(SDL_GPUDevice* device, SDL_GPUShader* vert, SDL_GPUShader* frag,
                                         SDL_GPUTextureFormat target_format, bool blend = false) {
  SDL_GPUColorTargetDescription target{};
  target.format = target_format;
  if (blend) {  // premultiplied alpha over what is there
    target.blend_state.enable_blend = true;
    target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
  }
  SDL_GPUGraphicsPipelineCreateInfo info{};
  info.vertex_shader = vert;
  info.fragment_shader = frag;
  info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
  info.target_info.num_color_targets = 1;
  info.target_info.color_target_descriptions = &target;
  SDL_GPUGraphicsPipeline* pipeline = SDL_CreateGPUGraphicsPipeline(device, &info);
  if (pipeline == nullptr) {
    throw std::runtime_error(std::string("could not create a graphics pipeline: ") + SDL_GetError());
  }
  return pipeline;
}

SDL_GPUTexture* create_texture(SDL_GPUDevice* device, std::uint32_t w, std::uint32_t h, SDL_GPUTextureFormat format,
                               SDL_GPUTextureUsageFlags usage) {
  SDL_GPUTextureCreateInfo info{};
  info.type = SDL_GPU_TEXTURETYPE_2D;
  info.format = format;
  info.usage = usage;
  info.width = w;
  info.height = h;
  info.layer_count_or_depth = 1;
  info.num_levels = 1;
  SDL_GPUTexture* texture = SDL_CreateGPUTexture(device, &info);
  if (texture == nullptr) {
    throw std::runtime_error(std::string("could not create a texture: ") + SDL_GetError());
  }
  return texture;
}

// A pixel rectangle in a target of the given size, as normalised device coordinates
// (x0, y_top, x1, y_bottom; NDC y points up).
void to_ndc(const Rect& r, std::uint32_t target_w, std::uint32_t target_h, float out[4]) {
  const auto tw = static_cast<float>(target_w);
  const auto th = static_cast<float>(target_h);
  out[0] = static_cast<float>(r.x) / tw * 2.0f - 1.0f;
  out[1] = 1.0f - static_cast<float>(r.y) / th * 2.0f;
  out[2] = static_cast<float>(r.x + r.w) / tw * 2.0f - 1.0f;
  out[3] = 1.0f - static_cast<float>(r.y + r.h) / th * 2.0f;
}

} // namespace

Presenter::Presenter(SDL_GPUDevice* device, SDL_GPUTextureFormat format) : device_(device) {
  SDL_GPUSamplerCreateInfo sampler{};
  sampler.min_filter = SDL_GPU_FILTER_LINEAR;
  sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
  sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
  sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  sampler_ = SDL_CreateGPUSampler(device_, &sampler);
  if (sampler_ == nullptr) {
    throw std::runtime_error(std::string("could not create a sampler: ") + SDL_GetError());
  }
  create_pipelines(format);
}

Presenter::~Presenter() {
  release_picture();
  release_blur();
  release_glow();
  for (SDL_GPUGraphicsPipeline* p :
       {sharp_to_swapchain_, sharp_to_offscreen_, blur_to_offscreen_, crt_to_swapchain_, beam_to_lit_, bezel_to_swapchain_}) {
    if (p != nullptr) {
      SDL_ReleaseGPUGraphicsPipeline(device_, p);
    }
  }
  if (sampler_ != nullptr) {
    SDL_ReleaseGPUSampler(device_, sampler_);
  }
}

void Presenter::create_pipelines(SDL_GPUTextureFormat swapchain_format) {
  const ShaderBytes quad{quad_vert_spirv, quad_vert_spirv_size, quad_vert_dxil,
                         quad_vert_dxil_size, quad_vert_msl, quad_vert_msl_size};
  const ShaderBytes sharp{sharp_bilinear_frag_spirv, sharp_bilinear_frag_spirv_size,
                          sharp_bilinear_frag_dxil,  sharp_bilinear_frag_dxil_size,
                          sharp_bilinear_frag_msl,   sharp_bilinear_frag_msl_size};
  const ShaderBytes blur{blur_frag_spirv, blur_frag_spirv_size, blur_frag_dxil,
                         blur_frag_dxil_size, blur_frag_msl, blur_frag_msl_size};
  const ShaderBytes crt{crt_frag_spirv, crt_frag_spirv_size, crt_frag_dxil,
                        crt_frag_dxil_size, crt_frag_msl, crt_frag_msl_size};

  SDL_GPUShader* vert = create_shader(device_, quad, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
  SDL_GPUShader* sharp_frag = create_shader(device_, sharp, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
  SDL_GPUShader* blur_frag = create_shader(device_, blur, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
  SDL_GPUShader* crt_frag = create_shader(device_, crt, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
  const ShaderBytes bezel{bezel_frag_spirv, bezel_frag_spirv_size, bezel_frag_dxil,
                          bezel_frag_dxil_size, bezel_frag_msl, bezel_frag_msl_size};
  SDL_GPUShader* bezel_frag = create_shader(device_, bezel, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
  sharp_to_swapchain_ = create_pipeline(device_, vert, sharp_frag, swapchain_format);
  sharp_to_offscreen_ = create_pipeline(device_, vert, sharp_frag, kOffscreenFormat);
  blur_to_offscreen_ = create_pipeline(device_, vert, blur_frag, kOffscreenFormat);
  crt_to_swapchain_ = create_pipeline(device_, vert, crt_frag, swapchain_format);
  const ShaderBytes beam{beam_frag_spirv, beam_frag_spirv_size, beam_frag_dxil,
                         beam_frag_dxil_size, beam_frag_msl, beam_frag_msl_size};
  SDL_GPUShader* beam_frag = create_shader(device_, beam, SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
  beam_to_lit_ = create_pipeline(device_, vert, beam_frag, kLitFormat);
  SDL_ReleaseGPUShader(device_, beam_frag);
  bezel_to_swapchain_ = create_pipeline(device_, vert, bezel_frag, swapchain_format, true);
  SDL_ReleaseGPUShader(device_, bezel_frag);
  SDL_ReleaseGPUShader(device_, vert);
  SDL_ReleaseGPUShader(device_, sharp_frag);
  SDL_ReleaseGPUShader(device_, blur_frag);
  SDL_ReleaseGPUShader(device_, crt_frag);
}

void Presenter::release_picture() {
  if (transfer_ != nullptr) {
    SDL_ReleaseGPUTransferBuffer(device_, transfer_);
    transfer_ = nullptr;
  }
  for (SDL_GPUTexture** t : {&frames_[0], &frames_[1], &frames_[2], &lit_}) {
    if (*t != nullptr) {
      SDL_ReleaseGPUTexture(device_, *t);
      *t = nullptr;
    }
  }
  picture_ = shown_ = nullptr;
  tex_w_ = tex_h_ = 0;
}

void Presenter::release_blur() {
  for (SDL_GPUTexture** t : {&blur_a_, &blur_b_}) {
    if (*t != nullptr) {
      SDL_ReleaseGPUTexture(device_, *t);
      *t = nullptr;
    }
  }
  blur_w_ = blur_h_ = 0;
}

void Presenter::release_glow() {
  for (SDL_GPUTexture*& t : glow_) {
    if (t != nullptr) {
      SDL_ReleaseGPUTexture(device_, t);
      t = nullptr;
    }
  }
  if (glow_spare_ != nullptr) {
    SDL_ReleaseGPUTexture(device_, glow_spare_);
    glow_spare_ = nullptr;
  }
  has_glow_ = false;
}

void Presenter::ensure_picture(int w, int h) {
  if (picture_ != nullptr && w == tex_w_ && h == tex_h_) {
    return;
  }
  release_picture();
  // Core pixels are 0xAARRGGBB words; in little-endian memory that is B, G, R, A.
  for (auto& frame : frames_) {
    frame = create_texture(device_, static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h),
                           SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER);
  }
  frames_filled_ = 0;
  newest_ = 0;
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

void Presenter::ensure_blur_targets(std::uint32_t w, std::uint32_t h) {
  const std::uint32_t bw = std::max<std::uint32_t>(w / kBlurDownscale, 1);
  const std::uint32_t bh = std::max<std::uint32_t>(h / kBlurDownscale, 1);
  if (blur_a_ != nullptr && bw == blur_w_ && bh == blur_h_) {
    return;
  }
  release_blur();
  const auto usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
  blur_a_ = create_texture(device_, bw, bh, kOffscreenFormat, usage);
  blur_b_ = create_texture(device_, bw, bh, kOffscreenFormat, usage);
  blur_w_ = bw;
  blur_h_ = bh;
}

void Presenter::ensure_glow_targets() {
  auto w = static_cast<std::uint32_t>(tex_w_);
  auto h = static_cast<std::uint32_t>(tex_h_);
  std::uint32_t sizes[kGlowLevels][2];
  for (auto& size : sizes) {
    w = std::max<std::uint32_t>(w / 2, 1);
    h = std::max<std::uint32_t>(h / 2, 1);
    size[0] = w, size[1] = h;
  }
  if (glow_[0] != nullptr && glow_w_[0] == sizes[0][0] && glow_h_[0] == sizes[0][1]) {
    return;
  }
  release_glow();
  const auto usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
  for (int i = 0; i < kGlowLevels; ++i) {
    glow_[i] = create_texture(device_, sizes[i][0], sizes[i][1], kOffscreenFormat, usage);
    glow_w_[i] = sizes[i][0];
    glow_h_[i] = sizes[i][1];
  }
  glow_spare_ = create_texture(device_, w, h, kOffscreenFormat, usage);
}

// The picture halved kGlowLevels times, then blurred: what its light looks like on the surround.
void Presenter::make_glow(SDL_GPUCommandBuffer* cmd) {
  ensure_glow_targets();
  QuadUniforms quad{};
  quad.uv[0] = 0, quad.uv[1] = 0, quad.uv[2] = 1, quad.uv[3] = 1;
  SDL_GPUTexture* source = picture_;
  auto source_w = static_cast<float>(tex_w_);
  auto source_h = static_cast<float>(tex_h_);
  for (int i = 0; i < kGlowLevels; ++i) {
    const Rect full{0, 0, static_cast<int>(glow_w_[i]), static_cast<int>(glow_h_[i])};
    to_ndc(full, glow_w_[i], glow_h_[i], quad.rect);
    // a scale of 1 makes sharp-bilinear plain bilinear; each output pixel's centre falls between
    // four source texels, so it is their average
    const FragmentUniforms halve{{source_w, source_h}, {1, 1}, {1, 1, 1, 1}};
    pass(cmd, glow_[i], true, sharp_to_offscreen_, source, quad, halve, nullptr, glow_w_[i], glow_h_[i]);
    source = glow_[i];
    source_w = static_cast<float>(glow_w_[i]);
    source_h = static_cast<float>(glow_h_[i]);
  }
  constexpr int last = kGlowLevels - 1;
  for (int i = 0; i < kGlowBlurIterations; ++i) {
    const FragmentUniforms horizontal{{kGlowBlurSpread / source_w, 0}, {0, 0}, {1, 1, 1, 1}};
    pass(cmd, glow_spare_, true, blur_to_offscreen_, glow_[last], quad, horizontal, nullptr, glow_w_[last],
         glow_h_[last]);
    const FragmentUniforms vertical{{0, kGlowBlurSpread / source_h}, {0, 0}, {1, 1, 1, 1}};
    pass(cmd, glow_[last], true, blur_to_offscreen_, glow_spare_, quad, vertical, nullptr, glow_w_[last],
         glow_h_[last]);
  }
  has_glow_ = true;
}

void Presenter::upload(SDL_GPUCommandBuffer* cmd, const emu::VideoView& video) {
  if (video.pixels == nullptr || video.width <= 0 || video.height <= 0) {
    return;
  }
  ensure_picture(video.width, video.height);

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

  newest_ = (newest_ + 1) % 3;
  picture_ = shown_ = frames_[newest_];
  frames_filled_ = std::min(frames_filled_ + 1, 3);
  SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
  SDL_GPUTextureTransferInfo src{};
  src.transfer_buffer = transfer_;
  src.pixels_per_row = static_cast<Uint32>(video.width);
  src.rows_per_layer = static_cast<Uint32>(video.height);
  line_rows_ = video.rows_per_line;
  if (tube_.dots == emu::LcdDots::Light) {
    find_ground(video);
  }
  SDL_GPUTextureRegion region{};
  region.texture = picture_;
  region.w = static_cast<Uint32>(video.width);
  region.h = static_cast<Uint32>(video.height);
  region.d = 1;
  SDL_UploadToGPUTexture(copy, &src, &region, true);
  SDL_EndGPUCopyPass(copy);

  virtual_w_ = video.virtual_width;
  virtual_h_ = video.virtual_height;
  smooth_ = video.smooth;
  has_frame_ = true;
  make_glow(cmd);
}

void Presenter::show_image(std::vector<std::uint32_t> pixels, int width, int height, int virtual_width,
                           int virtual_height) {
  pending_ = PendingImage{std::move(pixels), width, height, virtual_width, virtual_height};
}

bool Presenter::upload_pending(SDL_GPUCommandBuffer* cmd) {
  if (!pending_) {
    return false;
  }
  const PendingImage image = std::move(*pending_);
  pending_.reset();
  emu::VideoView view{image.pixels.data(), image.width,         image.height,
                      image.width,         image.virtual_width, image.virtual_height};
  view.smooth = smooth_; // a picture of the same machine
  upload(cmd, view);
  return true;
}

void Presenter::pass(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, bool clear, SDL_GPUGraphicsPipeline* pipeline,
                     SDL_GPUTexture* source, const QuadUniforms& quad, const FragmentUniforms& params,
                     const Rect* viewport, std::uint32_t target_w, std::uint32_t target_h) {
  SDL_GPUColorTargetInfo color{};
  color.texture = target;
  color.load_op = clear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
  color.store_op = SDL_GPU_STOREOP_STORE;
  color.clear_color = kBackground;
  SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &color, 1, nullptr);
  SDL_BindGPUGraphicsPipeline(rp, pipeline);
  const SDL_GPUViewport vp{0, 0, static_cast<float>(target_w), static_cast<float>(target_h), 0, 1};
  SDL_SetGPUViewport(rp, &vp);
  if (viewport != nullptr) {
    const SDL_Rect scissor{viewport->x, viewport->y, viewport->w, viewport->h};
    SDL_SetGPUScissor(rp, &scissor);
  }
  const SDL_GPUTextureSamplerBinding binding{source, sampler_};
  SDL_BindGPUFragmentSamplers(rp, 0, &binding, 1);
  SDL_PushGPUVertexUniformData(cmd, 0, &quad, sizeof(quad));
  SDL_PushGPUFragmentUniformData(cmd, 0, &params, sizeof(params));
  SDL_DrawGPUPrimitives(rp, 4, 1, 0, 0);
  SDL_EndGPURenderPass(rp);
}

// The light of this refresh, at the picture's own size: everything after draws it as it would the frame.
void Presenter::light_beam(SDL_GPUCommandBuffer* cmd) {
  if (lit_ == nullptr) {
    lit_ = create_texture(device_, static_cast<std::uint32_t>(tex_w_), static_cast<std::uint32_t>(tex_h_), kLitFormat,
                          SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
  }
  SDL_GPUColorTargetInfo color{};
  color.texture = lit_;
  color.load_op = SDL_GPU_LOADOP_DONT_CARE;
  color.store_op = SDL_GPU_STOREOP_STORE;
  color.cycle = true;
  SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &color, 1, nullptr);
  SDL_BindGPUGraphicsPipeline(rp, beam_to_lit_);
  const QuadUniforms quad{{-1, 1, 1, -1}, {0, 0, 1, 1}};
  const float params[4] = {static_cast<float>(beam_->from), static_cast<float>(beam_->to), static_cast<float>(beam_->gain),
                           static_cast<float>(host::kBeamPictureTime)};
  SDL_PushGPUVertexUniformData(cmd, 0, &quad, sizeof quad);
  SDL_PushGPUFragmentUniformData(cmd, 0, params, sizeof params);
  const SDL_GPUTextureSamplerBinding bindings[3] = {
      {frames_[newest_], sampler_}, {frames_[(newest_ + 2) % 3], sampler_}, {frames_[(newest_ + 1) % 3], sampler_}};
  SDL_BindGPUFragmentSamplers(rp, 0, bindings, 3);
  SDL_DrawGPUPrimitives(rp, 4, 1, 0, 0);
  SDL_EndGPURenderPass(rp);
  shown_ = lit_;
}

void Presenter::draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w,
                     std::uint32_t target_h, Mode mode) {
  if (mode == Mode::Clear || !has_frame_ || target_w == 0 || target_h == 0) {
    SDL_GPUColorTargetInfo clear{};
    clear.texture = target;
    clear.load_op = SDL_GPU_LOADOP_CLEAR;
    clear.store_op = SDL_GPU_STOREOP_STORE;
    clear.clear_color = kBackground;
    SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cmd, &clear, 1, nullptr));
    return;
  }

  const auto tex_w = static_cast<float>(tex_w_);
  const auto tex_h = static_cast<float>(tex_h_);

  shown_ = picture_;
  if (mode == Mode::Picture && beam_ && frames_filled_ == 3) {
    light_beam(cmd);
  }
  bezel_layout_.reset();
  if (mode == Mode::Picture) {
    const int room = std::max(static_cast<int>(target_w) - reserved_left_ - reserved_right_, 1);
    Rect r = fit_picture(virtual_w_, virtual_h_, room, static_cast<int>(target_h), whole_multiples());
    r.x += reserved_left_;
    if (bezel_ != nullptr) {
      const auto layout = fit_bezel(*bezel_, virtual_w_, virtual_h_,
                                    bezel_room(reserved_left_, room, static_cast<int>(target_h), bezel_fit_),
                                    whole_multiples(), bezel_fit_);
      if (layout.screen.w > 0) {
        r = layout.screen;
        bezel_layout_ = layout;
      }
    }
    if (style_ != Style::Sharp) {
      draw_crt(cmd, target, target_w, target_h, r);
      if (bezel_layout_) {
        draw_bezel(cmd, target, target_w, target_h, *bezel_layout_);
      }
      return;
    }
    QuadUniforms quad{};
    to_ndc(r, target_w, target_h, quad.rect);
    quad.uv[0] = 0, quad.uv[1] = 0, quad.uv[2] = 1, quad.uv[3] = 1;
    const FragmentUniforms params{{tex_w, tex_h},
                                  {static_cast<float>(r.w) / tex_w, static_cast<float>(r.h) / tex_h},
                                  {1, 1, 1, 1}};
    pass(cmd, target, true, sharp_to_swapchain_, shown_, quad, params, nullptr, target_w, target_h);
    if (bezel_layout_) {
      draw_bezel(cmd, target, target_w, target_h, *bezel_layout_);
    }
    return;
  }

  // Frosted: picture -> small target (cropped to cover), blur H/V a few times, stretch dimmed over
  // the window.
  ensure_blur_targets(target_w, target_h);
  const auto bw = static_cast<float>(blur_w_);
  const auto bh = static_cast<float>(blur_h_);
  const UvRect cover = cover_uv(virtual_w_, virtual_h_, static_cast<int>(target_w), static_cast<int>(target_h));
  const Rect full_blur{0, 0, static_cast<int>(blur_w_), static_cast<int>(blur_h_)};

  QuadUniforms quad{};
  to_ndc(full_blur, blur_w_, blur_h_, quad.rect);
  quad.uv[0] = cover.u0, quad.uv[1] = cover.v0, quad.uv[2] = cover.u1, quad.uv[3] = cover.v1;
  const FragmentUniforms downscale{{tex_w, tex_h}, {bw / tex_w, bh / tex_h}, {1, 1, 1, 1}};
  pass(cmd, blur_a_, true, sharp_to_offscreen_, picture_, quad, downscale, nullptr, blur_w_, blur_h_);

  quad.uv[0] = 0, quad.uv[1] = 0, quad.uv[2] = 1, quad.uv[3] = 1;
  for (int i = 0; i < kBlurIterations; ++i) {
    const FragmentUniforms horizontal{{kBlurSpread / bw, 0}, {0, 0}, {1, 1, 1, 1}};
    pass(cmd, blur_b_, true, blur_to_offscreen_, blur_a_, quad, horizontal, nullptr, blur_w_, blur_h_);
    const FragmentUniforms vertical{{0, kBlurSpread / bh}, {0, 0}, {1, 1, 1, 1}};
    pass(cmd, blur_a_, true, blur_to_offscreen_, blur_b_, quad, vertical, nullptr, blur_w_, blur_h_);
  }

  const Rect full{0, 0, static_cast<int>(target_w), static_cast<int>(target_h)};
  to_ndc(full, target_w, target_h, quad.rect);
  // A scale below 1 makes sharp-bilinear plain bilinear: a smooth upscale of the blurred image.
  const FragmentUniforms composite{{bw, bh}, {0.5f, 0.5f}, {kFrostedDim, kFrostedDim, kFrostedDim, 1}};
  pass(cmd, target, true, sharp_to_swapchain_, blur_a_, quad, composite, nullptr, target_w, target_h);
}

// The brightest pixel. A darker picture changes the ground slowly, so that a dark scene keeps it.
void Presenter::find_ground(const emu::VideoView& video) {
  const auto light = [](std::uint32_t c) { return (c >> 16 & 0xFF) * 3 + (c >> 8 & 0xFF) * 6 + (c & 0xFF); };
  std::uint32_t brightest = 0;
  for (int y = 0; y < video.height; ++y) {
    for (const std::uint32_t c : video.row(y)) {
      if (light(c) > light(brightest)) {
        brightest = c;
      }
    }
  }
  const std::array<float, 3> found{static_cast<float>(brightest >> 16 & 0xFF) / 255.0f,
                                   static_cast<float>(brightest >> 8 & 0xFF) / 255.0f,
                                   static_cast<float>(brightest & 0xFF) / 255.0f};
  const auto sum = [](const std::array<float, 3>& c) { return c[0] + c[1] + c[2]; };
  constexpr float kFollows = 0.01f;
  const float part = sum(found) >= sum(ground_) ? 1.0f : kFollows;
  for (std::size_t i = 0; i < ground_.size(); ++i) {
    ground_[i] += (found[i] - ground_[i]) * part;
  }
}

void Presenter::draw_crt(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w,
                         std::uint32_t target_h, const Rect& r) {
  const auto tex_w = static_cast<float>(tex_w_);
  const auto tex_h = static_cast<float>(tex_h_);
  const float shorter = static_cast<float>(std::min(r.w, r.h));
  const bool crt = style_ == Style::Crt && tube_.mask != BezelTube::Lcd;
  CrtUniforms u{};
  u.source_size[0] = tex_w;
  u.source_size[1] = tex_h;
  u.scale[0] = static_cast<float>(r.w) / tex_w;
  u.scale[1] = static_cast<float>(r.h) / tex_h;
  u.output_size[0] = static_cast<float>(r.w);
  u.output_size[1] = static_cast<float>(r.h);
  u.corner_radius = shorter * (crt ? 0.05f : 0.03f);
  u.curvature = crt ? 0.035f : 0.0f;
  u.background[0] = kBackground.r;
  u.background[1] = kBackground.g;
  u.background[2] = kBackground.b;
  u.background[3] = 1.0f;
  u.scanlines = crt ? 0.3f : 0.0f;
  u.vignette = crt ? 0.3f : 0.0f;
  u.line_rows = static_cast<float>(std::max(line_rows_, 1));
  // a panel's dots, in the CRT style only
  if (style_ == Style::Crt && tube_.dots != emu::LcdDots::None) {
    const bool on_light = tube_.dots == emu::LcdDots::Light;
    u.corner_radius = 0;
    u.dots = on_light ? 0.6f : 0.35f;
    std::copy(ground_.begin(), ground_.end(), u.mask);
    u.mask[3] = on_light ? 0.15f : 0.0f;
  }
  // the bezel's tube: its phosphor mask, in the CRT style only
  if (crt && tube_.mask != BezelTube::None && tube_.triads_across > 0) {
    u.mask[0] = static_cast<float>(tube_.mask);
    u.mask[1] = static_cast<float>(r.w) / tube_.triads_across;
    u.mask[2] = tube_.strength;
  }

  QuadUniforms quad{};
  to_ndc(r, target_w, target_h, quad.rect);
  quad.uv[0] = 0, quad.uv[1] = 0, quad.uv[2] = 1, quad.uv[3] = 1;

  SDL_GPUColorTargetInfo color{};
  color.texture = target;
  color.load_op = SDL_GPU_LOADOP_CLEAR;
  color.store_op = SDL_GPU_STOREOP_STORE;
  color.clear_color = kBackground;
  SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &color, 1, nullptr);
  SDL_BindGPUGraphicsPipeline(rp, crt_to_swapchain_);
  const SDL_GPUViewport vp{0, 0, static_cast<float>(target_w), static_cast<float>(target_h), 0, 1};
  SDL_SetGPUViewport(rp, &vp);
  const SDL_GPUTextureSamplerBinding binding{shown_, sampler_};
  SDL_BindGPUFragmentSamplers(rp, 0, &binding, 1);
  SDL_PushGPUVertexUniformData(cmd, 0, &quad, sizeof(quad));
  SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
  SDL_DrawGPUPrimitives(rp, 4, 1, 0, 0);
  SDL_EndGPURenderPass(rp);
}

Rect Presenter::content_rect(int target_w, int target_h) const {
  const int room = std::max(target_w - reserved_left_ - reserved_right_, 1);
  if (bezel_ != nullptr) {
    const auto layout =
        fit_bezel(*bezel_, virtual_w_, virtual_h_, bezel_room(reserved_left_, room, target_h, bezel_fit_),
                  whole_multiples(), bezel_fit_);
    if (layout.screen.w > 0) {
      // the part of the case inside the window
      const int x0 = std::max(layout.device.x, 0);
      const int y0 = std::max(layout.device.y, 0);
      const int x1 = std::min(layout.device.x + layout.device.w, target_w);
      const int y1 = std::min(layout.device.y + layout.device.h, target_h);
      return {x0, y0, x1 - x0, y1 - y0};
    }
  }
  Rect r = fit_picture(virtual_w_, virtual_h_, room, target_h, whole_multiples());
  r.x += reserved_left_;
  return r;
}

// The case over the picture (bezel.frag.hlsl), transparent where the tube is.
void Presenter::draw_bezel(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w,
                           std::uint32_t target_h, const BezelLayout& layout) {
  const auto& m = *bezel_;
  const auto rgb = [](std::uint32_t c, float* out) {
    out[0] = static_cast<float>((c >> 16) & 0xFF) / 255.0f;
    out[1] = static_cast<float>((c >> 8) & 0xFF) / 255.0f;
    out[2] = static_cast<float>(c & 0xFF) / 255.0f;
  };
  const auto& d = layout.device;
  const auto& sc = layout.screen;
  BezelUniforms u{};
  u.device[0] = static_cast<float>(d.x), u.device[1] = static_cast<float>(d.y);
  u.device[2] = static_cast<float>(d.w), u.device[3] = static_cast<float>(d.h);
  u.screen[0] = static_cast<float>(sc.x), u.screen[1] = static_cast<float>(sc.y);
  u.screen[2] = static_cast<float>(sc.w), u.screen[3] = static_cast<float>(sc.h);
  u.recess[0] = static_cast<float>(d.x) + m.recess_x * static_cast<float>(d.w);
  u.recess[1] = static_cast<float>(d.y) + m.recess_top * static_cast<float>(d.h);
  u.recess[2] = static_cast<float>(d.x + d.w) - (m.recess_right >= 0 ? m.recess_right : m.recess_x) * static_cast<float>(d.w);
  u.recess[3] = static_cast<float>(d.y) + m.recess_bottom * static_cast<float>(d.h);
  rgb(m.body, u.body);
  u.body[3] = m.case_radius * static_cast<float>(d.h);
  rgb(m.recess, u.walls);
  u.walls[3] = m.tube_radius * static_cast<float>(sc.h);
  const std::size_t count = std::min(m.shapes.size(), kMaxBezelShapes);
  u.info[0] = static_cast<float>(count);
  u.info[1] = bezel_lamp_ ? 1.0f : 0.0f;
  u.info[3] = (m.recess_radius >= 0 ? m.recess_radius : 1.6f * m.tube_radius) * static_cast<float>(sc.h);
  if (m.hinge > 0) {
    const float half = (m.side_by_side ? kBezelHingeBeside : kBezelHinge) / 2;
    const auto across = static_cast<float>(sc.w);
    const auto down = static_cast<float>(sc.h);
    u.hinge[0] = m.side_by_side ? u.screen[0] + (m.hinge - half) * across : u.screen[0];
    u.hinge[1] = m.side_by_side ? u.screen[1] : u.screen[1] + (m.hinge - half) * down;
    u.hinge[2] = m.side_by_side ? u.screen[0] + (m.hinge + half) * across : u.screen[0] + across;
    u.hinge[3] = m.side_by_side ? u.screen[1] + down : u.screen[1] + (m.hinge + half) * down;
  }
  for (std::size_t i = 0; i < count; ++i) {
    const auto& sh = m.shapes[i];
    u.shape_rect[i][0] = sh.x0, u.shape_rect[i][1] = sh.y0, u.shape_rect[i][2] = sh.x1, u.shape_rect[i][3] = sh.y1;
    u.shape_info[i][0] = static_cast<float>(sh.kind);
    rgb(sh.color, &u.shape_info[i][1]);
  }

  QuadUniforms quad{};
  to_ndc(d, target_w, target_h, quad.rect);
  quad.uv[0] = 0, quad.uv[1] = 0, quad.uv[2] = 1, quad.uv[3] = 1;
  SDL_GPUColorTargetInfo color{};
  color.texture = target;
  color.load_op = SDL_GPU_LOADOP_LOAD;
  color.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &color, 1, nullptr);
  SDL_BindGPUGraphicsPipeline(rp, bezel_to_swapchain_);
  const SDL_GPUViewport vp{0, 0, static_cast<float>(target_w), static_cast<float>(target_h), 0, 1};
  SDL_SetGPUViewport(rp, &vp);
  const SDL_GPUTextureSamplerBinding binding{has_glow_ ? glow_[kGlowLevels - 1] : picture_, sampler_};
  SDL_BindGPUFragmentSamplers(rp, 0, &binding, 1);
  SDL_PushGPUVertexUniformData(cmd, 0, &quad, sizeof(quad));
  SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
  SDL_DrawGPUPrimitives(rp, 4, 1, 0, 0);
  SDL_EndGPURenderPass(rp);
}

} // namespace vitrine::frontend
