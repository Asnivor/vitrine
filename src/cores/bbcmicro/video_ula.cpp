// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/VideoULA.cpp, GPL-3.0

#include "cores/bbcmicro/video_ula.h"

namespace vitrine::cores::bbc {

void VideoUla::emit(std::uint32_t* out, bool display) {
  if (!display) {
    for (int i = 0; i < 8; ++i) {
      out[i] = 0xFF000000u;
    }
  } else {
    switch (line_width()) {
    case 0: {  // 2 MHz: one pixel the whole half-microsecond
      const std::uint32_t c = shift();
      for (int i = 0; i < 8; ++i) {
        out[i] = c;
      }
      break;
    }
    case 1:  // 4 MHz
      for (int p = 0; p < 2; ++p) {
        const std::uint32_t c = shift();
        for (int i = 0; i < 4; ++i) {
          out[p * 4 + i] = c;
        }
      }
      break;
    case 2:  // 8 MHz
      for (int p = 0; p < 4; ++p) {
        const std::uint32_t c = shift();
        out[p * 2] = out[p * 2 + 1] = c;
      }
      break;
    default:  // 16 MHz
      for (int p = 0; p < 8; ++p) {
        out[p] = shift();
      }
      break;
    }
  }
  if ((cursor_pattern_ & 1) != 0) {
    for (int i = 0; i < 8; ++i) {
      out[i] ^= 0x00FFFFFFu;
    }
  }
  cursor_pattern_ = static_cast<std::uint8_t>(cursor_pattern_ >> (1 + (fast_6845() ? 1 : 0)));
}

void VideoUla::teletext_cursor(std::uint32_t* out) {
  if ((cursor_pattern_ & 1) != 0) {
    for (int i = 0; i < 8; ++i) {
      out[i] ^= 0x00FFFFFFu;
    }
  }
  cursor_pattern_ = static_cast<std::uint8_t>(cursor_pattern_ >> 1);
}

void VideoUla::sync_state(emu::StateArchive& ar) {
  ar.section("VideoULA", 1, [&] {
    ar.sync("control", control_);
    ar.sync_array("palette", std::span(palette_));
    ar.sync("work", work_);
    ar.sync("cursor_pattern", cursor_pattern_);
  });
}

} // namespace vitrine::cores::bbc
