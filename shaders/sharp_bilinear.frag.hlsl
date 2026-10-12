// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Sharp-bilinear scaling: each source texel is drawn as a solid block, and only a band about one
// output pixel wide at texel edges is blended. At whole-number scales this is identical to nearest
// neighbour; at fractional scales it avoids nearest's uneven pixel widths without bilinear's blur.
// Needs a linear-filtering sampler.

Texture2D<float4> source : register(t0, space2);
SamplerState linear_sampler : register(s0, space2);

cbuffer Params : register(b0, space3) {
  float2 source_size;   // texels
  float2 scale;         // output pixels per texel, per axis
  float4 tint;          // multiplied in (1,1,1,1 = unchanged)
};

float4 main(float2 texcoord : TEXCOORD0) : SV_Target0 {
  const float2 texel = texcoord * source_size;
  const float2 base = floor(texel);
  const float2 offset = frac(texel) - 0.5;
  // Distance from the texel centre within which the texel is drawn flat.
  const float2 flat = max(0.5 - 0.5 / scale, 0.0);
  const float2 blend = (offset - clamp(offset, -flat, flat)) * scale + 0.5;
  return source.Sample(linear_sampler, (base + blend) / source_size) * tint;
}
