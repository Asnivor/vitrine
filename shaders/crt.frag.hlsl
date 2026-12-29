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
  float dots;            // 0 to 1: how far the gaps between a liquid crystal panel's dots show (0: a tube)
  float4 mask;           // a panel: the ground between its dots, and how dark a dot's shadow on it is (0 to 1)
                         // a tube: its phosphor mask: kind (0 none, 1 slot, 2 aperture grille, 3 dots), the
                         // triad pitch in output pixels, strength
};

// The phosphor mask's light at a point on the glass (output pixels): each triad a red, a green and a blue
// stripe (or dot), soft-edged as phosphor glows, with dimmer gaps between slots or dots. Its mean is 1, so
// it shades the picture without darkening it.
float3 phosphor_mask(float2 p) {
  const float pitch = mask.y;
  const float kind = mask.x;
  const float u = p.x / pitch;
  const float col = floor(u);
  // each primary peaks at its third of the triad, falling off smoothly to the others
  const float3 centres = float3(1.0 / 6.0, 0.5, 5.0 / 6.0);
  const float3 d = abs(frac(u) - centres);
  const float3 dist = min(d, 1.0 - d);
  float3 rgb = 0.6 + 0.8 * saturate(1.0 - dist * 3.0);
  float gap = 1.0;
  if (kind < 1.5) {
    // slots: staggered by half a slot in alternate columns; the bridges between them dimmer
    const float v = frac(p.y / (pitch * 1.5) + (fmod(col, 2.0) >= 1.0 ? 0.5 : 0.0));
    gap = 0.75 + 0.25 * smoothstep(0.0, 0.12, min(v, 0.88 - v) + 0.06);
  } else if (kind > 2.5) {
    // dots: rows offset by half a triad, dimmer between them
    const float row = p.y / (pitch * 0.866);
    gap = 0.8 + 0.2 * (0.5 + 0.5 * cos(6.2831853 * row));
  }
  return rgb * gap;
}

float4 sharp_sample(float2 uv) {
  const float2 texel = uv * source_size;
  const float2 base = floor(texel);
  const float2 offset = frac(texel) - 0.5;
  const float2 flat = max(0.5 - 0.5 / scale, 0.0);
  const float2 blend = (offset - clamp(offset, -flat, flat)) * scale + 0.5;
  return source.Sample(linear_sampler, (base + blend) / source_size);
}

// A liquid crystal panel: each texel a dot, with the ground showing round it. On a light panel (mask.w above 0) the
// dots stand a little above the ground, on which they cast a shadow down and to the right.
float3 panel(float2 uv, float3 colour) {
  if (mask.w > 0.0) {
    const float3 above = sharp_sample(saturate(uv - 0.3 / source_size)).rgb;
    colour = min(colour, lerp(mask.rgb, above, mask.w));
  }
  const float2 from_edge = 0.5 - abs(frac(uv * source_size) - 0.5); // in dots
  const float2 half_gap = max(0.06, 0.5 / scale);                   // at least one output pixel in all
  const float2 cover = saturate((half_gap - from_edge) * scale + 0.5);
  const float gap = max(cover.x, cover.y);
  // too small a dot has no room for a gap
  const float room = saturate((min(scale.x, scale.y) - 2.0) / 2.0);
  return lerp(colour, mask.rgb, gap * dots * room);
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
  if (dots > 0.0) {
    colour = panel(uv, colour);
  }
  // Scanlines need a few output pixels per line to read as lines rather than moire.
  const float lines = scanlines * saturate(scale.y * line_rows - 2.0);
  const float phase = frac(uv.y * source_size.y / line_rows);
  colour *= 1.0 - lines * (1.0 - pow(sin(3.14159265 * phase), 2.0));
  colour *= 1.0 - vignette * dot(bent, bent) * 0.5;
  // the tube's mask: on the glass (flat, not following the picture's curve), and only where its triads
  // are big enough to show without moire (from 5 output pixels, in full by 8). Subtle, as at a viewing
  // distance on a real tube.
  if (dots <= 0.0 && mask.x > 0.5) {
    const float s = mask.z * saturate((mask.y - 5.0) / 3.0);
    colour *= lerp(float3(1.0, 1.0, 1.0), phosphor_mask(texcoord * output_size), s);
  }

  const float inside = saturate(0.5 - rounded_box(uv * output_size, output_size, corner_radius));
  return float4(lerp(background.rgb, colour, inside), 1.0);
}
