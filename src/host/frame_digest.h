// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/types.h"

#include <cstdint>

namespace vitrine::host {

// A per-frame fingerprint: the basis of run records, golden tests and the determinism check.
struct FrameDigest {
  std::uint64_t video = 0;  // dimensions + visible pixels (padding beyond `width` is ignored)
  std::uint64_t audio = 0;  // this frame's samples
  bool lagged = false;

  friend bool operator==(const FrameDigest&, const FrameDigest&) = default;
};

[[nodiscard]] std::uint64_t hash_video(const emu::VideoView& video);
[[nodiscard]] std::uint64_t hash_audio(const emu::AudioView& audio);

} // namespace vitrine::host
