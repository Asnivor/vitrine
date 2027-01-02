// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/types.h"
#include "frontend/bezel.h"
#include "frontend/fit.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace vitrine::frontend {

// Gets the core's framebuffer onto the swapchain with our own shaders (compiled from shaders/ at
// build time for Vulkan, Direct3D 12 and Metal):
//  - Picture: sharp-bilinear scaling of the aspect-correct picture, letterboxed.
//  - Frosted: the picture blurred, dimmed and stretched to cover the window - the backdrop for
//    menus, so the UI floats over the paused game.
// This is the start of plan §9's filter chain; user shader presets slot in here later.
class Presenter {
public:
  enum class Mode { Clear, Picture, Frosted };
  // How the picture is drawn: plain, with rounded corners, or as a CRT (curvature, scanlines,
  // vignette and rounded corners).
  enum class Style { Sharp, Rounded, Crt };

  // `format`: of the targets it will draw into (the swapchain's, for a window).
  Presenter(SDL_GPUDevice* device, SDL_GPUTextureFormat format);
  ~Presenter();
  Presenter(const Presenter&) = delete;
  Presenter& operator=(const Presenter&) = delete;

  // CRT-like motion: each draw shows the light of one display refresh (host/video/beam.h) of the last frames uploaded.
  // Without one, the newest frame as it is.
  struct Beam {
    double from = 0, to = 0;
    double gain = 1;
  };
  void set_beam(const std::optional<Beam>& beam) { beam_ = beam; }

  // Copies a frame into the GPU texture. Call before draw(), outside any pass.
  void upload(SDL_GPUCommandBuffer* cmd, const emu::VideoView& video);
  // Queues a picture to show instead of the core's current buffer (a loaded state's framebuffer).
  // Pixels are 0xAARRGGBB; uploaded at the next render.
  void show_image(std::vector<std::uint32_t> pixels, int width, int height, int virtual_width, int virtual_height);
  // Uploads a queued image, if any. Returns true if it did.
  bool upload_pending(SDL_GPUCommandBuffer* cmd);

  // Fills `target` (the swapchain) according to `mode`.
  void draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w, std::uint32_t target_h,
            Mode mode);

  void set_integer_scaling(bool on) { integer_scaling_ = on; }
  // The TV or monitor drawn around the picture (null: none); `lamp` lights its indicator.
  void set_bezel(const BezelModel* model, bool lamp, BezelFit fit = BezelFit::Picture) {
    bezel_ = model;
    bezel_lamp_ = lamp;
    bezel_fit_ = fit;
  }
  [[nodiscard]] bool has_bezel() const { return bezel_ != nullptr; }
  // The monitor's tube (its phosphor mask, for the CRT style), with or without its bezel drawn.
  void set_tube(const BezelTube& tube) {
    if (tube.dots != tube_.dots) {
      ground_ = {};
    }
    tube_ = tube;
  }
  // Where the last draw put the case and the picture, if it drew a bezel (for the UI's lettering).
  [[nodiscard]] const std::optional<BezelLayout>& bezel_layout() const { return bezel_layout_; }
  // Where the picture, or the part of the case around it in the window, goes in a window of that
  // size (for laying the UI out).
  [[nodiscard]] Rect content_rect(int target_w, int target_h) const;
  void set_style(Style style) { style_ = style; }
  // Pixels at the window's left and right edges kept clear of the picture (an on-screen keyboard
  // beside it); the picture is fitted into the rest.
  void set_reserved(int left, int right) {
    reserved_left_ = left;
    reserved_right_ = right;
  }
  // The same for what the debugger's windows cover.
  void set_covered(std::pair<int, int> edges) { covered_ = edges; }

private:
  struct QuadUniforms {
    float rect[4];  // NDC x0, y0, x1, y1
    float uv[4];
  };
  struct FragmentUniforms {
    float a[2];     // sharp-bilinear: source size; blur: step
    float b[2];     // sharp-bilinear: scale
    float tint[4];
  };

  struct CrtUniforms {  // crt.frag.hlsl's Params
    float source_size[2];
    float scale[2];
    float output_size[2];
    float corner_radius;
    float curvature;
    float background[4];
    float scanlines;
    float vignette;
    float line_rows;
    float dots;    // how far the gaps between a panel's dots show (0: no panel)
    float mask[4]; // the tube's mask: kind, triad pitch (output pixels), strength, unused; a panel's ground: r, g, b,
                   // and how dark a dot's shadow on it is
  };

  struct BezelUniforms {  // bezel.frag.hlsl's Params
    float device[4];
    float screen[4];
    float recess[4];
    float body[4];
    float walls[4];
    float info[4];
    float hinge[4];
    float shape_rect[kMaxBezelShapes][4];
    float shape_info[kMaxBezelShapes][4];
  };

  void create_pipelines(SDL_GPUTextureFormat swapchain_format);
  void draw_bezel(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w, std::uint32_t target_h,
                  const BezelLayout& layout);
  void find_ground(const emu::VideoView& video);
  void draw_crt(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, std::uint32_t target_w, std::uint32_t target_h,
                const Rect& r);
  void ensure_picture(int w, int h);
  void ensure_blur_targets(std::uint32_t w, std::uint32_t h);
  void ensure_glow_targets();
  void make_glow(SDL_GPUCommandBuffer* cmd);
  void light_beam(SDL_GPUCommandBuffer* cmd);
  void pass(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, bool clear, SDL_GPUGraphicsPipeline* pipeline,
            SDL_GPUTexture* source, const QuadUniforms& quad, const FragmentUniforms& params, const Rect* viewport,
            std::uint32_t target_w, std::uint32_t target_h);
  void release_picture();
  void release_blur();
  void release_glow();

  SDL_GPUDevice* device_;
  SDL_GPUSampler* sampler_ = nullptr;
  SDL_GPUGraphicsPipeline* sharp_to_swapchain_ = nullptr;
  SDL_GPUGraphicsPipeline* sharp_to_offscreen_ = nullptr;
  SDL_GPUGraphicsPipeline* blur_to_offscreen_ = nullptr;
  SDL_GPUGraphicsPipeline* crt_to_swapchain_ = nullptr;
  SDL_GPUGraphicsPipeline* beam_to_lit_ = nullptr;
  SDL_GPUGraphicsPipeline* bezel_to_swapchain_ = nullptr;  // blended over the picture
  const BezelModel* bezel_ = nullptr;
  BezelTube tube_{};
  bool bezel_lamp_ = false;
  BezelFit bezel_fit_ = BezelFit::Picture;
  std::optional<BezelLayout> bezel_layout_;
  Style style_ = Style::Sharp;
  int reserved_left_ = 0;
  int reserved_right_ = 0;
  std::pair<int, int> covered_{};
  [[nodiscard]] int left_edge() const { return std::max(reserved_left_, covered_.first); }
  [[nodiscard]] int right_edge() const { return std::max(reserved_right_, covered_.second); }

  // The last three frames, for the beam; picture_ is the newest, and shown_ what is drawn: it, or the beam's light.
  SDL_GPUTexture* frames_[3] = {};
  int newest_ = 0;
  int frames_filled_ = 0;
  SDL_GPUTexture* picture_ = nullptr;
  SDL_GPUTexture* lit_ = nullptr;
  SDL_GPUTexture* shown_ = nullptr;
  std::optional<Beam> beam_;
  SDL_GPUTransferBuffer* transfer_ = nullptr;
  int tex_w_ = 0, tex_h_ = 0;
  std::array<float, 3> ground_{}; // a light panel's colour where no dot is dark (0 to 1): the brightest seen lately
  int line_rows_ = 1;  // the picture's rows a scanline takes (VideoView::rows_per_line)
  [[nodiscard]] bool whole_multiples() const { return integer_scaling_ && !smooth_; }

  int virtual_w_ = 0, virtual_h_ = 0;
  bool has_frame_ = false;
  bool integer_scaling_ = true;
  bool smooth_ = false; // the picture has no dots of its own

  struct PendingImage {
    std::vector<std::uint32_t> pixels;
    int width = 0, height = 0, virtual_width = 0, virtual_height = 0;
  };
  std::optional<PendingImage> pending_;

  SDL_GPUTexture* blur_a_ = nullptr;
  SDL_GPUTexture* blur_b_ = nullptr;
  std::uint32_t blur_w_ = 0, blur_h_ = 0;

  // The picture's light on the case's surround (bezel.frag.hlsl): the picture halved a few times
  // (each halving a 2x2 average), then blurred, so it is a soft wash of its colours, not its detail.
  static constexpr int kGlowLevels = 3;
  SDL_GPUTexture* glow_[kGlowLevels] = {};
  SDL_GPUTexture* glow_spare_ = nullptr;  // the blur's other half, the smallest level's size
  std::uint32_t glow_w_[kGlowLevels] = {}, glow_h_[kGlowLevels] = {};
  bool has_glow_ = false;
};

} // namespace vitrine::frontend
