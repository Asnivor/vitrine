// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/FFmpegWriterForm.cs, IVideoWriter.cs,
// VideoWriterChooserForm.cs Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/dump_settings.h"

#include "host/avdump/writers.h"

#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace vitrine::host {

namespace {

constexpr VideoWriterInfo kWriters[] = {
    {"ffmpeg", "FFmpeg writer",
     "Uses an external FFmpeg process to encode video and audio. Various formats supported. Splits on resolution "
     "change."},
#ifdef _WIN32
    {"vfwavi", "AVI writer",
     "Uses the Microsoft AVIFIL32 system to write .avi files. Audio is uncompressed; video can be compressed with any "
     "installed VCM codec. Splits on 2G and resolution change."},
#endif
    {"gif", "GIF writer", "Creates an animated .gif."},
    {"imagesequence", "Image sequence writer", "Writes a sequence of 24bpp PNG or JPG files."},
    {"jmd", "JMD writer",
     "Writes a JPC-rr multidump file (JMD). These can be read and further processed with jpc-streamtools. One JMD file "
     "contains all audio (uncompressed) and video (compressed)."},
    {"nut", "NUT writer",
     "Writes a series of .nut files to disk, a container format which can be opened by ffmpeg. All data is "
     "uncompressed. Splits occur on resolution changes."},
    {"syncless", "Syncless recording",
     "Writes each frame to a directory as a PNG and WAV pair, identified by frame number. The results can be exported "
     "into one video file (vitrine-cli syncless-export)."},
    {"wave", "WAV writer",
     "Writes a series of standard RIFF wav files containing uncompressed audio. Does not write video. Splits every "
     "2G."},
    {"pngwav", "PNG sequence with a WAV (Vitrine)", "A PNG for each frame, numbered, and one WAV of the sound."},
};

constexpr FfmpegPreset kPresets[] = {
    {"AVI Lossless UT Video",
     "Lossless UT video and uncompressed audio in an AVI container. Compatible with AVISource(), if UT Video decoder "
     "is "
     "installed. Fast, but low compression.",
     "-c:a pcm_s16le -c:v utvideo -pred median -pix_fmt gbrp -f avi"},
    {"AVI Lossless FFV1",
     "Lossless FFV1 video and uncompressed audio in an AVI container. Compatible with AVISource(), if ffmpeg based "
     "decoder is installed. Slow, but high compression.",
     "-c:a pcm_s16le -c:v ffv1 -pix_fmt bgr0 -level 1 -g 1 -coder 1 -context 1 -f avi"},
    {"AVI Lossless AVC",
     "Lossless AVC video and uncompressed audio in an AVI container. High speed and compression, compatible with "
     "AVISource() if x264vfw or ffmpeg based decoder is installed. Seeking may be unstable.",
     "-c:a pcm_s16le -c:v libx264rgb -qp 0 -preset ultrafast -g 10 -pix_fmt rgb24 -f avi"},
    {"AVI Uncompressed", "Uncompressed video and audio in an AVI container. Very large, don't use!",
     "-c:a pcm_s16le -c:v rawvideo -f avi"},
    {"Matroska Lossless", "Lossless AVC video and uncompressed audio in a Matroska container.",
     "-c:a pcm_s16le -c:v libx264rgb -qp 0 -pix_fmt rgb24 -f matroska"},
    {"Matroska", "AVC video and Vorbis audio in a Matroska container.", "-c:a libvorbis -c:v libx264 -f matroska"},
    {"MP4", "AVC video and AAC audio in an MP4 container.", "-c:a aac -c:v libx264 -f mp4"},
    {"WebM", "VP8 video and Vorbis audio in a WebM container.", "-c:a libvorbis -c:v libvpx -auto-alt-ref 0 -f webm"},
    {"Ogg", "Theora video and Vorbis audio in an Ogg container.", "-c:a libvorbis -c:v libtheora -f ogg"},
    {"Xvid", "Xvid video and MP3 audio in an AVI container.", "-c:a libmp3lame -c:v libxvid -f avi"},
    {"QuickTime", "AVC video and AAC audio in a QuickTime container.", "-c:a aac -c:v libx264 -f mov"},
    {"FLV", "AVC video and AAC audio in a Flash Video container.", "-c:a aac -c:v libx264 -f flv"},
    {kDefaultFfmpegPreset,
     "Vitrine's own, for longplays: every pixel and sample exactly as the machine made them, the sound losslessly "
     "compressed.",
     "-c:a flac -c:v libx264rgb -qp 0 -pix_fmt rgb24 -f matroska", true},
    {"Matroska High Quality (FLAC)",
     "Vitrine's own: AVC video close to lossless that more players can show, and lossless sound.",
     "-vf \"pad=ceil(iw/2)*2:ceil(ih/2)*2\" -c:a flac -c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p "
     "-f matroska",
     true},
    {kCustomFfmpegPreset, "Write your own ffmpeg command. For advanced users only.", {}},
};

} // namespace

std::span<const VideoWriterInfo> video_writers() { return kWriters; }
std::span<const FfmpegPreset> ffmpeg_presets() { return kPresets; }

const emu::SettingsSchema& dump_schema() {
  static const emu::SettingsSchema schema = [] {
    const DumpSettings defaults;
    emu::SettingsSchema s;
    std::vector<emu::SettingOption> writers;
    for (const auto& w : kWriters) {
      writers.push_back({std::string(w.id), std::string(w.name)});
    }
    std::vector<emu::SettingOption> presets;
    for (const auto& p : kPresets) {
      presets.push_back({std::string(p.name), std::string(p.name) + (p.vitrine ? " - Vitrine" : "")});
    }
    s.add_enum(
        "writer", "Writer",
        "FFmpeg makes every kind of video file, and needs ffmpeg installed. The others are for special uses, and need "
        "nothing.",
        defaults.writer, std::move(writers));
    s.add_int("resize_width", "Resize to width",
              "Every picture is made this width and height (nearest neighbour). 0 for its own size; both are needed. "
              "Many codecs want multiples of 4.",
              0, 0, 16384);
    s.add_int("resize_height", "Resize to height", "See above.", 0, 0, 16384);
    s.add_bool("pad", "Pad instead of resizing",
               "The picture stays as it is, in the middle of that width and height, on black.", defaults.pad);
    s.add_bool("audio_sync", "Sync to audio",
               "On: the sound is recorded exactly as made, and pictures are dropped or repeated to follow it. Off: one "
               "picture for each frame of the machine, and the sound made to fit.",
               defaults.audio_sync);
    s.add_bool("crop", "Crop the borders (Vitrine)",
               "When a machine's borders are cropped in the window (its own Borders setting), crop the recording to "
               "match. What the machine displays is never cut, also where a bezel hides its edge: should it draw "
               "wider later on, the recording goes on in a second file of that size. Off: the whole picture.",
               defaults.crop);
    s.add_bool("capture_osd", "Capture the display",
               "Record the picture as the window shows it: its style, bezel and on-screen messages, at the window's "
               "size. Off: the machine's own picture.",
               defaults.capture_osd);
    s.group("FFmpeg writer");
    s.add_enum("ffmpeg_format", "Format",
               "What ffmpeg writes. The two marked Vitrine are its own: Matroska Lossless (FLAC) keeps every pixel and "
               "sample, and is the one for longplays. The rest are BizHawk's.",
               defaults.ffmpeg_format, std::move(presets));
    s.add_string("ffmpeg_custom_command", "Custom command",
                 "ffmpeg's output options for the [Custom] format; -f names the container.",
                 defaults.ffmpeg_custom_command);
    s.group("GIF writer");
    s.add_int("gif_frameskip", "Frames to skip", "After each frame kept.", defaults.gif_frameskip, 0, 999);
    s.add_int("gif_delay", "Delay", "How long each frame is shown, in hundredths of a second. -1: from the frame rate.",
              defaults.gif_delay, -1, 100);
    s.group("JMD writer");
    s.add_int("jmd_compression", "Compression", "0: none. 9: the hardest.", defaults.jmd_compression, 0, 9);
    s.add_int("jmd_threads", "Compression threads", "", defaults.jmd_threads, 1, 6);
#ifdef _WIN32
    s.group("AVI writer");
    s.add_string("avi_codec", "Codec",
                 "The codec last chosen in Windows' own dialog, or a codec's four letters. Empty: uncompressed.",
                 defaults.avi_codec);
#endif
    return s;
  }();
  return schema;
}

DumpSettings dump_settings(const emu::SettingsValues& values) {
  DumpSettings s;
  s.writer = values.get_string("writer");
  s.ffmpeg_format = values.get_string("ffmpeg_format");
  s.ffmpeg_custom_command = values.get_string("ffmpeg_custom_command");
  s.resize_width = static_cast<int>(values.get_int("resize_width"));
  s.resize_height = static_cast<int>(values.get_int("resize_height"));
  s.pad = values.get_bool("pad");
  s.audio_sync = values.get_bool("audio_sync");
  s.crop = values.get_bool("crop");
  s.capture_osd = values.get_bool("capture_osd");
  s.gif_frameskip = static_cast<int>(values.get_int("gif_frameskip"));
  s.gif_delay = static_cast<int>(values.get_int("gif_delay"));
  s.jmd_compression = static_cast<int>(values.get_int("jmd_compression"));
  s.jmd_threads = static_cast<int>(values.get_int("jmd_threads"));
#ifdef _WIN32
  s.avi_codec = values.get_string("avi_codec");
#endif
  return s;
}

std::string ffmpeg_command(const DumpSettings& settings) {
  if (settings.ffmpeg_format == kCustomFfmpegPreset) {
    return settings.ffmpeg_custom_command;
  }
  const auto* preset = std::find_if(std::begin(kPresets), std::end(kPresets),
                                    [&](const FfmpegPreset& p) { return p.name == settings.ffmpeg_format; });
  if (preset == std::end(kPresets)) {
    throw std::runtime_error("there is no ffmpeg format called " + settings.ffmpeg_format);
  }
  return std::string(preset->command);
}

std::string ffmpeg_extension(std::string_view command) {
  std::istringstream words{std::string(command)};
  for (std::string word; words >> word;) {
    if (word == "-f" && words >> word) {
      return word == "matroska" ? "mkv" : word;
    }
  }
  return {};
}

std::string dump_extension(const DumpSettings& settings) {
  if (settings.writer == "ffmpeg") {
    return ffmpeg_extension(ffmpeg_command(settings));
  }
  static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kExtensions = {
      {{"vfwavi", "avi"},
       {"gif", "gif"},
       {"imagesequence", "png"},
       {"jmd", "jmd"},
       {"nut", "nut"},
       {"syncless", "syncless.txt"},
       {"wave", "wav"},
       {"pngwav", "png"}}};
  const auto found =
      std::find_if(kExtensions.begin(), kExtensions.end(), [&](const auto& e) { return e.first == settings.writer; });
  return found != kExtensions.end() ? std::string(found->second) : std::string();
}

std::unique_ptr<AvWriter> make_dump_writer(const DumpSettings& settings, const std::filesystem::path& path,
                                           const std::string& ffmpeg, const std::optional<DumpMovie>& movie) {
  const auto& writer = settings.writer;
  if (writer == "ffmpeg") {
    if (ffmpeg.empty()) {
      throw std::runtime_error("ffmpeg was not found: the FFmpeg writer needs it");
    }
    return make_ffmpeg_writer(path, ffmpeg, ffmpeg_command(settings),
                              movie ? movie->chapters : std::vector<VideoChapter>{});
  }
#ifdef _WIN32
  if (writer == "vfwavi") {
    return make_avi_writer(path, settings.avi_codec);
  }
#endif
  if (writer == "gif") {
    return make_gif_writer(path, settings.gif_frameskip, settings.gif_delay);
  }
  if (writer == "imagesequence") {
    return make_image_sequence_writer(path);
  }
  if (writer == "jmd") {
    return make_jmd_writer(path, settings.jmd_compression, settings.jmd_threads, movie);
  }
  if (writer == "nut") {
    return make_nut_writer(path);
  }
  if (writer == "syncless") {
    return make_syncless_writer(path);
  }
  if (writer == "wave") {
    return make_wav_writer(path);
  }
  if (writer == "pngwav") {
    return make_png_sequence_writer(path);
  }
  throw std::runtime_error("there is no video writer called " + writer);
}

} // namespace vitrine::host
