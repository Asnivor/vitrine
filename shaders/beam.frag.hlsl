// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// One display refresh of a frame as a tube gives it off (host/video/beam.h, docs/crt-motion.md): each row is lit from when
// the beam passes it, for as long as its brightness takes. Draws the picture's own size.

Texture2D<float4> newest : register(t0, space2);
SamplerState newest_sampler : register(s0, space2);
Texture2D<float4> before : register(t1, space2);
SamplerState before_sampler : register(s1, space2);
Texture2D<float4> before_that : register(t2, space2);
SamplerState before_that_sampler : register(s2, space2);

cbuffer Params : register(b0, space3) {
  float from_time;     // the refresh, in frames from the newest one's start
  float to_time;
  float gain;
  float picture_time;  // the beam's time on the picture, of a frame
};

float3 lit(float3 colour, float start) {
  const float3 end = start + saturate(pow(max(colour, 0.0), 2.2) * gain);
  return max(min(end, to_time) - max(start, from_time), 0.0);
}

float4 main(float2 uv : TEXCOORD0) : SV_Target0 {
  const float start = uv.y * picture_time;
  const float3 light = lit(newest.Sample(newest_sampler, uv).rgb, start) + lit(before.Sample(before_sampler, uv).rgb, start - 1.0) +
                       lit(before_that.Sample(before_that_sampler, uv).rgb, start - 2.0);
  return float4(pow(saturate(light / (to_time - from_time)), 1.0 / 2.2), 1.0);
}
