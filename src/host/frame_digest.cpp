// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/frame_digest.h"

#include "common/hash.h"

#include <array>
#include <bit>

namespace vitrine::host {

// Hashing raw pixel/sample bytes is only portable on little-endian hosts. Every platform Vitrine
// targets is little-endian; if that ever changes, hash explicit LE bytes instead.
static_assert(std::endian::native == std::endian::little, "frame hashes assume a little-endian host");

namespace {

void hash_int(Fnv1a64& h, std::int32_t v) { h.update(std::as_bytes(std::span(&v, 1))); }

} // namespace

std::uint64_t hash_video(const emu::VideoView& video) {
  Fnv1a64 h;
  hash_int(h, video.width);
  hash_int(h, video.height);
  hash_int(h, video.virtual_width);
  hash_int(h, video.virtual_height);
  if (video.pixels != nullptr) {
    for (int y = 0; y < video.height; ++y) {
      h.update(std::as_bytes(video.row(y)));
    }
  }
  return h.value();
}

std::uint64_t hash_audio(const emu::AudioView& audio) { return fnv1a64(std::as_bytes(audio.samples)); }

} // namespace vitrine::host
