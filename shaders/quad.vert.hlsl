// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A rectangle from four triangle-strip vertices, generated from SV_VertexID (no vertex buffer).
// rect: x0, y0, x1, y1 in normalised device coordinates. uv: u0, v0, u1, v1.

cbuffer Quad : register(b0, space1) {
  float4 rect;
  float4 uv;
};

struct Output {
  float2 texcoord : TEXCOORD0;
  float4 position : SV_Position;
};

Output main(uint id : SV_VertexID) {
  const float2 corner = float2(id & 1, id >> 1);
  Output o;
  o.position = float4(lerp(rect.x, rect.z, corner.x), lerp(rect.y, rect.w, corner.y), 0.0, 1.0);
  o.texcoord = lerp(uv.xy, uv.zw, corner);
  return o;
}
