// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The picture as a CRT shows it: sharp-bilinear sampling (see sharp_bilinear.frag.hlsl) through a
// slight barrel curvature, with rounded corners, scanlines and a vignette. Each effect is off at 0,
// so the same shader draws plain rounded corners. Needs a linear-filtering sampler.

Texture2D<float4> source : register(t0, space2);
SamplerState linear_sampler : register(s0, space2);

cbuffer Params : register(b0, space3) {
  float2 source_size;    // texels
  float2 scale;          // output pixels per texel, per axis
  float2 output_size;    // the picture's rectangle, in output pixels
  float corner_radius;   // output pixels
  float curvature;       // 0: flat
  float4 background;     // shown outside the rounded screen
  float scanlines;       // 0 to 1: how dark the gaps between lines are
  float vignette;        // 0 to 1: how much the edges darken
  float line_rows;       // texels a scanline takes (2 where the picture holds both fields' rows)
  float unused;
};

float4 sharp_sample(float2 uv) {
  const float2 texel = uv * source_size;
  const float2 base = floor(texel);
  const float2 offset = frac(texel) - 0.5;
  const float2 flat = max(0.5 - 0.5 / scale, 0.0);
  const float2 blend = (offset - clamp(offset, -flat, flat)) * scale + 0.5;
  return source.Sample(linear_sampler, (base + blend) / source_size);
}

// Signed distance from a rounded rectangle filling `size` (negative inside).
float rounded_box(float2 p, float2 size, float radius) {
  const float2 q = abs(p - size * 0.5) - (size * 0.5 - radius);
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

float4 main(float2 texcoord : TEXCOORD0) : SV_Target0 {
  // Barrel curvature: points move outwards with the square of their distance from the centre.
  const float2 centred = texcoord * 2.0 - 1.0;
  const float2 bent = centred * (1.0 + curvature * dot(centred, centred));
  const float2 uv = bent * 0.5 + 0.5;

  float3 colour = sharp_sample(saturate(uv)).rgb;
  // Scanlines need a few output pixels per line to read as lines rather than moire.
  const float lines = scanlines * saturate(scale.y * line_rows - 2.0);
  const float phase = frac(uv.y * source_size.y / line_rows);
  colour *= 1.0 - lines * (1.0 - pow(sin(3.14159265 * phase), 2.0));
  colour *= 1.0 - vignette * dot(bent, bent) * 0.5;

  const float inside = saturate(0.5 - rounded_box(uv * output_size, output_size, corner_radius));
  return float4(lerp(background.rgb, colour, inside), 1.0);
}
