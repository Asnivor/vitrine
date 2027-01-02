// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/AVSync.cs, MainForm.cs (GetCaptureProvider)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "common/rational.h"
#include "emu/types.h"
#include "host/movie/chapters.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::host {

// What a dump receives: the container frame rate is the machine's exact refresh rate, audio is the
// system rate (48 kHz stereo s16).
struct AvFormat {
  Rational fps;
  int width = 0; // the picture's buffer size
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
  // Whether pictures of another size can follow: then resize() is called before the first of them, with the new size
  // (and nothing else in the format changed). Otherwise they are scaled to the size the dump began with.
  [[nodiscard]] virtual bool takes_sizes() const { return false; }
  virtual void resize(const AvFormat&) {}
  // The number of the emulated frame whose picture and sound come next.
  virtual void set_frame(std::uint64_t) {}
  // Pixels are 0xAARRGGBB at the format's width x height.
  virtual void frame(std::span<const std::uint32_t> pixels) = 0;
  virtual void audio(std::span<const std::int16_t> samples) = 0;
  // Throws std::runtime_error if the output could not be completed.
  virtual void finish() = 0;
};

// WAV only: a new file every 2 GB ("name_1.wav"...).
[[nodiscard]] std::unique_ptr<AvWriter> make_wav_writer(const std::filesystem::path& path);
// Sound only, by the extension: .wav directly; anything else (.flac, .mp3, .ogg, .opus, .m4a) encoded
// by ffmpeg (`ffmpeg` empty: found on the PATH). Throws if ffmpeg is needed and missing.
[[nodiscard]] std::unique_ptr<AvWriter> make_audio_writer(const std::filesystem::path& path, const std::string& ffmpeg = {});
// <stem>_000001.png, ... plus <stem>.wav.
[[nodiscard]] std::unique_ptr<AvWriter> make_png_sequence_writer(const std::filesystem::path& path);
// What Vitrine's own lossy recording asks ffmpeg for; the container comes from the file's extension. An odd width or
// height (the C64's 385 x 541) gets a black column or row: 4:2:0 needs even sizes, and nothing is scaled.
inline constexpr const char* kHighQualityVideo =
    "-vf \"pad=ceil(iw/2)*2:ceil(ih/2)*2\" -c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p";
inline constexpr const char* kLosslessSound = "-c:a flac";
// Encodes with an external ffmpeg, given picture and sound together down one pipe. `command` is ffmpeg's output
// options. A change of picture size starts a new file ("name_1.mkv"...), which has the chapters from there on.
[[nodiscard]] std::unique_ptr<AvWriter> make_ffmpeg_writer(const std::filesystem::path& path, const std::string& ffmpeg,
                                                           const std::string& command,
                                                           std::vector<VideoChapter> chapters = {});
// Finds ffmpeg on the PATH (or returns empty).
[[nodiscard]] std::string find_ffmpeg();

// Feeds a writer frame by frame, keeping picture and sound together one of BizHawk's two ways. Vitrine's cores make
// exactly rate/fps samples a frame on average, so in practice neither changes anything: they are the safety net.
class AvDumper {
public:
  struct Options {
    int width = 0; // the size every picture is made (nearest neighbour), or 0 for its own
    int height = 0;
    bool pad = false; // put the picture unscaled in the middle of that size instead, on black
    // On: the sound is written exactly as made, and pictures are dropped or repeated to follow it (the default). Off:
    // one picture for each emulated frame, and the sound is made to fit.
    bool audio_sync = true;
  };

  explicit AvDumper(std::unique_ptr<AvWriter> writer) : AvDumper(std::move(writer), Options{}) {}
  AvDumper(std::unique_ptr<AvWriter> writer, Options options) : writer_(std::move(writer)), options_(options) {}

  // One emulated frame. The first call fixes the format.
  void add(const emu::VideoView& video, const emu::AudioView& audio, Rational fps) {
    add(video, audio, fps, frames_added_);
  }
  // `number` is the emulated frame's, for a writer that names files by it.
  void add(const emu::VideoView& video, const emu::AudioView& audio, Rational fps, std::uint64_t number,
           std::uint32_t sample_rate = emu::kAudioSampleRate);
  void finish();

  [[nodiscard]] std::uint64_t frames_added() const { return frames_added_; } // emulated frames handed in
  [[nodiscard]] std::uint64_t frames_written() const { return frames_written_; }
  [[nodiscard]] std::uint64_t frames_duplicated() const { return duplicated_; }
  [[nodiscard]] std::uint64_t frames_dropped() const { return dropped_; }

private:
  [[nodiscard]] emu::VideoView shape(const emu::VideoView& video);
  void write_frame(const emu::VideoView& video);
  void write_fitted_audio(std::span<const std::int16_t> samples);

  std::unique_ptr<AvWriter> writer_;
  Options options_;
  AvFormat format_;
  bool started_ = false;
  std::int64_t accumulated_ = 0;  // audio samples x fps numerator, minus frames written
  std::int64_t thresh_total_ = 0, thresh_one_ = 0, thresh_more_ = 0;
  std::int64_t sound_remainder_ = 0; // audio_sync off: the fraction of a sample owed, x fps numerator
  std::vector<std::int16_t> sound_;  // audio_sync off: samples not yet written
  std::vector<std::uint32_t> shaped_, scaled_;
  std::uint64_t frames_added_ = 0;
  std::uint64_t frames_written_ = 0, duplicated_ = 0, dropped_ = 0;
};

} // namespace vitrine::host
