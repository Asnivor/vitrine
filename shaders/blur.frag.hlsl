// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// One direction of a separable Gaussian blur (run twice: horizontal, then vertical). 9 taps folded
// into 5 linear-filtered samples. Used for the frosted background behind menus.

Texture2D<float4> source : register(t0, space2);
SamplerState linear_sampler : register(s0, space2);

cbuffer Params : register(b0, space3) {
  float2 step;   // one texel in the blur direction, in UV units (scaled for a wider blur)
  float2 unused;
  float4 tint;
};

float4 main(float2 texcoord : TEXCOORD0) : SV_Target0 {
  const float weights[3] = { 0.2270270270, 0.3162162162, 0.0702702703 };
  const float offsets[3] = { 0.0, 1.3846153846, 3.2307692308 };
  float4 sum = source.Sample(linear_sampler, texcoord) * weights[0];
  [unroll] for (int i = 1; i < 3; ++i) {
    sum += source.Sample(linear_sampler, texcoord + step * offsets[i]) * weights[i];
    sum += source.Sample(linear_sampler, texcoord - step * offsets[i]) * weights[i];
  }
  return sum * tint;
}
