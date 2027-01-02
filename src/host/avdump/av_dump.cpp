// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Client.EmuHawk/AVOut/AVSync.cs, WavWriter.cs, FFmpegWriter.cs, MainForm.cs
// (GetCaptureProvider)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/av_dump.h"

#include "host/avdump/nut_muxer.h"
#include "host/avdump/wav_file.h"
#include "host/state/codec.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <format>
#include <fstream>
#include <stdexcept>
#include <utility>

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

class WavWriter final : public AvWriter {
public:
  explicit WavWriter(std::filesystem::path path) : path_(std::move(path)) {}
  void begin(const AvFormat& format) override {
    rate_ = format.sample_rate;
    wav_.open(path_, rate_);
  }
  void frame(std::span<const std::uint32_t>) override {}
  void audio(std::span<const std::int16_t> samples) override {
    wav_.write(samples);
    if (wav_.data_bytes() >= kSplitBytes) {
      wav_.close();
      wav_.open(numbered_file(path_, ++segment_), rate_);
    }
  }
  void finish() override { wav_.close(); }

private:
  static constexpr std::uint64_t kSplitBytes = 2'000'000'000;

  std::filesystem::path path_;
  WavFile wav_;
  std::uint32_t rate_ = 0;
  int segment_ = 0;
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

// The last lines ffmpeg said, for the message when it fails.
std::string last_lines(const std::filesystem::path& log) {
  constexpr std::size_t kLines = 5;
  std::ifstream in(log);
  std::deque<std::string> lines;
  for (std::string line; std::getline(in, line);) {
    if (line.ends_with('\r')) {
      line.pop_back();
    }
    if (!line.empty()) {
      lines.push_back(std::move(line));
    }
    if (lines.size() > kLines) {
      lines.pop_front();
    }
  }
  std::string text;
  for (const auto& line : lines) {
    text += "\n" + line;
  }
  return text;
}

class FfmpegWriter final : public AvWriter {
public:
  FfmpegWriter(std::filesystem::path path, std::string ffmpeg, std::string command, std::vector<VideoChapter> chapters)
      : path_(std::move(path)), ffmpeg_(std::move(ffmpeg)), command_(std::move(command)),
        chapters_(std::move(chapters)) {}
  ~FfmpegWriter() override {
    if (pipe_ != nullptr) {
      VITRINE_PCLOSE(pipe_);
      remove_log();
    }
  }

  void begin(const AvFormat& format) override { start(format); }
  [[nodiscard]] bool takes_sizes() const override { return true; }
  void resize(const AvFormat& format) override {
    end();
    ++segment_;
    start(format);
  }
  void frame(std::span<const std::uint32_t> pixels) override {
    muxer_->video(pixels);
    ++frames_;
  }
  void audio(std::span<const std::int16_t> samples) override { muxer_->audio(samples); }
  void finish() override { end(); }

private:
  void start(const AvFormat& format) {
    const auto file = numbered_file(path_, segment_);
    log_ = file;
    log_ += ".ffmpeg.log";
    const std::string command = quote(ffmpeg_) + " -hide_banner -loglevel error -y -f nut -i - " +
                                chapter_options(file, format) + command_ + " " + quote(file.string()) + " 2>" +
                                quote(log_.string());
#ifdef _WIN32
    pipe_ = VITRINE_POPEN(("\"" + command + "\"").c_str(), "wb");
#else
    pipe_ = VITRINE_POPEN(command.c_str(), "w");
#endif
    if (pipe_ == nullptr) {
      throw std::runtime_error("could not start ffmpeg (" + ffmpeg_ + ")");
    }
    muxer_ = std::make_unique<NutMuxer>(format, [this](std::span<const std::uint8_t> bytes) {
      if (std::fwrite(bytes.data(), 1, bytes.size(), pipe_) != bytes.size()) {
        fail("ffmpeg stopped");
      }
    });
  }
  // ffmpeg reads the chapters from a file beside the video, which goes when the video is finished.
  [[nodiscard]] std::string chapter_options(const std::filesystem::path& file, const AvFormat& format) {
    if (chapters_.empty()) {
      return {};
    }
    const auto before = format.fps.num > 0 ? frames_ * 1000 * format.fps.den / format.fps.num : 0;
    metadata_ = file;
    metadata_ += ".ffmpeg.txt";
    std::ofstream(metadata_, std::ios::binary | std::ios::trunc) << ffmpeg_metadata(chapters_, before);
    return "-f ffmetadata -i " + quote(metadata_.string()) + " -map_chapters 1 ";
  }
  void end() {
    muxer_->finish();
    muxer_.reset();
    const int status = VITRINE_PCLOSE(pipe_);
    pipe_ = nullptr;
    if (status != 0) {
      fail("ffmpeg failed");
    }
    remove_log();
  }
  [[noreturn]] void fail(const std::string& what) {
    if (pipe_ != nullptr) {
      VITRINE_PCLOSE(pipe_); // it has said all it will once it is closed
      pipe_ = nullptr;
    }
    const auto said = last_lines(log_);
    remove_log();
    throw std::runtime_error(what + (said.empty() ? std::string(" without saying why") : ":" + said));
  }
  void remove_log() {
    std::error_code error;
    std::filesystem::remove(log_, error);
    if (!metadata_.empty()) {
      std::filesystem::remove(metadata_, error);
    }
  }

  std::filesystem::path path_, log_, metadata_;
  std::string ffmpeg_, command_;
  std::vector<VideoChapter> chapters_;
  std::uint64_t frames_ = 0;
  std::FILE* pipe_ = nullptr;
  std::unique_ptr<NutMuxer> muxer_;
  int segment_ = 0;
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
                                             const std::string& command, std::vector<VideoChapter> chapters) {
  return std::make_unique<FfmpegWriter>(path, ffmpeg, command, std::move(chapters));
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

namespace {

void scale_nearest(const emu::VideoView& video, int width, int height, std::vector<std::uint32_t>& out) {
  out.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  auto* target = out.data();
  for (int y = 0; y < height; ++y) {
    const auto row = video.row(static_cast<int>(static_cast<std::int64_t>(y) * video.height / height));
    for (int x = 0; x < width; ++x) {
      *target++ = row[static_cast<std::size_t>(static_cast<std::int64_t>(x) * video.width / width)];
    }
  }
}

} // namespace

// The picture at the size asked for: resized (its pixels then square), or padded (its pixels as they were).
emu::VideoView AvDumper::shape(const emu::VideoView& video) {
  const int width = options_.width;
  const int height = options_.height;
  if (width <= 0 || height <= 0) {
    return video;
  }
  if (!options_.pad) {
    scale_nearest(video, width, height, shaped_);
    return {shaped_.data(), width, height, width, width, height};
  }
  shaped_.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0xFF000000u);
  const int left = (width - video.width) / 2; // negative when the picture is larger: its middle is kept
  const int top = (height - video.height) / 2;
  const int first_x = std::max(0, left);
  const int end_x = std::min(width, left + video.width);
  for (int y = std::max(0, top); y < std::min(height, top + video.height); ++y) {
    const auto row = video.row(y - top);
    std::copy(row.begin() + (first_x - left), row.begin() + (end_x - left),
              shaped_.begin() + static_cast<std::ptrdiff_t>(y) * width + first_x);
  }
  return {shaped_.data(),
          width,
          height,
          width,
          static_cast<int>(static_cast<std::int64_t>(width) * video.virtual_width / video.width),
          static_cast<int>(static_cast<std::int64_t>(height) * video.virtual_height / video.height),
          video.rows_per_line};
}

void AvDumper::write_frame(const emu::VideoView& video) {
  const bool same = video.width == format_.width && video.height == format_.height;
  if (!same && writer_->takes_sizes()) {
    format_.width = video.width;
    format_.height = video.height;
    format_.virtual_width = video.virtual_width;
    format_.virtual_height = video.virtual_height;
    format_.rows_per_line = video.rows_per_line;
    writer_->resize(format_);
  }
  if (video.width == format_.width && video.height == format_.height && video.pitch == video.width) {
    writer_->frame(
        std::span(video.pixels, static_cast<std::size_t>(video.width) * static_cast<std::size_t>(video.height)));
  } else {
    scale_nearest(video, format_.width, format_.height, scaled_);
    writer_->frame(scaled_);
  }
  ++frames_written_;
}

// Exactly rate/fps samples for this frame, taken from what the machine has made. A shortage or a surplus of more than
// half a frame is stretched or squeezed (linear), so the sound can't drift from the picture.
void AvDumper::write_fitted_audio(std::span<const std::int16_t> samples) {
  constexpr auto kChannels = static_cast<std::size_t>(emu::kAudioChannels);
  sound_.insert(sound_.end(), samples.begin(), samples.end());
  const auto fps_num = static_cast<std::int64_t>(format_.fps.num);
  const auto owed =
      static_cast<std::int64_t>(format_.sample_rate) * static_cast<std::int64_t>(format_.fps.den) + sound_remainder_;
  const auto wanted = static_cast<std::size_t>(owed / fps_num);
  sound_remainder_ = owed % fps_num;
  const auto have = sound_.size() / kChannels;
  if (have >= wanted && have - wanted <= wanted / 2) {
    writer_->audio(std::span(sound_).first(wanted * kChannels));
    sound_.erase(sound_.begin(), sound_.begin() + static_cast<std::ptrdiff_t>(wanted * kChannels));
    return;
  }
  std::vector<std::int16_t> fitted(wanted * kChannels);
  for (std::size_t i = 0; have > 0 && i < wanted; ++i) {
    const auto at = i * have;
    const auto first = at / wanted;
    const auto part = static_cast<std::int64_t>(at % wanted);
    const auto second = std::min(first + 1, have - 1);
    for (std::size_t c = 0; c < kChannels; ++c) {
      const std::int64_t a = sound_[first * kChannels + c];
      const std::int64_t b = sound_[second * kChannels + c];
      fitted[i * kChannels + c] = static_cast<std::int16_t>(a + (b - a) * part / static_cast<std::int64_t>(wanted));
    }
  }
  sound_.clear();
  writer_->audio(fitted);
}

void AvDumper::add(const emu::VideoView& picture, const emu::AudioView& audio, Rational fps, std::uint64_t number,
                   std::uint32_t sample_rate) {
  const auto video = shape(picture);
  if (!started_) {
    format_ = {fps,         video.width,        video.height, video.virtual_width, video.virtual_height,
               sample_rate, video.rows_per_line};
    writer_->begin(format_);
    // Each video frame counts as fps.den * rate / fps.num samples; thresholds as BizHawk's.
    thresh_total_ = static_cast<std::int64_t>(fps.den) * format_.sample_rate;
    thresh_one_ = thresh_total_ * 4 / 10;
    thresh_more_ = thresh_total_ * 9 / 10;
    started_ = true;
  }
  ++frames_added_;
  writer_->set_frame(number);
  if (!options_.audio_sync) {
    write_frame(video);
    write_fitted_audio(audio.samples);
    return;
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
    if (!sound_.empty()) {
      writer_->audio(sound_);
      sound_.clear();
    }
    writer_->finish();
  }
}

} // namespace vitrine::host
