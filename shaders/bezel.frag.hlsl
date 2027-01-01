// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TV or monitor around the picture (frontend/bezel.h): drawn over the picture, transparent
// where the tube is, so the case's surround frames it. Everything is signed distances to rounded
// rectangles and circles, in target pixels:
//   - the case: its plastic, a faint vertical sheen, a lighter rim along its top edge;
//   - the surround: walls sloping in to the tube, lit from above (the top wall in shade, the bottom
//     one catching the light), with the screen's own light glowing on them;
//   - the tube: dark glass at its corners, a faint reflection across it;
//   - the details: plates, panels, buttons, sockets, knobs, grooves, stripes and a lamp.

Texture2D<float4> glow : register(t0, space2);  // the picture, small and blurred (Presenter::make_glow)
SamplerState linear_sampler : register(s0, space2);

#define MAX_SHAPES 40  // bezel.h's kMaxBezelShapes

cbuffer Params : register(b0, space3) {
  float4 device;     // x, y, w, h
  float4 screen;     // x, y, w, h: the picture
  float4 recess;     // x0, y0, x1, y1: the surround's outer edge
  float4 body;       // rgb, case corner radius
  float4 walls;      // rgb, tube corner radius
  float4 info;       // shape count, lamp lit, dark case (1) or light (0), the surround's corner radius
  float4 hinge;      // x0, y0, x1, y1: the case across the picture, between two screens (all 0: none)
  float4 shape_rect[MAX_SHAPES];  // x0, y0, x1, y1 in case units
  float4 shape_info[MAX_SHAPES];  // kind, r, g, b
};

// Signed distance to a rounded rectangle given by its corners (negative inside).
float box(float2 p, float2 lo, float2 hi, float radius) {
  const float2 centre = (lo + hi) * 0.5;
  const float2 half_size = (hi - lo) * 0.5;
  const float2 q = abs(p - centre) - (half_size - radius);
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

float cover(float d) { return saturate(0.5 - d); }  // coverage of a pixel at signed distance d

// A cheap hash for the plastic's grain.
float grain(float2 p) { return frac(sin(dot(floor(p), float2(12.9898, 78.233))) * 43758.5453) - 0.5; }

// The picture's light near the screen's edge nearest p: a little way in from the edge, and spread
// along it, over an already blurred copy, so stripes and detail become a soft wash of colour.
float3 screen_light(float2 p) {
  const float2 lo = screen.xy;
  const float2 hi = screen.xy + screen.zw;
  const float2 q = clamp(p, lo, hi);
  const float2 uv = lerp((q - lo) / screen.zw, float2(0.5, 0.5), 0.08);
  const float2 spread = float2(0.12, 0.12 * screen.z / screen.w);
  float3 sum = float3(0, 0, 0);
  [unroll] for (int y = -1; y <= 1; ++y) {
    [unroll] for (int x = -1; x <= 1; ++x) {
      sum += glow.Sample(linear_sampler, saturate(uv + float2(x, y) * spread)).rgb;
    }
  }
  return sum / 9.0;
}

float4 main(float2 texcoord : TEXCOORD0) : SV_Target0 {
  const float2 p = device.xy + texcoord * device.zw;  // the quad covers the case exactly
  const float2 dlo = device.xy;
  const float2 dhi = device.xy + device.zw;
  const float scale = device.w;  // case units to pixels, vertically

  // ---- the case ----
  const int count = (int)info.x;
  float2 q = p;      // where this is on a case that doesn't taper
  float holes = 1.0;
  for (int j = 0; j < count && j < MAX_SHAPES; ++j) {
    const float outline = shape_info[j].x;
    if (outline > 8.5 && outline < 9.5) {  // cut away
      holes *= 1.0 - cover(box(p, dlo + shape_rect[j].xy * device.zw, dlo + shape_rect[j].zw * device.zw, 0.0));
    } else if (outline > 9.5 && outline < 10.5) {  // tapering
      const float foot = dlo.y + shape_rect[j].w * device.w;
      const float top = dlo.y + shape_rect[j].y * device.w;
      const float width = lerp(shape_rect[j].z - shape_rect[j].x, 1.0, saturate((p.y - top) / max(foot - top, 1.0)));
      const float middle = dlo.x + 0.5 * device.z;
      q.x = middle + (p.x - middle) / max(width, 0.1);
    }
  }
  const float case_cover = cover(box(q, dlo, dhi, body.w)) * holes;
  if (case_cover <= 0.0) {
    return float4(0, 0, 0, 0);
  }
  const float2 cu = (p - dlo) / device.zw;  // case units
  float3 colour = body.rgb * (1.04 - 0.08 * cu.y) + grain(p * 0.7) * 0.012;
  colour += 0.06 * saturate(1.0 - (p.y - dlo.y) / max(scale * 0.012, 1.0));  // the rim along the top

  // ---- the surround ----
  const float2 tlo = screen.xy;
  const float2 thi = screen.xy + screen.zw;
  const float tube_r = walls.w;
  const float d_tube = box(p, tlo, thi, tube_r);
  const float d_recess = box(p, recess.xy, recess.zw, info.w);
  if (d_recess < 0.5) {
    // where on the wall: 0 at the tube, 1 at the outer edge
    const float wall = saturate(d_tube / max(-d_recess + d_tube, 1.0));
    const float2 out_dir = normalize(p - clamp(p, tlo + tube_r, thi - tube_r) + 1e-4);
    const float light = 1.0 + 0.45 * out_dir.y;  // top wall shaded, bottom wall lit
    float3 w = walls.rgb * light * (0.72 + 0.28 * wall);
    const float falloff = exp(-max(d_tube, 0.0) / max(scale * 0.03, 1.0));
    w += screen_light(p) * falloff * 0.2;
    // the lip at the surround's outer edge
    w += 0.05 * saturate(1.0 - abs(d_recess) / 1.5) * (out_dir.y < 0 ? 1.0 : 0.3);
    colour = lerp(colour, w, cover(d_recess));
  }

  // ---- the details ----
  for (int i = 0; i < count && i < MAX_SHAPES; ++i) {
    const float2 lo = dlo + shape_rect[i].xy * device.zw;
    const float2 hi = dlo + shape_rect[i].zw * device.zw;
    const float kind = shape_info[i].x;
    const float3 tint = shape_info[i].yzw;
    const float2 size = hi - lo;
    if (kind < 0.5) {  // plate
      const float d = box(p, lo, hi, min(size.x, size.y) * 0.08);
      const float3 c = any(tint > 0.0) ? tint : body.rgb * 1.2;
      colour = lerp(colour, c + 0.04 * saturate(1.0 - abs(p.y - lo.y) / 2.0), cover(d));
    } else if (kind < 1.5) {  // recessed panel
      const float d = box(p, lo, hi, min(size.x, size.y) * 0.08);
      const float shade = 0.82 + 0.1 * saturate((p.y - lo.y) / size.y);
      float3 c = body.rgb * shade;
      c *= 1.0 - 0.25 * saturate(1.0 - (p.y - lo.y) / 3.0);  // the shadow under its top edge
      colour = lerp(colour, c, cover(d));
    } else if (kind < 2.5) {  // button
      const float d = box(p, lo, hi, min(size.x, size.y) * 0.15);
      const float t = saturate((p.y - lo.y) / size.y);
      float3 c = body.rgb * (1.25 - 0.35 * t);
      c = lerp(c, body.rgb * 0.5, saturate(1.0 + d / 1.2) * 0.5);  // its edge
      colour = lerp(colour, c, cover(d));
    } else if (kind < 3.5) {  // socket
      const float2 c0 = (lo + hi) * 0.5;
      const float r = min(size.x, size.y) * 0.5;
      const float d = length(p - c0) - r;
      float3 c = lerp(float3(0.05, 0.05, 0.05), body.rgb * 1.3, saturate((length(p - c0) - r * 0.45) / (r * 0.2)));
      colour = lerp(colour, c, cover(d));
    } else if (kind < 4.5) {  // knob
      const float2 c0 = (lo + hi) * 0.5;
      const float r = min(size.x, size.y) * 0.5;
      const float d = length(p - c0) - r;
      const float2 n = (p - c0) / r;
      float3 c = float3(0.09, 0.09, 0.095) * (1.0 - 0.35 * n.y) + 0.12 * saturate(1.0 - length(n + float2(0.35, 0.45)) * 1.6);
      colour = lerp(colour * (1.0 - 0.35 * saturate(1.0 - abs(d) / 3.0)), c, cover(d));
    } else if (kind < 5.5) {  // red, green and blue stripes
      const float d = box(p, lo, hi, 0.0);
      const float band = saturate((p.y - lo.y) / size.y) * 3.0;
      const float3 c = band < 1.0 ? float3(0.85, 0.15, 0.12) : band < 2.0 ? float3(0.15, 0.62, 0.2) : float3(0.15, 0.3, 0.8);
      colour = lerp(colour, c, cover(d));
    } else if (kind < 6.5) {  // groove
      const float d = box(p, lo, hi, 0.0);
      colour = lerp(colour, colour * 0.55, cover(d));
      colour += 0.04 * cover(box(p, float2(lo.x, hi.y), float2(hi.x, hi.y + 1.0), 0.0));
    } else if (kind < 7.5) {  // lamp
      const float2 c0 = (lo + hi) * 0.5;
      const float r = min(size.x, size.y) * 0.5;
      const float d = length(p - c0) - r;
      const float3 lit = any(tint > 0.0) ? tint : float3(1.0, 0.25, 0.18);  // its colour, or red
      const float3 lamp = info.y > 0.5 ? lit : lit * 0.3;
      colour = lerp(colour, lamp, cover(d));
    } else if (kind > 8.5 && kind < 10.5) {
      // the case's outline: above
    } else if (kind > 10.5 && kind < 11.5) {  // pill
      const float d = box(p, lo, hi, min(size.x, size.y) * 0.5);
      const float t = saturate((p.y - lo.y) / size.y);
      const float3 c = tint * (1.12 - 0.3 * t);
      colour = lerp(colour * (1.0 - 0.3 * saturate(1.0 - abs(d) / 2.5)), c, cover(d));
    } else if (kind > 11.5 && kind < 12.5) {  // raised plate
      const float r = min(size.x, size.y) * 0.05;
      const float d = box(p, lo, hi, r);
      const float edge = saturate(1.0 + d / max(scale * 0.012, 1.0));  // 1 at its rim
      const float side = (p.y - lo.y) / size.y * 2.0 - 1.0;  // -1 at the top
      const float3 c = tint * (1.03 - 0.16 * edge * side);
      colour = lerp(colour * (1.0 - 0.25 * saturate(1.0 - abs(d) / 3.0)), c, cover(d));
    } else if (kind > 12.5) {  // crest: below 63% of its height its sides run in, by 26.5% until 83%
      const float2 u = (p - lo) / size;
      const float in_by = saturate((u.y - 0.63) / 0.2) * 0.265;
      const float d = max(box(p, lo, hi, min(size.x, size.y) * 0.04), (in_by - min(u.x, 1.0 - u.x)) * size.x * 0.75);
      colour = lerp(colour, tint + 0.04 * saturate(1.0 - abs(p.y - lo.y) / 2.0), cover(d));
    } else {  // round push button: its colour, lit from above, in a shadowed ring
      const float2 c0 = (lo + hi) * 0.5;
      const float r = min(size.x, size.y) * 0.5;
      const float d = length(p - c0) - r;
      const float2 n = (p - c0) / r;
      const float3 base = any(tint > 0.0) ? tint : body.rgb * 0.62;
      float3 c = base * (1.08 - 0.22 * n.y) + 0.10 * saturate(1.0 - length(n + float2(0.3, 0.5)) * 1.8);
      colour = lerp(colour * (1.0 - 0.3 * saturate(1.0 - abs(d) / 2.5)), c, cover(d));
    }
  }

  // ---- the tube: clear for the picture, dark glass at its corners, a faint reflection ----
  float in_tube = cover(d_tube);
  if (hinge.z > hinge.x) {
    const float d_hinge = box(p, hinge.xy, hinge.zw, 0.0);
    in_tube *= 1.0 - cover(d_hinge);
    // its pin: a dark line along the middle
    const float2 from_middle = abs(p - (hinge.xy + hinge.zw) * 0.5);
    const float2 half_size = (hinge.zw - hinge.xy) * 0.5;
    const float off = half_size.x > half_size.y ? from_middle.y : from_middle.x;
    colour *= 1.0 - 0.5 * cover(d_hinge) * saturate(1.5 - off);
  }
  const float in_screen = cover(box(p, tlo, thi, 0.0));
  const float2 su = (p - tlo) / screen.zw;
  const float sheen = 0.035 * saturate(1.0 - length(su - float2(0.2, 0.15)) * 1.4);
  if (in_screen > 0.0) {
    // the picture shows through the tube; outside the tube's rounded corners, the case
    const float3 glass = float3(sheen, sheen, sheen);
    const float alpha = lerp(1.0, sheen, in_tube);
    const float3 c = lerp(colour, glass / max(alpha, 1e-3), in_tube);
    return float4(c * alpha, alpha * case_cover);  // premultiplied
  }
  return float4(colour * case_cover, case_cover);
}
