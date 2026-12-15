// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Client.EmuHawk/AVOut/AVSync.cs (VideoStretcher)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/av_dump.h"

#include "host/state/codec.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <stdexcept>

#ifdef _WIN32
#define VITRINE_POPEN _popen
#define VITRINE_PCLOSE _pclose
#else
#define VITRINE_POPEN popen
#define VITRINE_PCLOSE pclose
#endif

namespace vitrine::host {

namespace {

// ---- WAV ---------------------------------------------------------------------------------------

class WavFile {
public:
  void open(const std::filesystem::path& path, std::uint32_t rate) {
    rate_ = rate;
    out_.open(path, std::ios::binary | std::ios::trunc);
    if (!out_) {
      throw std::runtime_error("could not create " + path.string());
    }
    write_header(0);
  }
  void write(std::span<const std::int16_t> samples) {
    out_.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size_bytes()));
    data_bytes_ += samples.size_bytes();
  }
  void close() {
    if (!out_.is_open()) {
      return;
    }
    out_.seekp(0);
    write_header(data_bytes_);  // sizes are only known at the end
    out_.close();
  }

private:
  void put32(std::uint32_t v) {
    const char b[4] = {static_cast<char>(v), static_cast<char>(v >> 8), static_cast<char>(v >> 16), static_cast<char>(v >> 24)};
    out_.write(b, 4);
  }
  void put16(std::uint16_t v) {
    const char b[2] = {static_cast<char>(v), static_cast<char>(v >> 8)};
    out_.write(b, 2);
  }
  void write_header(std::uint64_t data_bytes) {
    // Plain 44-byte RIFF header; capped at 4 GB (over 6 hours at 48 kHz stereo s16).
    const auto data = static_cast<std::uint32_t>(std::min<std::uint64_t>(data_bytes, 0xFFFFFFFFull - 36));
    out_.write("RIFF", 4);
    put32(36 + data);
    out_.write("WAVEfmt ", 8);
    put32(16);
    put16(1);  // PCM
    put16(2);  // stereo
    put32(rate_);
    put32(rate_ * 4);
    put16(4);
    put16(16);
    out_.write("data", 4);
    put32(data);
  }

  std::ofstream out_;
  std::uint32_t rate_ = 0;
  std::uint64_t data_bytes_ = 0;
};

class WavWriter final : public AvWriter {
public:
  explicit WavWriter(std::filesystem::path path) : path_(std::move(path)) {}
  void begin(const AvFormat& format) override { wav_.open(path_, format.sample_rate); }
  void frame(std::span<const std::uint32_t>) override {}
  void audio(std::span<const std::int16_t> samples) override { wav_.write(samples); }
  void finish() override { wav_.close(); }

private:
  std::filesystem::path path_;
  WavFile wav_;
};

// ---- PNG sequence --------------------------------------------------------------------------------

class PngSequenceWriter final : public AvWriter {
public:
  explicit PngSequenceWriter(std::filesystem::path path) : path_(std::move(path)) {}
  void begin(const AvFormat& format) override {
    format_ = format;
    auto wav = path_;
    wav.replace_extension(".wav");
    wav_.open(wav, format.sample_rate);
  }
  void frame(std::span<const std::uint32_t> pixels) override {
    // A picture drawn two buffer rows a scanline (crt_monitor) is scaled to its display aspect, as the GUI shows it;
    // any other is written as it is.
    const int height = format_.rows_per_line > 1 ? png_height(format_) : format_.height;
    const auto rows = scale_png_rows(pixels, format_.width, format_.height, format_.width, height);
    const emu::VideoView view{rows.data(), format_.width, height, format_.width, format_.width, height};
    const auto png = encode_png(view);
    auto file = path_;
    file.replace_filename(std::format("{}_{:06}.png", path_.stem().string(), ++index_));
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    if (!out) {
      throw std::runtime_error("could not write " + file.string());
    }
  }
  void audio(std::span<const std::int16_t> samples) override { wav_.write(samples); }
  void finish() override { wav_.close(); }

private:
  std::filesystem::path path_;
  AvFormat format_;
  WavFile wav_;
  std::uint64_t index_ = 0;
};

// ---- ffmpeg ------------------------------------------------------------------------------------

std::string quote(const std::string& s) { return "\"" + s + "\""; }

int run_command(const std::string& command) {
#ifdef _WIN32
  // cmd.exe strips one level of outer quotes from the whole line.
  return std::system(("\"" + command + "\"").c_str());
#else
  return std::system(command.c_str());
#endif
}

class FfmpegWriter final : public AvWriter {
public:
  FfmpegWriter(std::filesystem::path path, std::string ffmpeg, std::string video_args, std::string audio_args)
      : path_(std::move(path)), ffmpeg_(std::move(ffmpeg)), video_args_(std::move(video_args)),
        audio_args_(std::move(audio_args)) {}
  ~FfmpegWriter() override {
    if (pipe_ != nullptr) {
      VITRINE_PCLOSE(pipe_);
    }
  }

  void begin(const AvFormat& format) override {
    video_tmp_ = path_;
    video_tmp_ += ".video.mkv";
    audio_tmp_ = path_;
    audio_tmp_ += ".audio.wav";
    wav_.open(audio_tmp_, format.sample_rate);
    // An odd width or height (the C64's 385 x 541) gets a black column or row: 4:2:0 encoders need even sizes,
    // and padding keeps every pixel as it was (no scaling).
    // Non-square pixels: tell the encoder the display aspect via the sample aspect ratio.
    const auto sar_num = static_cast<long long>(format.virtual_width) * format.height;
    const auto sar_den = static_cast<long long>(format.virtual_height) * format.width;
    const std::string command =
        quote(ffmpeg_) + " -hide_banner -loglevel error -y -f rawvideo -pix_fmt bgra -s " +
        std::to_string(format.width) + "x" + std::to_string(format.height) + " -framerate " +
        std::to_string(format.fps.num) + "/" + std::to_string(format.fps.den) + " -i - -vf pad=ceil(iw/2)*2:ceil(ih/2)*2,setsar=" +
        std::to_string(sar_num) + "/" + std::to_string(sar_den) + " " + video_args_ + " " + quote(video_tmp_.string());
#ifdef _WIN32
    pipe_ = VITRINE_POPEN(("\"" + command + "\"").c_str(), "wb");
#else
    pipe_ = VITRINE_POPEN(command.c_str(), "w");
#endif
    if (pipe_ == nullptr) {
      throw std::runtime_error("could not start ffmpeg (" + ffmpeg_ + ")");
    }
  }
  void frame(std::span<const std::uint32_t> pixels) override {
    if (std::fwrite(pixels.data(), 4, pixels.size(), pipe_) != pixels.size()) {
      throw std::runtime_error("ffmpeg stopped accepting video (see its error output)");
    }
  }
  void audio(std::span<const std::int16_t> samples) override { wav_.write(samples); }
  void finish() override {
    wav_.close();
    const int video_status = VITRINE_PCLOSE(pipe_);
    pipe_ = nullptr;
    if (video_status != 0) {
      throw std::runtime_error("ffmpeg failed while encoding the video");
    }
    const std::string mux = quote(ffmpeg_) + " -hide_banner -loglevel error -y -i " + quote(video_tmp_.string()) +
                            " -i " + quote(audio_tmp_.string()) + " -map 0:v -map 1:a -c:v copy " + audio_args_ +
                            " -shortest " + quote(path_.string());
    if (run_command(mux) != 0) {
      throw std::runtime_error("ffmpeg failed while muxing the audio (intermediate files kept)");
    }
    std::error_code ec;
    std::filesystem::remove(video_tmp_, ec);
    std::filesystem::remove(audio_tmp_, ec);
  }

private:
  std::filesystem::path path_;
  std::string ffmpeg_, video_args_, audio_args_;
  std::filesystem::path video_tmp_, audio_tmp_;
  std::FILE* pipe_ = nullptr;
  WavFile wav_;
};

// Sound only, in the format the file's extension names: written as a WAV beside it, then encoded by
// ffmpeg (FLAC, MP3, Ogg, Opus, M4A...).
class AudioFileWriter final : public AvWriter {
public:
  AudioFileWriter(std::filesystem::path path, std::string ffmpeg) : path_(std::move(path)), ffmpeg_(std::move(ffmpeg)) {}
  void begin(const AvFormat& format) override {
    tmp_ = path_;
    tmp_ += ".audio.wav";
    wav_.open(tmp_, format.sample_rate);
  }
  void frame(std::span<const std::uint32_t>) override {}
  void audio(std::span<const std::int16_t> samples) override { wav_.write(samples); }
  void finish() override {
    wav_.close();
    auto ext = path_.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const std::string codec = ext == ".mp3"    ? "-c:a libmp3lame -q:a 2"
                              : ext == ".flac" ? "-c:a flac"
                              : ext == ".ogg"  ? "-c:a libvorbis -q:a 6"
                              : ext == ".opus" ? "-c:a libopus -b:a 160k"
                              : ext == ".m4a"  ? "-c:a aac -b:a 256k"
                                               : "";
    const std::string command = quote(ffmpeg_) + " -hide_banner -loglevel error -y -i " + quote(tmp_.string()) + " " +
                                codec + " " + quote(path_.string());
    if (run_command(command) != 0) {
      throw std::runtime_error("ffmpeg failed to encode " + path_.filename().string() + " (the WAV is kept)");
    }
    std::error_code ec;
    std::filesystem::remove(tmp_, ec);
  }

private:
  std::filesystem::path path_, tmp_;
  std::string ffmpeg_;
  WavFile wav_;
};

} // namespace

std::unique_ptr<AvWriter> make_wav_writer(const std::filesystem::path& path) { return std::make_unique<WavWriter>(path); }

std::unique_ptr<AvWriter> make_audio_writer(const std::filesystem::path& path, const std::string& ffmpeg) {
  auto ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext == ".wav") {
    return make_wav_writer(path);
  }
  const auto encoder = ffmpeg.empty() ? find_ffmpeg() : ffmpeg;
  if (encoder.empty()) {
    throw std::runtime_error("ffmpeg was not found on the PATH: it is needed for " + ext + " (WAV needs nothing)");
  }
  return std::make_unique<AudioFileWriter>(path, encoder);
}

std::unique_ptr<AvWriter> make_png_sequence_writer(const std::filesystem::path& path) {
  return std::make_unique<PngSequenceWriter>(path);
}

int png_height(const AvFormat& format) {
  if (format.virtual_width <= 0 || format.virtual_height <= 0) {
    return format.height;
  }
  const auto scaled = (static_cast<std::int64_t>(format.width) * format.virtual_height * 2 + format.virtual_width) /
                      (static_cast<std::int64_t>(format.virtual_width) * 2);
  return std::max(1, static_cast<int>(scaled));
}

std::vector<std::uint32_t> scale_png_rows(std::span<const std::uint32_t> pixels, int width, int height, int pitch,
                                          int out_height) {
  std::vector<std::uint32_t> out(static_cast<std::size_t>(width) * static_cast<std::size_t>(out_height));
  for (int y = 0; y < out_height; ++y) {
    // the source rows this output row covers; at least one (enlarging repeats a row)
    const int first = static_cast<int>(static_cast<std::int64_t>(y) * height / out_height);
    const int last = std::max(first + 1, static_cast<int>(static_cast<std::int64_t>(y + 1) * height / out_height));
    const auto count = static_cast<std::uint32_t>(last - first);
    for (int x = 0; x < width; ++x) {
      std::uint32_t alpha = 0;
      std::uint32_t red = 0;
      std::uint32_t green = 0;
      std::uint32_t blue = 0;
      for (int row = first; row < last; ++row) {
        const auto pixel =
            pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(pitch) + static_cast<std::size_t>(x)];
        alpha += (pixel >> 24) & 0xFFu;
        red += (pixel >> 16) & 0xFFu;
        green += (pixel >> 8) & 0xFFu;
        blue += pixel & 0xFFu;
      }
      out[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] =
          ((alpha / count) << 24) | ((red / count) << 16) | ((green / count) << 8) | (blue / count);
    }
  }
  return out;
}

std::unique_ptr<AvWriter> make_ffmpeg_writer(const std::filesystem::path& path, const std::string& ffmpeg,
                                             const std::string& video_args, const std::string& audio_args) {
  return std::make_unique<FfmpegWriter>(path, ffmpeg, video_args, audio_args);
}

std::string find_ffmpeg() {
  const char* path_env = std::getenv("PATH");
  if (path_env == nullptr) {
    return {};
  }
#ifdef _WIN32
  const char sep = ';';
  const char* exe = "ffmpeg.exe";
#else
  const char sep = ':';
  const char* exe = "ffmpeg";
#endif
  std::string paths(path_env);
  std::size_t start = 0;
  while (start <= paths.size()) {
    const auto end = paths.find(sep, start);
    const std::filesystem::path candidate =
        std::filesystem::path(paths.substr(start, end == std::string::npos ? std::string::npos : end - start)) / exe;
    std::error_code ec;
    if (std::filesystem::exists(candidate, ec)) {
      return candidate.string();
    }
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return {};
}

void AvDumper::write_frame(const emu::VideoView& video) {
  if (video.width == format_.width && video.height == format_.height && video.pitch == video.width) {
    writer_->frame(std::span(video.pixels, static_cast<std::size_t>(video.width) * video.height));
  } else {
    // Resolution changed mid-dump (a mode switch): nearest-neighbour to the dump's size.
    scaled_.resize(static_cast<std::size_t>(format_.width) * format_.height);
    for (int y = 0; y < format_.height; ++y) {
      const auto row = video.row(y * video.height / format_.height);
      for (int x = 0; x < format_.width; ++x) {
        scaled_[static_cast<std::size_t>(y) * format_.width + x] = row[static_cast<std::size_t>(x * video.width / format_.width)];
      }
    }
    writer_->frame(scaled_);
  }
  ++frames_written_;
}

void AvDumper::add(const emu::VideoView& video, const emu::AudioView& audio, Rational fps) {
  if (!started_) {
    format_ = {fps,
               video.width,
               video.height,
               video.virtual_width,
               video.virtual_height,
               emu::kAudioSampleRate,
               video.rows_per_line};
    writer_->begin(format_);
    // Each video frame counts as fps.den * rate / fps.num samples; thresholds as BizHawk's.
    thresh_total_ = static_cast<std::int64_t>(fps.den) * format_.sample_rate;
    thresh_one_ = thresh_total_ * 4 / 10;
    thresh_more_ = thresh_total_ * 9 / 10;
    started_ = true;
  }
  accumulated_ += static_cast<std::int64_t>(audio.frames()) * static_cast<std::int64_t>(format_.fps.num);
  if (accumulated_ >= thresh_one_) {
    write_frame(video);
    accumulated_ -= thresh_total_;
  } else {
    ++dropped_;
  }
  while (accumulated_ >= thresh_more_) {
    write_frame(video);
    accumulated_ -= thresh_total_;
    ++duplicated_;
  }
  writer_->audio(audio.samples);
}

void AvDumper::finish() {
  if (started_) {
    writer_->finish();
  }
}

} // namespace vitrine::host
