// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Client.EmuHawk/AVOut/AVSync.cs (VideoStretcher)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "common/rational.h"
#include "emu/types.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::host {

// What a dump receives: the container frame rate is the machine's exact refresh rate, audio is the
// system rate (48 kHz stereo s16).
struct AvFormat {
  Rational fps;
  int width = 0;            // the first frame's buffer size; later frames are scaled to it
  int height = 0;
  int virtual_width = 0;    // display aspect: pixels may be non-square
  int virtual_height = 0;
  std::uint32_t sample_rate = emu::kAudioSampleRate;
  int rows_per_line = 1; // buffer rows a scanline takes (VideoView::rows_per_line)
};

// The height a PNG of this picture has at its display aspect (virtual_width x virtual_height) and its own width.
[[nodiscard]] int png_height(const AvFormat& format);
// The picture's rows resampled to out_height: each output row the average (integer, per channel) of the source rows
// it covers, or a repeat of one when enlarging.
[[nodiscard]] std::vector<std::uint32_t> scale_png_rows(std::span<const std::uint32_t> pixels, int width, int height,
                                                        int pitch, int out_height);

// A video/audio sink (BizHawk's IVideoWriter).
class AvWriter {
public:
  virtual ~AvWriter() = default;
  virtual void begin(const AvFormat& format) = 0;
  // Pixels are 0xAARRGGBB at the format's width x height.
  virtual void frame(std::span<const std::uint32_t> pixels) = 0;
  virtual void audio(std::span<const std::int16_t> samples) = 0;
  // Throws std::runtime_error if the output could not be completed.
  virtual void finish() = 0;
};

// WAV only.
[[nodiscard]] std::unique_ptr<AvWriter> make_wav_writer(const std::filesystem::path& path);
// Sound only, by the extension: .wav directly; anything else (.flac, .mp3, .ogg, .opus, .m4a) encoded
// by ffmpeg (`ffmpeg` empty: found on the PATH). Throws if ffmpeg is needed and missing.
[[nodiscard]] std::unique_ptr<AvWriter> make_audio_writer(const std::filesystem::path& path, const std::string& ffmpeg = {});
// <stem>_000001.png, ... plus <stem>.wav.
[[nodiscard]] std::unique_ptr<AvWriter> make_png_sequence_writer(const std::filesystem::path& path);
// Encodes with an external ffmpeg: video is piped straight into the final codec, audio goes to a
// WAV beside it, and finish() muxes both into `path`. `video_args` are ffmpeg's output codec options.
[[nodiscard]] std::unique_ptr<AvWriter> make_ffmpeg_writer(const std::filesystem::path& path,
                                                           const std::string& ffmpeg,
                                                           const std::string& video_args = "-c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p",
                                                           const std::string& audio_args = "-c:a flac");
// Finds ffmpeg on the PATH (or returns empty).
[[nodiscard]] std::string find_ffmpeg();

// Feeds a writer frame by frame, keeping video in step with audio exactly as BizHawk's default
// "audio sync" does: audio is written exactly as produced and video frames are dropped or
// duplicated against the sample count. Vitrine's cores already produce exactly rate/fps samples per
// frame on average, so in practice this never drops or duplicates - it is the safety net.
class AvDumper {
public:
  explicit AvDumper(std::unique_ptr<AvWriter> writer) : writer_(std::move(writer)) {}

  // One emulated frame. The first call fixes the format.
  void add(const emu::VideoView& video, const emu::AudioView& audio, Rational fps);
  void finish();

  [[nodiscard]] std::uint64_t frames_written() const { return frames_written_; }
  [[nodiscard]] std::uint64_t frames_duplicated() const { return duplicated_; }
  [[nodiscard]] std::uint64_t frames_dropped() const { return dropped_; }

private:
  void write_frame(const emu::VideoView& video);

  std::unique_ptr<AvWriter> writer_;
  AvFormat format_;
  bool started_ = false;
  std::int64_t accumulated_ = 0;  // audio samples x fps numerator, minus frames written
  std::int64_t thresh_total_ = 0, thresh_one_ = 0, thresh_more_ = 0;
  std::vector<std::uint32_t> scaled_;
  std::uint64_t frames_written_ = 0, duplicated_ = 0, dropped_ = 0;
};

} // namespace vitrine::host
