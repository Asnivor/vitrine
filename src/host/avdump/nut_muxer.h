// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/NutMuxer.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "host/avdump/av_dump.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::host {

// A NUT stream (ffmpeg.org/~michael/nut.txt) of one uncompressed BGRA video track and one 16-bit PCM audio track: what
// the FFmpeg writer feeds ffmpeg, so that picture and sound go down one pipe, and what the NUT writer puts in a file.
class NutMuxer {
public:
  using Sink = std::function<void(std::span<const std::uint8_t>)>;

  // Writes the headers at once.
  NutMuxer(const AvFormat& format, Sink sink);
  void video(std::span<const std::uint32_t> pixels);
  void audio(std::span<const std::int16_t> samples);
  // Ends both tracks and writes what is still queued.
  void finish();

private:
  struct Packet {
    std::vector<std::uint8_t> bytes;
    std::uint64_t pts = 0;
  };

  void write_headers(const AvFormat& format);
  [[nodiscard]] static Packet make_packet(std::span<const std::uint8_t> payload, std::uint64_t pts, int stream);
  // Whether this video packet's time is at or before that audio packet's.
  [[nodiscard]] bool video_first(const Packet& video, const Packet& audio) const;
  void queue_video(std::span<const std::uint8_t> payload);
  void queue_audio(std::span<const std::uint8_t> payload, std::size_t frames);

  Sink sink_;
  Rational fps_;
  std::uint32_t sample_rate_ = 0;
  std::uint64_t video_pts_ = 0;      // in frames
  std::uint64_t audio_pts_ = 0;      // in samples
  std::deque<Packet> video_, audio_; // waiting for the other track to catch up, so they interleave by time
};

} // namespace vitrine::host
