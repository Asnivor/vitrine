// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/FFmpegWriterForm.cs, IVideoWriter.cs,
// VideoWriterChooserForm.cs Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/settings.h"
#include "host/avdump/av_dump.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

inline constexpr std::string_view kCustomFfmpegPreset = "[Custom]";
inline constexpr std::string_view kDefaultFfmpegPreset = "Matroska Lossless (FLAC)";

// What a video dump is written as, and how. BizHawk's setting names are in the comments.
struct DumpSettings {
  std::string writer = "ffmpeg";                                  // VideoWriter: a VideoWriterInfo id
  std::string ffmpeg_format = std::string(kDefaultFfmpegPreset);  // FFmpegFormat: an FfmpegPreset name
  std::string ffmpeg_custom_command = "-c:a foo -c:v bar -f baz"; // FFmpegCustomCommand
  int resize_width = 0; // AVWriterResizeWidth and AVWriterResizeHeight: 0 for the picture's own size
  int resize_height = 0;
  bool pad = false;         // AVWriterPad: the picture unscaled in the middle of that size
  bool audio_sync = true;   // VideoWriterAudioSync: AvDumper::Options::audio_sync
  bool crop = false;        // Vitrine's: crop the borders off as the window does (the window's to do)
  bool capture_osd = false; // AviCaptureOsd: the picture as the window shows it (the window's to do)
  int gif_frameskip = 3;    // GifWriterFrameskip, 0 to 999
  int gif_delay = -1;       // GifWriterDelay: hundredths of a second, to 100; -1 from the frame rate
  int jmd_compression = 3;  // JmdCompression, 0 to 9
  int jmd_threads = 3;      // JmdThreads, 1 to 6
  std::string avi_codec;    // AviCodecToken, in BizHawk's form; or a codec's four letters; empty: uncompressed

  [[nodiscard]] AvDumper::Options dumper_options() const { return {resize_width, resize_height, pad, audio_sync}; }
};

// The same settings as a schema, for the window's page and the command line's --dump-set.
[[nodiscard]] const emu::SettingsSchema& dump_schema();
[[nodiscard]] DumpSettings dump_settings(const emu::SettingsValues& values);

// The movie being played, for the writer that keeps such a thing (JMD).
struct DumpMovie {
  std::string game, authors;
  std::uint64_t length_ms = 0;
  std::uint64_t rerecords = 0;
  std::vector<VideoChapter> chapters = {}; // for the kinds of file that have them: ffmpeg's Matroska and MP4
};

struct VideoWriterInfo {
  std::string_view id; // BizHawk's short name
  std::string_view name;
  std::string_view description;
};
// Every writer this build has, the FFmpeg one first and the rest by name.
[[nodiscard]] std::span<const VideoWriterInfo> video_writers();

struct FfmpegPreset {
  std::string_view name;
  std::string_view description;
  std::string_view command; // ffmpeg's output options; empty for the custom one
  bool vitrine = false;     // not one of BizHawk's
};
[[nodiscard]] std::span<const FfmpegPreset> ffmpeg_presets();

// ffmpeg's output options for these settings. Throws std::runtime_error if the preset is unknown.
[[nodiscard]] std::string ffmpeg_command(const DumpSettings& settings);
// The extension (no dot) that names the container `command` asks for with -f: "mkv" for matroska.
[[nodiscard]] std::string ffmpeg_extension(std::string_view command);
// The extension the chosen writer's file has.
[[nodiscard]] std::string dump_extension(const DumpSettings& settings);

// The chosen writer, writing to `path` (and files named after it). `ffmpeg` is needed by the FFmpeg writer only.
// Throws std::runtime_error with a message for the user.
[[nodiscard]] std::unique_ptr<AvWriter> make_dump_writer(const DumpSettings& settings,
                                                         const std::filesystem::path& path, const std::string& ffmpeg,
                                                         const std::optional<DumpMovie>& movie = std::nullopt);

// A syncless recording (its .syncless.txt file) made into one video by the writer chosen in `settings`: BizHawk's
// Syncless Recording Tools. Returns the frames written.
std::uint64_t export_syncless(const std::filesystem::path& project, const DumpSettings& settings,
                              const std::filesystem::path& path, const std::string& ffmpeg);

} // namespace vitrine::host
